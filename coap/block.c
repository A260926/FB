/*******************************************************************************
 *
 * Copyright (c) 2016 Intel Corporation and others.
 * All rights reserved. This program and the accompanying materials
 * are made available under the terms of the Eclipse Public License v2.0
 * and Eclipse Distribution License v1.0 which accompany this distribution.
 *
 * The Eclipse Public License is available at
 *    http://www.eclipse.org/legal/epl-v20.html
 * The Eclipse Distribution License is available at
 *    http://www.eclipse.org/org/documents/edl-v10.php.
 *
 * Contributors:
 *    Simon Bernard - initial API and implementation
 *    Tuve Nordius, Husqvarna Group - Please refer to git log
 *
 *******************************************************************************/
/*
 Copyright (c) 2016 Intel Corporation

 Redistribution and use in source and binary forms, with or without modification,
 are permitted provided that the following conditions are met:

     * Redistributions of source code must retain the above copyright notice,
       this list of conditions and the following disclaimer.
     * Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.
     * Neither the name of Intel Corporation nor the names of its contributors
       may be used to endorse or promote products derived from this software
       without specific prior written permission.

 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
 INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
 OF THE POSSIBILITY OF SUCH DAMAGE.
*/
#include "internals.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Per-peer bounds on the block1 state kept on the heap. A buffered transfer
 * holds at most LWM2M_COAP_MAX_MESSAGE_SIZE bytes, a completed transfer is
 * turned into a tombstone (resource URI + bookkeeping only) so the
 * retransmission of its last block can be answered without delivering the
 * payload a second time. The bounds keep the heap usage of a peer below
 * LWM2M_COAP_MAX_MESSAGE_SIZE * BLOCK1_MAX_BUFFERED_TRANSFERS plus a handful of
 * small tombstones, no matter how many broken or abandoned transfers a
 * misbehaving server sends.
 */
#define BLOCK1_MAX_BUFFERED_TRANSFERS 8
#define BLOCK1_MAX_TOMBSTONES 16

bool prv_matchBlock1(block_data_identifier_t identifier, lwm2m_block_data_t * blockData)
{
    if (blockData->identifier.uri == NULL || identifier.uri == NULL)
    {
        return false;
    }
    return strcmp(identifier.uri, blockData->identifier.uri) == 0;
}

bool prv_matchBlock2(block_data_identifier_t identifier, lwm2m_block_data_t * blockData)
{
    return identifier.mid == blockData->identifier.mid;
}

bool (* prv_get_matcher(block_type_t blockType)) (block_data_identifier_t, lwm2m_block_data_t *) {
    if (blockType == BLOCK_1)
    {
        return &prv_matchBlock1;
    }
    else
    {
        return &prv_matchBlock2;
    }
}

lwm2m_block_data_t * find_block_data(lwm2m_block_data_t * blockDataHead,
                                     block_data_identifier_t identifier,
                                     block_type_t blockType)
{
    bool (* match) (block_data_identifier_t, lwm2m_block_data_t *) = prv_get_matcher(blockType);
    lwm2m_block_data_t * blockData = blockDataHead;

    while (blockData != NULL && !match(identifier, blockData))
    {
        blockData = blockData->next;
    }

    return blockData;
}

/*
 * Creates and inserts a blockData entry.
 * Returns the newly created entry or NULL if creation fails.
 */
static
lwm2m_block_data_t * prv_block_insert(lwm2m_block_data_t ** pBlockDataHead, block_data_identifier_t identifier,
                                      block_type_t blockType)
{
    lwm2m_block_data_t * blockData = (lwm2m_block_data_t *) lwm2m_malloc(sizeof(lwm2m_block_data_t));
    if (NULL == blockData) return NULL;
    memset(blockData, 0, sizeof(lwm2m_block_data_t));
    blockData->next = *pBlockDataHead;
    blockData->blockType = blockType;
    blockData->identifier = identifier;
    if (blockType == BLOCK_1) {
        blockData->identifier.uri = lwm2m_strdup(identifier.uri);
        if (blockData->identifier.uri == NULL)
        {
            lwm2m_free(blockData);
            return NULL;
        }
    }
    *pBlockDataHead = blockData;
    return blockData;
}

static
void prv_block_unlink(lwm2m_block_data_t ** pBlockDataHead, lwm2m_block_data_t * blockData)
{
    if (blockData == *pBlockDataHead)
    {
        *pBlockDataHead = blockData->next;
    }
    else
    {
        lwm2m_block_data_t * target = *pBlockDataHead;
        while (target != NULL && target->next != blockData)
        {
            target = target->next;
        }
        if (target != NULL)
        {
            target->next = blockData->next;
        }
    }
    free_block_data(blockData);
}

static
void prv_block_data_delete(lwm2m_block_data_t ** pBlockDataHead,
                           block_data_identifier_t identifier,
                           block_type_t blockType
                           )
{
    lwm2m_block_data_t * removed = find_block_data(*pBlockDataHead, identifier, blockType);

    if (removed == NULL) {
        return;
    }

    prv_block_unlink(pBlockDataHead, removed);
}

/*
 * Moves an entry to the head of the list, marking it as the most recently
 * used one. Actively progressing transfers therefore never become eviction
 * candidates.
 */
static void prv_block_move_to_front(lwm2m_block_data_t ** pBlockDataHead, lwm2m_block_data_t * blockData)
{
    lwm2m_block_data_t * target;

    if (blockData == *pBlockDataHead)
    {
        return;
    }
    target = *pBlockDataHead;
    while (target != NULL && target->next != blockData)
    {
        target = target->next;
    }
    if (target == NULL)
    {
        return;
    }
    target->next = blockData->next;
    blockData->next = *pBlockDataHead;
    *pBlockDataHead = blockData;
}

/*
 * A tombstone is a block1 entry whose payload has been delivered and released;
 * an in-progress (buffered) transfer always keeps its payload buffer.
 */
static bool prv_block1_is_tombstone(const lwm2m_block_data_t * blockData)
{
    return blockData->blockType == BLOCK_1 && blockData->blockBuffer == NULL;
}

static size_t prv_block1_count(lwm2m_block_data_t * blockDataHead, bool tombstone)
{
    size_t count = 0;
    lwm2m_block_data_t * blockData = blockDataHead;

    while (blockData != NULL)
    {
        if (prv_block1_is_tombstone(blockData) == tombstone)
        {
            ++count;
        }
        blockData = blockData->next;
    }
    return count;
}

/*
 * Removes the oldest (tail of the list) block1 entry of the given class so a
 * newly starting transfer can be tracked. Block2 entries are never evicted.
 */
static void prv_block1_evict_oldest(lwm2m_block_data_t ** pBlockDataHead, bool tombstone)
{
    lwm2m_block_data_t * previous = NULL;
    lwm2m_block_data_t * candidate_prev = NULL;
    lwm2m_block_data_t * candidate = NULL;
    lwm2m_block_data_t * blockData = *pBlockDataHead;

    while (blockData != NULL)
    {
        if (prv_block1_is_tombstone(blockData) == tombstone)
        {
            candidate = blockData;
            candidate_prev = previous;
        }
        previous = blockData;
        blockData = blockData->next;
    }

    if (candidate != NULL)
    {
        if (candidate_prev == NULL)
        {
            *pBlockDataHead = candidate->next;
        }
        else
        {
            candidate_prev->next = candidate->next;
        }
        free_block_data(candidate);
    }
}

/*
 * Tracks a new transfer entry. For block1 the number of in-progress transfers
 * and tombstones per peer is bounded by evicting the oldest entry of the same
 * class; block2 entries are not bounded.
 */
static lwm2m_block_data_t * prv_block_insert_bounded(lwm2m_block_data_t ** pBlockDataHead,
                                                     block_data_identifier_t identifier, block_type_t blockType,
                                                     bool tombstone)
{
    if (blockType == BLOCK_1)
    {
        const size_t limit = tombstone ? BLOCK1_MAX_TOMBSTONES : BLOCK1_MAX_BUFFERED_TRANSFERS;

        if (prv_block1_count(*pBlockDataHead, tombstone) >= limit)
        {
            prv_block1_evict_oldest(pBlockDataHead, tombstone);
        }
    }
    return prv_block_insert(pBlockDataHead, identifier, blockType);
}

#ifdef LWM2M_RAW_BLOCK1_REQUESTS
/*
 * Raw block1 transfers do not reassemble any payload, the application callback
 * is handed every block on its own. The state machine below only keeps track of
 * the block sequence so that:
 *  - blocks are processed strictly in order, gaps are answered with 4.08 and
 *    invalidate the transfer;
 *  - a block number 0 carrying a new message id always starts a new transfer,
 *    even if an unfinished one is still tracked for the same resource;
 *  - retransmitted blocks (same message id) are answered with the same status
 *    as the original message without invoking the application callbacks again.
 * Entries never carry a payload buffer in this mode and are kept as tombstones
 * once the transfer is complete.
 */
static uint8_t prv_coap_raw_block_handler(lwm2m_block_data_t **pBlockDataHead, block_data_identifier_t identifier,
                                          uint16_t mid, block_type_t blockType, const uint8_t *buffer, size_t length,
                                          uint16_t blockSize, uint32_t blockNum, bool blockMore) {
    (void) buffer;
    (void) length;
    (void) blockSize;
    (void) blockMore;

    lwm2m_block_data_t * blockData = find_block_data(*pBlockDataHead, identifier, blockType);

    // a block number 0 (re)starts the transfer for this resource
    if (blockNum == 0)
    {
        if (blockData != NULL)
        {
            if (blockData->mid == mid)
            {
                // retransmission of the first block, do not call back again
                return COAP_RETRANSMISSION;
            }
            // a new transfer takes precedence over anything tracked so far
            prv_block_data_delete(pBlockDataHead, identifier, blockType);
        }
        blockData = prv_block_insert_bounded(pBlockDataHead, identifier, blockType, true);
        if (blockData == NULL)
        {
            return COAP_500_INTERNAL_SERVER_ERROR;
        }
    }
    else if (blockData == NULL)
    {
        // we never received the first block
        return COAP_408_REQ_ENTITY_INCOMPLETE;
    }
    else if (blockNum <= blockData->blockNum)
    {
        // retransmission of an already processed block: answer with the same
        // status as the original message without calling back again
        return COAP_RETRANSMISSION;
    }
    else if (blockNum != blockData->blockNum + 1)
    {
        // gap in the block sequence: the missing block can not be delivered later
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_408_REQ_ENTITY_INCOMPLETE;
    }

    blockData->blockNum = blockNum;
    blockData->mid = mid;

    return NO_ERROR;
}
#endif

/*
 * Buffered block-wise transfer state machine (block1 requests and block2 responses).
 *
 * Blocks are positioned by their byte offset (block number * block size) rather
 * than by a contiguous block number, which lets a server negotiate a smaller
 * block size in the middle of a transfer. A transfer is only delivered to the
 * upper layer once every block has been received in order and validated. Any
 * protocol error (gap, block bigger than the negotiated size, a short block
 * while more blocks follow, total size over the limit) aborts the transfer,
 * frees all of its state and answers with a 4.xx error; no byte of a failed
 * transfer is handed to the upper layer.
 */
static uint8_t prv_coap_block_handler(lwm2m_block_data_t **pBlockDataHead, block_data_identifier_t identifier,
                                      block_type_t blockType, uint16_t mid, const uint8_t *buffer, size_t length,
                                      uint16_t blockSize, uint32_t blockNum, bool blockMore, uint8_t **outputBuffer,
                                      size_t *outputLength) {
    lwm2m_block_data_t * blockData = find_block_data(*pBlockDataHead, identifier, blockType);
    const uint32_t block_offset = (uint32_t) blockNum * blockSize;

    if (blockNum == 0 && blockType == BLOCK_1)
    {
        // block 0 of a block1 transfer starts or restarts that transfer
        if (blockData != NULL)
        {
            if (blockData->mid == mid)
            {
                // retransmission of the block that initiated the current
                // transfer, including a completed single-block one: keep the
                // state untouched and answer with the same status
                return COAP_RETRANSMISSION;
            }
            // a new transfer takes precedence, even if its first bytes are
            // identical to an unfinished or already completed one
            prv_block_data_delete(pBlockDataHead, identifier, blockType);
        }
        blockData = prv_block_insert_bounded(pBlockDataHead, identifier, blockType, false);
        if (blockData == NULL)
        {
            return COAP_500_INTERNAL_SERVER_ERROR;
        }
        blockData->mid = mid;
    }
    else if (blockData == NULL)
    {
        if (blockNum != 0)
        {
            // no block 0 was ever received for this transfer
            return COAP_408_REQ_ENTITY_INCOMPLETE;
        }
        // block 0 of a block2 transfer starts it
        blockData = prv_block_insert_bounded(pBlockDataHead, identifier, blockType, false);
        if (blockData == NULL)
        {
            return COAP_500_INTERNAL_SERVER_ERROR;
        }
        blockData->mid = mid;
    }
    else if (prv_block1_is_tombstone(blockData))
    {
        // the block1 transfer for this identifier is already complete: answer
        // with the same result as for the original message, never redeliver
        return COAP_RETRANSMISSION;
    }

    if (block_offset > blockData->blockBufferSize)
    {
        // gap in the byte sequence, a missing block can not be filled later
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_408_REQ_ENTITY_INCOMPLETE;
    }
    if (block_offset < blockData->blockBufferSize)
    {
        if ((size_t) block_offset + length <= blockData->blockBufferSize)
        {
            // fully covered by already received bytes, this is a retransmission
            return COAP_RETRANSMISSION;
        }
        // partial overlap of an already covered range is not a valid sequence
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_408_REQ_ENTITY_INCOMPLETE;
    }
    // block_offset == blockBufferSize: the block starts exactly at the first
    // missing byte, it is the next block expected in sequence

    // from here on the block is new and starts exactly at the first missing byte
    if (blockSize == 0 || length > blockSize)
    {
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_400_BAD_REQUEST;
    }
    if (blockMore && length != blockSize)
    {
        // only the last block of a transfer is allowed to be shorter than the
        // negotiated block size
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_400_BAD_REQUEST;
    }
    if (length > (size_t) -1 - blockData->blockBufferSize)
    {
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_413_ENTITY_TOO_LARGE;
    }

    const size_t new_size = blockData->blockBufferSize + length;
    if (new_size > LWM2M_COAP_MAX_MESSAGE_SIZE)
    {
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_413_ENTITY_TOO_LARGE;
    }

    // lwm2m_malloc(0) is implementation defined, always request at least one byte
    uint8_t * new_buffer = (uint8_t *) lwm2m_malloc(new_size == 0 ? 1 : new_size);
    if (new_buffer == NULL)
    {
        prv_block_data_delete(pBlockDataHead, identifier, blockType);
        return COAP_500_INTERNAL_SERVER_ERROR;
    }
    if (blockData->blockBuffer != NULL)
    {
        memcpy(new_buffer, blockData->blockBuffer, blockData->blockBufferSize);
        lwm2m_free(blockData->blockBuffer);
    }
    memcpy(new_buffer + blockData->blockBufferSize, buffer, length);
    blockData->blockBuffer = new_buffer;
    blockData->blockBufferSize = new_size;
    blockData->blockNum = blockNum;
    prv_block_move_to_front(pBlockDataHead, blockData);

    if (blockMore)
    {
        *outputLength = (size_t) -1;
        return COAP_231_CONTINUE;
    }

    // transfer complete: hand the reassembled payload over. The entry is kept
    // and its payload released by block1_release_payload() once the caller has
    // sent the response, so a retransmission of the last block can be answered
    // with the same result without delivering the payload a second time.
    *outputLength = blockData->blockBufferSize;
    *outputBuffer = blockData->blockBuffer;

    return NO_ERROR;
}

lwm2m_block_data_t * block1_create(lwm2m_block_data_t ** pBlockDataHead, char *uri)
{
    block_data_identifier_t identifier;
    identifier.uri = uri;
    return prv_block_insert(pBlockDataHead, identifier, BLOCK_1);
}

void block1_delete(lwm2m_block_data_t ** pBlockDataHead,
                   char * uri)
{
    block_data_identifier_t identifier;
    identifier.uri = uri;

    prv_block_data_delete(pBlockDataHead, identifier, BLOCK_1);
}

void block1_release_payload(lwm2m_block_data_t ** pBlockDataHead,
                            const char * uri)
{
    block_data_identifier_t identifier;
    identifier.uri = (char *) uri;

    lwm2m_block_data_t * blockData = find_block_data(*pBlockDataHead, identifier, BLOCK_1);
    if (blockData == NULL || blockData->blockBuffer == NULL)
    {
        return;
    }

    lwm2m_free(blockData->blockBuffer);
    blockData->blockBuffer = NULL;
    blockData->blockBufferSize = 0;

    // keep only a bounded number of tombstones, evict the oldest one if needed
    if (prv_block1_count(*pBlockDataHead, true) > BLOCK1_MAX_TOMBSTONES)
    {
        prv_block1_evict_oldest(pBlockDataHead, true);
    }
}

uint8_t coap_block1_handler(lwm2m_block_data_t **pBlockDataHead,
                            const char *uri,
                            uint16_t mid,
                            const uint8_t *buffer, size_t length, uint16_t blockSize, uint32_t blockNum, bool blockMore,
                            uint8_t **outputBuffer, size_t *outputLength) {
    block_data_identifier_t identifier;
    identifier.uri = (char *) uri;
#ifdef LWM2M_RAW_BLOCK1_REQUESTS
    (void) outputBuffer;
    (void) outputLength;
    return prv_coap_raw_block_handler(pBlockDataHead, identifier, mid, BLOCK_1, buffer, length, blockSize, blockNum,
                                      blockMore);
#else
    return prv_coap_block_handler(pBlockDataHead, identifier, BLOCK_1, mid, buffer, length, blockSize, blockNum,
                                  blockMore, outputBuffer, outputLength);
#endif
}

lwm2m_block_data_t * block2_create(lwm2m_block_data_t ** pBlockDataHead, uint16_t mid)
{
    block_data_identifier_t identifier;
    identifier.mid = mid;
    return prv_block_insert(pBlockDataHead, identifier, BLOCK_2);
}

void block2_delete(lwm2m_block_data_t ** pBlockDataHead, uint16_t mid)
{
    block_data_identifier_t identifier;
    identifier.mid = mid;

    prv_block_data_delete(pBlockDataHead, identifier, BLOCK_2);
}

void coap_block2_set_expected_mid(lwm2m_block_data_t * blockDataHead, uint16_t currentMid, uint16_t expectedMid)
{
    block_data_identifier_t identifier;
    identifier.mid = currentMid;

    lwm2m_block_data_t * blockData = find_block_data(blockDataHead, identifier, BLOCK_2);
    if (blockData == NULL)
    {
        return;
    }
    blockData->identifier.mid = expectedMid;
}

uint8_t coap_block2_handler(lwm2m_block_data_t **pBlockDataHead, uint16_t mid, const uint8_t *buffer, size_t length,
                            uint16_t blockSize, uint32_t blockNum, bool blockMore, uint8_t **outputBuffer,
                            size_t *outputLength) {
    block_data_identifier_t identifier;
    identifier.mid = mid;

    return prv_coap_block_handler(pBlockDataHead, identifier, BLOCK_2, mid, buffer, length, blockSize, blockNum,
                                  blockMore, outputBuffer, outputLength);
}
void free_block_data(lwm2m_block_data_t * blockData)
{
    if (blockData != NULL) {
        lwm2m_free(blockData->blockBuffer);
        if (blockData->blockType == BLOCK_1)
        {
            lwm2m_free(blockData->identifier.uri);
        }
        lwm2m_free(blockData);
    }
}

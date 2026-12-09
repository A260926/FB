/*******************************************************************************
 *
 * Copyright (c) 2015 Bosch Software Innovations GmbH, Germany.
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
 *   Julien Vermillard - Please refer to git log
 *   Tuve Nordius, Husqvarna Group - Please refer to git log
 *
 *******************************************************************************/

#include "CUnit/Basic.h"
#include "internals.h"
#include "liblwm2m.h"
#include "tests.h"

#ifndef LWM2M_RAW_BLOCK1_REQUESTS

static const char *URI = "/1/2/3";
static const char *URI2 = "/4/5/6";
static const uint16_t BLOCK_SIZE = 5;

static uint8_t handle_block(lwm2m_block_data_t **blk1, const char *uri, uint16_t mid, const uint8_t *buffer,
                            size_t bufferLength, uint16_t blockSize, uint32_t blockNum, bool blockMore,
                            uint8_t **resultBuffer, size_t *resultLen) {
    return coap_block1_handler(blk1, uri, mid, buffer, bufferLength, blockSize, blockNum, blockMore, resultBuffer,
                               resultLen);
}

static uint8_t handle_12345(lwm2m_block_data_t **blk1, uint16_t mid, uint8_t **resultBuffer, size_t *resultLen) {
    const char *buffer = "12345";
    return handle_block(blk1, URI, mid, (const uint8_t *const)buffer, strlen(buffer), BLOCK_SIZE, 0, true, resultBuffer,
                        resultLen);
}

static uint8_t handle_67(lwm2m_block_data_t **blk1, uint16_t mid, uint8_t **resultBuffer, size_t *resultLen) {
    const char *buffer = "67";
    return handle_block(blk1, URI, mid, (const uint8_t *const)buffer, strlen(buffer), BLOCK_SIZE, 1, false,
                        resultBuffer, resultLen);
}

static size_t count_block1_entries(lwm2m_block_data_t *blk1, bool tombstone) {
    size_t count = 0;
    while (blk1 != NULL) {
        if (blk1->blockType == BLOCK_1 && (blk1->blockBuffer == NULL) == tombstone) {
            ++count;
        }
        blk1 = blk1->next;
    }
    return count;
}

static void free_all_blocks(lwm2m_block_data_t *blk1) {
    while (blk1 != NULL) {
        lwm2m_block_data_t *next = blk1->next;
        free_block_data(blk1);
        blk1 = next;
    }
}

static void test_block1_nominal(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    CU_ASSERT_PTR_NOT_NULL(blk1)
    CU_ASSERT_PTR_NULL(resultBuffer)

    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 2, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_PTR_NOT_NULL(blk1)
    CU_ASSERT_PTR_NOT_NULL(resultBuffer)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)

    block1_release_payload(&blk1, URI);
    CU_ASSERT_PTR_NULL(blk1->blockBuffer)
    free_all_blocks(blk1);
}

/* A duplicated block 0 must not discard the blocks already received. */
static void test_block1_duplicate_first_block_keeps_state(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    /* exact retransmission (same mid): answered, state untouched */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_RETRANSMISSION)
    CU_ASSERT_PTR_NOT_NULL(blk1)
    CU_ASSERT_EQUAL(blk1->blockBufferSize, 5)

    /* the transfer still completes with the full payload */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 2, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)

    block1_release_payload(&blk1, URI);
    free_all_blocks(blk1);
}

/* A block 0 with a new mid starts a new transfer, even with identical payload. */
static void test_block1_new_transfer_restarts(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    /* server abandons the upload and restarts it with a new message id */
    const char *newFirst = "abcde";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 10, (const uint8_t *const)newFirst, 5, BLOCK_SIZE, 0, true, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    CU_ASSERT_EQUAL(blk1->blockBufferSize, 5)
    CU_ASSERT_NSTRING_EQUAL(blk1->blockBuffer, "abcde", 5)

    const char *newLast = "fg";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 11, (const uint8_t *const)newLast, 2, BLOCK_SIZE, 1, false, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "abcdefg", 7)

    block1_release_payload(&blk1, URI);
    free_all_blocks(blk1);
}

static void test_block1_retransmit(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    CU_ASSERT_PTR_NOT_NULL(blk1)
    CU_ASSERT_PTR_NULL(resultBuffer)

    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 2, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_PTR_NOT_NULL(resultBuffer)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)

    block1_release_payload(&blk1, URI);

    /* Retransmission of the last block after completion: same answer, no redelivery. */
    status = handle_67(&blk1, 2, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_RETRANSMISSION)
    CU_ASSERT_PTR_NOT_NULL(blk1)

    /* A new transfer (new mid) still works after a completed one. */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_12345(&blk1, 20, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 21, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)

    block1_release_payload(&blk1, URI);
    free_all_blocks(blk1);
}

/* A gap in the block sequence is rejected with 4.08 and the state is dropped. */
static void test_block1_missing_block(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    /* block 2 arrives while block 1 is missing */
    const char *buffer = "xyz";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 2, (const uint8_t *const)buffer, 3, BLOCK_SIZE, 2, false, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, COAP_408_REQ_ENTITY_INCOMPLETE)
    CU_ASSERT_PTR_NULL(blk1)
    CU_ASSERT_PTR_NULL(resultBuffer)

    /* a late retransmission of the last block must not be written either */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 3, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_408_REQ_ENTITY_INCOMPLETE)
    CU_ASSERT_PTR_NULL(resultBuffer)

    /* the resource can be uploaded again from scratch */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_12345(&blk1, 30, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 31, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)

    block1_release_payload(&blk1, URI);
    free_all_blocks(blk1);
}

/* The block size may be negotiated down in the middle of a transfer. */
static void test_block1_block_size_change(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    uint8_t payload[14];
    memset(payload, 0, sizeof(payload));
    for (uint8_t i = 0; i < 14; ++i) {
        payload[i] = (uint8_t)('a' + i);
    }

    /* first block: 8 bytes, size 8, more follows */
    uint8_t status = handle_block(&blk1, URI, 1, payload, 8, 8, 0, true, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    CU_ASSERT_EQUAL(blk1->blockBufferSize, 8)

    /* server switches to size 4: next block number 2 covers byte offset 8 */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 2, payload + 8, 4, 4, 2, true, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
    CU_ASSERT_EQUAL(blk1->blockBufferSize, 12)

    /* last block of 2 bytes */
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 3, payload + 12, 2, 4, 3, false, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 14)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, payload, 14)

    block1_release_payload(&blk1, URI);
    free_all_blocks(blk1);
}

/* A non-final block shorter than the declared block size is rejected. */
static void test_block1_short_non_final_block(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    const char *buffer = "67";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 2, (const uint8_t *const)buffer, 2, BLOCK_SIZE, 1, true, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, COAP_400_BAD_REQUEST)
    CU_ASSERT_PTR_NULL(blk1)

    free_all_blocks(blk1);
}

static void test_block1_unbounded_allocation(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    const size_t max_message_size = LWM2M_COAP_MAX_MESSAGE_SIZE;
    const size_t test_block_size = 128;

    const size_t total_blocks_num = max_message_size / test_block_size;

    uint8_t block_buffer[test_block_size];
    memset(block_buffer, 0xaf, test_block_size);

    for (size_t block_num = 0; block_num <= total_blocks_num; ++block_num) {
        const bool block_more = true;
        const uint8_t status = coap_block1_handler(&blk1, URI, (uint16_t)block_num + 1, block_buffer,
                                                   test_block_size, test_block_size, (uint32_t)block_num, block_more,
                                                   &resultBuffer, &resultLen);
        CU_ASSERT_PTR_NULL(resultBuffer)

        if (total_blocks_num > block_num) {
            CU_ASSERT_PTR_NOT_NULL(blk1)
            CU_ASSERT_EQUAL(blk1->blockNum, block_num)
            CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
            CU_ASSERT(blk1->blockBufferSize <= max_message_size)
        } else {
            // The last block leads to bigger total message than the max. buffer size.
            CU_ASSERT_EQUAL(status, COAP_413_ENTITY_TOO_LARGE);
            // the failed transfer leaves no state behind
            CU_ASSERT_PTR_NULL(blk1)
        }
    }

    free_all_blocks(blk1);
}

/* Once 4.13 rejected a transfer, a following last block can not deliver data. */
static void test_block1_too_large_then_last_block_rejected(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    const size_t test_block_size = 128;
    uint8_t block_buffer[test_block_size];
    memset(block_buffer, 0xaf, test_block_size);

    const size_t total_blocks_num = LWM2M_COAP_MAX_MESSAGE_SIZE / test_block_size;
    for (size_t block_num = 0; block_num <= total_blocks_num; ++block_num) {
        (void)coap_block1_handler(&blk1, URI, (uint16_t)block_num + 1, block_buffer, test_block_size,
                                  test_block_size, (uint32_t)block_num, true, &resultBuffer, &resultLen);
    }
    CU_ASSERT_PTR_NULL(blk1)

    /* server sends the final block anyway: nothing must be delivered */
    resultBuffer = NULL;
    resultLen = 0;
    const uint8_t status = coap_block1_handler(&blk1, URI, 1000, block_buffer, 2, test_block_size,
                                               (uint32_t)total_blocks_num + 1, false, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_408_REQ_ENTITY_INCOMPLETE)
    CU_ASSERT_PTR_NULL(resultBuffer)
    CU_ASSERT_PTR_NULL(blk1)

    free_all_blocks(blk1);
}

/* Transfers to different resources interleave without corrupting each other. */
static void test_block1_interleaved_resources(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;

    uint8_t status = handle_12345(&blk1, 1, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    const char *other = "hello";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI2, 2, (const uint8_t *const)other, 5, BLOCK_SIZE, 0, true, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)

    resultBuffer = NULL;
    resultLen = 0;
    status = handle_67(&blk1, 3, &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 7)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)
    block1_release_payload(&blk1, URI);

    const char *otherLast = "world";
    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI2, 4, (const uint8_t *const)otherLast, 5, BLOCK_SIZE, 1, false, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 10)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "helloworld", 10)
    block1_release_payload(&blk1, URI2);

    free_all_blocks(blk1);
}

/* Abandoned first-block-only uploads must not accumulate without bounds. */
static void test_block1_bounded_in_progress_entries(void) {
    lwm2m_block_data_t *blk1 = NULL;
    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    const char *buffer = "12345";
    char uri[16];

    for (uint16_t i = 0; i < 20; ++i) {
        snprintf(uri, sizeof(uri), "/%u/0/0", i);
        const uint8_t status = handle_block(&blk1, uri, i, (const uint8_t *const)buffer, 5, BLOCK_SIZE, 0, true,
                                            &resultBuffer, &resultLen);
        CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
        CU_ASSERT(count_block1_entries(blk1, false) <= 8)
    }
    CU_ASSERT_EQUAL(count_block1_entries(blk1, false), 8)

    /* the most recently started transfer is still tracked and can complete */
    resultBuffer = NULL;
    resultLen = 0;
    const uint8_t status = handle_block(&blk1, "/19/0/0", 100, (const uint8_t *const)"67", 2, BLOCK_SIZE, 1, false,
                                        &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "1234567", 7)
    block1_release_payload(&blk1, "/19/0/0");

    free_all_blocks(blk1);
}

/* Completed transfers keep only bounded tombstones. */
static void test_block1_bounded_tombstones(void) {
    lwm2m_block_data_t *blk1 = NULL;
    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    const char *buffer = "12345";
    char uri[16];

    for (uint16_t i = 0; i < 20; ++i) {
        snprintf(uri, sizeof(uri), "/%u/0/0", i);
        uint8_t status = handle_block(&blk1, uri, i, (const uint8_t *const)buffer, 5, BLOCK_SIZE, 0, true,
                                      &resultBuffer, &resultLen);
        CU_ASSERT_EQUAL(status, COAP_231_CONTINUE)
        resultBuffer = NULL;
        resultLen = 0;
        status = handle_block(&blk1, uri, i + 100, (const uint8_t *const)"67", 2, BLOCK_SIZE, 1, false, &resultBuffer,
                              &resultLen);
        CU_ASSERT_EQUAL(status, NO_ERROR)
        block1_release_payload(&blk1, uri);
        CU_ASSERT(count_block1_entries(blk1, true) <= 16)
    }
    CU_ASSERT_EQUAL(count_block1_entries(blk1, true), 16)
    CU_ASSERT_EQUAL(count_block1_entries(blk1, false), 0)

    free_all_blocks(blk1);
}

/* A single-block transfer (block 0, no more bit) is delivered exactly once. */
static void test_block1_single_block_delivery_once(void) {
    lwm2m_block_data_t *blk1 = NULL;

    uint8_t *resultBuffer = NULL;
    size_t resultLen = 0;
    const char *buffer = "data";

    uint8_t status = handle_block(&blk1, URI, 1, (const uint8_t *const)buffer, 4, BLOCK_SIZE, 0, false,
                                  &resultBuffer, &resultLen);
    CU_ASSERT_EQUAL(status, NO_ERROR)
    CU_ASSERT_EQUAL(resultLen, 4)
    CU_ASSERT_NSTRING_EQUAL(resultBuffer, "data", 4)
    block1_release_payload(&blk1, URI);

    resultBuffer = NULL;
    resultLen = 0;
    status = handle_block(&blk1, URI, 1, (const uint8_t *const)buffer, 4, BLOCK_SIZE, 0, false, &resultBuffer,
                          &resultLen);
    CU_ASSERT_EQUAL(status, COAP_RETRANSMISSION)
    CU_ASSERT_PTR_NULL(resultBuffer)

    free_all_blocks(blk1);
}

static struct TestTable table[] = {
    {"test of test_block1_nominal()", test_block1_nominal},
    {"test of test_block1_duplicate_first_block_keeps_state()", test_block1_duplicate_first_block_keeps_state},
    {"test of test_block1_new_transfer_restarts()", test_block1_new_transfer_restarts},
    {"test of test_block1_retransmit()", test_block1_retransmit},
    {"test of test_block1_missing_block()", test_block1_missing_block},
    {"test of test_block1_block_size_change()", test_block1_block_size_change},
    {"test of test_block1_short_non_final_block()", test_block1_short_non_final_block},
    {"test of test_block1_unbounded_allocation()", test_block1_unbounded_allocation},
    {"test of test_block1_too_large_then_last_block_rejected()", test_block1_too_large_then_last_block_rejected},
    {"test of test_block1_interleaved_resources()", test_block1_interleaved_resources},
    {"test of test_block1_bounded_in_progress_entries()", test_block1_bounded_in_progress_entries},
    {"test of test_block1_bounded_tombstones()", test_block1_bounded_tombstones},
    {"test of test_block1_single_block_delivery_once()", test_block1_single_block_delivery_once},
    {NULL, NULL},
};

CU_ErrorCode create_block1_suit(void) {
    CU_pSuite pSuite = NULL;
    pSuite = CU_add_suite("Suite_block1", NULL, NULL);

    if (NULL == pSuite) {
        return CU_get_error();
    }
    return add_tests(pSuite, table);
}

#endif

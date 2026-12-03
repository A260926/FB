/*
 * Copyright (C) 2026 h264bsd partition extension
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*------------------------------------------------------------------------------

    h264bsd data partitioning (H.264 NAL units 2/3/4, partitions A/B/C)
    public input layer.

    The three entry points allow an input layer that receives the control
    partition (NAL type 2, A), the intra residual partition (NAL type 3, B)
    and the inter residual partition (NAL type 4, C) as separately delivered
    NAL units.  The partitions of one access unit are accumulated per auTag
    and merged back into ordinary slice syntax only inside h264bsdDpEnd().
    A successful End runs the existing decode, deblocking, POC and DPB
    machinery and makes the picture available through h264bsdNextOutputPicture.

    Return codes of the three public entries are deliberately NOT the
    H264BSD_* decoder status values:
        h264bsdDpBegin / h264bsdDpPush : 0 success, 2 error
        h264bsdDpEnd                    : 1 success, 2 error

------------------------------------------------------------------------------*/

#ifndef H264BSD_PARTITION_H
#define H264BSD_PARTITION_H

#include <stdint.h>

#include "h264bsd_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Begin a new partitioned access unit.  Must be called between two pictures
 * (no other partitioned AU active, decoder idle after the committed picture).
 * auTag must be strictly larger than the tag of the previously successfully
 * begun AU on this instance.  maxBytes bounds the total number of NAL bytes
 * (the complete NAL including the one-byte header) held for this AU and must
 * be in [1, 1048576].  Returns 0 on success, 2 on parameter/state error. */
u32 h264bsdDpBegin(storage_t *pStorage, uint64_t auTag, u32 picId,
    u32 maxBytes);

/* Push one complete partition NAL (one header byte followed by the original
 * EBSP, no Annex-B start code).  The bytes are copied synchronously.  NAL
 * types 2/3/4 are accepted; anything else, a wrong auTag, a capacity
 * overflow, a conflicting duplicate or an obviously illegal NAL returns 2
 * and leaves all previously received content intact.  An exact duplicate
 * of an already stored NAL is accepted (0) and does not consume capacity. */
u32 h264bsdDpPush(storage_t *pStorage, uint64_t auTag, const u8 *nal,
    u32 length);

/* Merge and decode the AU addressed by auTag.  On full success the picture
 * is deblocked, POC and reference markers advance and the picture enters
 * the normal DPB output queue; returns 1.  On any rejection or decode failure
 * all staging for the AU is discarded and the committed decoder state
 * (references, POC, output queue, previous pictures) is left untouched;
 * returns 2.  A repeated End (success or failure) returns 2. */
u32 h264bsdDpEnd(storage_t *pStorage, uint64_t auTag);

/* Internal hooks used by h264bsd_decoder.c. */
u32 h264bsdDpExternalBlocked(storage_t *pStorage);
void h264bsdDpFlushAbort(storage_t *pStorage);
void h264bsdDpShutdown(storage_t *pStorage);

#ifdef __cplusplus
}
#endif

#endif /* H264BSD_PARTITION_H */

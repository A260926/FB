/*
 * Data partition (H.264 NAL unit types 2/3/4, partitions A/B/C) input API.
 *
 * This header exposes the out-of-band data partition assembly entry points
 * used when AVC control syntax, intra residual and inter residual are
 * delivered as separate NAL units instead of a conventional coded slice
 * NAL unit.
 */

#ifndef H264BSD_PARTITION_H
#define H264BSD_PARTITION_H

#include <stdint.h>

#include "basetype.h"
#include "h264bsd_storage.h"

/* Return codes shared by the partition API. */
#define H264BSD_DP_OK        0
#define H264BSD_DP_PIC_RDY   1
#define H264BSD_DP_ERROR     2

/* NAL unit types of the three data partitions. */
#define H264BSD_DP_NAL_A     2
#define H264BSD_DP_NAL_B     3
#define H264BSD_DP_NAL_C     4

/* Upper bound for the number of NAL bytes accepted for one access unit. */
#define H264BSD_DP_MAX_BYTES 1048576u

/* Open a partitioned access unit. May only be called between pictures,
 * after the parameter sets and an initial IDR have been fed through the
 * conventional h264bsdDecode entry point. auTag must be strictly greater
 * than the tag of every previously successfully opened access unit on
 * this decoder instance. maxBytes bounds the total number of NAL bytes
 * held for this access unit and shall be in [1, H264BSD_DP_MAX_BYTES].
 * Returns H264BSD_DP_OK on success and H264BSD_DP_ERROR otherwise. */
u32 h264bsdDpBegin(storage_t *pStorage, uint64_t auTag, u32 picId,
    u32 maxBytes);

/* Hand in one complete partition NAL unit. The buffer starts with the
 * single NAL header byte followed by the raw EBSP bytes; no Annex B start
 * code is present. The content is copied synchronously. NAL units of one
 * partition kind (A/B/C) shall be delivered in slice order; the three
 * kinds themselves may arrive in any order. Exact duplicates of an
 * already accepted partition are ignored, conflicting duplicates, stale
 * tags, capacity overruns and malformed NAL units are rejected with
 * H264BSD_DP_ERROR while already accepted content is retained. */
u32 h264bsdDpPush(storage_t *pStorage, uint64_t auTag, const u8 *nal,
    u32 length);

/* Assemble, validate and decode the access unit. Deblocking, picture
 * order count advancement, reference picture marking and DPB output
 * happen only after the whole access unit decodes successfully. A failed
 * End discards all staged data without touching committed decoder state.
 * Returns H264BSD_DP_PIC_RDY when a picture was produced and
 * H264BSD_DP_ERROR on failure. Repeating End for the same access unit
 * always returns H264BSD_DP_ERROR. */
u32 h264bsdDpEnd(storage_t *pStorage, uint64_t auTag);

/* Discard any staged partition data without decoding it. */
void h264bsdDpDiscard(storage_t *pStorage);

#endif /* H264BSD_PARTITION_H */

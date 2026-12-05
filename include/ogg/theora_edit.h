/*
 * include/ogg/theora_edit.h
 *
 * Shot-list based, lossless (packet-copy) concatenation/editing of
 * sequentially concatenated Ogg/Theora logical streams.
 *
 * The API is C99 and only depends on the standard C library and the
 * bundled libogg.  Existing libogg API and structure ABI are untouched.
 *
 * A plan is built by ogg_theora_plan_create() after fully scanning the
 * seekable source FILE and preflighting every cut.  A plan only keeps a
 * packet index with source byte intervals plus a few header copies; the
 * compressed video payload is never cached.  ogg_theora_plan_write()
 * re-reads the selected packets from the original source and re-pages
 * them through the standard libogg encode path, so a plan may be
 * written repeatedly with different Ogg serial numbers.
 */
#ifndef OGG_THEORA_EDIT_H
#define OGG_THEORA_EDIT_H

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque plan object; defined privately in src/theora_edit_internal.h. */
typedef struct ogg_theora_plan ogg_theora_plan;

/*
 * One edit cut.
 *
 * stream : zero-based ordinal of the logical Theora stream inside the
 *          source file (streams are concatenated one after another;
 *          interleaved multi-track files are not supported).  This is
 *          an ordinal, NOT the Ogg page serial number.
 * begin  : zero-based inclusive frame index inside that stream.
 * end    : zero-based exclusive frame index (half-open interval
 *          [begin, end)).  begin must point at a keyframe; the interval
 *          may end in the middle of a GOP.
 *
 * Cuts may appear in any order: reverse ordering, overlapping ranges
 * and repeated ranges are all allowed.  Every cut is emitted once, in
 * the order given, into a single new continuous Theora stream.
 */
typedef struct ogg_theora_cut {
    uint32_t stream;
    uint64_t begin;
    uint64_t end;
} ogg_theora_cut;

/* Return codes.  0 is success; every non-zero value is a failure. */
enum ogg_theora_result {
    OGG_THEORA_OK          = 0,
    OGG_THEORA_ERR_ARG     = 1,  /* invalid pointer / argument combination */
    OGG_THEORA_ERR_IO      = 2,  /* source or output FILE I/O failure */
    OGG_THEORA_ERR_FORMAT  = 3,  /* malformed Ogg/Theora structure */
    OGG_THEORA_ERR_CRC     = 4,  /* page checksum mismatch */
    OGG_THEORA_ERR_HOLE    = 5,  /* missing page / page-number discontinuity */
    OGG_THEORA_ERR_RANGE   = 6,  /* cut out of bounds or empty */
    OGG_THEORA_ERR_NOKEY   = 7,  /* cut begin does not land on a keyframe */
    OGG_THEORA_ERR_GRANULE = 8,  /* granule/anchor mismatch or overflow */
    OGG_THEORA_ERR_VERSION = 9,  /* unsupported Theora version (only 3.2.1) */
    OGG_THEORA_ERR_NOMEM   = 10  /* allocation failure */
};

/*
 * Scan the seekable source (read from its current... actually from byte
 * zero; the caller must keep the FILE open and positioned wherever, the
 * implementation rewind/seeks itself), validate the whole container and
 * all cuts, and build an immutable plan.  On entry *out is set to NULL.
 * Returns OGG_THEORA_OK and fills *out on success; otherwise returns a
 * non-zero code and leaves *out as NULL (any partially built plan is
 * destroyed internally).  No output is produced during create.
 */
int ogg_theora_plan_create(FILE *source,
                           const ogg_theora_cut *cuts,
                           size_t count,
                           ogg_theora_plan **out);

/*
 * Write one freshly paged Theora stream for the plan to output using the
 * given Ogg serial number.  Output state is initialised independently on
 * every call, so the same plan can be written any number of times with
 * different serials.  The caller owns both FILE objects; output must not
 * be the same FILE pointer as the source.  On an output I/O error a
 * non-zero code is returned immediately; already written bytes are not
 * rolled back, but the plan remains usable and a later call (with a
 * repaired output) restarts from the beginning of the plan.
 */
int ogg_theora_plan_write(ogg_theora_plan *plan, FILE *output, int serial);

/* Release all plan resources.  Safe to call with NULL. */
void ogg_theora_plan_destroy(ogg_theora_plan *plan);

#ifdef __cplusplus
}
#endif

#endif /* OGG_THEORA_EDIT_H */

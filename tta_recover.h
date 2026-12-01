/*
 * tta_recover.h
 *
 * Recovery path for TTA1 recordings whose seek table is untrustworthy and
 * whose single internal compressed frame has been replaced by bad bytes.
 *
 * The original libtta codec interface (libtta.h) is unchanged; this header
 * adds the standalone recovery entry point.
 *
 * Scope of the recovery contract:
 *   - TTA1 (magic "TTA1", format == 1), no ID3v2 and no trailing tags
 *   - 16 or 24 bit samples, 1 or 2 channels, sample rate 8000..48000 Hz
 *   - total sample count (per channel) positive and the 22 byte header
 *     CRC32 valid
 *   - at most one lost frame, and it is an INTERNAL source frame: at least
 *     one good frame precedes it and at least one good frame follows it
 *
 * Output is little-endian interleaved raw PCM (packed 16 bit / 3 byte
 * 24 bit samples), one sample frame per channel at a time.  The input
 * FILE is only read and is never modified.
 */

#ifndef TTA_RECOVER_H
#define TTA_RECOVER_H

#include <stdint.h>
#include <stdio.h>

/* Return codes. */
#define TTA_RECOVER_OK         0
#define TTA_RECOVER_INVALID   -1  /* bad arguments / unsupported limits */
#define TTA_RECOVER_FORMAT    -2  /* not a supported TTA1 stream / bad header CRC */
#define TTA_RECOVER_NO_PATH   -3  /* no complete unique suffix candidate */
#define TTA_RECOVER_AMBIGUOUS -4  /* more than one complete suffix candidate */
#define TTA_RECOVER_LIMIT     -5  /* planning budget exhausted before the scan finished */
#define TTA_RECOVER_IO        -6  /* underlying FILE I/O failure */
#define TTA_RECOVER_NOMEM     -7  /* allocation failure */

/*
 * Resource limits for one tta_recover() call.
 *
 * scan_bytes: size of the byte window scanned after the first failed frame
 *             start b.  Must be in [1, 1048576].  Candidate positions are
 *             b+1 .. min(b + scan_bytes, EOF).
 * max_work:   positive planning budget in work units.  Work accumulates the
 *             Rice bit consumption of every frame probe (payload bits, tail
 *             zero-padding bits and the 32 CRC bits), plus one unit per
 *             fully decoded residual symbol.  Failed probes and repeated
 *             parses are charged too.  Header/seek-table skipping and the
 *             final production PCM output are not charged.
 */
struct tta_recover_limits {
    uint64_t scan_bytes;
    uint64_t max_work;
};

/*
 * Report filled only after a plan has been committed (i.e. when
 * tta_recover() returns TTA_RECOVER_OK).  On planning failure the caller's
 * report structure and the output FILE are left untouched.
 *
 * samples_written: number of per-channel sample frames written (so a
 *                  stereo stream with N time positions reports N).
 * lost_frames:     number of frames replaced by silence (0 on a clean
 *                  stream).
 * lost_frame:      zero-based source frame index of the lost frame, or
 *                  UINT64_MAX when no frame was lost.
 * skipped_bytes:    candidate suffix start minus the first failed frame
 *                  start b (0 for a clean stream).
 * probes:           number of frame probes actually started during planning.
 * work:             cumulative planning work actually consumed.
 */
struct tta_recover_report {
    uint64_t samples_written;
    uint64_t lost_frames;
    uint64_t lost_frame;
    uint64_t skipped_bytes;
    uint64_t probes;
    uint64_t work;
};

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Recover a TTA1 stream from input (read from offset 0, seekable binary)
 * and write little-endian interleaved raw PCM to output (empty, positioned
 * at 0 on entry).  Returns one of the TTA_RECOVER_* constants.
 */
int tta_recover(FILE *input, FILE *output,
               const struct tta_recover_limits *limits,
               struct tta_recover_report *report);

#ifdef __cplusplus
}
#endif

#endif /* TTA_RECOVER_H */

/*
 * Streaming input for Thorenc.
 *
 * The module owns exactly one data stream for the lifetime of an encode:
 *   - "-"            -> stdin (file descriptor 0)
 *   - any other path -> a regular file or FIFO opened once with open()
 *
 * It performs chunked (short-read tolerant) parsing of both raw 8-bit I420
 * streams (geometry/fps/pixel format taken from the command line) and
 * YUV4MPEG2 streams (geometry and format taken from the header).  Y4M frame
 * markers are "FRAME" followed by an arbitrary newline terminated label, so
 * markers are parsed line by line instead of assuming a fixed six byte
 * header.
 *
 * A small display-order ring of at most num_reorder_pics+2 complete input
 * frames feeds the existing coding-order schedule in enc/mainenc.c.  No
 * whole-segment buffering, temporary files, seeks or re-opens are used.
 *
 * This header is intentionally free of project headers so it can be force
 * included into every translation unit by the task build.
 */

#ifndef ENC_INPUT_STREAM_H
#define ENC_INPUT_STREAM_H

#include <stddef.h>
#include <stdint.h>

#define STREAM_LINE_MAX 4096   /* max accepted header / FRAME marker line length */
#define STREAM_READ_BUF 4096   /* chunk read buffer size */

/* Return codes for the stream reader / window. */
#define STREAM_OK    1   /* a complete frame (or the requested operation) succeeded */
#define STREAM_EOF   0   /* clean end of stream at a frame boundary */
#define STREAM_ERROR (-1)

typedef struct stream_input stream_input_t;
typedef struct stream_window stream_window_t;

/* Geometry / format description of the input stream.  Callers initialize the
 * fields from the command line parameters; stream_input_open() overwrites
 * them from a YUV4MPEG2 header when one is present. */
typedef struct
{
    int is_y4m;            /* 1 when a YUV4MPEG2 header was detected */
    int width;
    int height;
    int fps_num;           /* frame rate numerator   (Y4M F<n>:<d>) */
    int fps_den;           /* frame rate denominator */
    float frame_rate;      /* fps_num / fps_den (command line value for raw) */
    int subsample;         /* 420 for every supported format */
    int input_bitdepth;    /* 8 or 10 (10 for C420p10, little endian) */
    int aspectnum;
    int aspectden;
} stream_geo_t;

/* Open the single input stream and, for Y4M, parse the header and fill geo.
 * On failure returns STREAM_ERROR and writes a NUL terminated message into
 * err (at most errsz bytes).  The stream object is owned by the caller and
 * released with stream_input_close(). */
int stream_input_open(stream_input_t **out, const char *path,
                      stream_geo_t *geo, char *err, size_t errsz);

/* Read the next complete display-order frame into dst, which must point at a
 * yuv_frame_t (see common/types.h) allocated as an 8-bit frame with the geo
 * geometry.  10-bit little endian samples are converted to 8-bit here.
 * Returns STREAM_OK, STREAM_EOF (clean boundary) or STREAM_ERROR (truncated
 * frame / bad marker / read failure; message in the stream error string). */
int stream_input_read_frame(stream_input_t *s, void *dst_yuv,
                            const stream_geo_t *geo);

/* Last error message (NUL terminated, valid until close). */
const char *stream_input_error(const stream_input_t *s);

/* Close the underlying descriptor (only closes fds this object opened). */
void stream_input_close(stream_input_t *s);

/* Create the display-order lookahead window around an opened stream.  Allocates
 * reorder_pics+2 complete 8-bit input frames.  The path is opened exactly once
 * here (stream_input_open); the window owns the stream afterwards. */
int stream_window_create(stream_window_t **out, const char *path,
                         stream_geo_t *geo, int num_reorder_pics,
                         char *err, size_t errsz);

/* Discard exactly count complete input frames (used for -skip).  A short
 * stream is an error. */
int stream_window_skip(stream_window_t *w, int count);

/* Ensure segment display frame rel (0 based) is loaded and copy its pixels
 * into dst_yuv (a yuv_frame_t matching the stream geometry, 8-bit).
 * Returns STREAM_OK / STREAM_EOF (rel is beyond a clean EOF) / STREAM_ERROR. */
int stream_window_fetch(stream_window_t *w, int rel, void *dst_yuv);

/* Like fetch but only guarantees the frame is resident (no copy).  Used by the
 * encoder loop to decide whether the next sub-GOP anchor exists. */
int stream_window_probe(stream_window_t *w, int rel);

/* Number of retained complete input frames (num_reorder_pics+2). */
int stream_window_capacity(const stream_window_t *w);

const char *stream_window_error(const stream_window_t *w);

void stream_window_destroy(stream_window_t *w);

/* Pure schedule oracle: reproduce the coding-order sequence emitted by
 * enc/mainenc.c for one segment.  n is -n (number of requested segment frames),
 * M is the number of complete frames actually available in the segment,
 * num_reorder_pics/dyadic_coding are the encoder parameters.  Writes the
 * segment-relative display indices in coding order into seq (capacity max_seq)
 * and returns the number of entries (at most n). */
int stream_schedule_sequence(int n, int M, int num_reorder_pics, int dyadic,
                              int *seq, int max_seq);

#endif /* ENC_INPUT_STREAM_H */

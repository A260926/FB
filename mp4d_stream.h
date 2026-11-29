#ifndef MP4D_STREAM_H
#define MP4D_STREAM_H
/*
    Streaming fragmented-MP4 reader for minimp4.

    A push-style counterpart to MP4D_open(): instead of requiring the whole
    file behind a seekable read callback, MP4D_stream_feed() accepts arbitrary
    byte chunks (even ones split inside a box header or a sample) and delivers
    each complete sample through the callback as soon as its bytes arrive,
    without buffering the whole mdat or waiting for EOF.

    Supported layout: one ftyp/moov initialization segment (moov contains
    mvex/trex) followed by consecutive moof/mdat fragment pairs.
*/
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MP4D_stream MP4D_stream_t;

typedef struct
{
    uint32_t track_id;
    uint32_t timescale;
    uint64_t dts;
    int64_t  pts;
    uint32_t duration;
    uint32_t size;
    uint32_t flags;      /* resolved ISO sample_flags word */
} MP4D_stream_sample_t;

/*
    Called once per complete sample, in the order the compressed payloads
    appear in the media bytes. The payload pointer is borrowed: it is only
    valid for the duration of the callback. Return 0 on success, nonzero to
    put the stream into a permanent failure state.
*/
typedef int (*MP4D_stream_cb)(const MP4D_stream_sample_t *sample,
                              const unsigned char *payload, void *token);

/*
    Create a stream. `limit` independently bounds the retained initialization
    data, the total storage of the current moof description tables, and the
    single in-flight sample buffer. Returns NULL for a zero limit or null
    callback.
*/
MP4D_stream_t *MP4D_stream_open(size_t limit, MP4D_stream_cb cb, void *token);

/* 0 on success, negative on failure. A failed stream stays failed forever.
   feed(NULL, 0) is a no-op on a healthy stream. */
int MP4D_stream_feed(MP4D_stream_t *st, const void *data, size_t bytes);

/* 0 on success, negative on failure (half box/moof/sample, missing mdat).
   Idempotent: a successful finish may be repeated; feeding non-empty data
   after a successful finish fails. */
int MP4D_stream_finish(MP4D_stream_t *st);

/* Releases all resources; safe in any state, including after failure. */
void MP4D_stream_close(MP4D_stream_t *st);

#ifdef __cplusplus
}
#endif

#endif /* MP4D_STREAM_H */

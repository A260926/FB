/*
    mp4frag: read a fragmented MP4 from stdin and print one line per sample:

        track_id timescale dts pts duration size flags payload-hex

    Fields are separated by single spaces, there is no header, and the
    compressed payload is emitted as lowercase hexadecimal. stdout is flushed
    after every line so a producer feeding a pipe sees output before EOF.
*/
#include "mp4d_stream.h"

#include <stdio.h>
#include <inttypes.h>

static int on_sample(const MP4D_stream_sample_t *s,
                     const unsigned char *payload, void *token)
{
    uint32_t i;
    (void)token;
    if (printf("%" PRIu32 " %" PRIu32 " %" PRIu64 " %" PRId64
               " %" PRIu32 " %" PRIu32 " %" PRIu32 " ",
               s->track_id, s->timescale, s->dts, s->pts,
               s->duration, s->size, s->flags) < 0)
        return 1;
    for (i = 0; i < s->size; i++)
    {
        if (printf("%02x", payload[i]) < 0)
            return 1;
    }
    if (putchar('\n') == EOF || fflush(stdout) != 0)
        return 1;
    return 0;
}

int main(void)
{
    enum { LIMIT = 16u * 1024u * 1024u };
    unsigned char chunk[4096];
    size_t bytes;
    MP4D_stream_t *st = MP4D_stream_open(LIMIT, on_sample, NULL);
    if (!st)
        return 2;
    while ((bytes = fread(chunk, 1, sizeof chunk, stdin)) != 0)
    {
        if (MP4D_stream_feed(st, chunk, bytes) < 0)
        {
            MP4D_stream_close(st);
            return 3;
        }
    }
    if (ferror(stdin) || MP4D_stream_finish(st) < 0)
    {
        MP4D_stream_close(st);
        return 4;
    }
    MP4D_stream_close(st);
    return 0;
}

/**********************************************************************************************/
/* The MIT License                                                                            */
/*                                                                                            */
/* Copyright 2016-2017 Twitch Interactive, Inc. or its affiliates. All Rights Reserved.       */
/*                                                                                            */
/* Permission is hereby granted, free of charge, to any person obtaining a copy               */
/* of this software and associated documentation files (the "Software"), to deal              */
/* in the Software without restriction, including without limitation the rights               */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell                  */
/* copies of the Software, and to permit persons to whom the Software is                      */
/* furnished to do so, subject to the following conditions:                                   */
/*                                                                                            */
/* The above copyright notice and this permission notice shall be included in                 */
/* all copies or substantial portions of the Software.                                        */
/*                                                                                            */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR                 */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,                   */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE                */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER                     */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,              */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN                  */
/* THE SOFTWARE.                                                                              */
/**********************************************************************************************/
/*
 * flv_split_main: distribute one AVC/FLV stream into four single-channel FLV
 * files (CC1..CC4) without re-encoding audio or video.
 *
 * Usage: flv-split input.flv out1.flv out2.flv out3.flv out4.flv
 *
 * Output buffers are owned by the splitter and are borrowed for the duration
 * of each callback, so the callback writes them out immediately and does not
 * retain the pointer.  *consumed from feed() reports how many input bytes were
 * actually taken; when the splitter is paused, any bytes not yet consumed are
 * fed again, and a zero-byte feed re-drives pending output.
 */
#include "caption/flv_splitter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE* file[4];
    int failed;
} writer_t;

static int emit(unsigned service, const uint8_t* bytes, size_t size, void* opaque)
{
    writer_t* w = (writer_t*)opaque;

    if (service < 1 || service > 4 || w->failed) {
        return -1;
    }
    if (size && fwrite(bytes, 1, size, w->file[service - 1]) != size) {
        w->failed = 1;
        return -1;
    }
    return 0;
}

static void close_all(writer_t* w)
{
    int i;
    for (i = 0; i < 4; ++i) {
        if (w->file[i]) {
            fclose(w->file[i]);
            w->file[i] = NULL;
        }
    }
}

static void remove_outputs(char** paths)
{
    int i;
    for (i = 0; i < 4; ++i) {
        if (paths[i]) {
            remove(paths[i]);
        }
    }
}

static int drive_paused(caption_flv_splitter_t* ctx)
{
    size_t consumed;
    int rc;
    do {
        rc = caption_flv_splitter_feed(ctx, NULL, 0, &consumed);
    } while (0 == rc);
    return rc;
}

int main(int argc, char** argv)
{
    FILE* in;
    writer_t writer;
    caption_flv_splitter_t* ctx;
    uint8_t* buffer = NULL;
    size_t buffer_size;
    int rc = 1, i;

    memset(&writer, 0, sizeof(writer));

    if (6 != argc) {
        fprintf(stderr, "Usage: %s input.flv out1.flv out2.flv out3.flv out4.flv\n", argv[0]);
        return 2;
    }

    in = fopen(argv[1], "rb");
    if (!in) {
        fprintf(stderr, "Failed to open input '%s'\n", argv[1]);
        return 2;
    }

    for (i = 0; i < 4; ++i) {
        writer.file[i] = fopen(argv[2 + i], "wb");
        if (!writer.file[i]) {
            fprintf(stderr, "Failed to open output '%s'\n", argv[2 + i]);
            fclose(in);
            close_all(&writer);
            remove_outputs(&argv[2]);
            return 2;
        }
    }

    ctx = caption_flv_splitter_new(4 * 1024 * 1024, emit, &writer);
    if (!ctx) {
        fprintf(stderr, "Failed to create splitter\n");
        goto cleanup;
    }

    buffer_size = 65536;
    buffer = (uint8_t*)malloc(buffer_size);
    if (!buffer) {
        goto cleanup;
    }

    for (;;) {
        size_t got = fread(buffer, 1, buffer_size, in);
        size_t offset = 0;

        if (ferror(in)) {
            fprintf(stderr, "Failed to read input\n");
            goto cleanup;
        }

        while (offset < got) {
            size_t consumed = 0;
            int frc = caption_flv_splitter_feed(ctx, buffer + offset, got - offset, &consumed);

            offset += consumed;
            if (frc < 0) {
                fprintf(stderr, "Splitter failed\n");
                goto cleanup;
            }
            if (frc == 1) {
                if (drive_paused(ctx) < 0) {
                    fprintf(stderr, "Splitter failed\n");
                    goto cleanup;
                }
            }
        }

        if (!got) {
            break;
        }
    }

    for (;;) {
        int frc = caption_flv_splitter_finish(ctx);
        if (frc == 1) {
            if (drive_paused(ctx) < 0) {
                fprintf(stderr, "Splitter failed\n");
                goto cleanup;
            }
            continue;
        }
        if (frc < 0) {
            fprintf(stderr, "Splitter failed\n");
            goto cleanup;
        }
        break;
    }

    rc = 0;

cleanup:
    free(buffer);
    caption_flv_splitter_free(ctx);
    fclose(in);
    close_all(&writer);
    if (rc) {
        remove_outputs(&argv[2]);
    }
    return rc;
}

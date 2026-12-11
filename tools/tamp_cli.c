/**
 * tamp_cli: minimal stdin -> stdout front end for the C library.
 *
 *   tamp_cli c [-w window_bits] [-l literal_bits] [-e] < plain > packed
 *   tamp_cli d < packed > plain
 *
 * Decompression allocates exactly the window the stream header asks for.
 * Exit status: 0 on success, 1 on a corrupt/unsupported stream, 2 on usage
 * or I/O errors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tamp/compressor.h"
#include "tamp/decompressor.h"

#define CHUNK (64 * 1024)

static int usage(void) {
    fprintf(stderr, "usage: tamp_cli c [-w 8..15] [-l 5..8] [-e] | tamp_cli d\n");
    return 2;
}

static int write_all(const unsigned char *buf, size_t n) {
    if (n && fwrite(buf, 1, n, stdout) != n) {
        fprintf(stderr, "tamp_cli: write error\n");
        return -1;
    }
    return 0;
}

/* Final-integrity check once EOF is reached.
 *
 * A complete tamp stream ends on a token boundary; the compressor pads the
 * final partial byte with zero bits, so a finished decode leaves the bit
 * buffer empty apart from zero padding and has no suspended token. Nonzero
 * residual bits, a half-decoded extended token, or a suspended match copy
 * mean the input was truncated mid-token and must be rejected. A header-only
 * stream (no data tokens) naturally passes and decodes to zero bytes. */
static int stream_decoded_fully(const TampDecompressor *d) {
#if TAMP_EXTENDED_DECOMPRESS
    if (d->token_state != 0) return 0;
#endif
    if (d->skip_bytes != 0) return 0;
    uint8_t bit_pos = d->bit_buffer_pos;
    uint32_t residual = bit_pos ? (d->bit_buffer >> (32 - bit_pos)) : 0;
    return residual == 0;
}

static int do_compress(int argc, char **argv) {
    TampConf conf = {0};
    conf.window = 10;
    conf.literal = 8;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-w") && i + 1 < argc) {
            conf.window = (uint16_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-l") && i + 1 < argc) {
            conf.literal = (uint16_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-e")) {
            conf.extended = 1;
        } else {
            return usage();
        }
    }
    unsigned char *window = calloc(1, (size_t)1 << conf.window);
    unsigned char *in = malloc(CHUNK);
    unsigned char *out = malloc(CHUNK);
    if (!window || !in || !out) return 2;

    TampCompressor c;
    if (tamp_compressor_init(&c, &conf, window) != TAMP_OK) {
        fprintf(stderr, "tamp_cli: invalid compressor configuration\n");
        return 2;
    }
    size_t n;
    while ((n = fread(in, 1, CHUNK, stdin)) > 0) {
        size_t pos = 0;
        while (pos < n) {
            size_t consumed = 0, written = 0;
            tamp_res res = tamp_compressor_compress(&c, out, CHUNK, &written, in + pos, n - pos, &consumed);
            if (res < TAMP_OK) return 1;
            pos += consumed;
            if (write_all(out, written)) return 2;
        }
    }
    size_t written = 0;
    if (tamp_compressor_flush(&c, out, CHUNK, &written, false) != TAMP_OK) return 1;
    if (write_all(out, written)) return 2;
    free(window);
    free(in);
    free(out);
    return fflush(stdout) ? 2 : 0;
}

static int do_decompress(void) {
    unsigned char *in = malloc(CHUNK);
    unsigned char *out = malloc(CHUNK);
    if (!in || !out) return 2;

    size_t avail = fread(in, 1, CHUNK, stdin);
    size_t pos = 0;
    int eof = avail < CHUNK;

    TampConf conf;
    size_t header_len = 0;
    if (tamp_decompressor_read_header(&conf, in, avail, &header_len) != TAMP_OK) {
        fprintf(stderr, "tamp_cli: bad or missing header\n");
        return 1;
    }
    unsigned char *window = calloc(1, (size_t)1 << conf.window);
    if (!window) return 2;
    TampDecompressor d;
    if (tamp_decompressor_init(&d, NULL, window, (uint8_t)conf.window) != TAMP_OK) {
        fprintf(stderr, "tamp_cli: unsupported stream configuration\n");
        return 1;
    }

    for (;;) {
        if (avail == 0 && !eof) {
            avail = fread(in, 1, CHUNK, stdin);
            pos = 0;
            if (avail < CHUNK) eof = 1;
        }
        size_t consumed = 0, written = 0;
        tamp_res res = tamp_decompressor_decompress(&d, out, CHUNK, &written, in + pos, avail, &consumed);
        pos += consumed;
        avail -= consumed;
        if (write_all(out, written)) return 2;
        if (res < TAMP_OK) {
            fprintf(stderr, "tamp_cli: corrupt stream (code %d)\n", (int)res);
            return 1;
        }
        if (res == TAMP_INPUT_EXHAUSTED && avail == 0 && eof) {
            /* EOF with the decoder waiting for more bits: only a clean finish
             * (zero padding, no suspended token) is acceptable; anything else
             * is a truncated stream, even though partial output was written. */
            if (!stream_decoded_fully(&d)) {
                fprintf(stderr, "tamp_cli: corrupt stream (truncated input)\n");
                return 1;
            }
            break;
        }
        if (res == TAMP_INPUT_EXHAUSTED && consumed == 0 && written == 0 && avail != 0) {
            fprintf(stderr, "tamp_cli: decoder made no progress\n");
            return 1;
        }
    }
    free(window);
    free(in);
    free(out);
    return fflush(stdout) ? 2 : 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return usage();
    if (!strcmp(argv[1], "c")) return do_compress(argc, argv);
    if (!strcmp(argv[1], "d") && argc == 2) return do_decompress();
    return usage();
}

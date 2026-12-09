#include "common.h"

#if TAMP_STREAM && TAMP_STREAM_WORK_BUFFER_SIZE < 4
#error "TAMP_STREAM_WORK_BUFFER_SIZE must be at least 4 bytes"
#endif

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if TAMP_STREAM_STDIO
#include <stdio.h>
#endif

/* Per-literal-size seed tables.  All 16 entries must be unique and fit within
 * (1 << literal) - 1.  literal=7,8 share the original table (all < 0x80). */
// clang-format off
TAMP_STATIC_CONST unsigned char common_characters_8[] = {' ', 0, '0', 'e', 'i', '>', 't', 'o',
                                                         '<', 'a', 'n', 's', '\n', 'r', '/', '.'};
/* Common English characters, downshifted to 6 bits */
TAMP_STATIC_CONST unsigned char common_characters_6[] = {' ' & 0x3F, 'e' & 0x3F, 't' & 0x3F, 'a' & 0x3F, 'o' & 0x3F, 'i' & 0x3F, 'n' & 0x3F, 's' & 0x3F,
                                                         'h' & 0x3F, 'r' & 0x3F, 'd' & 0x3F, 'l' & 0x3F, 'c' & 0x3F, 'u' & 0x3F, 'm' & 0x3F, 'w' & 0x3F};
/* Common English characters, downshifted to 5 bits */
TAMP_STATIC_CONST unsigned char common_characters_5[] = {' ' & 0x1F, 'e' & 0x1F, 't' & 0x1F, 'a' & 0x1F, 'o' & 0x1F, 'i' & 0x1F, 'n' & 0x1F, 's' & 0x1F,
                                                         'h' & 0x1F, 'r' & 0x1F, 'd' & 0x1F, 'l' & 0x1F, 'c' & 0x1F, 'u' & 0x1F, 'm' & 0x1F, 'w' & 0x1F};
// clang-format on

static inline uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

TAMP_OPTIMIZE_SIZE void tamp_initialize_dictionary(unsigned char *buffer, size_t size, uint8_t literal) {
    uint32_t seed = 3758097560;  // This was experimentally discovered with tools/find_seed.py
    uint32_t randbuf = 0;
    const unsigned char *chars;
    if (literal <= 5)
        chars = common_characters_5;
    else if (literal <= 6)
        chars = common_characters_6;
    else
        chars = common_characters_8;
    for (size_t i = 0; i < size; i++) {
        if (TAMP_UNLIKELY((i & 0x7) == 0)) randbuf = xorshift32(&seed);
        buffer[i] = chars[randbuf & 0x0F];
        randbuf >>= 4;
    }
}

TAMP_OPTIMIZE_SIZE int8_t tamp_compute_min_pattern_size(uint8_t window, uint8_t literal) {
    return 2 + (window > (10 + ((literal - 5) << 1)));
}

/* Match-size Huffman code: {symbol, code bits following the leading 1, number of such bits}.
 * Symbol 0 is the single-bit code "0" and is handled inline by the decoder. */
static const uint8_t HUFFMAN_CODES[][3] = {
    {1, 0x1, 1},  {2, 0x0, 3},  {3, 0x3, 3},  {4, 0x4, 4},   {5, 0x04, 5},  {6, 0x06, 5},  {13, 0x07, 5},
    {7, 0x0B, 5}, {8, 0x0B, 6}, {9, 0x14, 6}, {10, 0x14, 7}, {11, 0x15, 7}, {12, 0x2A, 7}, {14, 0x2B, 7},
};

/* Pre-expanded 128-entry decode table (upper nibble: code length in bits,
 * lower nibble: symbol). The decoder indexes it with the 7 bits after the
 * leading "1". Keeping it in .rodata avoids rebuilding it on the stack on
 * every decompress call; tamp_build_huffman_table() below produces the
 * identical layout for callers that need their own mutable copy. */
const uint8_t tamp_huffman_table[128] = {
    50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50,
    85, 85, 85, 85, 122, 123, 104, 104, 86, 86, 86, 86, 93, 93, 93, 93,
    68, 68, 68, 68, 68, 68, 68, 68, 105, 105, 124, 126, 87, 87, 87, 87,
    51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51,
    17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17,
};

void tamp_build_huffman_table(uint8_t table[128]) {
    for (size_t i = 0; i < sizeof(HUFFMAN_CODES) / sizeof(HUFFMAN_CODES[0]); i++) {
        const uint8_t sym = HUFFMAN_CODES[i][0], code = HUFFMAN_CODES[i][1], len = HUFFMAN_CODES[i][2];
        const uint32_t span = 1u << (7 - len);
        for (uint32_t j = 0; j < span; j++) table[(code << (7 - len)) + j] = (uint8_t)((len << 4) | sym);
    }
}

void tamp_window_copy(unsigned char *window, uint16_t *window_pos, uint16_t window_offset, uint8_t match_size,
                      uint16_t window_mask) {
    const uint32_t window_size = (uint32_t)window_mask + 1u;
    uint32_t wp = *window_pos;
    *window_pos = (uint16_t)((wp + match_size) & window_mask);
    /* Calculate distance from source to destination in circular buffer.
     * src_to_dst = (dst - src) & mask gives the forward distance. */
    const uint32_t src_to_dst = (wp + window_size - window_offset) & window_mask;

    /* Critical overlap case: destination is AHEAD of source and they overlap.
     * When dst > src by less than match_size, a forward copy corrupts data because
     * we write to positions before reading from them.
     *
     * Example: src=100, dst=105, match_size=8
     *   - Forward copy at i=5 would read window[105], but we already overwrote it at i=0!
     *   - Must copy in REVERSE order (end to start) to read source bytes before overwriting.
     */
    const unsigned char *src = window + window_offset;
    if (TAMP_UNLIKELY(src_to_dst < match_size && src_to_dst > 0)) {
        /* Copy in reverse order: start from last byte, work backwards to first byte.
         * This ensures we read all overlapping source bytes before they're overwritten.
         * Destination wraps via mask; source doesn't need wrapping (pre-validated bounds). */
        for (uint32_t i = match_size; i-- > 0;) {
            window[(wp + i) & window_mask] = src[i];
        }
    } else {
        /* No overlap: straight byte copies. The destination crosses the end of the
         * circular buffer at most once (match_size <= window_size), so split there
         * and use linear loops instead of a per-byte mask (its software division is
         * expensive on narrow cores). */
        uint32_t first = window_size - wp;
        if (first > match_size) first = match_size;
        TAMP_NOVECTOR
        for (uint32_t i = 0; i < first; i++) {
            window[wp + i] = src[i];
        }
        uint32_t remaining = match_size - first;
        TAMP_NOVECTOR
        for (uint32_t i = 0; i < remaining; i++) {
            window[i] = src[first + i];
        }
    }
}

/*******************************************************************************
 * Built-in I/O handler implementations
 ******************************************************************************/

#if TAMP_STREAM_MEMORY

int tamp_stream_mem_read(void *handle, unsigned char *buffer, size_t size) {
    TampMemReader *r = (TampMemReader *)handle;
    size_t available = r->size - r->pos;
    size_t to_read = (size < available) ? size : available;
    if (to_read > (size_t)INT_MAX) to_read = (size_t)INT_MAX;
    memcpy(buffer, r->data + r->pos, to_read);
    r->pos += to_read;
    return (int)to_read;
}

int tamp_stream_mem_write(void *handle, const unsigned char *buffer, size_t size) {
    TampMemWriter *w = (TampMemWriter *)handle;
    size_t available = w->capacity - w->pos;
    if (size > available) return -1;
    if (size > (size_t)INT_MAX) return -1;
    memcpy(w->data + w->pos, buffer, size);
    w->pos += size;
    return (int)size;
}

#endif /* TAMP_STREAM_MEMORY */

#if TAMP_STREAM_STDIO

int tamp_stream_stdio_read(void *handle, unsigned char *buffer, size_t size) {
    FILE *f = (FILE *)handle;
    size_t bytes_read = fread(buffer, 1, size, f);
    if (bytes_read == 0 && ferror(f)) return -1;
    return (int)bytes_read;
}

int tamp_stream_stdio_write(void *handle, const unsigned char *buffer, size_t size) {
    FILE *f = (FILE *)handle;
    size_t bytes_written = fwrite(buffer, 1, size, f);
    if (bytes_written < size && ferror(f)) return -1;
    return (int)bytes_written;
}

#endif /* TAMP_STREAM_STDIO */

#if TAMP_STREAM_LITTLEFS

int tamp_stream_lfs_read(void *handle, unsigned char *buffer, size_t size) {
    TampLfsFile *f = (TampLfsFile *)handle;
    lfs_ssize_t result = lfs_file_read(f->lfs, f->file, buffer, size);
    return (int)result;
}

int tamp_stream_lfs_write(void *handle, const unsigned char *buffer, size_t size) {
    TampLfsFile *f = (TampLfsFile *)handle;
    lfs_ssize_t result = lfs_file_write(f->lfs, f->file, buffer, size);
    return (int)result;
}

#endif /* TAMP_STREAM_LITTLEFS */

#if TAMP_STREAM_FATFS

int tamp_stream_fatfs_read(void *handle, unsigned char *buffer, size_t size) {
    UINT bytes_read;
    FRESULT res = f_read((FIL *)handle, buffer, (UINT)size, &bytes_read);
    if (res != FR_OK) return -1;
    return (int)bytes_read;
}

int tamp_stream_fatfs_write(void *handle, const unsigned char *buffer, size_t size) {
    UINT bytes_written;
    FRESULT res = f_write((FIL *)handle, buffer, (UINT)size, &bytes_written);
    if (res != FR_OK) return -1;
    return (int)bytes_written;
}

#endif /* TAMP_STREAM_FATFS */

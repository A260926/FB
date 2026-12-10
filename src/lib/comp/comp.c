/*
 * Copyright 2018 Jonathan Dieter <jdieter@gmail.com>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *  1. Redistributions of source code must retain the above copyright notice,
 *     this list of conditions and the following disclaimer.
 *
 *  2. Redistributions in binary form must reproduce the above copyright notice,
 *     this list of conditions and the following disclaimer in the documentation
 *     and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <zck.h>

#include "zck_private.h"
#include "comp/nocomp/nocomp.h"
#ifdef ZCHUNK_ZSTD
#include "comp/zstd/zstd.h"
#endif

#define BLK_SIZE 32768

static char unknown[] = "Unknown(\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0";

const static char *COMP_NAME[] = {
    "no",
    "Unknown (1)",
    "zstd"
};

static void update_buzhash_bits(zckCtx *zck) {
    int s=1;
    for(int i=0; i<zck->buzhash_match_bits; i++)
        s *= 2;
    s -= 1;
    zck->buzhash_bitmask = s;
}

static bool set_comp_type(zckCtx *zck, ssize_t type) {
    VALIDATE_BOOL(zck);

    zckComp *comp = &(zck->comp);

    /* Cannot change compression type after compression has started */
    if(comp->started) {
        set_error(zck, "Unable to set compression type after initialization");
        return false;
    }

    /* Set all values to 0 before setting compression type */
    char *dc_data = comp->dc_data;
    size_t dc_data_loc = comp->dc_data_loc;
    size_t dc_data_size = comp->dc_data_size;
    memset(comp, 0, sizeof(zckComp));
    comp->dc_data = dc_data;
    comp->dc_data_loc = dc_data_loc;
    comp->dc_data_size = dc_data_size;

    zck_log(ZCK_LOG_DEBUG, "Setting compression to %s",
            zck_comp_name_from_type(type));
    if(type == ZCK_COMP_NONE) {
        return nocomp_setup(zck, comp);
#ifdef ZCHUNK_ZSTD
    } else if(type == ZCK_COMP_ZSTD) {
        return zstd_setup(zck, comp);
#endif
    } else {
        set_error(zck, "Unsupported compression type: %s",
                  zck_comp_name_from_type(type));
        return false;
    }
    return true;
}

static ssize_t comp_write(zckCtx *zck, const char *src, const size_t src_size) {
    VALIDATE_WRITE_INT(zck);

    if(src_size == 0)
        return 0;

    char *dst = NULL;
    size_t dst_size = 0;
    if(zck->comp.compress(zck, &(zck->comp), src, src_size, &dst,
                          &dst_size, 1) < 0)
        return -1;
    zck->comp.dc_data_size += src_size;

    if(zck->no_write == 0 && dst_size > 0 && !write_data(zck, zck->temp_fd, dst, dst_size)) {
        free(dst);
        return -1;
    }
    if(!index_add_to_chunk(zck, dst, dst_size, src_size)) {
        free(dst);
        return -1;
    }
    if(zck->has_uncompressed_source && !hash_update(zck, &(zck->work_index_hash_uncomp), src, src_size))
        return -1;
    free(dst);
    return src_size;
}

bool comp_init(zckCtx *zck) {
    VALIDATE_BOOL(zck);

    zckComp *comp = &(zck->comp);

    if(zck->comp.started) {
        set_error(zck, "Compression already initialized");
        return false;
    }
    if((zck->comp.dict && zck->comp.dict_size == 0) ||
       (zck->comp.dict == NULL && zck->comp.dict_size > 0)) {
        set_error(zck, "Invalid dictionary configuration");
        return false;
    }
    zck_log(ZCK_LOG_DEBUG, "Initializing %s compression",
            zck_comp_name_from_type(comp->type));
    if(!zck->comp.init(zck, &(zck->comp)))
        return false;
    if(zck->mode == ZCK_MODE_WRITE) {
        if(zck->chunk_min_size == 0) {
            zck->chunk_min_size = CHUNK_DEFAULT_MIN;
            zck_log(ZCK_LOG_DEBUG, "Using default minimum chunk size of %llu",
                    (long long unsigned) zck->chunk_min_size);
        }
        if(zck->chunk_max_size == 0) {
            zck->chunk_max_size = CHUNK_DEFAULT_MAX;
            zck_log(ZCK_LOG_DEBUG, "Using default maximum chunk size of %llu",
                    (long long unsigned) zck->chunk_max_size);
        }
        if(zck->manual_chunk == 0) {
            zck_log(ZCK_LOG_DEBUG, "Using buzhash algorithm for chunking");
            zck->buzhash_width = DEFAULT_BUZHASH_WIDTH;
            zck->buzhash_match_bits = DEFAULT_BUZHASH_BITS;
            update_buzhash_bits(zck);
            zck_log(ZCK_LOG_DEBUG, "Setting average chunk size to %llu",
                    (long long unsigned) zck->buzhash_bitmask + 1);
            zck->chunk_auto_min = (zck->buzhash_bitmask + 1) / 4;
            if(zck->chunk_auto_min < zck->chunk_min_size)
                zck->chunk_auto_min = zck->chunk_min_size;
            zck_log(ZCK_LOG_DEBUG, "Setting automatic minimum chunk size to %llu",
                    (long long unsigned) zck->chunk_auto_min);
            zck->chunk_auto_max = (zck->buzhash_bitmask + 1) * 4;
            if(zck->chunk_auto_max > zck->chunk_max_size)
                zck->chunk_auto_max = zck->chunk_max_size;
            zck_log(ZCK_LOG_DEBUG, "Setting automatic maximum chunk size to %llu",
                    (long long unsigned) zck->chunk_auto_max);
        }
    }

    if(zck->temp_fd || zck->no_write) {
        if(zck->comp.dict) {
            char *dst = NULL;
            size_t dst_size = 0;

            if(zck->comp.compress(zck, comp, zck->comp.dict,
                                  zck->comp.dict_size, &dst, &dst_size, 0) < 0)
                return false;
            zck->comp.dc_data_size = zck->comp.dict_size;
            if(zck->no_write == 0 && !write_data(zck, zck->temp_fd, dst, dst_size)) {
                free(dst);
                return false;
            }
            if(!index_add_to_chunk(zck, dst, dst_size,
                                       zck->comp.dict_size)) {
                free(dst);
                return false;
            }
            free(dst);
            dst = NULL;
            dst_size = 0;

            if(!zck->comp.end_cchunk(zck, comp, &dst, &dst_size, 0))
                return false;
            zck->comp.dc_data_size = 0;
            if(zck->no_write == 0 && !write_data(zck, zck->temp_fd, dst, dst_size)) {
                free(dst);
                return false;
            }
            if(!index_add_to_chunk(zck, dst, dst_size, 0) ||
               !index_finish_chunk(zck)) {
                free(dst);
                return false;
            }
            free(dst);
        } else {
            if(!index_finish_chunk(zck))
                return false;
        }
    }
    zck->comp.started = true;
    return true;
}

bool comp_reset(zckCtx *zck) {
    ALLOCD_BOOL(zck, zck);

    zck->comp.started = 0;
    comp_read_reset(zck);
    if(zck->comp.dc_data) {
        free(zck->comp.dc_data);
        zck->comp.dc_data = NULL;
        zck->comp.dc_data_loc = 0;
        zck->comp.dc_data_size = 0;
    }
    if(zck->comp.close == NULL)
        return true;
    return zck->comp.close(zck, &(zck->comp));
}

bool comp_reset_comp_data(zckCtx *zck) {
    ALLOCD_BOOL(zck, zck);

    if(zck->comp.data) {
        free(zck->comp.data);
        zck->comp.data = NULL;
        zck->comp.data_size = 0;
        zck->comp.data_loc = 0;
        zck->comp.data_idx = NULL;
    }
    return true;
}

bool comp_close(zckCtx *zck) {
    ALLOCD_BOOL(zck, zck);

    zck_log(ZCK_LOG_DEBUG, "Closing compression");
    comp_reset_comp_data(zck);
    if(zck->comp.rd_inbuf) {
        free(zck->comp.rd_inbuf);
        zck->comp.rd_inbuf = NULL;
    }
    if(zck->comp.dict)
        free(zck->comp.dict);
    zck->comp.dict = NULL;
    zck->comp.dict_size = 0;

    return comp_reset(zck);
}

bool comp_ioption(zckCtx *zck, zck_ioption option, ssize_t value) {
    VALIDATE_BOOL(zck);

    /* Cannot change compression parameters after compression has started */
    if(zck && zck->comp.started) {
        set_error(zck,
                  "Unable to set compression parameters after initialization");
        return false;
    }
    if(option == ZCK_COMP_TYPE) {
        return set_comp_type(zck, value);

    /* Manual chunking */
    } else if(option == ZCK_MANUAL_CHUNK) {
        VALIDATE_WRITE_BOOL(zck);
        if(value != 0) {
            zck_log(ZCK_LOG_DEBUG, "Disabling automatic chunking");
            zck->manual_chunk = 1;
        } else {
            zck_log(ZCK_LOG_DEBUG, "Enabling automatic chunking");
            zck->manual_chunk = 0;
        }
        return true;

    /* Minimum chunk size */
    } else if(option == ZCK_CHUNK_MIN) {
        VALIDATE_WRITE_BOOL(zck);
        if(value < 1) {
            set_error(zck, "Minimum chunk size must be > 0");
            return false;
        }
        if(value > zck->chunk_max_size) {
            set_error(zck, "Minimum chunk size must be <= maximum chunk size");
            return false;
        }
        zck->chunk_min_size = value;
        zck_log(ZCK_LOG_DEBUG, "Setting minimum chunk size to %lli", (long long) value);
        return true;

    /* Maximum chunk size */
    } else if(option == ZCK_CHUNK_MAX) {
        if(value < 1) {
            set_error(zck, "Maximum chunk size must be > 0");
            return false;
        }
        /* chunk_max_size is an int */
        if(value > INT_MAX)
            value = INT_MAX;
        if(value < zck->chunk_min_size) {
            set_error(zck, "Maximum chunk size must be >= minimum chunk size");
            return false;
        }
        zck->chunk_max_size = value;
        zck_log(ZCK_LOG_DEBUG, "Setting maximum chunk size to %lli", (long long) value);
        return true;

    } else {
        if(zck && zck->comp.set_parameter)
            return zck->comp.set_parameter(zck, &(zck->comp), option, &value);

        set_error(zck, "Unsupported compression parameter: %i",
                  option);
        return false;
    }
    return true;
}

bool comp_soption(zckCtx *zck, zck_soption option, const void *value,
                  size_t length) {
    VALIDATE_BOOL(zck);

    /* Cannot change compression parameters after compression has started */
    if(zck && zck->comp.started) {
        set_error(zck,
                  "Unable to set compression parameters after initialization");
        return false;
    }
    if(option == ZCK_COMP_DICT) {
        zck_log(ZCK_LOG_DEBUG, "Adding dictionary of size %lli", (long long) length);
        zck->comp.dict = (char *)value;
        zck->comp.dict_size = length;
    } else {
        if(zck && zck->comp.set_parameter)
            return zck->comp.set_parameter(zck, &(zck->comp), option, value);

        set_error(zck, "Unsupported compression parameter: %i", option);
        return false;
    }
    return true;
}

bool comp_add_to_dc(zckCtx *zck, zckComp *comp, const char *src,
                    size_t src_size) {
    VALIDATE_BOOL(zck);
    ALLOCD_BOOL(zck, comp);
    ALLOCD_BOOL(zck, src);

    /* Get rid of any already read data and allocate space for new data */
    char *temp = zmalloc(comp->dc_data_size - comp->dc_data_loc + src_size);
    if (!temp) {
        zck_log(ZCK_LOG_ERROR, "OOM in %s", __func__);
        return false;
    }
    if(comp->dc_data_loc != 0)
        zck_log(ZCK_LOG_DEBUG, "Freeing %llu bytes from decompressed buffer",
                (long long unsigned) comp->dc_data_loc);
    zck_log(ZCK_LOG_DEBUG, "Adding %llu bytes to decompressed buffer",
            (long long unsigned) src_size);
    if(comp->dc_data_size > comp->dc_data_loc)
        memcpy(temp, comp->dc_data + comp->dc_data_loc,
               comp->dc_data_size - comp->dc_data_loc);
    free(comp->dc_data);
    comp->dc_data_size -= comp->dc_data_loc;
    comp->dc_data_loc = 0;
    comp->dc_data = temp;

    /* Copy new uncompressed data into comp */
    memcpy(comp->dc_data + comp->dc_data_size, src, src_size);
    comp->dc_data_size += src_size;
    return true;
}

/* =======================================================================
 * Bounded streaming read engine
 *
 * The old read path buffered an entire compressed chunk and then allocated
 * an output buffer sized by the index's attacker-controlled uncompressed
 * length before decompressing, which allowed gigabyte-scale allocations,
 * multi-second CPU spins and out-of-bounds access on malformed files.
 *
 * The engine below uses fixed-size I/O blocks, verifies each chunk's
 * compressed checksum before (and while) decoding it, streams decompressed
 * bytes straight into the caller's buffer, and accounts every produced byte
 * against the index's declared chunk length.  No allocation ever scales with
 * a length field from the file.
 * ======================================================================= */

typedef struct rd_sink {
    char *buf;
    size_t cap;
    size_t len;
} rd_sink;

void comp_read_reset(zckCtx *zck) {
    if(zck == NULL)
        return;
    zckComp *comp = &(zck->comp);
    comp->rd_chunk = NULL;
    comp->rd_comp_left = 0;
    comp->rd_out_total = 0;
    comp->rd_in_len = 0;
    comp->rd_in_off = 0;
    comp->rd_phase = 0;
    comp->rd_started = 0;
}

static bool rd_ensure_buf(zckCtx *zck) {
    zckComp *comp = &(zck->comp);
    if(comp->rd_inbuf == NULL) {
        comp->rd_inbuf = zmalloc(ZCK_READ_BUF_SIZE);
        if(comp->rd_inbuf == NULL) {
            set_error(zck, "Out of memory allocating read buffer");
            return false;
        }
    }
    return true;
}

/* Stream one chunk's compressed bytes through a fixed buffer and verify the
 * embedded chunk checksum.  When update_full_hash is set, the bytes are also
 * fed to the whole-file data hash used by zck_close(). */
static bool rd_verify_chunk(zckCtx *zck, zckChunk *c, bool update_full_hash) {
    zckComp *comp = &(zck->comp);

    if(!hash_init(zck, &(zck->check_chunk_hash), &(zck->chunk_hash_type)))
        return false;

    off_t start = zck_get_chunk_start(c);
    if(start < 0 || !seek_data(zck, start, SEEK_SET))
        return false;

    size_t left = c->comp_length;
    while(left > 0) {
        size_t want = left < ZCK_READ_BUF_SIZE ? left : ZCK_READ_BUF_SIZE;
        ssize_t r = read_data(zck, comp->rd_inbuf, want);
        if(r < 0)
            return false;
        if(r == 0) {
            set_error(zck,
                      "Chunk %zu is truncated: expected %zu compressed bytes",
                      c->number, c->comp_length);
            return false;
        }
        if(!hash_update(zck, &(zck->check_chunk_hash),
                        comp->rd_inbuf, (size_t)r))
            return false;
        if(update_full_hash && !zck->has_uncompressed_source) {
            if(!hash_update(zck, &(zck->check_full_hash),
                            comp->rd_inbuf, (size_t)r))
                return false;
        }
        left -= (size_t)r;
    }

    int valid = validate_chunk(c, ZCK_LOG_ERROR);
    if(valid != 1) {
        if(valid == -1)
            set_error(zck, "Chunk %zu checksum verification failed",
                      c->number);
        return false;
    }
    return true;
}

/* Seek to a chunk and initialize the codec's per-chunk stream state.  The
 * first fixed-size input block is read immediately so backends can inspect the
 * frame header (e.g. its declared content size) before allocating decoder
 * windows proportional to a corrupt length. */
static bool rd_start_chunk(zckCtx *zck, zckChunk *c, bool use_dict) {
    zckComp *comp = &(zck->comp);
    off_t start = zck_get_chunk_start(c);
    if(start < 0 || !seek_data(zck, start, SEEK_SET))
        return false;

    comp->rd_chunk = c;
    comp->rd_comp_left = c->comp_length;
    comp->rd_out_total = 0;
    comp->rd_in_len = 0;
    comp->rd_in_off = 0;
    comp->rd_phase = 1;

    size_t first_want = comp->rd_comp_left < ZCK_READ_BUF_SIZE ?
                       comp->rd_comp_left : ZCK_READ_BUF_SIZE;
    if(first_want > 0) {
        ssize_t r = read_data(zck, comp->rd_inbuf, first_want);
        if(r < 0)
            return false;
        if(r == 0) {
            set_error(zck, "Chunk %zu is truncated (no compressed data)",
                      c->number);
            return false;
        }
        comp->rd_comp_left -= (size_t)r;
        comp->rd_in_len = (size_t)r;
        comp->rd_in_off = 0;
    }

    if(comp->stream_init != NULL &&
       !comp->stream_init(zck, comp, c,
                           use_dict && comp->dict != NULL &&
                           comp->dict_size > 0,
                           comp->rd_inbuf, comp->rd_in_len))
        return false;
    return true;
}

/* Refill the fixed codec input block from the chunk's remaining bytes. */
static bool rd_refill(zckCtx *zck) {
    zckComp *comp = &(zck->comp);
    if(comp->rd_comp_left == 0)
        return true;

    size_t want = comp->rd_comp_left < ZCK_READ_BUF_SIZE ?
                  comp->rd_comp_left : ZCK_READ_BUF_SIZE;
    ssize_t r = read_data(zck, comp->rd_inbuf, want);
    if(r < 0)
        return false;
    if(r == 0) {
        set_error(zck, "Chunk %zu is truncated while decompressing",
                  comp->rd_chunk ? comp->rd_chunk->number : (size_t)-1);
        return false;
    }
    comp->rd_comp_left -= (size_t)r;
    comp->rd_in_len = (size_t)r;
    comp->rd_in_off = 0;
    return true;
}

/* Run bounded codec steps until the sink is full or the chunk frame ends.
 * On success *done is 1 when the chunk is fully decoded and all length
 * accounting matches the index. */
static bool rd_pump(zckCtx *zck, zckChunk *c, rd_sink *sink, int *done) {
    zckComp *comp = &(zck->comp);
    *done = 0;

    for(;;) {
        if(comp->rd_in_off == comp->rd_in_len && !rd_refill(zck))
            return false;

        if(comp->type == ZCK_COMP_NONE) {
            /* Uncompressed storage: decompression is a plain bounded copy. */
            while(sink->len < sink->cap &&
                  comp->rd_in_off < comp->rd_in_len) {
                size_t n = comp->rd_in_len - comp->rd_in_off;
                size_t space = sink->cap - sink->len;
                if(n > space)
                    n = space;
                memcpy(sink->buf + sink->len,
                       comp->rd_inbuf + comp->rd_in_off, n);
                comp->rd_in_off += n;
                sink->len += n;
                comp->rd_out_total += n;
                if(comp->rd_out_total > c->length) {
                    set_error(zck,
                              "Chunk %zu produced %llu bytes but index "
                              "declares %llu uncompressed bytes",
                              c->number,
                              (long long unsigned) comp->rd_out_total,
                              (long long unsigned) c->length);
                    return false;
                }
            }
            if(comp->rd_comp_left == 0 &&
               comp->rd_in_off == comp->rd_in_len) {
                if(comp->rd_out_total != c->length) {
                    set_error(zck,
                              "Chunk %zu uncompressed length mismatch: got "
                              "%llu bytes, expected %llu",
                              c->number,
                              (long long unsigned) comp->rd_out_total,
                              (long long unsigned) c->length);
                    return false;
                }
                *done = 1;
                return true;
            }
            if(sink->len == sink->cap)
                return true;
            continue;
        }

        if(comp->stream_pump == NULL) {
            set_error(zck,
                      "No streaming decompressor for compression type %u",
                      (unsigned) comp->type);
            return false;
        }

        zckCodecPump pump = {
            comp->rd_inbuf + comp->rd_in_off,
            comp->rd_in_len - comp->rd_in_off,
            sink->buf + sink->len,
            sink->cap - sink->len
        };
        zckCodecResult res;
        memset(&res, 0, sizeof(res));
        if(!comp->stream_pump(zck, comp, &pump, &res))
            return false;

        comp->rd_in_off += res.in_used;
        sink->len += res.out_used;
        comp->rd_out_total += res.out_used;

        if(comp->rd_out_total > c->length) {
            set_error(zck,
                      "Chunk %zu decompressed to more than the declared "
                      "%llu bytes",
                      c->number, (long long unsigned) c->length);
            return false;
        }

        if(res.frame_done) {
            if(comp->rd_comp_left != 0 ||
               comp->rd_in_off != comp->rd_in_len) {
                set_error(zck,
                          "Chunk %zu has unexpected trailing compressed data",
                          c->number);
                return false;
            }
            if(comp->rd_out_total != c->length) {
                set_error(zck,
                          "Chunk %zu decompressed length mismatch: got %llu "
                          "bytes, expected %llu",
                          c->number,
                          (long long unsigned) comp->rd_out_total,
                          (long long unsigned) c->length);
                return false;
            }
            *done = 1;
            return true;
        }

        if(sink->len == sink->cap)
            return true;

        /* A healthy codec always consumes input or produces output.  Fail
         * rather than spinning forever on a malformed stream. */
        if(res.in_used == 0 && res.out_used == 0) {
            set_error(zck, "Decompressor made no progress on chunk %zu",
                      c->number);
            return false;
        }
    }
}

/* Decode the dictionary entry (index.first) into a bounded growing buffer.
 * The dictionary chunk is compressed without a dictionary, so use_dict is
 * false here. */
static bool rd_decode_dictionary(zckCtx *zck, zckChunk *d,
                                 char **out, size_t *out_len) {
    zckComp *comp = &(zck->comp);
    char block[ZCK_READ_BUF_SIZE];
    char *dict = NULL;
    size_t len = 0;
    size_t cap = 0;

    if(!rd_ensure_buf(zck))
        return false;
    if(!rd_verify_chunk(zck, d, true))
        return false;
    if(!rd_start_chunk(zck, d, false))
        return false;

    for(;;) {
        rd_sink sink = { block, sizeof(block), 0 };
        int done = 0;
        if(!rd_pump(zck, d, &sink, &done))
            goto error;

        if(sink.len > 0) {
            if(len > ZCK_MAX_DICT_SIZE - sink.len) {
                set_error(zck,
                          "Dictionary exceeds the %u-byte safety limit",
                          ZCK_MAX_DICT_SIZE);
                goto error;
            }
            if(len + sink.len > cap) {
                size_t new_cap = cap ? cap : 4096;
                while(new_cap < len + sink.len)
                    new_cap *= 2;
                char *nb = zrealloc(dict, new_cap);
                if(nb == NULL) {
                    set_error(zck, "Out of memory allocating dictionary");
                    goto error;
                }
                dict = nb;
                cap = new_cap;
            }
            memcpy(dict + len, block, sink.len);
            len += sink.len;
        }

        if(done)
            break;
        if(sink.len == 0) {
            set_error(zck, "Dictionary decompression made no progress");
            goto error;
        }
    }

    if(len != d->length) {
        set_error(zck,
                  "Dictionary length mismatch: decompressed %llu bytes, "
                  "index declares %llu",
                  (long long unsigned) len,
                  (long long unsigned) d->length);
        goto error;
    }

    *out = dict;
    *out_len = len;
    return true;

error:
    free(dict);
    return false;
}

bool comp_load_dictionary(zckCtx *zck) {
    VALIDATE_READ_BOOL(zck);
    zckComp *comp = &(zck->comp);
    zckChunk *d = zck->index.first;

    if(d == NULL || d->comp_length == 0) {
        comp->rd_dict_loaded = 1;
        return true;
    }
    if(comp->dict != NULL && comp->dict_size > 0) {
        comp->rd_dict_loaded = 1;
        return true;
    }

    char *dict = NULL;
    size_t dict_len = 0;
    if(!rd_decode_dictionary(zck, d, &dict, &dict_len))
        return false;

    comp->dict = dict;
    comp->dict_size = dict_len;
    comp->rd_dict_loaded = 1;
    zck_log(ZCK_LOG_DEBUG, "Loaded dictionary of %llu bytes",
            (long long unsigned) dict_len);
    return true;
}

ssize_t comp_read_chunk(zckCtx *zck, zckChunk *c, char *dst, size_t dst_size,
                        bool use_dict) {
    VALIDATE_READ_INT(zck);
    ALLOCD_INT(zck, c);
    ALLOCD_INT(zck, dst);

    if(dst_size == 0)
        return 0;
    if(!zck->comp.started) {
        set_error(zck, "Compression hasn't been initialized yet");
        return -1;
    }
    if(!rd_ensure_buf(zck))
        return -1;

    comp_read_reset(zck);
    zck->comp.rd_started = 1;

    if(!rd_verify_chunk(zck, c, false))
        return -1;
    if(!rd_start_chunk(zck, c, use_dict))
        return -1;

    rd_sink sink = { dst, dst_size, 0 };
    int done = 0;
    while(sink.len < dst_size && !done) {
        if(!rd_pump(zck, c, &sink, &done))
            return -1;
    }
    if(!done) {
        set_error(zck, "Output buffer too small for chunk %zu (%llu bytes)",
                  c->number, (long long unsigned) c->length);
        return -1;
    }
    return (ssize_t)sink.len;
}

ssize_t comp_read(zckCtx *zck, char *dst, size_t dst_size, bool use_dict) {
    VALIDATE_READ_INT(zck);
    ALLOCD_INT(zck, dst);

    if(!zck->comp.started) {
        set_error(zck, "Compression hasn't been initialized yet");
        return -1;
    }
    if(dst_size == 0)
        return 0;
    if(!rd_ensure_buf(zck))
        return -1;

    zckComp *comp = &(zck->comp);
    zckChunk *first = zck->index.first;
    bool has_dict = (first != NULL && first->comp_length > 0);
    bool first_call = !comp->rd_started;

    if(first_call) {
        /* Fresh whole-data hash so zck_close()'s final verification covers the
         * exact bytes streamed by this read pass.  Initialized once; zck_read
         * is called repeatedly with small buffers and must not reset it. */
        if(!hash_init(zck, &(zck->check_full_hash), &(zck->hash_type)))
            return -1;
    }

    /* The first index entry carries the dictionary when it has body bytes;
     * decode and retain it before streaming the data chunks.  The dictionary
     * decoder temporarily uses the per-chunk read state, so the main cursor
     * is (re)initialized afterwards. */
    if(use_dict && has_dict && comp->dict == NULL &&
       !comp_load_dictionary(zck))
        return -1;

    if(first_call) {
        comp->rd_started = 1;
        if(comp->data_idx != NULL) {
            /* A caller (zck_get_chunk_data) preset the chunk to read. */
            comp->rd_chunk = comp->data_idx;
        } else if(has_dict) {
            comp->rd_chunk = first->next;
        } else {
            comp->rd_chunk = first;
            /* Skip the mandatory empty dictionary slot. */
            if(comp->rd_chunk != NULL && comp->rd_chunk->comp_length == 0)
                comp->rd_chunk = comp->rd_chunk->next;
        }
        comp->rd_comp_left = 0;
        comp->rd_out_total = 0;
        comp->rd_in_len = 0;
        comp->rd_in_off = 0;
        comp->rd_phase = 0;
    }

    rd_sink sink = { dst, dst_size, 0 };
    while(sink.len < dst_size) {
        zckChunk *c = comp->rd_chunk;
        if(c == NULL)
            break;

        if(comp->rd_phase == 0) {
            if(!rd_verify_chunk(zck, c, true))
                return -1;
            if(!rd_start_chunk(zck, c, use_dict))
                return -1;
            comp->rd_phase = 1;
        }

        int done = 0;
        if(!rd_pump(zck, c, &sink, &done))
            return -1;

        if(done) {
            comp->rd_chunk = c->next;
            comp->data_idx = comp->rd_chunk;
            comp->rd_phase = 0;
            if(comp->rd_chunk == NULL) {
                comp->data_eof = 1;
                break;
            }
        } else {
            /* Caller buffer filled; resume the same chunk next call. */
            break;
        }
    }

    return (ssize_t)sink.len;
}

const char ZCK_PUBLIC_API *zck_comp_name_from_type(int comp_type) {
    if(comp_type > 2) {
        snprintf(unknown+8, 21, "%i)", comp_type);
        return unknown;
    }
    return COMP_NAME[comp_type];
}

ssize_t ZCK_PUBLIC_API zck_write(zckCtx *zck, const char *src, const size_t src_size) {
    VALIDATE_WRITE_INT(zck);

    if(src_size == 0)
        return 0;

    if(!zck->comp.started && !comp_init(zck))
        return -1;

    const char *loc = src;
    size_t loc_size = src_size;
    size_t loc_written = 0;
    uint32_t buzhash_res;

    if(zck->manual_chunk) {
        while(zck->comp.dc_data_size + loc_size > zck->chunk_max_size) {
            loc_written = zck->chunk_max_size - zck->comp.dc_data_size;
            if(comp_write(zck, loc, loc_written) != loc_written)
                return -1;
            loc_size -= loc_written;
            loc += loc_written;
            zck_log(ZCK_LOG_DDEBUG,
                    "Chunk has reached maximum size, forcing a new chunk");
            if(zck_end_chunk(zck) < 0)
                return -1;
        }
        if(comp_write(zck, loc, loc_size) != loc_size)
            return -1;
        else
            return src_size;
    } else {
        for(size_t i=0; i<loc_size; ) {
            if (!buzhash_update(&(zck->buzhash), loc+i, zck->buzhash_width, &buzhash_res)) {
                zck_log(ZCK_LOG_ERROR, "OOM in buzhash_update");
                return -1;
            }

            if((buzhash_res & zck->buzhash_bitmask) == 0 ||
               zck->comp.dc_data_size + i >= zck->chunk_auto_max) {
                if(comp_write(zck, loc, i) != i)
                    return -1;
                loc += i;
                loc_size -= i;
                i = 0;
                if(zck->comp.dc_data_size >= zck->chunk_max_size)
                    zck_log(ZCK_LOG_DDEBUG,
                            "Chunk has reached maximum size, forcing a new "
                            "chunk");
                else
                    zck_log(ZCK_LOG_DDEBUG, "Automatically ending chunk");
                if(zck->comp.dc_data_size < zck->chunk_auto_min) {
                    zck_log(ZCK_LOG_DDEBUG,
                            "Chunk too small, refusing to end chunk");
                    continue;
                }
                if(zck_end_chunk(zck) < 0)
                    return -1;
            } else {
                i++;
            }
        }
        if(loc_size > 0 && comp_write(zck, loc, loc_size) != loc_size)
            return -1;
        return src_size;
    }
}

ssize_t ZCK_PUBLIC_API zck_end_chunk(zckCtx *zck) {
    VALIDATE_WRITE_INT(zck);

    if(!zck->comp.started && !comp_init(zck))
        return -1;

    if(zck->comp.dc_data_size < zck->chunk_min_size) {
        zck_log(ZCK_LOG_DDEBUG, "Chunk too small, refusing to end chunk");
        return zck->comp.dc_data_size;
    }

    buzhash_reset(&(zck->buzhash));
    /* No point in compressing empty data */
    if(zck->comp.dc_data_size == 0)
        return 0;

    size_t data_size = zck->comp.dc_data_size;
    char *dst = NULL;
    size_t dst_size = 0;
    if(!zck->comp.end_cchunk(zck, &(zck->comp), &dst, &dst_size, 1))
        return -1;
    zck->comp.dc_data_size = 0;
    if(zck->no_write == 0 && dst_size > 0 && !write_data(zck, zck->temp_fd, dst, dst_size)) {
        free(dst);
        return -1;
    }
    if(!index_add_to_chunk(zck, dst, dst_size, 0)) {
        free(dst);
        return -1;
    }
    if(!index_finish_chunk(zck)) {
        free(dst);
        return -1;
    }
    zck_log(ZCK_LOG_DDEBUG, "Finished chunk size: %llu", (long long unsigned) data_size);
    free(dst);
    return data_size;
}

ssize_t ZCK_PUBLIC_API zck_read(zckCtx *zck, char *dst, size_t dst_size) {
    VALIDATE_READ_INT(zck);
    ALLOCD_INT(zck, dst);

    return comp_read(zck, dst, dst_size, 1);
}

ssize_t ZCK_PUBLIC_API zck_get_chunk_comp_data(zckChunk *idx, char *dst,
                                       size_t dst_size) {
    zckCtx *zck = NULL;
    if(idx && idx->zck) {
        VALIDATE_INT(idx->zck);
        zck = idx->zck;
    }
    ALLOCD_INT(zck, idx);
    ALLOCD_INT(zck, dst);

    /* Make sure chunk size is valid */
    if(zck_get_chunk_size(idx) < 0)
        return -1;

    /* If the chunk is empty, we're done */
    if(zck_get_chunk_size(idx) == 0)
        return 0;

    /* Make sure requested chunk has a beginning */
    if(zck_get_chunk_start(idx) < 0)
        return -1;

    /* Seek to beginning of requested chunk */
    if(!seek_data(zck, zck_get_chunk_start(idx), SEEK_SET))
        return -1;

    /* Return read chunk */
    return read_data(zck, dst, dst_size);
}

ssize_t ZCK_PUBLIC_API zck_get_chunk_data(zckChunk *idx, char *dst,
                                  size_t dst_size) {
    zckCtx *zck = NULL;
    if(idx && idx->zck) {
        VALIDATE_INT(idx->zck);
        zck = idx->zck;
    }
    ALLOCD_INT(zck, idx);
    ALLOCD_INT(zck, dst);

    /* Make sure chunk size is valid */
    if(zck_get_chunk_size(idx) < 0)
        return -1;
    /* If the chunk is empty, we're done */
    if(zck_get_chunk_size(idx) == 0)
        return 0;
    /* Make sure requested chunk has a beginning */
    if(zck_get_chunk_start(idx) < 0)
        return -1;

    zckChunk *first = zck_get_first_chunk(zck);
    if(first == NULL)
        return -1;

    /* The first index entry carries the dictionary when it has compressed
     * bytes; the dictionary chunk itself is compressed without a dictionary.
     * All later chunks are decoded using the loaded dictionary. */
    bool is_dict_chunk = (idx == first && first->comp_length > 0);
    if(!is_dict_chunk && first->comp_length > 0 && zck->comp.dict == NULL) {
        if(!comp_load_dictionary(zck))
            return -1;
    }

    return comp_read_chunk(zck, idx, dst, dst_size, !is_dict_chunk);
}

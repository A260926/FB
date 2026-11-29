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
#include "flv_splitter.h"
#include "eia608.h"
#include "mpeg.h"
#include "sei_wire_impl.h"
#include <stdlib.h>
#include <string.h>

#define FLV_HEADER_SIZE 13
#define FLV_TAG_HEADER_SIZE 11
#define FLV_TAG_FOOTER_SIZE 4

#define FLV_TAG_AUDIO 0x08
#define FLV_TAG_VIDEO 0x09
#define FLV_TAG_SCRIPT 0x12

#define AVC_PACKET_SEQUENCE_HEADER 0
#define AVC_PACKET_NALU 1

#define GA94_ID 0x47413934u

////////////////////////////////////////////////////////////////////////////////
// 608 routing

typedef struct {
    int sel_chan[2]; // last selected channel per field (0 = CC1/CC3, 1 = CC2/CC4)
    int xds[2]; // XDS sequence in progress, per field
} routing_t;

static void routing_init(routing_t* r)
{
    memset(r, 0, sizeof(*r));
}

/*
 * Update the per-field channel selection for a parity-stripped 608 word and
 * return the service (1..4) this word belongs to, or 0 when the word is kept
 * in every output (XDS / padding).  The caller handles type 2/3 and invalid
 * entries separately.
 */
static unsigned route_608(routing_t* r, int field, uint16_t word)
{
    uint16_t cc = (uint16_t)(word & 0x7F7F);

    // XDS lives in field 2 and uses class/type bytes with a zero high byte.
    if (0 == (cc & 0x7F00)) {
        int type = cc & 0x7F;
        if (0 == type) {
            return 0; // padding / null, preserve everywhere
        }
        if (r->xds[field] || (0x01 <= type && 0x0E >= type)) {
            r->xds[field] = (0x0F == type) ? 0 : 1;
            return 0;
        }
        return 0;
    }

    if (r->xds[field]) {
        // Printable data bytes continue the XDS sequence; a caption code
        // (control/preamble/special with a non-printable high byte) ends it.
        if (0x20 <= (cc >> 8) && 0x7F >= (cc >> 8)) {
            return 0;
        }
        r->xds[field] = 0;
    }

    if (eia608_is_preamble(cc) || eia608_is_midrowchange(cc) || eia608_is_specialna(cc)
        || eia608_is_westeu(cc) || eia608_is_norpak(cc)) {
        // These codes always carry an explicit channel bit.
        r->sel_chan[field] = !!(cc & 0x0800);
        return (unsigned)(field * 2 + r->sel_chan[field] + 1);
    }

    if (eia608_is_control(cc)) {
        // Control commands with byte1 >= 0x20 carry a channel selection;
        // field-only commands (tab offsets, byte1 < 0x20) keep it.
        if (0x20 <= (cc & 0x7F)) {
            r->sel_chan[field] = !!(cc & 0x0800);
        }
        return (unsigned)(field * 2 + r->sel_chan[field] + 1);
    }

    // Basic North American characters inherit the most recent selection.
    return (unsigned)(field * 2 + r->sel_chan[field] + 1);
}

////////////////////////////////////////////////////////////////////////////////
// ATSC GA94 608 payload projection

/*
 * Recognize a US ATSC GA94 user_data_type_code 3 payload with
 * process_cc_data_flag set.  Returns 1 with the entry base offset and count,
 * 0 when the message must be preserved untouched.
 */
static int ga94_cc_layout(const uint8_t* d, size_t n, size_t* entry_offset, unsigned* cc_count)
{
    unsigned count;

    if (n < 10 || 0xB5 != d[0] || 0x0031 != ((d[1] << 8) | d[2])) {
        return 0;
    }
    if (GA94_ID != (((uint32_t)d[3] << 24) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 8) | d[6])) {
        return 0;
    }
    if (3 != d[7] || 0 == (d[8] & 0x40)) {
        return 0;
    }

    count = d[8] & 0x1F;
    if ((size_t)count > (n - 10) / 3) {
        return 0; // truncated / malformed: leave alone
    }

    *entry_offset = 10;
    *cc_count = count;
    return 1;
}

/*
 * Compute, for each of the four services, which 608 entries survive.  Routing
 * is advanced exactly once over the original input order.
 */
static void filter_cc_entries(const uint8_t* d, size_t entry_offset, unsigned count, routing_t* r, uint8_t keep[4][32], unsigned kept[4])
{
    unsigned i, s;
    uint8_t* e;

    memset(keep, 0, sizeof(uint8_t) * 4 * 32);
    memset(kept, 0, sizeof(unsigned) * 4);

    for (i = 0; i < count; ++i) {
        unsigned valid, type, svc;
        uint16_t cc;
        int field;

        e = (uint8_t*)&d[entry_offset + 3 * i];
        valid = (e[0] >> 2) & 0x01;
        type = e[0] & 0x03;
        cc = (uint16_t)((e[1] << 8) | e[2]);

        if (0 == valid) {
            for (s = 0; s < 4; ++s) {
                keep[s][i] = 1; // invalid entry, preserve raw
            }
            continue;
        }

        if (2 == type || 3 == type) {
            for (s = 0; s < 4; ++s) {
                keep[s][i] = 1; // native 708, preserve raw
            }
            continue;
        }

        if (!eia608_parity_varify(cc)) {
            // Not a valid 608 word; it cannot be routed, so keep it raw.
            for (s = 0; s < 4; ++s) {
                keep[s][i] = 1;
            }
            continue;
        }

        field = (0 == type) ? 0 : 1;
        svc = route_608(r, field, (uint16_t)(cc & 0x7F7F));

        if (0 == svc) {
            for (s = 0; s < 4; ++s) {
                keep[s][i] = 1;
            }
        } else {
            keep[svc - 1][i] = 1;
        }
    }

    for (i = 0; i < count; ++i) {
        for (s = 0; s < 4; ++s) {
            kept[s] += keep[s][i];
        }
    }
}

/*
 * Build a filtered copy of a GA94 payload for one service.  Returns the new
 * payload buffer (caller frees) and size.
 */
static uint8_t* build_cc_payload(const uint8_t* d, size_t n, size_t entry_offset, unsigned count, const uint8_t* mask, unsigned new_count, size_t* out_size)
{
    size_t tail_offset = entry_offset + 3 * (size_t)count;
    size_t tail_size = n - tail_offset;
    size_t size = entry_offset + 3 * (size_t)new_count + tail_size;
    uint8_t* out = (uint8_t*)malloc(size ? size : 1);
    unsigned i;

    if (!out) {
        return NULL;
    }

    memcpy(out, d, entry_offset);
    // Only cc_count is recomputed; the other flags and em_data stay intact.
    out[8] = (uint8_t)((d[8] & 0xE0) | (new_count & 0x1F));

    {
        size_t w = entry_offset;
        for (i = 0; i < count; ++i) {
            if (mask[i]) {
                memcpy(out + w, d + entry_offset + 3 * i, 3);
                w += 3;
            }
        }
    }

    if (tail_size) {
        memcpy(out + entry_offset + 3 * (size_t)new_count, d + tail_offset, tail_size);
    }

    *out_size = size;
    return out;
}

/*
 * Project a decoded SEI chain into four chains, one per service.  Routing is
 * advanced once, in original message order.
 */
static int build_service_chains(sei_t* src, routing_t* r, sei_t out[4], int changed[4])
{
    sei_message_t* msg;

    for (int s = 0; s < 4; ++s) {
        sei_init(&out[s], 0);
        changed[s] = 0;
    }

    for (msg = sei_message_head(src); msg; msg = sei_message_next(msg)) {
        const uint8_t* d = sei_message_data(msg);
        size_t n = sei_message_size(msg);
        size_t entry_offset = 0;
        unsigned count = 0;
        int applicable = sei_type_user_data_registered_itu_t_t35 == sei_message_type(msg)
            && ga94_cc_layout(d, n, &entry_offset, &count);
        uint8_t keep[4][32];
        unsigned kept[4];
        int s;

        if (!applicable) {
            for (s = 0; s < 4; ++s) {
                if (sei_chain_push_checked(&out[s].head, &out[s].tail, (int)sei_message_type(msg), d, n) < 0) {
                    goto fail;
                }
            }
            continue;
        }

        filter_cc_entries(d, entry_offset, count, r, keep, kept);

        for (s = 0; s < 4; ++s) {
            if (kept[s] == count) {
                if (sei_chain_push_checked(&out[s].head, &out[s].tail, (int)sei_message_type(msg), d, n) < 0) {
                    goto fail;
                }
            } else {
                size_t new_size = 0;
                uint8_t* payload = build_cc_payload(d, n, entry_offset, count, keep[s], kept[s], &new_size);
                if (!payload) {
                    goto fail;
                }
                if (sei_chain_push_checked(&out[s].head, &out[s].tail, (int)sei_message_type(msg), payload, new_size) < 0) {
                    free(payload);
                    goto fail;
                }
                free(payload);
                changed[s] = 1;
            }
        }
    }

    return 0;

fail:
    for (int s = 0; s < 4; ++s) {
        sei_free(&out[s]);
    }
    return -1;
}

////////////////////////////////////////////////////////////////////////////////
// Splitter internals

typedef enum {
    PH_HEADER = 0,
    PH_TAG_HEAD,
    PH_TAG_BODY,
} phase_t;

struct caption_flv_splitter_t {
    size_t max_tag;
    caption_flv_emit_fn emit;
    void* opaque;

    int failed;
    int finished;

    phase_t phase;
    size_t fill; // bytes collected for the current unit
    uint8_t header[FLV_HEADER_SIZE];
    uint8_t* unit; // complete tag buffer, max_tag bytes
    size_t tag_data_size;
    size_t tag_total;

    // Staged state, committed only after all four outputs are accepted.
    routing_t route;
    int have_config;
    size_t nal_length_size;
    routing_t staged_route;
    int staged_have_config;
    size_t staged_nal_length_size;

    uint8_t* out[4];
    size_t out_size[4];
    int out_ready[4];
    int next; // delivery cursor while pending output exists
};

static int has_pending(const caption_flv_splitter_t* c)
{
    return c->out_ready[0] || c->out_ready[1] || c->out_ready[2] || c->out_ready[3];
}

static void splitter_free_outputs(caption_flv_splitter_t* c)
{
    int i;
    for (i = 0; i < 4; ++i) {
        free(c->out[i]);
        c->out[i] = NULL;
    }
}

static void mark_failed(caption_flv_splitter_t* c)
{
    c->failed = 1;
    c->out_ready[0] = c->out_ready[1] = c->out_ready[2] = c->out_ready[3] = 0;
    c->next = 0;
}

////////////////////////////////////////////////////////////////////////////////
// FLV tag processing

static uint32_t read_be24(const uint8_t* p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

static int parse_avc_config(caption_flv_splitter_t* c, const uint8_t* tag, size_t data_size)
{
    const uint8_t* rec;

    // VideoTagHeader (5) + AVCPacketHeader (5) + configurationVersion ...
    // lengthSizeMinusOne.  The SPS/PPS arrays are not needed for the NAL
    // length size and some sources carry synthetic/empty arrays, so they are
    // not structurally validated here.
    if (data_size < 5 + 6) {
        return -1;
    }

    rec = tag + FLV_TAG_HEADER_SIZE + 5;
    if (1 != rec[0]) {
        return -1;
    }

    c->staged_nal_length_size = (size_t)(rec[4] & 0x03) + 1;
    return 0;
}

static uint32_t read_nal_length(const uint8_t* p, size_t length_size)
{
    uint32_t v = 0;
    size_t i;
    for (i = 0; i < length_size; ++i) {
        v = (v << 8) | p[i];
    }
    return v;
}

static void write_nal_length(uint8_t* p, size_t length_size, uint32_t v)
{
    size_t i;
    for (i = 0; i < length_size; ++i) {
        p[length_size - 1 - i] = (uint8_t)(v >> (8 * i));
    }
}

/*
 * Rebuild one AVC NALU tag for all four services, projecting its SEI NALs.
 * `tag` still holds the original tag bytes; c->out[] holds scratch copies to
 * rebuild into.  Returns 0 on success.
 */
static int rebuild_avc_tag(caption_flv_splitter_t* c, const uint8_t* tag, routing_t* work)
{
    const uint8_t* body = tag + FLV_TAG_HEADER_SIZE;
    size_t data_size = c->tag_data_size;
    size_t length_size = c->nal_length_size;
    size_t off = 5; // VideoTagHeader + AVCPacketHeader
    size_t dlen[4];
    int s;

    // Routing may advance while SEI messages are inspected; a failure part
    // way through must not leave the splitter with a half-updated selection.
    *work = c->route;

    for (s = 0; s < 4; ++s) {
        memcpy(c->out[s] + FLV_TAG_HEADER_SIZE, body, 5);
        dlen[s] = 5;
    }

    while (off < data_size) {
        uint32_t nal_size;
        const uint8_t* nal;

        if (off + length_size > data_size) {
            return -1;
        }
        nal_size = read_nal_length(body + off, length_size);
        off += length_size;
        if ((size_t)nal_size > data_size - off) {
            return -1;
        }
        nal = body + off;

        if (nal_size && 6 == (nal[0] & 0x1F)) {
            sei_t src;
            sei_t chains[4];
            int changed[4];
            int rc = 0;
            int s;

            sei_init(&src, 0);
            if (sei_wire_decode(&src, nal, nal_size)) {
                return -1;
            }
            if (build_service_chains(&src, work, chains, changed)) {
                sei_free(&src);
                return -1;
            }
            sei_free(&src);

            for (s = 0; s < 4 && 0 == rc; ++s) {
                const uint8_t* segment = nal;
                size_t segment_size = nal_size;
                uint8_t* encoded = NULL;
                size_t encoded_size = 0;

                if (changed[s]) {
                    if (sei_wire_encode(&chains[s], &encoded, &encoded_size)) {
                        rc = -1;
                        break;
                    }
                    segment = encoded;
                    segment_size = encoded_size;
                }

                if (segment_size >= ((size_t)1 << (8 * length_size)) || dlen[s] + length_size + segment_size > c->max_tag - FLV_TAG_HEADER_SIZE - FLV_TAG_FOOTER_SIZE) {
                    rc = -1;
                } else {
                    write_nal_length(c->out[s] + FLV_TAG_HEADER_SIZE + dlen[s], length_size, (uint32_t)segment_size);
                    dlen[s] += length_size;
                    if (segment_size) {
                        memcpy(c->out[s] + FLV_TAG_HEADER_SIZE + dlen[s], segment, segment_size);
                        dlen[s] += segment_size;
                    }
                }
                free(encoded);
            }

            for (s = 0; s < 4; ++s) {
                sei_free(&chains[s]);
            }
            if (rc) {
                return -1;
            }
        } else {
            for (s = 0; s < 4; ++s) {
                if (dlen[s] + length_size + nal_size > c->max_tag - FLV_TAG_HEADER_SIZE - FLV_TAG_FOOTER_SIZE) {
                    return -1;
                }
                write_nal_length(c->out[s] + FLV_TAG_HEADER_SIZE + dlen[s], length_size, nal_size);
                dlen[s] += length_size;
                if (nal_size) {
                    memcpy(c->out[s] + FLV_TAG_HEADER_SIZE + dlen[s], nal, nal_size);
                    dlen[s] += nal_size;
                }
            }
        }

        off += nal_size;
    }

    for (s = 0; s < 4; ++s) {
        uint8_t* p = c->out[s];
        memcpy(p, tag, FLV_TAG_HEADER_SIZE);
        p[1] = (uint8_t)(dlen[s] >> 16);
        p[2] = (uint8_t)(dlen[s] >> 8);
        p[3] = (uint8_t)(dlen[s]);
        {
            uint32_t prev = (uint32_t)(FLV_TAG_HEADER_SIZE + dlen[s]);
            p[FLV_TAG_HEADER_SIZE + dlen[s] + 0] = (uint8_t)(prev >> 24);
            p[FLV_TAG_HEADER_SIZE + dlen[s] + 1] = (uint8_t)(prev >> 16);
            p[FLV_TAG_HEADER_SIZE + dlen[s] + 2] = (uint8_t)(prev >> 8);
            p[FLV_TAG_HEADER_SIZE + dlen[s] + 3] = (uint8_t)(prev);
        }
        c->out_size[s] = FLV_TAG_HEADER_SIZE + dlen[s] + FLV_TAG_FOOTER_SIZE;
    }

    return 0;
}

static int process_tag(caption_flv_splitter_t* c, const uint8_t* tag, size_t total)
{
    uint8_t type = tag[0] & 0x1F;
    int s;

    for (s = 0; s < 4; ++s) {
        memcpy(c->out[s], tag, total);
        c->out_size[s] = total;
        c->out_ready[s] = 1;
    }

    // Every tag starts from the committed state; only a completed output
    // delivery commits new routing/config.  A configuration therefore applies
    // to the NALU tag that immediately follows it.
    c->staged_route = c->route;
    c->staged_have_config = c->have_config;
    c->staged_nal_length_size = c->nal_length_size;

    if (FLV_TAG_VIDEO == type && c->tag_data_size >= 5 && 7 == (tag[FLV_TAG_HEADER_SIZE] & 0x0F)) {
        unsigned packet_type = tag[FLV_TAG_HEADER_SIZE + 1];

        if (AVC_PACKET_SEQUENCE_HEADER == packet_type) {
            if (parse_avc_config(c, tag, c->tag_data_size)) {
                return -1;
            }
            c->staged_have_config = 1;
        } else if (AVC_PACKET_NALU == packet_type && c->have_config) {
            {
                routing_t work;
                if (rebuild_avc_tag(c, tag, &work)) {
                    return -1;
                }
                c->staged_route = work;
            }
        }
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Delivery

static void commit_staged(caption_flv_splitter_t* c)
{
    c->route = c->staged_route;
    c->have_config = c->staged_have_config;
    c->nal_length_size = c->staged_nal_length_size;
    // A configuration tag is produced at most once.  If it is followed by
    // another tag, the caller has already reset staged_have_config.
}

/*
 * Deliver pending outputs in service order.  Returns 0 when everything is
 * delivered (and the staged state committed), 1 when paused, -1 on abort.
 */
static int drive(caption_flv_splitter_t* c)
{
    while (c->next < 4) {
        int rc;
        unsigned service = (unsigned)(c->next + 1);

        if (!c->out_ready[c->next]) {
            c->next++;
            continue;
        }

        rc = c->emit(service, c->out[c->next], c->out_size[c->next], c->opaque);
        if (1 == rc) {
            return 1;
        }
        if (0 != rc) {
            mark_failed(c);
            return -1;
        }

        c->out_ready[c->next] = 0;
        c->next++;
    }

    commit_staged(c);
    c->next = 0;
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Public API

caption_flv_splitter_t* caption_flv_splitter_new(size_t max_tag, caption_flv_emit_fn emit, void* opaque)
{
    caption_flv_splitter_t* c;
    int i;

    if (max_tag < FLV_HEADER_SIZE || !emit) {
        return NULL;
    }

    c = (caption_flv_splitter_t*)calloc(1, sizeof(*c));
    if (!c) {
        return NULL;
    }

    c->max_tag = max_tag;
    c->emit = emit;
    c->opaque = opaque;
    c->phase = PH_HEADER;
    c->unit = (uint8_t*)malloc(max_tag);
    if (!c->unit) {
        free(c);
        return NULL;
    }
    for (i = 0; i < 4; ++i) {
        c->out[i] = (uint8_t*)malloc(max_tag);
        if (!c->out[i]) {
            int j;
            for (j = 0; j < 4; ++j) {
                free(c->out[j]);
            }
            free(c->unit);
            free(c);
            return NULL;
        }
    }

    routing_init(&c->route);
    c->staged_route = c->route;
    c->next = 0;
    return c;
}

static int validate_header(const uint8_t* h)
{
    if ('F' != h[0] || 'L' != h[1] || 'V' != h[2]) {
        return 0;
    }
    if (1 != h[3]) {
        return 0;
    }
    if (0 != (h[4] & ~0x05)) {
        return 0; // only audio/video flags are defined
    }
    if (9u != (((uint32_t)h[5] << 24) | ((uint32_t)h[6] << 16) | ((uint32_t)h[7] << 8) | h[8])) {
        return 0; // DataOffset must be 9
    }
    if (h[9] || h[10] || h[11] || h[12]) {
        return 0; // PreviousTagSize0 must be zero
    }
    return 1;
}

int caption_flv_splitter_feed(caption_flv_splitter_t* c, const uint8_t* data, size_t size, size_t* consumed)
{
    size_t taken = 0;

    if (!c || c->failed) {
        if (consumed) {
            *consumed = 0;
        }
        return -1;
    }

    if (c->finished) {
        if (consumed) {
            *consumed = 0;
        }
        return size ? -1 : 0;
    }

    if (!data && size) {
        if (consumed) {
            *consumed = 0;
        }
        mark_failed(c);
        return -1;
    }

    for (;;) {
        if (has_pending(c)) {
            int rc = drive(c);
            if (1 == rc) {
                break;
            }
            if (rc < 0) {
                if (consumed) {
                    *consumed = taken;
                }
                return -1;
            }
        }

        if (0 == size) {
            break;
        }

        if (PH_HEADER == c->phase) {
            size_t need = FLV_HEADER_SIZE - c->fill;
            size_t n = (size < need) ? size : need;

            memcpy(c->header + c->fill, data, n);
            c->fill += n;
            data += n;
            size -= n;
            taken += n;

            if (FLV_HEADER_SIZE == c->fill) {
                if (!validate_header(c->header)) {
                    mark_failed(c);
                    if (consumed) {
                        *consumed = taken;
                    }
                    return -1;
                }
                for (int s = 0; s < 4; ++s) {
                    memcpy(c->out[s], c->header, FLV_HEADER_SIZE);
                    c->out_size[s] = FLV_HEADER_SIZE;
                    c->out_ready[s] = 1;
                }
                c->next = 0;
                c->fill = 0;
                c->phase = PH_TAG_HEAD;
            }
        } else {
            size_t need;

            if (PH_TAG_HEAD == c->phase) {
                need = FLV_TAG_HEADER_SIZE - c->fill;
                {
                    size_t n = (size < need) ? size : need;
                    memcpy(c->unit + c->fill, data, n);
                    c->fill += n;
                    data += n;
                    size -= n;
                    taken += n;
                }

                if (FLV_TAG_HEADER_SIZE == c->fill) {
                    uint8_t type = c->unit[0] & 0x1F;
                    uint32_t data_size = read_be24(c->unit + 1);
                    uint32_t stream_id = read_be24(c->unit + 8);
                    size_t total;

                    if (FLV_TAG_AUDIO != type && FLV_TAG_VIDEO != type && FLV_TAG_SCRIPT != type) {
                        mark_failed(c);
                        if (consumed) {
                            *consumed = taken;
                        }
                        return -1;
                    }
                    if (0 != stream_id) {
                        mark_failed(c);
                        if (consumed) {
                            *consumed = taken;
                        }
                        return -1;
                    }
                    total = FLV_TAG_HEADER_SIZE + (size_t)data_size + FLV_TAG_FOOTER_SIZE;
                    if (total > c->max_tag) {
                        mark_failed(c);
                        if (consumed) {
                            *consumed = taken;
                        }
                        return -1;
                    }

                    c->tag_data_size = data_size;
                    c->tag_total = total;
                    c->phase = PH_TAG_BODY;
                }
            } else {
                need = c->tag_total - c->fill;
                {
                    size_t n = (size < need) ? size : need;
                    memcpy(c->unit + c->fill, data, n);
                    c->fill += n;
                    data += n;
                    size -= n;
                    taken += n;
                }

                if (c->tag_total == c->fill) {
                    uint32_t prev = ((uint32_t)c->unit[c->tag_total - 4] << 24) | ((uint32_t)c->unit[c->tag_total - 3] << 16) | ((uint32_t)c->unit[c->tag_total - 2] << 8) | c->unit[c->tag_total - 1];
                    if (prev != (uint32_t)(FLV_TAG_HEADER_SIZE + c->tag_data_size)) {
                        mark_failed(c);
                        if (consumed) {
                            *consumed = taken;
                        }
                        return -1;
                    }
                    if (process_tag(c, c->unit, c->tag_total)) {
                        mark_failed(c);
                        if (consumed) {
                            *consumed = taken;
                        }
                        return -1;
                    }
                    c->next = 0;
                    c->fill = 0;
                    c->phase = PH_TAG_HEAD;
                }
            }
        }
    }

    if (consumed) {
        *consumed = taken;
    }
    return has_pending(c) ? 1 : 0;
}

int caption_flv_splitter_finish(caption_flv_splitter_t* c)
{
    if (!c || c->failed) {
        return -1;
    }

    if (c->finished) {
        return 0;
    }

    if (has_pending(c)) {
        int rc = drive(c);
        if (1 == rc) {
            return 1;
        }
        if (rc < 0) {
            return -1;
        }
    }

    // A clean boundary means no partial header (PH_HEADER) and no partial
    // tag header or body (PH_TAG_HEAD/PH_TAG_BODY with a non-zero fill).
    if (0 != c->fill) {
        mark_failed(c);
        return -1;
    }

    c->finished = 1;
    return 0;
}

void caption_flv_splitter_free(caption_flv_splitter_t* c)
{
    if (!c) {
        return;
    }
    splitter_free_outputs(c);
    free(c->unit);
    free(c);
}

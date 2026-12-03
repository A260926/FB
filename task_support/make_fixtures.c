/*
 * Fixture generator for the FLVMeta stitch task tests.
 *
 * The supplied red.flv / blue.flv only cover POC type 2, one DPB size and
 * no_output_of_prior_pics_flag == 0. This program derives the additional
 * valid / invalid FLV inputs the task requires by bit-level H.264 surgery
 * on copies of those files, without re-encoding any picture:
 *
 *   poc0      SPS pic_order_cnt_type 2 -> 0 plus the pic_order_cnt_lsb
 *             slice header fields
 *   vui       a VUI bitstream restriction carrying max_dec_frame_buffering
 *             = 1 is inserted in the SPS
 *   idrflag   no_output_of_prior_pics_flag is flipped to 1
 *   lens1     media NAL length prefixes are rewritten to one byte
 *   lens2     media NAL length prefixes are rewritten to two bytes
 *   multips   a second SPS/PPS pair (ids 5) is added to the avcC
 *   strip     in-band SPS/PPS NAL units are removed from media tags
 *   tiny      only VCL NAL units are kept (so every NAL fits lens1)
 *
 * The committed files under task_tests/fixtures were produced with this
 * tool (lens1 runs on a tiny intermediate, and the cropped / DPB-control
 * streams were first encoded with x264 and then stripped here).
 *
 * Usage: make_fixtures SRC.flv KIND OUT.flv
 *
 * Test support code only; not linked into the flvmeta executable.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ----------------------------- bit helpers ----------------------------- */

typedef struct { uint8_t *b; size_t cap, len, bits; } bitbuf;

static void bb_init(bitbuf *w, size_t cap) {
    w->b = (uint8_t *)calloc(cap, 1);
    w->cap = cap; w->len = 0; w->bits = 0;
}
static void bb_put(bitbuf *w, int v) {
    if ((w->bits >> 3) >= w->cap) { fprintf(stderr, "overflow\n"); exit(2); }
    if (v & 1) w->b[w->bits >> 3] |= (uint8_t)(1u << (7 - (w->bits & 7)));
    w->bits++;
    w->len = (w->bits + 7) >> 3;
}
static void bb_ue(bitbuf *w, unsigned v) {
    unsigned code = v + 1;
    unsigned n = 0, i;
    while ((1u << n) <= code) n++;
    for (i = 0; i < n - 1; i++) bb_put(w, 0);
    for (i = n; i > 0; i--) bb_put(w, (code >> (i - 1)) & 1);
}
static void rbsp_trailing(bitbuf *w) {
    bb_put(w, 1);
    while (w->bits & 7) bb_put(w, 0);
}
static size_t ebsp_escape(const uint8_t *rbsp, size_t n, uint8_t *out,
                          size_t cap) {
    size_t i, o = 0; int zeros = 0;
    for (i = 0; i < n; i++) {
        if (zeros >= 2 && rbsp[i] <= 3) {
            if (o >= cap) { fprintf(stderr, "esc overflow\n"); exit(2); }
            out[o++] = 3; zeros = 0;
        }
        if (o >= cap) { fprintf(stderr, "esc overflow\n"); exit(2); }
        out[o++] = rbsp[i];
        zeros = rbsp[i] ? 0 : zeros + 1;
    }
    return o;
}
static size_t ebsp_unescape(const uint8_t *eb, size_t n, uint8_t *out) {
    size_t i, o = 0; int zeros = 0;
    for (i = 0; i < n; i++) {
        if (zeros >= 2 && eb[i] <= 3) {
            if (eb[i] != 3) { fprintf(stderr, "bad escape\n"); exit(2); }
            zeros = 0; continue;
        }
        out[o++] = eb[i];
        zeros = eb[i] ? 0 : zeros + 1;
    }
    return o;
}

/* bit reader over an RBSP */
typedef struct { const uint8_t *b; size_t bits; } bitrd;
static int br_bit(bitrd *r) {
    int v = (r->b[r->bits >> 3] >> (7 - (r->bits & 7))) & 1;
    r->bits++; return v;
}
static unsigned br_ue(bitrd *r) {
    unsigned zeros = 0, suffix = 0, i;
    while (br_bit(r) == 0) { zeros++; if (zeros > 31) exit(2); }
    for (i = 0; i < zeros; i++) suffix = (suffix << 1) | br_bit(r);
    return (1u << zeros) - 1 + suffix;
}
static void br_copy(bitrd *r, bitbuf *w, size_t nbits) {
    size_t i;
    for (i = 0; i < nbits; i++) bb_put(w, br_bit(r));
}
/* stream index of the rbsp_trailing_bits stop bit */
static size_t rbsp_payload_bits(const uint8_t *rb, size_t n) {
    uint8_t last = rb[n - 1]; int lsb = 0;
    while (!(last & (1u << lsb))) lsb++;
    return (n - 1) * 8 + (size_t)(7 - lsb);
}

/* ----------------------------- FLV walking ----------------------------- */

static unsigned be24(const uint8_t *p) {
    return ((unsigned)p[0] << 16) | ((unsigned)p[1] << 8) | p[2];
}
static unsigned be32(const uint8_t *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16)
         | ((unsigned)p[2] << 8) | p[3];
}

static uint8_t *file_read(const char *name, size_t *len) {
    FILE *f = fopen(name, "rb");
    long sz; uint8_t *buf;
    if (f == NULL) { perror(name); exit(2); }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (uint8_t *)malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) exit(2);
    fclose(f); *len = (size_t)sz; return buf;
}

static int nal_len_size;
static unsigned target_len_size;

/* return a rewritten NAL unit (EBSP), or NULL to keep the original bytes */
static uint8_t *mutate_nal(const uint8_t *nal, size_t n, size_t *out_len,
                           const char *kind, unsigned *poc_lsb,
                           int *poc_consumed) {
    unsigned type = nal[0] & 31;
    uint8_t *rbsp = malloc(n);
    size_t rb_len = ebsp_unescape(nal, n, rbsp);
    size_t payload = rbsp_payload_bits(rbsp, rb_len);
    bitrd r; bitbuf w;
    uint8_t *out;

    if (!strcmp(kind, "poc0") && type == 7) {
        /* SPS: skip nal header + profile/compat/level + sps_id ue */
        unsigned v;
        bb_init(&w, n * 2 + 16);
        r.b = rbsp; r.bits = 0;
        br_copy(&r, &w, 32);          /* nal header + 3 fixed bytes */
        v = br_ue(&r); bb_ue(&w, v);   /* seq_parameter_set_id */
        v = br_ue(&r); bb_ue(&w, v);   /* log2_max_frame_num_minus4 */
        (void)br_ue(&r);               /* old pic_order_cnt_type (2) */
        bb_ue(&w, 0);                  /* new pic_order_cnt_type = 0 */
        bb_ue(&w, 0);                  /* log2_max_pic_order_cnt_lsb_minus4 */
        br_copy(&r, &w, payload - r.bits);
        rbsp_trailing(&w);
        out = malloc(w.len + w.len / 2 + 1);
        *out_len = ebsp_escape(w.b, w.len, out, w.len + w.len / 2 + 1);
        free(w.b); free(rbsp); return out;
    }

    if (!strcmp(kind, "poc0") && (type == 1 || type == 5)) {
        /* slice: after frame_num (and idr_pic_id for IDR) insert 4-bit
           pic_order_cnt_lsb = 2 * frame_num for the poc type 0 stream */
        unsigned log2_frame_num = 4; /* minus4 = 0, as in the source SPS */
        unsigned v, lsb, i;
        bb_init(&w, n * 2 + 16);
        r.b = rbsp; r.bits = 0;
        br_copy(&r, &w, 8);           /* nal header */
        v = br_ue(&r); bb_ue(&w, v);  /* first_mb_in_slice */
        v = br_ue(&r); bb_ue(&w, v);  /* slice_type */
        v = br_ue(&r); bb_ue(&w, v);  /* pic_parameter_set_id */
        br_copy(&r, &w, log2_frame_num);  /* frame_num */
        if (type == 5) {
            v = br_ue(&r); bb_ue(&w, v); /* idr_pic_id */
        }
        /* pic_order_cnt_lsb, width = 4 + log2_minus4 = 4; frames count 2 */
        lsb = (*poc_lsb) * 2;
        for (i = 0; i < 4; i++) bb_put(&w, (lsb >> (3 - i)) & 1);
        if (poc_consumed != NULL) *poc_consumed = 1;
        br_copy(&r, &w, payload - r.bits);
        rbsp_trailing(&w);
        out = malloc(w.len + w.len / 2 + 1);
        *out_len = ebsp_escape(w.b, w.len, out, w.len + w.len / 2 + 1);
        free(w.b); free(rbsp); return out;
    }

    if (!strcmp(kind, "vui") && type == 7) {
        /* the source SPS ends with vui_parameters_present_flag = 0; replace
           that final payload bit with 1 and append a minimal VUI whose
           bitstream restriction sets max_dec_frame_buffering to 1 */
        bb_init(&w, n * 2 + 32);
        r.b = rbsp; r.bits = 0;
        br_copy(&r, &w, payload - 1); /* everything except the vui flag */
        bb_put(&w, 1);              /* vui_parameters_present_flag */
        bb_put(&w, 0);              /* aspect_ratio_info_present_flag */
        bb_put(&w, 0);              /* overscan_info_present_flag */
        bb_put(&w, 0);              /* video_signal_type_present_flag */
        bb_put(&w, 0);              /* chroma_loc_info_present_flag */
        bb_put(&w, 0);              /* timing_info_present_flag */
        bb_put(&w, 0);              /* nal_hrd_parameters_present_flag */
        bb_put(&w, 0);              /* vcl_hrd_parameters_present_flag */
        bb_put(&w, 0);              /* pic_struct_present_flag */
        bb_put(&w, 1);              /* bitstream_restriction_flag */
        bb_put(&w, 1);              /* motion_vectors_over_pic_boundaries */
        bb_ue(&w, 0);               /* max_bytes_per_pic_denom */
        bb_ue(&w, 0);               /* max_bits_per_mb_denom */
        bb_ue(&w, 0);               /* log2_max_mv_length_horizontal */
        bb_ue(&w, 0);               /* log2_max_mv_length_vertical */
        bb_ue(&w, 0);               /* num_reorder_frames */
        bb_ue(&w, 1);               /* max_dec_frame_buffering */
        rbsp_trailing(&w);
        out = malloc(w.len + w.len / 2 + 1);
        *out_len = ebsp_escape(w.b, w.len, out, w.len + w.len / 2 + 1);
        free(w.b); free(rbsp); return out;
    }

    if (!strcmp(kind, "idrflag") && type == 5) {
        /* flip no_output_of_prior_pics_flag, the first dec_ref_pic_marking
           bit right after idr_pic_id; length is unchanged */
        unsigned v;
        bb_init(&w, n + 1);
        r.b = rbsp; r.bits = 0;
        br_copy(&r, &w, 8);           /* nal header */
        v = br_ue(&r); bb_ue(&w, v);  /* first_mb_in_slice */
        v = br_ue(&r); bb_ue(&w, v);  /* slice_type */
        v = br_ue(&r); bb_ue(&w, v);  /* pic_parameter_set_id */
        br_copy(&r, &w, 4);           /* frame_num */
        v = br_ue(&r); bb_ue(&w, v);  /* idr_pic_id */
        (void)br_bit(&r);             /* discard old no_output flag (0) */
        bb_put(&w, 1);                /* no_output_of_prior_pics_flag = 1 */
        br_copy(&r, &w, payload - r.bits);
        rbsp_trailing(&w);
        out = malloc(w.len + w.len / 2 + 1);
        *out_len = ebsp_escape(w.b, w.len, out, w.len + w.len / 2 + 1);
        free(w.b); free(rbsp); return out;
    }

    free(rbsp);
    (void)poc_consumed;
    return NULL;
}

/* replace every media NAL length prefix and the avcC length size byte */
static int wants_length_mode(const char *kind, unsigned *new_size) {
    if (!strcmp(kind, "lens1")) { *new_size = 1; return 1; }
    if (!strcmp(kind, "lens2")) { *new_size = 2; return 1; }
    return 0;
}

/*
    multips: append a second SPS/PPS pair to the configuration record, with
    original ids 5 (ue code 00110) so the merge exercises Exp-Golomb bit
    length changes. Media slices keep referencing the original PPS id 0.
*/
static int is_multips(const char *kind) { return !strcmp(kind, "multips"); }

static size_t rewrite_sps_id_bytes(const uint8_t *nal, size_t n, unsigned id,
                                   uint8_t *out) {
    /* reuse mutate_nal through a local tiny ue rewriter by calling the
       generic path is unavailable here; implement directly on RBSP */
    uint8_t *rb = malloc(n); size_t rl = ebsp_unescape(nal, n, rb);
    size_t payload = rbsp_payload_bits(rb, rl);
    bitbuf w; bitrd r; size_t nl, i;
    bb_init(&w, n + 16);
    r.b = rb; r.bits = 0;
    br_copy(&r, &w, 32);
    (void)br_ue(&r); bb_ue(&w, id);
    br_copy(&r, &w, payload - r.bits);
    rbsp_trailing(&w);
    nl = ebsp_escape(w.b, w.len, out, n + 16);
    for (i = 0; i < nl; i++) (void)i;
    free(w.b); free(rb);
    return nl;
}
static size_t rewrite_pps_ids_bytes(const uint8_t *nal, size_t n,
                                    unsigned pps_id, unsigned sps_id,
                                    uint8_t *out) {
    uint8_t *rb = malloc(n); size_t rl = ebsp_unescape(nal, n, rb);
    size_t payload = rbsp_payload_bits(rb, rl);
    bitbuf w; bitrd r; size_t nl;
    bb_init(&w, n + 16);
    r.b = rb; r.bits = 0;
    br_copy(&r, &w, 8);
    (void)br_ue(&r); bb_ue(&w, pps_id);
    (void)br_ue(&r); bb_ue(&w, sps_id);
    br_copy(&r, &w, payload - r.bits);
    rbsp_trailing(&w);
    nl = ebsp_escape(w.b, w.len, out, n + 16);
    free(w.b); free(rb);
    return nl;
}

int main(int argc, char **argv) {
    size_t flen, pos;
    uint8_t *flv;
    FILE *out;
    unsigned frame_num = 0;

    if (argc != 4) {
        fprintf(stderr, "usage: %s SRC.flv poc0|vui|idrflag|strip OUT.flv\n",
                argv[0]);
        return 2;
    }
    flv = file_read(argv[1], &flen);
    out = fopen(argv[3], "wb");
    if (out == NULL) { perror(argv[3]); return 2; }

    {
        unsigned forced_len = 0;
        wants_length_mode(argv[2], &forced_len);
        target_len_size = forced_len;
    }

    /* header + first prev tag size copied verbatim */
    pos = 13;
    fwrite(flv, 1, 13, out);

    while (pos + 11 <= flen) {
        uint8_t *tag = flv + pos;
        unsigned body_len = be24(tag + 1);
        unsigned ts = be24(tag + 4) | ((unsigned)tag[7] << 24);
        uint8_t *body = tag + 11;
        uint8_t *newbody = NULL;
        size_t newlen = 0, cap = 0;
        uint32_t prev;

        if (pos + 11 + body_len + 4 > flen) { fprintf(stderr, "trunc\n"); return 2; }
        prev = be32(tag + 11 + body_len);
        (void)prev;

        if (tag[0] == 9 && body_len >= 5 && body[1] == 0) {
            /* configuration record */
            nal_len_size = (body[9] & 3) + 1;
            {
                size_t p = 5;
                unsigned num_sps = body[10] & 31, i;
                uint8_t *record;
                size_t rcap = body_len + 256, rlen = 0;
                unsigned num_pps, out_len_size;

                record = malloc(rcap);
                /* 7-byte header through numOfSPS */
                memcpy(record, body, 11);
                rlen = 11;
                p = 11;
                for (i = 0; i < num_sps; i++) {
                    unsigned L = (body[p] << 8) | body[p + 1]; p += 2;
                    size_t nl; uint8_t *nn = mutate_nal(body + p, L, &nl,
                                                        argv[2], &frame_num,
                                                        NULL);
                    unsigned vl = nn ? (unsigned)nl : L;
                    record[rlen++] = (uint8_t)(vl >> 8);
                    record[rlen++] = (uint8_t)(vl & 0xFF);
                    memcpy(record + rlen, nn ? nn : body + p, vl);
                    rlen += vl;
                    free(nn);
                    p += L;
                }
                if (is_multips(argv[2])) {
                    /* duplicate the sole SPS with id 5, then restore count */
                    unsigned L0 = (body[11] << 8) | body[12];
                    uint8_t sps5[256];
                    size_t s5 = rewrite_sps_id_bytes(body + 13, L0, 5,
                                                     sps5);
                    record[10] = (record[10] & 0xE0) | 2;
                    record[rlen++] = (uint8_t)(s5 >> 8);
                    record[rlen++] = (uint8_t)(s5 & 0xFF);
                    memcpy(record + rlen, sps5, s5);
                    rlen += s5;
                }
                num_pps = body[p++];
                {
                    size_t count_pos = rlen;
                    record[rlen++] = (uint8_t)num_pps;
                    for (i = 0; i < num_pps; i++) {
                        unsigned L = (body[p] << 8) | body[p + 1]; p += 2;
                        record[rlen++] = (uint8_t)(L >> 8);
                        record[rlen++] = (uint8_t)(L & 0xFF);
                        memcpy(record + rlen, body + p, L);
                        rlen += L;
                        p += L;
                    }
                    if (is_multips(argv[2])) {
                        /* locate the first PPS NAL in the source record and
                           clone it as PPS id 5 referencing SPS id 5 */
                        unsigned k, c = body[10] & 31, pp = 11;
                        unsigned L0;
                        uint8_t pps5[256];
                        size_t q5;
                        for (k = 0; k < c; k++) {
                            unsigned l = (body[pp] << 8) | body[pp + 1];
                            pp += 2 + l;
                        }
                        pp++; /* skip source numOfPPS */
                        L0 = (body[pp] << 8) | body[pp + 1];
                        q5 = rewrite_pps_ids_bytes(body + pp + 2, L0,
                                                  5, 5, pps5);
                        record[count_pos] = (uint8_t)(num_pps + 1);
                        record[rlen++] = (uint8_t)(q5 >> 8);
                        record[rlen++] = (uint8_t)(q5 & 0xFF);
                        memcpy(record + rlen, pps5, q5);
                        rlen += q5;
                    }
                }
                out_len_size = target_len_size ? target_len_size
                                               : nal_len_size;
                record[9] = (uint8_t)(0xFC | (out_len_size - 1));
                {
                    uint8_t hdr[11];
                    uint32_t pts;
                    uint8_t pb[4];
                    memcpy(hdr, tag, 11);
                    hdr[1] = (uint8_t)(rlen >> 16);
                    hdr[2] = (uint8_t)(rlen >> 8);
                    hdr[3] = (uint8_t)rlen;
                    fwrite(hdr, 1, 11, out);
                    fwrite(record, 1, rlen, out);
                    pts = (uint32_t)rlen + 11u;
                    pb[0] = (uint8_t)(pts >> 24); pb[1] = (uint8_t)(pts >> 16);
                    pb[2] = (uint8_t)(pts >> 8);  pb[3] = (uint8_t)pts;
                    fwrite(pb, 1, 4, out);
                }
                free(record);
                /* keep the source nal_len_size for parsing; media tags use
                   out_len_size only when emitting new prefixes */
            }
            pos += 11 + body_len + 4;
            continue;
        }

        if (tag[0] == 9 && body_len >= 5 && body[1] == 1) {
            /* media tag: walk every length-prefixed NAL unit */
            size_t p = 5;
            int is_idr = 0;
            unsigned out_len_size = target_len_size ? target_len_size
                                                     : nal_len_size;
            cap = body_len + 64;
            newbody = malloc(cap);
            memcpy(newbody, body, 5);
            newlen = 5;
            while (p < body_len) {
                unsigned L;
                size_t nl;
                uint8_t *nn;
                if (nal_len_size == 1) L = body[p];
                else if (nal_len_size == 2)
                    L = ((unsigned)body[p] << 8) | body[p + 1];
                else L = be32(body + p);
                p += nal_len_size;
                if ((body[p] & 31) == 5) is_idr = 1;
                if ((!strcmp(argv[2], "strip")
                        && ((body[p] & 31) == 7 || (body[p] & 31) == 8))
                    || (!strcmp(argv[2], "tiny")
                        && (body[p] & 31) != 1 && (body[p] & 31) != 5)) {
                    /* strip: drop in-band parameter sets (avcC carries them);
                       tiny: keep only VCL NAL units so every NAL fits a
                       one-byte length prefix */
                    p += L;
                    continue;
                }
                nn = mutate_nal(body + p, L, &nl, argv[2], &frame_num, NULL);
                {
                    unsigned vl = nn ? (unsigned)nl : L;
                    if (newlen + out_len_size + vl > cap) {
                        cap = (newlen + out_len_size + vl) * 2;
                        newbody = realloc(newbody, cap);
                    }
                    if (out_len_size == 1) {
                        if (vl > 0xFF) { fprintf(stderr, "len1 overflow\n"); return 2; }
                        newbody[newlen++] = (uint8_t)vl;
                    } else if (out_len_size == 2) {
                        if (vl > 0xFFFF) { fprintf(stderr, "len2 overflow\n"); return 2; }
                        newbody[newlen++] = (uint8_t)(vl >> 8);
                        newbody[newlen++] = (uint8_t)vl;
                    } else {
                        newbody[newlen++] = (uint8_t)(vl >> 24);
                        newbody[newlen++] = (uint8_t)(vl >> 16);
                        newbody[newlen++] = (uint8_t)(vl >> 8);
                        newbody[newlen++] = (uint8_t)vl;
                    }
                    if (nn) { memcpy(newbody + newlen, nn, nl); newlen += nl; }
                    else { memcpy(newbody + newlen, body + p, L); newlen += L; }
                }
                free(nn);
                p += L;
            }
            if (!strcmp(argv[2], "poc0")) {
                /* poc lsb advances per access unit; IDR resets to 0 */
                frame_num = is_idr ? 0 : frame_num + 1;
            }
            {
                uint8_t hdr[11];
                uint32_t pts;
                uint8_t pb[4];
                memcpy(hdr, tag, 11);
                hdr[1] = (uint8_t)(newlen >> 16);
                hdr[2] = (uint8_t)(newlen >> 8);
                hdr[3] = (uint8_t)newlen;
                fwrite(hdr, 1, 11, out);
                fwrite(newbody, 1, newlen, out);
                pts = (uint32_t)newlen + 11u;
                pb[0] = (uint8_t)(pts >> 24); pb[1] = (uint8_t)(pts >> 16);
                pb[2] = (uint8_t)(pts >> 8);  pb[3] = (uint8_t)pts;
                fwrite(pb, 1, 4, out);
            }
            free(newbody);
            pos += 11 + body_len + 4;
            (void)ts;
            continue;
        }

        /* any other tag: copy verbatim */
        fwrite(tag, 1, 11 + body_len + 4, out);
        pos += 11 + body_len + 4;
    }

    free(flv);
    fclose(out);
    return 0;
}

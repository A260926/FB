/********************************************************************
 * tests/rehuff_cases.c
 *
 * Registered TASK cases for the direct Theora Huffman-codebook
 * rewriter (include/theora/rehuff.h + lib/rehuff.c).
 *
 * The three groups are:
 *   codebooks - target table validation, setup header generation,
 *               distinct / varied complete codebooks;
 *   tokens    - byte-identical same-table rewriting, a hand-planned
 *               independent block/token plan, failure handling and
 *               retry, empty and coded-fragment-free packets;
 *   pictures  - full continuous I/P clips in 4:2:0/4:2:2/4:4:4 with
 *               pixel/granule comparison before and after rewriting
 *               with two genuinely different codebooks, plus the
 *               naive "swap setup only, copy packets" counterexample.
 *
 * This file is compiled together with task_support/driver.c and never
 * defines main().
 ********************************************************************/

#define _POSIX_C_SOURCE 200809L

#include "task_support/check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>

#include <ogg/ogg.h>
#include "theora/rehuff.h"
#include "theora/theoraenc.h"
#include "theora/theoradec.h"
#include "huffenc.h"
#include "huffman.h"



/*--------------------------------------------------------------------*/
/* Codebook generation: complete prefix trees with 32 symbols each.   */
/* The split-tree construction starts from two depth-1 leaves and      */
/* performs 30 deterministic splits, so every table is a full binary   */
/* tree with Kraft sum 1 and code lengths in [1,31].  Canonical code   */
/* assignment matches the th_huff_code convention (pattern bit n-1    */
/* is the first transmitted bit).                                      */
/*--------------------------------------------------------------------*/
static void gen_book(th_huff_code b[TH_NHUFFMAN_TABLES][TH_NDCT_TOKENS],
                     unsigned seed, int deep) {
  unsigned r = seed * 2654435761u + 1u;
  int t, i;
  for (t = 0; t < TH_NHUFFMAN_TABLES; t++) {
    int depth[TH_NDCT_TOKENS], ord[TH_NDCT_TOKENS], n = 2;
    depth[0] = 1; depth[1] = 1;
    r = r * 1103515245u + 12345u;
    for (i = 0; i < 30; i++) {
      int pick = (int)(r % (unsigned)n);
      r = r * 1103515245u + 12345u;
      if (deep && (r % 3)) {
        int mx = 0, k;
        for (k = 0; k < n; k++) if (depth[k] > mx) mx = depth[k];
        for (k = 0; k < n; k++) if (depth[k] == mx) { pick = k; break; }
      }
      depth[pick]++;
      depth[n] = depth[pick];
      n++;
    }
    for (i = 0; i < TH_NDCT_TOKENS; i++) ord[i] = i;
    for (i = 0; i < TH_NDCT_TOKENS - 1; i++)
      for (int j = i + 1; j < TH_NDCT_TOKENS; j++)
        if (depth[ord[j]] < depth[ord[i]] ||
            (depth[ord[j]] == depth[ord[i]] && ord[j] < ord[i])) {
          int tmp = ord[i]; ord[i] = ord[j]; ord[j] = tmp;
        }
    {
      unsigned code = 0;
      int prev = depth[ord[0]];
      for (i = 0; i < TH_NDCT_TOKENS; i++) {
        int sym = ord[i], len = depth[sym];
        if (i > 0) code = (code + 1) << (len - prev);
        b[t][sym].pattern = (ogg_uint32_t)code;
        b[t][sym].nbits = len;
        prev = len;
      }
    }
  }
}

static int books_differ(const th_huff_code a[80][32],
                        const th_huff_code b[80][32]) {
  return memcmp(a, b, sizeof(th_huff_code) * 80 * 32) != 0;
}



/*--------------------------------------------------------------------*/
/* Clip capture and decoded-frame storage.                             */
/*--------------------------------------------------------------------*/
typedef struct {
  unsigned char *data;
  size_t         bytes;
  ogg_packet     meta;   /*metadata with packet pointer == data*/
} re_pkt;

typedef struct {
  unsigned char  *hdr[3];
  size_t          hdr_len[3];
  ogg_packet      hdr_meta[3];
  re_pkt         *pkts;
  int             npkts, pcap;
  th_info         info;
  th_comment      comment;
  th_info         dinfo;
  th_comment      dcomment;
  th_setup_info  *setup;
  int             W, H, pf, nframes;
} Clip;

static void clip_free(Clip *c) {
  int i;
  if (!c) return;
  for (i = 0; i < 3; i++) free(c->hdr[i]);
  for (i = 0; i < c->npkts; i++) free(c->pkts[i].data);
  free(c->pkts);
  if (c->setup) th_setup_free(c->setup);
  th_info_clear(&c->info);
  th_comment_clear(&c->comment);
  th_info_clear(&c->dinfo);
  th_comment_clear(&c->dcomment);
  memset(c, 0, sizeof(*c));
}

static int pkt_push(Clip *c, const ogg_packet *p) {
  unsigned char *buf;
  re_pkt *rp;
  if (c->npkts == c->pcap) {
    int nc = c->pcap ? c->pcap * 2 : 32;
    re_pkt *np = (re_pkt *)realloc(c->pkts, (size_t)nc * sizeof(*np));
    if (!np) return -1;
    c->pkts = np; c->pcap = nc;
  }
  buf = (unsigned char *)malloc(p->bytes > 0 ? (size_t)p->bytes : 1);
  if (!buf) return -1;
  if (p->bytes > 0) memcpy(buf, p->packet, (size_t)p->bytes);
  rp = &c->pkts[c->npkts++];
  rp->data = buf; rp->bytes = (size_t)p->bytes; rp->meta = *p;
  rp->meta.packet = buf;
  return 0;
}

/*Encodes a deterministic moving clip with the stock VP3.1 tables.*/
static int clip_encode(Clip *c, int W, int H, int pf, int quality,
                       int bitrate, int nframes, int shift, unsigned seed) {
  th_enc_ctx *enc;
  ogg_packet p;
  int nh = 0, f, i;
  unsigned char *y = (unsigned char *)malloc((size_t)W * H);
  /*Chroma dimensions: 4:2:0 halves both; 4:2:2 halves width only;
    4:4:4 keeps full resolution.*/
  int cw, ch;
  if (pf == TH_PF_420)      { cw = W / 2; ch = H / 2; }
  else if (pf == TH_PF_422) { cw = W / 2; ch = H; }
  else                      { cw = W;     ch = H; }
  unsigned char *cb = (unsigned char *)malloc((size_t)cw * ch);
  unsigned char *cr = (unsigned char *)malloc((size_t)cw * ch);
  th_ycbcr_buffer in;
  if (!y || !cb || !cr) goto fail;

  memset(c, 0, sizeof(*c));
  c->W = W; c->H = H; c->pf = pf; c->nframes = nframes;
  th_info_init(&c->info);
  th_comment_init(&c->comment);
  th_info_init(&c->dinfo);
  th_comment_init(&c->dcomment);
  c->info.frame_width = c->info.pic_width = W;
  c->info.frame_height = c->info.pic_height = H;
  c->info.fps_numerator = 25; c->info.fps_denominator = 1;
  c->info.aspect_numerator = 1; c->info.aspect_denominator = 1;
  c->info.pixel_fmt = (th_pixel_fmt)pf;
  c->info.quality = quality;
  c->info.target_bitrate = bitrate;
  c->info.keyframe_granule_shift = shift;
  enc = th_encode_alloc(&c->info);
  if (!enc) goto fail;

  while (th_encode_flushheader(enc, &c->comment, &p) > 0) {
    unsigned char *hb = (unsigned char *)malloc((size_t)p.bytes);
    if (!hb) { th_encode_free(enc); goto fail; }
    memcpy(hb, p.packet, (size_t)p.bytes);
    c->hdr[nh] = hb; c->hdr_len[nh] = (size_t)p.bytes;
    c->hdr_meta[nh] = p; c->hdr_meta[nh].packet = hb;
    if (th_decode_headerin(&c->dinfo, &c->dcomment, &c->setup, &p) < 0) {
      th_encode_free(enc); goto fail;
    }
    nh++;
    if (nh == 3) break;
  }
  if (nh != 3 || !c->setup) { th_encode_free(enc); goto fail; }

  in[0] = (th_img_plane){ W, H, W, y };
  in[1] = (th_img_plane){ cw, ch, cw, cb };
  in[2] = (th_img_plane){ cw, ch, cw, cr };

  for (f = 0; f < nframes; f++) {
    unsigned rs = seed + (unsigned)f * 7919u;
    for (i = 0; i < W * H; i++) {
      int bx = i % W, by = i / W;
      int v = 40 + ((bx / 8) + (by / 8)) * 9;
      v += ((bx + f * 3 + (int)(rs % 13)) % 19) * 2;
      v += ((by + f * 5) % 11);
      y[i] = (unsigned char)(v > 255 ? 255 : v);
    }
    for (i = 0; i < cw * ch; i++) {
      int cx = i % cw, cy = i / cw;
      cb[i] = (unsigned char)(90 + f * 3 + (cx + cy + f) % 23);
      cr[i] = (unsigned char)(160 - f * 2 + (cx * 2 + cy + f) % 19);
    }
    if (th_encode_ycbcr_in(enc, in) != 0) { th_encode_free(enc); goto fail; }
    for (;;) {
      int r = th_encode_packetout(enc, f == nframes - 1, &p);
      if (r <= 0) break;
      if (pkt_push(c, &p) != 0) { th_encode_free(enc); goto fail; }
    }
  }
  th_encode_free(enc);
  free(y); free(cb); free(cr);
  return 0;
fail:
  free(y); free(cb); free(cr);
  clip_free(c);
  return -1;
}

typedef struct {
  unsigned char **plane;   /*3 top-down planes*/
  size_t         psize[3];
  size_t         total;
  ogg_int64_t    *gran;
  int             n;
} Frames;

static void frames_free(Frames *f) {
  int i;
  if (!f) return;
  for (i = 0; i < 3; i++) free(f->plane[i]);
  free(f->plane); free(f->gran);
  memset(f, 0, sizeof(*f));
}

/*Full per-frame capture used by the picture comparisons.*/
static int decode_frames(const Clip *c, const unsigned char *setup_bytes,
                         size_t setup_len, const re_pkt *pkts, int npkts,
                         Frames *out) {
  th_info di; th_comment dc; th_setup_info *su = NULL;
  th_dec_ctx *d;
  int pp = 0, i, pl;
  memset(out, 0, sizeof(*out));
  th_info_init(&di); th_comment_init(&dc);
  {
    ogg_packet p = c->hdr_meta[0]; p.packet = c->hdr[0]; p.bytes = (long)c->hdr_len[0];
    if (th_decode_headerin(&di, &dc, &su, &p) < 0) return -1;
    p = c->hdr_meta[1]; p.packet = c->hdr[1]; p.bytes = (long)c->hdr_len[1];
    if (th_decode_headerin(&di, &dc, &su, &p) < 0) return -1;
    p.packet = (unsigned char *)setup_bytes; p.bytes = (long)setup_len;
    p.b_o_s = 0; p.e_o_s = 0; p.granulepos = 0; p.packetno = 2;
    if (th_decode_headerin(&di, &dc, &su, &p) < 0) return -1;
  }
  d = th_decode_alloc(&di, su);
  th_setup_free(su);
  th_info_clear(&di); th_comment_clear(&dc);
  if (!d) return -1;
  th_decode_ctl(d, TH_DECCTL_SET_PPLEVEL, &pp, sizeof(pp));

  out->plane = (unsigned char **)calloc(3 * (size_t)(npkts + 1), sizeof(unsigned char *));
  out->gran = (ogg_int64_t *)calloc((size_t)(npkts + 1), sizeof(ogg_int64_t));
  if (!out->plane || !out->gran) { th_decode_free(d); frames_free(out); return -1; }

  for (i = 0; i < npkts; i++) {
    ogg_packet p = pkts[i].meta;
    th_ycbcr_buffer img;
    ogg_int64_t g = 0;
    int r = th_decode_packetin(d, &p, &g);
    if (r < 0) { th_decode_free(d); frames_free(out); return -1; }
    if (th_decode_ycbcr_out(d, img) != 0) { th_decode_free(d); frames_free(out); return -1; }
    out->gran[i] = g;
    for (pl = 0; pl < 3; pl++) {
      size_t sz = (size_t)img[pl].width * (size_t)img[pl].height;
      unsigned char *buf = (unsigned char *)malloc(sz ? sz : 1);
      int row;
      if (!buf) { th_decode_free(d); frames_free(out); return -1; }
      for (row = 0; row < img[pl].height; row++)
        memcpy(buf + (size_t)row * img[pl].width,
               img[pl].data + (ptrdiff_t)row * img[pl].stride,
               (size_t)img[pl].width);
      out->plane[(size_t)i * 3 + pl] = buf;
      out->psize[pl] = sz;
      out->total += sz;
    }
    out->n = i + 1;
  }
  th_decode_free(d);
  return 0;
}

static int frames_equal(const Frames *a, const Frames *b) {
  int i, pl;
  if (a->n != b->n) return 0;
  for (i = 0; i < a->n; i++) {
    if (a->gran[i] != b->gran[i]) return 0;
    for (pl = 0; pl < 3; pl++) {
      size_t sz = a->psize[pl];
      if (b->psize[pl] != sz) return 0;
      if (memcmp(a->plane[(size_t)i * 3 + pl],
                 b->plane[(size_t)i * 3 + pl], sz) != 0)
        return 0;
    }
  }
  return 1;
}

/*Rewrites every clip packet with the given book, copying outputs into
  caller-owned re_pkt storage and returning the new setup bytes.*/
static int rewrite_clip(const Clip *c, const th_huff_code book[80][32],
                        unsigned char **setup_out, size_t *setup_len,
                        re_pkt *out, int *nout, int *changed) {
  th_rehuff_ctx *cx = th_rehuff_alloc(&c->dinfo, c->setup, book);
  ogg_packet sp;
  int i;
  *nout = 0; *changed = 0; *setup_out = NULL; *setup_len = 0;
  if (!cx) return -1;
  if (th_rehuff_headerout(cx, &sp) != 0) { th_rehuff_free(cx); return -1; }
  *setup_len = (size_t)sp.bytes;
  *setup_out = (unsigned char *)malloc(*setup_len);
  if (!*setup_out) { th_rehuff_free(cx); return -1; }
  memcpy(*setup_out, sp.packet, *setup_len);
  for (i = 0; i < c->npkts; i++) {
    ogg_packet in = c->pkts[i].meta, op;
    unsigned char *buf;
    int rc = th_rehuff_packetin(cx, &in, &op);
    if (rc != 0) { th_rehuff_free(cx); return rc; }
    buf = (unsigned char *)malloc(op.bytes > 0 ? (size_t)op.bytes : 1);
    if (!buf) { th_rehuff_free(cx); return -1; }
    if (op.bytes > 0) memcpy(buf, op.packet, (size_t)op.bytes);
    out[i].data = buf; out[i].bytes = (size_t)op.bytes;
    out[i].meta = op; out[i].meta.packet = buf;
    if (op.bytes != c->pkts[i].bytes ||
        memcmp(buf, c->pkts[i].data, c->pkts[i].bytes) != 0)
      (*changed)++;
    (*nout)++;
  }
  th_rehuff_free(cx);
  return 0;
}

static void re_pkts_free(re_pkt *p, int n) {
  int i;
  for (i = 0; i < n; i++) free(p[i].data);
}



/*--------------------------------------------------------------------*/
/* Small MSB-first writer and super-block run packer for the hand-built*/
/* empty-coded-fragment drop packet.                                   */
/*--------------------------------------------------------------------*/
typedef struct { unsigned char *buf; size_t len, cap; unsigned cur; int bits; } bw;
static void bw_init(bw *w) { memset(w, 0, sizeof(*w)); }
static int bw_put(bw *w, unsigned v, int n) {
  int i;
  for (i = n - 1; i >= 0; i--) {
    if (w->bits == 0) {
      if (w->len + 1 > w->cap) {
        size_t nc = w->cap ? w->cap * 2 : 256;
        unsigned char *nb = (unsigned char *)realloc(w->buf, nc);
        if (!nb) return -1;
        w->buf = nb; w->cap = nc;
      }
      w->cur = 0;
    }
    w->cur = (unsigned char)((w->cur << 1) | ((v >> i) & 1u));
    if (++w->bits == 8) { w->buf[w->len++] = w->cur; w->bits = 0; w->cur = 0; }
  }
  return 0;
}
static size_t bw_bytes(bw *w) {
  if (w->bits) { w->cur = (unsigned char)(w->cur << (8 - w->bits)); w->buf[w->len++] = w->cur; w->bits = 0; }
  return w->len;
}
static void bw_free(bw *w) { free(w->buf); memset(w, 0, sizeof(*w)); }

static const unsigned SB_RUN_VAL_MIN[8] = {1,2,4,6,10,18,34,4130};
static const unsigned SB_RUN_PREFIX[7] = {0,4,0xC,0x38,0xF0,0x3E0,0x3F000};
static const unsigned char SB_RUN_NBITS[7] = {1,3,4,6,8,10,18};
static int bw_sb_run(bw *w, int count) {
  int i = 0;
  if (count >= 4129) return -1; /*not needed for the tiny geometries*/
  while (count >= (int)SB_RUN_VAL_MIN[i + 1]) i++;
  return bw_put(w, SB_RUN_PREFIX[i] + (unsigned)(count - SB_RUN_VAL_MIN[i]),
                SB_RUN_NBITS[i]);
}

/*Builds a non-empty inter packet whose coded flags mark every super
  block as uncoded (the VP3-compatible drop-frame form), followed by
  the mode/MV scheme bits and the four table-selection nibbles.*/
static int build_drop_packet(const Clip *c, unsigned char **out, size_t *out_len) {
  bw w; bw_init(&w);
  int W = c->W, H = c->H, pf = c->pf;
  int yhf = W >> 3, yvf = H >> 3;
  int hdec = !(pf & 1), vdec = !(pf & 2);
  int chf = (yhf + hdec) >> hdec, cvf = (yvf + vdec) >> vdec;
  unsigned ysbs = (unsigned)(((yhf + 3) >> 2) * ((yvf + 3) >> 2));
  unsigned csbs = (unsigned)(((chf + 3) >> 2) * ((cvf + 3) >> 2));
  unsigned nsbs = ysbs + 2 * csbs;
  if (bw_put(&w, 0, 1)) goto fail;       /*data packet*/
  if (bw_put(&w, 1, 1)) goto fail;       /*inter frame*/
  if (bw_put(&w, c->info.quality & 63, 6)) goto fail; /*single qi*/
  if (bw_put(&w, 0, 1)) goto fail;       /*nqis = 1*/
  if (bw_put(&w, 0, 1)) goto fail;       /*partial-flag initial value*/
  if (bw_sb_run(&w, (int)nsbs)) goto fail;
  if (bw_put(&w, 0, 1)) goto fail;       /*fully-flag initial value*/
  if (bw_sb_run(&w, (int)nsbs)) goto fail;
  if (bw_put(&w, 7, 3)) goto fail;       /*mode scheme 7 (raw 3 bits)*/
  if (bw_put(&w, 1, 1)) goto fail;        /*MV scheme: CLC trees*/
  if (bw_put(&w, 0, 4) || bw_put(&w, 0, 4) ||
      bw_put(&w, 0, 4) || bw_put(&w, 0, 4)) goto fail;
  *out_len = bw_bytes(&w);
  *out = w.buf;
  return 0;
fail:
  bw_free(&w);
  return -1;
}



/*--------------------------------------------------------------------*/
/* CASE: codebooks group                                              */
/*--------------------------------------------------------------------*/
static int case_codebook_validation(void) {
  static th_huff_code good[80][32];
  th_rehuff_ctx *cx;
  Clip c;
  gen_book(good, 11, 1);
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 4, 6, 1) == 0);

  TASK_CHECK(th_rehuff_alloc(NULL, c.setup, good) == NULL);
  TASK_CHECK(th_rehuff_alloc(&c.dinfo, NULL, good) == NULL);
  TASK_CHECK(th_rehuff_alloc(&c.dinfo, c.setup, NULL) == NULL);
  th_rehuff_free(NULL);

  {
    th_huff_code bad0[80][32];
    memcpy(bad0, good, sizeof(bad0));
    bad0[3][7].nbits = 0;
    TASK_CHECK(th_rehuff_alloc(&c.dinfo, c.setup, bad0) == NULL);
  }
  {
    th_huff_code badlen[80][32];
    memcpy(badlen, good, sizeof(badlen));
    badlen[9][20].nbits = 33;
    TASK_CHECK(th_rehuff_alloc(&c.dinfo, c.setup, badlen) == NULL);
  }
  {
    th_huff_code baddup[80][32];
    memcpy(baddup, good, sizeof(baddup));
    baddup[5][1].pattern = baddup[5][0].pattern;
    baddup[5][1].nbits = baddup[5][0].nbits;
    TASK_CHECK(th_rehuff_alloc(&c.dinfo, c.setup, baddup) == NULL);
  }
  cx = th_rehuff_alloc(&c.dinfo, c.setup, good);
  TASK_CHECK(cx != NULL);
  th_rehuff_free(cx);
  clip_free(&c);
  return 0;
}

static int case_codebook_header_generation(void) {
  static th_huff_code bookA[80][32], bookB[80][32];
  Clip c;
  th_rehuff_ctx *cx;
  ogg_packet sp;
  unsigned char *copy;
  th_setup_info *su = NULL;
  gen_book(bookA, 0x1234, 1);
  gen_book(bookB, 0xABCD, 0);
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 4, 6, 2) == 0);

  /*The stock tables reproduce the encoder setup packet byte-for-byte.*/
  cx = th_rehuff_alloc(&c.dinfo, c.setup, TH_VP31_HUFF_CODES);
  TASK_CHECK(cx != NULL);
  TASK_CHECK(th_rehuff_headerout(cx, &sp) == 0);
  TASK_CHECK(sp.bytes == (long)c.hdr_len[2]);
  TASK_CHECK(memcmp(sp.packet, c.hdr[2], c.hdr_len[2]) == 0);
  TASK_CHECK(sp.packet[0] == 0x82 && memcmp(sp.packet + 1, "theora", 6) == 0);
  th_rehuff_free(cx);

  /*Each generated book yields a setup packet the normal decoder accepts.
    The clip's dinfo/dcomment already hold the parsed info/comment
    headers, so only the replacement setup needs to be header-parsed.*/
  {
    const th_huff_code (*books[2])[32] = { bookA, bookB };
    int b;
    for (b = 0; b < 2; b++) {
      su = NULL;
      cx = th_rehuff_alloc(&c.dinfo, c.setup, books[b]);
      TASK_CHECK(cx != NULL);
      TASK_CHECK(th_rehuff_headerout(cx, &sp) == 0);
      copy = (unsigned char *)malloc((size_t)sp.bytes);
      TASK_CHECK(copy != NULL);
      memcpy(copy, sp.packet, (size_t)sp.bytes);
      {
        ogg_packet hp; memset(&hp, 0, sizeof(hp));
        hp.packet = copy; hp.bytes = sp.bytes;
        TASK_CHECK(th_decode_headerin(&c.dinfo, &c.dcomment, &su, &hp) == 1);
        TASK_CHECK(th_decode_alloc(&c.dinfo, su) != NULL);
        th_setup_free(su);
      }
      free(copy);
      th_rehuff_free(cx);
    }
  }
  clip_free(&c);
  return 0;
}

static int case_codebook_distinct_variety(void) {
  static th_huff_code bookA[80][32], bookB[80][32];
  int t, sym, maxlen = 0, minlen = 99, maxA = 0;
  gen_book(bookA, 0x5555, 1);
  gen_book(bookB, 0xAAAA, 0);
  TASK_CHECK(books_differ(bookA, bookB));
  TASK_CHECK(books_differ(bookA, TH_VP31_HUFF_CODES));
  TASK_CHECK(books_differ(bookB, TH_VP31_HUFF_CODES));
  for (t = 0; t < 80; t++) for (sym = 0; sym < 32; sym++) {
    int n = bookA[t][sym].nbits;
    TASK_CHECK(n >= 1 && n <= 32);
    if (n > maxA) maxA = n;
    if (n > maxlen) maxlen = n;
    if (n < minlen) minlen = n;
  }
  /*The deep-biased generator produces genuinely long codewords while
    every table still has short ones.*/
  TASK_CHECK(maxA >= 12);
  TASK_CHECK(minlen <= 4);
  TASK_CHECK(maxlen >= 12);
  return 0;
}



/*--------------------------------------------------------------------*/
/* CASE: tokens group                                                  */
/*--------------------------------------------------------------------*/
static int case_same_table_byte_identity(void) {
  Clip c;
  th_rehuff_ctx *cx;
  ogg_packet out;
  int i;
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 10, 6, 3) == 0);
  cx = th_rehuff_alloc(&c.dinfo, c.setup, TH_VP31_HUFF_CODES);
  TASK_CHECK(cx != NULL);
  for (i = 0; i < c.npkts; i++) {
    ogg_packet in = c.pkts[i].meta;
    TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
    TASK_CHECK(out.bytes == c.pkts[i].bytes);
    TASK_CHECK(memcmp(out.packet, c.pkts[i].data, (size_t)out.bytes) == 0);
    TASK_CHECK(out.b_o_s == in.b_o_s);
    TASK_CHECK(out.e_o_s == in.e_o_s);
    TASK_CHECK(out.granulepos == in.granulepos);
    TASK_CHECK(out.packetno == in.packetno);
  }
  th_rehuff_free(cx);
  clip_free(&c);
  return 0;
}

/*Hand-planned 16x16 4:2:0 keyframe built from an independent block
  plan (not from the encoder's token choices).  The plan deliberately
  sequences a ZRL zero run followed by ONE, an EOB3 whose run crosses
  from the luma plane into Cb, a 12-bit REPEAT_RUN3 EOB at the
  zzi=5 group boundary (crossing coefficient groups), and extra-bit
  tokens.  The real decoder must accept the packet and the rewritten
  stream must reconstruct identical pixels.*/
static int case_directed_block_plan(void) {
  static th_huff_code bookA[80][32];
  Clip enc;
  bw w;
  unsigned char *pkt = NULL; size_t plen = 0;
  th_rehuff_ctx *cx;
  ogg_packet sp, in, out;
  unsigned char *setup_copy = NULL, *hdr_info = NULL, *hdr_comm = NULL;
  size_t hdr_info_len = 0, hdr_comm_len = 0;
  th_info di; th_comment dc; th_setup_info *su = NULL;
  Frames ref = {0}, rew = {0};
  re_pkt rp[1];
  int group_eob = 0, rc;

  gen_book(bookA, 0x7777, 1);
  TASK_CHECK(clip_encode(&enc, 16, 16, TH_PF_420, 32, 0, 1, 6, 4) == 0);
  /*Keep the info/comment packets for the rewritten decoder.*/
  hdr_info = (unsigned char *)malloc(enc.hdr_len[0]); memcpy(hdr_info, enc.hdr[0], enc.hdr_len[0]); hdr_info_len = enc.hdr_len[0];
  hdr_comm = (unsigned char *)malloc(enc.hdr_len[1]); memcpy(hdr_comm, enc.hdr[1], enc.hdr_len[1]); hdr_comm_len = enc.hdr_len[1];
  (void)hdr_info_len; (void)hdr_comm_len;

  bw_init(&w);
  TASK_CHECK(bw_put(&w, 0, 1) == 0);          /*data packet*/
  TASK_CHECK(bw_put(&w, 0, 1) == 0);          /*intra*/
  TASK_CHECK(bw_put(&w, 32, 6) == 0);         /*single qi*/
  TASK_CHECK(bw_put(&w, 0, 1) == 0);          /*nqis=1*/
  TASK_CHECK(bw_put(&w, 0, 3) == 0);          /*reserved*/
  TASK_CHECK(bw_put(&w, 0, 4) == 0);          /*DC Y table 0*/
  TASK_CHECK(bw_put(&w, 0, 4) == 0);          /*DC C table 0*/

  {
    const int N[3] = {4, 1, 1};
    ptrdiff_t ntok[3][64];
    ptrdiff_t eobs = 0, fragii = 0;
    int pl, z;
    for (pl = 0; pl < 3; pl++) for (z = 0; z < 64; z++) ntok[pl][z] = N[pl];
    for (pl = 0; pl < 3; pl++) {
      ptrdiff_t rcnt[64]; memset(rcnt, 0, sizeof(rcnt));
      ptrdiff_t ncoded = fragii + N[pl], eob_count = 0, eobi;
      int slot = 0;
      eobi = eobs;
      if (ncoded - fragii < eobi) eobi = ncoded - fragii;
      eob_count = eobi; eobs -= eobi; fragii += eobi;
      while (fragii < ncoded) {
        int ext = 0, ebr = 0, eo, skip;
        if (pl == 0) {
          if (slot == 0) { ext = 8; ebr = 2; }       /*ZRL run of 2*/
          else if (slot == 1) { ext = 9; }           /*ONE after zero run*/
          else if (slot == 2) { ext = 2; }          /*EOB3 crosses plane*/
        }
        slot++;
        TASK_CHECK(bw_put(&w, TH_VP31_HUFF_CODES[0][ext].pattern,
                          TH_VP31_HUFF_CODES[0][ext].nbits) == 0);
        { int E = OC_DCT_TOKEN_EXTRA_BITS[ext]; if (E) TASK_CHECK(bw_put(&w, (unsigned)ebr, E) == 0); }
        /*effect model for the neb=0 planned tokens*/
        eo = 0; skip = 0;
        if (ext == 0) eo = 1; else if (ext == 1) eo = 2; else if (ext == 2) eo = 3;
        else if (ext == 8) skip = ebr; else if (ext == 9) { }
        eobs = eo;
        if (eobs) {
          eobi = eobs < ncoded - fragii ? eobs : ncoded - fragii;
          eob_count += eobi; eobs -= eobi; fragii += eobi;
        } else { rcnt[skip]++; fragii++; }
      }
      rcnt[63] += eob_count;
      for (int r = 63; r-- > 0; ) rcnt[r] += rcnt[r + 1];
      for (int r = 64; r-- > 0; ) ntok[pl][r] -= rcnt[r];
    }
    TASK_CHECK(bw_put(&w, 0, 4) == 0);          /*AC Y base 0*/
    TASK_CHECK(bw_put(&w, 0, 4) == 0);          /*AC C base 0*/
    {
      int zzi = 1, hgi;
      static const unsigned char LM[5] = {1, 6, 15, 28, 64};
      for (hgi = 1; hgi < 5; hgi++) {
        int hy = 16 * hgi, hc = 16 * hgi;
        for (; zzi < LM[hgi]; zzi++) {
          for (pl = 0; pl < 3; pl++) {
            ptrdiff_t rcnt[64]; memset(rcnt, 0, sizeof(rcnt));
            ptrdiff_t Nl = ntok[pl][zzi], nt = 0, eo_count = 0;
            while (nt + eobs < Nl) {
              int ext = 9, ebr = 0, eo, skip;
              nt += eobs; eo_count += eobs;
              if (!group_eob && zzi == 5 && pl == 0 && nt == 0) {
                ext = 6; ebr = 300; group_eob = 1;  /*cross group boundary*/
              }
              TASK_CHECK(bw_put(&w,
                  TH_VP31_HUFF_CODES[pl == 0 ? hy : hc][ext].pattern,
                  TH_VP31_HUFF_CODES[pl == 0 ? hy : hc][ext].nbits) == 0);
              { int E = OC_DCT_TOKEN_EXTRA_BITS[ext]; if (E) TASK_CHECK(bw_put(&w, (unsigned)ebr, E) == 0); }
              eo = 0; skip = 0;
              if (ext == 6) eo = ebr;
              eobs = eo;
              if (eobs == 0) { rcnt[skip]++; nt++; }
            }
            eo_count += Nl - nt; eobs -= Nl - nt;
            rcnt[63] += eo_count;
            for (int r = 63; r-- > 0; ) rcnt[r] += rcnt[r + 1];
            for (int r = 64 - zzi; r-- > 0; ) ntok[pl][zzi + r] -= rcnt[r];
          }
        }
      }
    }
  }
  plen = bw_bytes(&w);
  pkt = w.buf; w.buf = NULL;
  TASK_CHECK(group_eob == 1);
  TASK_CHECK(plen > 0 && plen <= 64);

  /*The hand-planned packet must be a valid Theora frame.*/
  {
    re_pkt dp; memset(&dp, 0, sizeof(dp));
    dp.data = pkt; dp.bytes = plen;
    dp.meta.packet = pkt; dp.meta.bytes = (long)plen;
    TASK_CHECK(decode_frames(&enc, enc.hdr[2], enc.hdr_len[2], &dp, 1, &ref) == 0);
    TASK_CHECK(ref.n == 1 && ref.total == 16 * 16 * 3 / 2);
  }

  /*Rewrite with the deep/long target book and compare decoded pixels.*/
  cx = th_rehuff_alloc(&enc.dinfo, enc.setup, bookA);
  TASK_CHECK(cx != NULL);
  TASK_CHECK(th_rehuff_headerout(cx, &sp) == 0);
  setup_copy = (unsigned char *)malloc((size_t)sp.bytes);
  TASK_CHECK(setup_copy != NULL);
  memcpy(setup_copy, sp.packet, (size_t)sp.bytes);
  memset(&in, 0, sizeof(in)); in.packet = pkt; in.bytes = (long)plen;
  TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
  rp[0].data = (unsigned char *)malloc((size_t)out.bytes ? (size_t)out.bytes : 1);
  TASK_CHECK(rp[0].data != NULL);
  if (out.bytes > 0) memcpy(rp[0].data, out.packet, (size_t)out.bytes);
  rp[0].bytes = (size_t)out.bytes; rp[0].meta = out; rp[0].meta.packet = rp[0].data;
  TASK_CHECK(decode_frames(&enc, setup_copy, (size_t)sp.bytes, rp, 1, &rew) == 0);
  TASK_CHECK(frames_equal(&ref, &rew));
  TASK_CHECK(out.bytes != (long)plen || memcmp(out.packet, pkt, plen) != 0);
  th_rehuff_free(cx);

  /*Same target as source: the hand plan rewrites byte-for-byte.*/
  cx = th_rehuff_alloc(&enc.dinfo, enc.setup, TH_VP31_HUFF_CODES);
  TASK_CHECK(cx != NULL);
  TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
  TASK_CHECK(out.bytes == (long)plen);
  TASK_CHECK(memcmp(out.packet, pkt, plen) == 0);
  th_rehuff_free(cx);

  free(rp[0].data); free(setup_copy); free(hdr_info); free(hdr_comm);
  frames_free(&ref); frames_free(&rew);
  bw_free(&w);
  clip_free(&enc);
  return 0;
}

static int case_failure_retry(void) {
  Clip c;
  static th_huff_code bookA[80][32];
  th_rehuff_ctx *cx;
  ogg_packet good, out, guard;
  unsigned char *keep0;
  size_t keep0_len;
  int i;
  gen_book(bookA, 0x2222, 1);
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 6, 6, 5) == 0);
  cx = th_rehuff_alloc(&c.dinfo, c.setup, bookA);
  TASK_CHECK(cx != NULL);

  /*A successful first output whose buffer we keep.*/
  good = c.pkts[0].meta;
  TASK_CHECK(th_rehuff_packetin(cx, &good, &out) == 0);
  keep0_len = (size_t)out.bytes;
  keep0 = (unsigned char *)malloc(keep0_len ? keep0_len : 1);
  TASK_CHECK(keep0 != NULL);
  memcpy(keep0, out.packet, keep0_len);
  {
    const unsigned char *prev_ptr = out.packet;
    /*NULL arguments -> TH_EFAULT.*/
    TASK_CHECK(th_rehuff_packetin(NULL, &good, &out) == TH_EFAULT);
    TASK_CHECK(th_rehuff_packetin(cx, NULL, &out) == TH_EFAULT);
    TASK_CHECK(th_rehuff_packetin(cx, &good, NULL) == TH_EFAULT);
    TASK_CHECK(th_rehuff_headerout(NULL, &out) == TH_EFAULT);
    TASK_CHECK(th_rehuff_headerout(cx, NULL) == TH_EFAULT);

    /*Malformed packets -> TH_EBADPACKET and the output struct untouched.*/
    memset(&guard, 0x5A, sizeof(guard));
    out = guard;
    {
      ogg_packet bad = c.hdr_meta[2]; /*a setup header packet: first bit set*/
      TASK_CHECK(th_rehuff_packetin(cx, &bad, &out) == TH_EBADPACKET);
      TASK_CHECK(memcmp(&out, &guard, sizeof(out)) == 0);
    }
    {
      ogg_packet trunc = c.pkts[0].meta;
      trunc.bytes = 4;
      TASK_CHECK(th_rehuff_packetin(cx, &trunc, &out) == TH_EBADPACKET);
      TASK_CHECK(memcmp(&out, &guard, sizeof(out)) == 0);
    }
    {
      ogg_packet half = c.pkts[1].meta;
      half.bytes = c.pkts[1].bytes / 2;
      TASK_CHECK(th_rehuff_packetin(cx, &half, &out) == TH_EBADPACKET);
      TASK_CHECK(memcmp(&out, &guard, sizeof(out)) == 0);
    }
    {
      unsigned char garbage[24];
      ogg_packet g;
      memset(garbage, 0, sizeof(garbage));
      memset(&g, 0, sizeof(g));
      g.packet = garbage; g.bytes = sizeof(garbage);
      TASK_CHECK(th_rehuff_packetin(cx, &g, &out) == TH_EBADPACKET);
      TASK_CHECK(memcmp(&out, &guard, sizeof(out)) == 0);
    }

    /*The previous successful result's context-owned memory was not
      invalidated by the failed calls.*/
    TASK_CHECK(memcmp(prev_ptr, keep0, keep0_len) == 0);
  }

  /*The context still processes a later legal packet.*/
  for (i = 1; i < c.npkts; i++) {
    ogg_packet in = c.pkts[i].meta;
    int rc = th_rehuff_packetin(cx, &in, &out);
    TASK_CHECK(rc == 0);
    if (rc == 0) break;
  }
  TASK_CHECK(i < c.npkts);
  free(keep0);
  th_rehuff_free(cx);
  clip_free(&c);
  return 0;
}

static int case_special_packets(void) {
  Clip c;
  static th_huff_code bookA[80][32];
  th_rehuff_ctx *cx;
  ogg_packet in, out;
  unsigned char *drop = NULL; size_t drop_len = 0;
  th_dec_ctx *d;
  int pp = 0;
  gen_book(bookA, 0x3333, 0);
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 4, 6, 6) == 0);
  cx = th_rehuff_alloc(&c.dinfo, c.setup, bookA);
  TASK_CHECK(cx != NULL);

  /*Empty repeat/drop packet.*/
  memset(&in, 0, sizeof(in));
  in.bytes = 0; in.packet = NULL;
  in.b_o_s = 0; in.e_o_s = 0; in.granulepos = c.pkts[1].meta.granulepos;
  in.packetno = c.pkts[1].meta.packetno;
  TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
  TASK_CHECK(out.bytes == 0);
  TASK_CHECK(out.b_o_s == in.b_o_s);
  TASK_CHECK(out.e_o_s == in.e_o_s);
  TASK_CHECK(out.granulepos == in.granulepos);
  TASK_CHECK(out.packetno == in.packetno);

  /*Non-empty packet with no coded fragment (hand-built drop form).*/
  TASK_CHECK(build_drop_packet(&c, &drop, &drop_len) == 0);
  memset(&in, 0, sizeof(in));
  in.packet = drop; in.bytes = (long)drop_len;
  in.b_o_s = 0; in.e_o_s = 0; in.granulepos = 129; in.packetno = 5;
  TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
  TASK_CHECK(out.bytes == (long)drop_len);
  TASK_CHECK(memcmp(out.packet, drop, drop_len) == 0); /*no tokens to rewrite*/
  TASK_CHECK(out.granulepos == 129 && out.packetno == 5);

  /*The normal decoder treats both forms as duplicate frames after the
    keyframe.*/
  {
    th_info di; th_comment dc; th_setup_info *su = NULL;
    th_info_init(&di); th_comment_init(&dc);
    {
      ogg_packet p = c.hdr_meta[0]; p.packet = c.hdr[0]; p.bytes = (long)c.hdr_len[0];
      TASK_CHECK(th_decode_headerin(&di, &dc, &su, &p) > 0);
      p = c.hdr_meta[1]; p.packet = c.hdr[1]; p.bytes = (long)c.hdr_len[1];
      TASK_CHECK(th_decode_headerin(&di, &dc, &su, &p) > 0);
      p.packet = c.hdr[2]; p.bytes = (long)c.hdr_len[2];
      TASK_CHECK(th_decode_headerin(&di, &dc, &su, &p) == 1);
    }
    d = th_decode_alloc(&di, su);
    TASK_CHECK(d != NULL);
    th_setup_free(su);
    th_decode_ctl(d, TH_DECCTL_SET_PPLEVEL, &pp, sizeof(pp));
    {
      ogg_packet kf = c.pkts[0].meta;
      TASK_CHECK(th_decode_packetin(d, &kf, NULL) == 0);
    }
    {
      ogg_packet empty; memset(&empty, 0, sizeof(empty)); empty.bytes = 0;
      TASK_CHECK(th_decode_packetin(d, &empty, NULL) == TH_DUPFRAME);
    }
    {
      ogg_packet dp; memset(&dp, 0, sizeof(dp));
      dp.packet = drop; dp.bytes = (long)drop_len;
      TASK_CHECK(th_decode_packetin(d, &dp, NULL) == TH_DUPFRAME);
    }
    th_decode_free(d);
    th_info_clear(&di); th_comment_clear(&dc);
  }
  free(drop);
  th_rehuff_free(cx);
  clip_free(&c);
  return 0;
}



/*--------------------------------------------------------------------*/
/* CASE: pictures group                                               */
/*--------------------------------------------------------------------*/
static int picture_format_case(int pf, int W, int H, int quality,
                                unsigned seed, const char *name) {
  Clip c;
  static th_huff_code bookA[80][32], bookB[80][32];
  Frames ref = {0}, ra = {0}, rb = {0};
  unsigned char *sa = NULL, *sb = NULL; size_t la = 0, lb = 0;
  re_pkt *pa = NULL, *pb = NULL; int na = 0, nb = 0, ca = 0, cb = 0;
  int rc;
  (void)name;
  gen_book(bookA, 0x9999, 1);
  gen_book(bookB, 0x6666, 0);
  TASK_CHECK(clip_encode(&c, W, H, pf, quality, 0, 10, 6, seed) == 0);
  TASK_CHECK(decode_frames(&c, c.hdr[2], c.hdr_len[2], c.pkts, c.npkts, &ref) == 0);
  TASK_CHECK(ref.n == c.npkts && ref.n > 0);

  pa = (re_pkt *)calloc((size_t)c.npkts, sizeof(re_pkt));
  pb = (re_pkt *)calloc((size_t)c.npkts, sizeof(re_pkt));
  TASK_CHECK(pa && pb);
  rc = rewrite_clip(&c, bookA, &sa, &la, pa, &na, &ca);
  TASK_CHECK(rc == 0 && na == c.npkts && ca > 0);
  rc = rewrite_clip(&c, bookB, &sb, &lb, pb, &nb, &cb);
  TASK_CHECK(rc == 0 && nb == c.npkts && cb > 0);

  TASK_CHECK(decode_frames(&c, sa, la, pa, na, &ra) == 0);
  TASK_CHECK(frames_equal(&ref, &ra));
  TASK_CHECK(decode_frames(&c, sb, lb, pb, nb, &rb) == 0);
  TASK_CHECK(frames_equal(&ref, &rb));

  /*Same-table rewrite stays byte canonical for the whole clip.*/
  {
    th_rehuff_ctx *cx = th_rehuff_alloc(&c.dinfo, c.setup, TH_VP31_HUFF_CODES);
    int i;
    TASK_CHECK(cx != NULL);
    for (i = 0; i < c.npkts; i++) {
      ogg_packet in = c.pkts[i].meta, out;
      TASK_CHECK(th_rehuff_packetin(cx, &in, &out) == 0);
      TASK_CHECK(out.bytes == c.pkts[i].bytes);
      TASK_CHECK(memcmp(out.packet, c.pkts[i].data, (size_t)out.bytes) == 0);
      TASK_CHECK(out.granulepos == in.granulepos);
    }
    th_rehuff_free(cx);
  }

  frames_free(&ref); frames_free(&ra); frames_free(&rb);
  re_pkts_free(pa, na); re_pkts_free(pb, nb);
  free(pa); free(pb); free(sa); free(sb);
  clip_free(&c);
  return 0;
}

static int case_picture_420(void) { return picture_format_case(TH_PF_420, 128, 128, 28, 100, "420"); }
static int case_picture_422(void) { return picture_format_case(TH_PF_422, 128, 128, 28, 102, "422"); }
static int case_picture_444(void) { return picture_format_case(TH_PF_444, 64, 64, 32, 3, "444"); }

/*The naive approach of swapping only the setup packet while copying the
  old packets verbatim must NOT preserve the picture; it is kept as the
  documented counterexample.  Run the risky decode in a child so a
  malformed-table decoder crash cannot kill the test driver.*/
static int case_naive_setup_swap_counterexample(void) {
  Clip c;
  static th_huff_code bookA[80][32];
  Frames ref = {0};
  unsigned char *newsetup = NULL; size_t newlen = 0;
  th_rehuff_ctx *cx;
  ogg_packet sp;
  pid_t pid;
  int status, child_ok = 0;
  gen_book(bookA, 0x4242, 1);
  TASK_CHECK(clip_encode(&c, 64, 64, TH_PF_420, 32, 0, 8, 6, 7) == 0);
  TASK_CHECK(decode_frames(&c, c.hdr[2], c.hdr_len[2], c.pkts, c.npkts, &ref) == 0);
  TASK_CHECK(ref.n == c.npkts);
  cx = th_rehuff_alloc(&c.dinfo, c.setup, bookA);
  TASK_CHECK(cx != NULL);
  TASK_CHECK(th_rehuff_headerout(cx, &sp) == 0);
  newlen = (size_t)sp.bytes;
  newsetup = (unsigned char *)malloc(newlen);
  TASK_CHECK(newsetup != NULL);
  memcpy(newsetup, sp.packet, newlen);
  th_rehuff_free(cx);

  pid = fork();
  if (pid < 0) { free(newsetup); frames_free(&ref); clip_free(&c); TASK_CHECK(0); return 1; }
  if (pid == 0) {
    Frames naive = {0};
    int bad = decode_frames(&c, newsetup, newlen, c.pkts, c.npkts, &naive);
    int confirmed = (bad != 0) || !frames_equal(&ref, &naive);
    frames_free(&naive);
    _exit(confirmed ? 0 : 1);
  }
  TASK_CHECK(waitpid(pid, &status, 0) == pid);
  if (WIFEXITED(status)) child_ok = (WEXITSTATUS(status) == 0);
  else child_ok = 1; /*a crash in the naive decode also proves the point*/
  TASK_CHECK(child_ok);

  free(newsetup);
  frames_free(&ref);
  clip_free(&c);
  return 0;
}



/*--------------------------------------------------------------------*/
/* Registration                                                        */
/*--------------------------------------------------------------------*/
const struct task_case task_cases[] = {
  { "codebooks", "validation",            case_codebook_validation },
  { "codebooks", "header_generation",    case_codebook_header_generation },
  { "codebooks", "distinct_variety",     case_codebook_distinct_variety },
  { "tokens",    "same_table_byte",      case_same_table_byte_identity },
  { "tokens",    "directed_block_plan",  case_directed_block_plan },
  { "tokens",    "failure_retry",        case_failure_retry },
  { "tokens",    "special_packets",      case_special_packets },
  { "pictures",  "picture_420",          case_picture_420 },
  { "pictures",  "picture_422",          case_picture_422 },
  { "pictures",  "picture_444",          case_picture_444 },
  { "pictures",  "naive_setup_swap",     case_naive_setup_swap_counterexample }
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

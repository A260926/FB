/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: conformance tests for the Theora splice planner and writer

 The tests build their own Ogg/Theora streams with the libogg stream
 layer (headers, pagination and CRCs constructed independently of the
 production code), run plans over them and over the bundled
 tests/fixtures/frames.ogv, then re-parse the output with an
 independent strict parser: payloads are compared frame by frame and
 granule positions are decoded and checked against independently
 computed values.

 ********************************************************************/

#include "task_support/check.h"

#include <ogg/theora_edit.h>
#include <ogg/ogg.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define FIXTURE "tests/fixtures/frames.ogv"
#define MAX_PACKETS 512

/* ---------------------------------------------------------------- */
/* byte buffer                                                       */

typedef struct { unsigned char *p; size_t n, a; } mbuf;

static int mput(mbuf *m, const void *d, size_t n) {
  if (m->n + n > m->a) {
    size_t na = m->a ? m->a * 2 : 4096;
    unsigned char *np;
    while (na < m->n + n) na *= 2;
    np = realloc(m->p, na);
    if (!np) return -1;
    m->p = np;
    m->a = na;
  }
  memcpy(m->p + m->n, d, n);
  m->n += n;
  return 0;
}

static void mfree(mbuf *m) { free(m->p); memset(m, 0, sizeof(*m)); }

static void put_be32(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
  p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}

static void put_le32(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)v;       p[1] = (unsigned char)(v >> 8);
  p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void put_le64(unsigned char *p, uint64_t v) {
  int i;
  for (i = 0; i < 8; i++) { p[i] = (unsigned char)(v & 0xff); v >>= 8; }
}

static uint32_t get_le32(const unsigned char *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static uint64_t get_le64(const unsigned char *p) {
  uint64_t v = 0;
  int i;
  for (i = 7; i >= 0; i--) v = (v << 8) | p[i];
  return v;
}

/* ---------------------------------------------------------------- */
/* Theora header/packet builders                                     */

static void make_id(unsigned char id[42], unsigned shift, uint32_t fpsn,
                    uint32_t fpsd) {
  memset(id, 0, 42);
  id[0] = 0x80;
  memcpy(id + 1, "theora", 6);
  id[7] = 3; id[8] = 2; id[9] = 1;      /* version 3.2.1 */
  id[11] = 2; id[13] = 2;               /* FMBW/FMBH */
  id[16] = 32; id[19] = 32;             /* PICW/PICH */
  put_be32(id + 22, fpsn);
  put_be32(id + 26, fpsd);
  id[32] = 1; id[35] = 1;               /* PARN/PARD */
  id[40] = (unsigned char)((32 << 2) | ((shift >> 3) & 3)); /* QUAL=32 */
  id[41] = (unsigned char)((shift & 7) << 5);
}

static size_t make_comment(unsigned char *out, const char *vendor) {
  size_t vl = strlen(vendor);
  out[0] = 0x81;
  memcpy(out + 1, "theora", 6);
  put_le32(out + 7, (uint32_t)vl);
  memcpy(out + 11, vendor, vl);
  put_le32(out + 11 + vl, 0);
  return vl + 15;
}

static size_t make_setup(unsigned char *out, size_t total, unsigned seed) {
  size_t i;
  out[0] = 0x82;
  memcpy(out + 1, "theora", 6);
  for (i = 7; i < total; i++) out[i] = (unsigned char)(seed + (unsigned)i * 37u);
  return total;
}

static void make_frame(unsigned char *out, size_t len, int key, unsigned tag) {
  size_t i;
  if (!len) return;
  out[0] = key ? 0x00 : 0x40; /* data packet; bit6 clear = keyframe */
  for (i = 1; i < len; i++) out[i] = (unsigned char)(tag + (unsigned)i * 13u);
}

typedef struct {
  unsigned char id[42];
  unsigned char *comment;
  size_t clen;
  unsigned char *setup;
  size_t slen;
} theora_headers;

static void gen_headers(theora_headers *h, unsigned shift, uint32_t fpsn,
                        uint32_t fpsd, const char *vendor, size_t setup_len,
                        unsigned seed) {
  make_id(h->id, shift, fpsn, fpsd);
  h->comment = malloc(256);
  h->clen = make_comment(h->comment, vendor);
  h->setup = malloc(setup_len);
  h->slen = make_setup(h->setup, setup_len, seed);
}

static void free_headers(theora_headers *h) {
  free(h->comment);
  free(h->setup);
  memset(h, 0, sizeof(*h));
}

/* ---------------------------------------------------------------- */
/* stream builder: paginates with the libogg stream layer            */

typedef struct {
  mbuf file;
  ogg_stream_state os;
  unsigned shift;
  uint64_t nframe, last_key;
} bld;

static void bld_open(bld *b, int serial, unsigned shift) {
  memset(&b->file, 0, sizeof(b->file));
  ogg_stream_init(&b->os, serial);
  b->shift = shift;
  b->nframe = 0;
  b->last_key = 0;
}

static void bld_drain(bld *b, int flush) {
  ogg_page pg;
  if (flush) {
    while (ogg_stream_flush(&b->os, &pg)) {
      mput(&b->file, pg.header, (size_t)pg.header_len);
      mput(&b->file, pg.body, (size_t)pg.body_len);
    }
  } else {
    while (ogg_stream_pageout(&b->os, &pg)) {
      mput(&b->file, pg.header, (size_t)pg.header_len);
      mput(&b->file, pg.body, (size_t)pg.body_len);
    }
  }
}

static void bld_header(bld *b, const unsigned char *d, long n) {
  ogg_packet op;
  memset(&op, 0, sizeof(op));
  op.packet = (unsigned char *)d;
  op.bytes = n;
  op.granulepos = 0;
  ogg_stream_packetin(&b->os, &op);
}

static void bld_frame(bld *b, const unsigned char *d, long n, int key, int eos) {
  ogg_packet op;
  uint64_t k;
  memset(&op, 0, sizeof(op));
  if (key) b->last_key = b->nframe;
  k = b->last_key;
  op.packet = (unsigned char *)d;
  op.bytes = n;
  op.granulepos = (ogg_int64_t)(((k + 1) << b->shift) + (b->nframe - k));
  op.e_o_s = eos;
  ogg_stream_packetin(&b->os, &op);
  b->nframe++;
}

static void bld_close(bld *b) { ogg_stream_clear(&b->os); }

/* append the three headers in the canonical layout: identification
   alone on the BOS page, comment and setup on following page(s) */
static void bld_headers(bld *b, const theora_headers *h, int split_comment) {
  bld_header(b, h->id, 42);
  bld_drain(b, 1);
  bld_header(b, h->comment, (long)h->clen);
  if (split_comment) bld_drain(b, 1);
  bld_header(b, h->setup, (long)h->slen);
  bld_drain(b, 1);
}

/* write an mbuf to a fresh temporary file, rewound for reading */
static FILE *memfile(const mbuf *m) {
  FILE *f = tmpfile();
  if (!f) return NULL;
  if (m->n && fwrite(m->p, 1, m->n, f) != m->n) { fclose(f); return NULL; }
  if (fflush(f)) { fclose(f); return NULL; }
  if (fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
  return f;
}

/* ---------------------------------------------------------------- */
/* independent strict parser used to verify produced streams         */

typedef struct {
  unsigned char *pk[MAX_PACKETS];
  size_t pklen[MAX_PACKETS];
  int npk;
  int pg_last[MAX_PACKETS]; /* last packet completed on each page, -1 */
  int64_t pg_gran[MAX_PACKETS];
  int pg_flags[MAX_PACKETS];
  uint32_t pg_seq[MAX_PACKETS];
  uint32_t pg_serial[MAX_PACKETS];
  int npg;
} pr;

static void pr_clear(pr *r) {
  int i;
  for (i = 0; i < r->npk; i++) free(r->pk[i]);
  memset(r, 0, sizeof(*r));
}

static int pr_parse(FILE *f, pr *r) {
  unsigned char h[27 + 255];
  unsigned char *body = malloc(65025);
  unsigned char *cur = malloc(1 << 20);
  size_t curn = 0;
  int rc = -1;
  memset(r, 0, sizeof(*r));
  if (!body || !cur) goto out;
  if (fseek(f, 0, SEEK_SET)) goto out;
  for (;;) {
    size_t got = fread(h, 1, 27, f);
    int nseg, i, pi;
    long blen = 0, boff = 0;
    ogg_page pg;
    unsigned char sv[4];
    if (got == 0) { if (ferror(f)) goto out; break; }
    if (got < 27) goto out;
    if (memcmp(h, "OggS", 4)) goto out;
    nseg = h[26];
    if (fread(h + 27, 1, (size_t)nseg, f) != (size_t)nseg) goto out;
    for (i = 0; i < nseg; i++) blen += h[27 + i];
    if (fread(body, 1, (size_t)blen, f) != (size_t)blen) goto out;
    if (h[4] != 0) goto out;
    memcpy(sv, h + 22, 4);
    memset(h + 22, 0, 4);
    pg.header = h; pg.header_len = 27 + nseg;
    pg.body = body; pg.body_len = blen;
    ogg_page_checksum_set(&pg);
    if (memcmp(h + 22, sv, 4)) goto out;
    if (r->npg >= MAX_PACKETS) goto out;
    pi = r->npg++;
    r->pg_flags[pi] = h[5];
    r->pg_gran[pi] = (int64_t)get_le64(h + 6);
    r->pg_serial[pi] = get_le32(h + 14);
    r->pg_seq[pi] = get_le32(h + 18);
    r->pg_last[pi] = -1;
    for (i = 0; i < nseg; i++) {
      int v = h[27 + i];
      memcpy(cur + curn, body + boff, (size_t)v);
      curn += (size_t)v;
      boff += v;
      if (v < 255) {
        if (r->npk >= MAX_PACKETS) goto out;
        r->pk[r->npk] = malloc(curn ? curn : 1);
        if (!r->pk[r->npk]) goto out;
        memcpy(r->pk[r->npk], cur, curn);
        r->pklen[r->npk] = curn;
        r->pg_last[pi] = r->npk;
        r->npk++;
        curn = 0;
      }
    }
  }
  rc = 0;
out:
  free(body);
  free(cur);
  return rc;
}

/* Verify a produced stream end to end: structure, payloads and an
   independent decode of every page granule. */
static int verify_stream(FILE *f, int serial,
                         const unsigned char *const *hdr, const size_t *hdrlen,
                         const unsigned char *const *fr, const size_t *frlen,
                         const int *frkey, size_t nfr, unsigned shift) {
  pr r;
  int i, bos = 0, eos = 0;
  int64_t expect[MAX_PACKETS];
  int64_t k = -1;
  size_t n;
  if (pr_parse(f, &r)) return 1;
  TASK_CHECK(r.npk == 3 + (int)nfr);
  TASK_CHECK(r.npg >= 2);
  for (i = 0; i < r.npg; i++) {
    TASK_CHECK(r.pg_seq[i] == (uint32_t)i);
    TASK_CHECK(r.pg_serial[i] == (uint32_t)serial);
    TASK_CHECK(!(r.pg_flags[i] & ~7));
    if (r.pg_flags[i] & 2) { bos++; TASK_CHECK(i == 0); }
    if (r.pg_flags[i] & 4) { eos++; TASK_CHECK(i == r.npg - 1); }
  }
  TASK_CHECK(bos == 1);
  TASK_CHECK(eos == 1);
  TASK_CHECK(r.pg_last[r.npg - 1] == r.npk - 1); /* EOS on last packet */
  for (i = 0; i < 3; i++)
    TASK_CHECK(r.pklen[i] == hdrlen[i] && !memcmp(r.pk[i], hdr[i], hdrlen[i]));
  for (n = 0; n < nfr; n++)
    TASK_CHECK(r.pklen[3 + n] == frlen[n] &&
               !memcmp(r.pk[3 + n], fr[n], frlen[n]));
  for (n = 0; n < nfr; n++) {
    if (frkey[n]) k = (int64_t)n;
    TASK_CHECK(k >= 0);
    expect[n] = (ogg_int64_t)(((uint64_t)(k + 1) << shift) + (uint64_t)(n - k));
  }
  for (i = 0; i < r.npg; i++) {
    int last = r.pg_last[i];
    if (last < 0) TASK_CHECK(r.pg_gran[i] == -1);
    else if (last < 3) TASK_CHECK(r.pg_gran[i] == 0);
    else TASK_CHECK(r.pg_gran[i] == expect[last - 3]);
  }
  pr_clear(&r);
  return 0;
}

/* collect the expected output frame sequence for single-stream cuts */
static void expect_frames(const pr *src, const ogg_theora_cut *cuts,
                          size_t ncuts, const unsigned char **fr, size_t *flen,
                          int *fkey, size_t *nout) {
  size_t n = 0, i;
  uint64_t f;
  for (i = 0; i < ncuts; i++) {
    for (f = cuts[i].begin; f < cuts[i].end; f++) {
      size_t idx = 3 + (size_t)f;
      fr[n] = src->pk[idx];
      flen[n] = src->pklen[idx];
      fkey[n] = src->pklen[idx] > 0 && !(src->pk[idx][0] & 0x40);
      n++;
    }
  }
  *nout = n;
}

/* locate the byte offset of page idx in a raw stream image */
static long page_offset(const unsigned char *p, size_t n, int idx) {
  size_t off = 0;
  int i = 0, j;
  while (off + 27 <= n) {
    int nseg;
    long blen = 0;
    if (memcmp(p + off, "OggS", 4)) return -1;
    nseg = p[off + 26];
    for (j = 0; j < nseg; j++) blen += p[off + 27 + j];
    if (i == idx) return (long)off;
    off += 27 + (size_t)nseg + (size_t)blen;
    i++;
  }
  return -1;
}

/* recompute the CRC of the page at off after in-place edits */
static void fix_crc(unsigned char *p, long off) {
  ogg_page pg;
  int nseg = p[off + 26], j;
  long blen = 0;
  for (j = 0; j < nseg; j++) blen += p[off + 27 + j];
  pg.header = p + off;
  pg.header_len = 27 + nseg;
  pg.body = p + off + 27 + nseg;
  pg.body_len = blen;
  ogg_page_checksum_set(&pg);
}

/* load the bundled fixture into a parsed representation */
static int load_fixture(pr *r, FILE **keep) {
  FILE *f = fopen(FIXTURE, "rb");
  if (!f) return -1;
  if (pr_parse(f, r)) { fclose(f); return -1; }
  *keep = f;
  return 0;
}

/* ---------------------------------------------------------------- */
/* anchors: granule anchor handling on valid but tricky layouts      */

static int anchors_multi_packet_page(void) {
  /* six frames complete on a single page; the page anchor belongs to
     the last of them */
  static const size_t flen[6] = {40, 15, 15, 40, 15, 15};
  static const int fkey[6] = {1, 0, 0, 1, 0, 0};
  theora_headers h;
  unsigned char *pay[6];
  const unsigned char *hp[3];
  size_t hlen[3];
  size_t i;
  bld b;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cut = {0, 0, 6};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "anchors/one-page", 900, 0x5a);
  for (i = 0; i < 6; i++) {
    pay[i] = malloc(flen[i]);
    make_frame(pay[i], flen[i], fkey[i], 100 + (unsigned)i * 7);
  }
  bld_open(&b, 1001, 2);
  bld_headers(&b, &h, 0);
  for (i = 0; i < 6; i++) bld_frame(&b, pay[i], (long)flen[i], fkey[i], i == 5);
  bld_drain(&b, 1); /* all six frames on one page */
  bld_close(&b);

  in = memfile(&b.file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 2002) == 0);
  hp[0] = h.id; hlen[0] = 42;
  hp[1] = h.comment; hlen[1] = h.clen;
  hp[2] = h.setup; hlen[2] = h.slen;
  TASK_CHECK(verify_stream(out, 2002, hp, hlen,
                           (const unsigned char **)pay, flen, fkey, 6, 2) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  for (i = 0; i < 6; i++) free(pay[i]);
  free_headers(&h);
  mfree(&b.file);
  return rc;
}

static int anchors_spanning_pages(void) {
  /* a setup header and a frame packet both span pages; the pages that
     complete no packet carry a -1 granule */
  static const size_t flen[5] = {40, 70000, 15, 40, 15};
  static const int fkey[5] = {1, 0, 0, 1, 0};
  theora_headers h;
  unsigned char *pay[5];
  const unsigned char *hp[3];
  size_t hlen[3];
  size_t i;
  bld b;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cut = {0, 0, 5};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "anchors/spanning", 70000, 0x11);
  for (i = 0; i < 5; i++) {
    pay[i] = malloc(flen[i]);
    make_frame(pay[i], flen[i], fkey[i], 200 + (unsigned)i * 7);
  }
  bld_open(&b, 1002, 2);
  bld_headers(&b, &h, 0);
  for (i = 0; i < 5; i++) {
    bld_frame(&b, pay[i], (long)flen[i], fkey[i], i == 4);
    bld_drain(&b, 1);
  }
  bld_close(&b);

  in = memfile(&b.file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 3003) == 0);
  hp[0] = h.id; hlen[0] = 42;
  hp[1] = h.comment; hlen[1] = h.clen;
  hp[2] = h.setup; hlen[2] = h.slen;
  TASK_CHECK(verify_stream(out, 3003, hp, hlen,
                           (const unsigned char **)pay, flen, fkey, 5, 2) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  for (i = 0; i < 5; i++) free(pay[i]);
  free_headers(&h);
  mfree(&b.file);
  return rc;
}

static int anchors_split_headers(void) {
  /* comment and setup on separate pages: two header-only pages, each
     anchored at granule zero */
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  unsigned char *pay[4];
  const unsigned char *hp[3];
  size_t hlen[3];
  size_t i;
  bld b;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "anchors/split", 800, 0x22);
  for (i = 0; i < 4; i++) {
    pay[i] = malloc(flen[i]);
    make_frame(pay[i], flen[i], fkey[i], 300 + (unsigned)i * 7);
  }
  bld_open(&b, 1003, 2);
  bld_headers(&b, &h, 1); /* comment and setup on separate pages */
  for (i = 0; i < 4; i++) bld_frame(&b, pay[i], (long)flen[i], fkey[i], i == 3);
  bld_drain(&b, 1);
  bld_close(&b);

  in = memfile(&b.file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 4004) == 0);
  hp[0] = h.id; hlen[0] = 42;
  hp[1] = h.comment; hlen[1] = h.clen;
  hp[2] = h.setup; hlen[2] = h.slen;
  TASK_CHECK(verify_stream(out, 4004, hp, hlen,
                           (const unsigned char **)pay, flen, fkey, 4, 2) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  for (i = 0; i < 4; i++) free(pay[i]);
  free_headers(&h);
  mfree(&b.file);
  return rc;
}

/* ---------------------------------------------------------------- */
/* montage: editing behavior                                         */

static int montage_fixture_head(void) {
  /* the bundled 12-frame material, first two frames */
  pr src;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cut = {0, 0, 2};
  ogg_theora_plan *pl = NULL;
  const unsigned char *hp[3];
  size_t hlen[3];
  const unsigned char *fr[16];
  size_t flen[16];
  int fkey[16];
  size_t nfr = 0;
  unsigned shift;
  int rc = 1;

  memset(&src, 0, sizeof(src));
  TASK_CHECK(load_fixture(&src, &in) == 0);
  TASK_CHECK(src.npk == 15);
  shift = ((unsigned)(src.pk[0][40] & 3) << 3) | (src.pk[0][41] >> 5);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 4242) == 0);
  hp[0] = src.pk[0]; hlen[0] = src.pklen[0];
  hp[1] = src.pk[1]; hlen[1] = src.pklen[1];
  hp[2] = src.pk[2]; hlen[2] = src.pklen[2];
  expect_frames(&src, &cut, 1, fr, flen, fkey, &nfr);
  TASK_CHECK(nfr == 2);
  TASK_CHECK(verify_stream(out, 4242, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  pr_clear(&src);
  return rc;
}

static int montage_reverse_repeat(void) {
  /* later GOP first, then an earlier one, then the later one again */
  pr src;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cuts[3] = {{0, 8, 12}, {0, 4, 8}, {0, 8, 12}};
  ogg_theora_plan *pl = NULL;
  const unsigned char *hp[3];
  size_t hlen[3];
  const unsigned char *fr[16];
  size_t flen[16];
  int fkey[16];
  size_t nfr = 0;
  unsigned shift;
  int rc = 1;

  memset(&src, 0, sizeof(src));
  TASK_CHECK(load_fixture(&src, &in) == 0);
  shift = ((unsigned)(src.pk[0][40] & 3) << 3) | (src.pk[0][41] >> 5);
  TASK_CHECK(ogg_theora_plan_create(in, cuts, 3, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 5151) == 0);
  hp[0] = src.pk[0]; hlen[0] = src.pklen[0];
  hp[1] = src.pk[1]; hlen[1] = src.pklen[1];
  hp[2] = src.pk[2]; hlen[2] = src.pklen[2];
  expect_frames(&src, cuts, 3, fr, flen, fkey, &nfr);
  TASK_CHECK(nfr == 12);
  TASK_CHECK(fkey[0] && fkey[4] && fkey[8]); /* every segment opens a GOP */
  TASK_CHECK(verify_stream(out, 5151, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  pr_clear(&src);
  return rc;
}

static int montage_mid_gop_overlap(void) {
  /* both segments end in the middle of their GOPs and overlap */
  pr src;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cuts[2] = {{0, 0, 6}, {0, 4, 9}};
  ogg_theora_plan *pl = NULL;
  const unsigned char *hp[3];
  size_t hlen[3];
  const unsigned char *fr[16];
  size_t flen[16];
  int fkey[16];
  size_t nfr = 0;
  unsigned shift;
  int rc = 1;

  memset(&src, 0, sizeof(src));
  TASK_CHECK(load_fixture(&src, &in) == 0);
  shift = ((unsigned)(src.pk[0][40] & 3) << 3) | (src.pk[0][41] >> 5);
  TASK_CHECK(ogg_theora_plan_create(in, cuts, 2, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 6161) == 0);
  hp[0] = src.pk[0]; hlen[0] = src.pklen[0];
  hp[1] = src.pk[1]; hlen[1] = src.pklen[1];
  hp[2] = src.pk[2]; hlen[2] = src.pklen[2];
  expect_frames(&src, cuts, 2, fr, flen, fkey, &nfr);
  TASK_CHECK(nfr == 11);
  TASK_CHECK(verify_stream(out, 6161, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  pr_clear(&src);
  return rc;
}

static int montage_chained_comments(void) {
  /* two concatenated streams share identification and setup but carry
     different comments; the output keeps the first selected stream's
     headers */
  static const size_t flen_a[4] = {40, 15, 40, 15};
  static const int fkey_a[4] = {1, 0, 1, 0};
  static const size_t flen_b[4] = {40, 15, 15, 40};
  static const int fkey_b[4] = {1, 0, 0, 1};
  theora_headers ha, hb;
  unsigned char *pay_a[4], *pay_b[4];
  const unsigned char *fr[8];
  size_t flen[8];
  int fkey[8];
  const unsigned char *hp[3];
  size_t hlen[3];
  size_t i;
  bld b;
  mbuf file = {0, 0, 0};
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cuts[2] = {{1, 0, 2}, {0, 2, 4}};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&ha, 2, 30000, 1000, "chain/alpha", 900, 0x33);
  gen_headers(&hb, 2, 30000, 1000, "chain/beta", 900, 0x33);
  for (i = 0; i < 4; i++) {
    pay_a[i] = malloc(flen_a[i]);
    make_frame(pay_a[i], flen_a[i], fkey_a[i], 410 + (unsigned)i * 7);
    pay_b[i] = malloc(flen_b[i]);
    make_frame(pay_b[i], flen_b[i], fkey_b[i], 450 + (unsigned)i * 7);
  }
  bld_open(&b, 11, 2);
  bld_headers(&b, &ha, 0);
  for (i = 0; i < 4; i++) bld_frame(&b, pay_a[i], (long)flen_a[i], fkey_a[i], i == 3);
  bld_drain(&b, 1);
  bld_close(&b);
  mput(&file, b.file.p, b.file.n);
  mfree(&b.file);
  bld_open(&b, 22, 2);
  bld_headers(&b, &hb, 0);
  for (i = 0; i < 4; i++) bld_frame(&b, pay_b[i], (long)flen_b[i], fkey_b[i], i == 3);
  bld_drain(&b, 1);
  bld_close(&b);
  mput(&file, b.file.p, b.file.n);
  mfree(&b.file);

  in = memfile(&file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, cuts, 2, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 777) == 0);
  /* first selected stream is stream 1: its comment goes to the output */
  hp[0] = hb.id; hlen[0] = 42;
  hp[1] = hb.comment; hlen[1] = hb.clen;
  hp[2] = hb.setup; hlen[2] = hb.slen;
  fr[0] = pay_b[0]; flen[0] = flen_b[0]; fkey[0] = fkey_b[0];
  fr[1] = pay_b[1]; flen[1] = flen_b[1]; fkey[1] = fkey_b[1];
  fr[2] = pay_a[2]; flen[2] = flen_a[2]; fkey[2] = fkey_a[2];
  fr[3] = pay_a[3]; flen[3] = flen_a[3]; fkey[3] = fkey_a[3];
  TASK_CHECK(verify_stream(out, 777, hp, hlen, fr, flen, fkey, 4, 2) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  for (i = 0; i < 4; i++) { free(pay_a[i]); free(pay_b[i]); }
  free_headers(&ha);
  free_headers(&hb);
  mfree(&file);
  return rc;
}

static int montage_repeat_frames(void) {
  /* zero-byte repeat frames are legal non-keyframes and are copied
     through unchanged */
  static const size_t flen[6] = {40, 0, 15, 0, 40, 15};
  static const int fkey[6] = {1, 0, 0, 0, 1, 0};
  theora_headers h;
  unsigned char *pay[6];
  const unsigned char *hp[3];
  size_t hlen[3];
  size_t i;
  bld b;
  FILE *in = NULL, *out = NULL;
  ogg_theora_cut cut = {0, 0, 6};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "montage/repeat", 900, 0x44);
  for (i = 0; i < 6; i++) {
    pay[i] = malloc(flen[i] ? flen[i] : 1);
    make_frame(pay[i], flen[i], fkey[i], 500 + (unsigned)i * 7);
  }
  bld_open(&b, 1004, 2);
  bld_headers(&b, &h, 0);
  for (i = 0; i < 6; i++) bld_frame(&b, pay[i], (long)flen[i], fkey[i], i == 5);
  bld_drain(&b, 1);
  bld_close(&b);

  in = memfile(&b.file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out = tmpfile();
  TASK_CHECK(out != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out, 888) == 0);
  hp[0] = h.id; hlen[0] = 42;
  hp[1] = h.comment; hlen[1] = h.clen;
  hp[2] = h.setup; hlen[2] = h.slen;
  TASK_CHECK(verify_stream(out, 888, hp, hlen,
                           (const unsigned char **)pay, flen, fkey, 6, 2) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out) fclose(out);
  for (i = 0; i < 6; i++) free(pay[i]);
  free_headers(&h);
  mfree(&b.file);
  return rc;
}

static int montage_reserialize(void) {
  /* one plan, written twice with different serials */
  pr src;
  FILE *in = NULL, *out1 = NULL, *out2 = NULL;
  ogg_theora_cut cut = {0, 0, 5};
  ogg_theora_plan *pl = NULL;
  const unsigned char *hp[3];
  size_t hlen[3];
  const unsigned char *fr[16];
  size_t flen[16];
  int fkey[16];
  size_t nfr = 0;
  unsigned shift;
  int rc = 1;

  memset(&src, 0, sizeof(src));
  TASK_CHECK(load_fixture(&src, &in) == 0);
  shift = ((unsigned)(src.pk[0][40] & 3) << 3) | (src.pk[0][41] >> 5);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);
  out1 = tmpfile();
  out2 = tmpfile();
  TASK_CHECK(out1 != NULL && out2 != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, out1, 11) == 0);
  TASK_CHECK(ogg_theora_plan_write(pl, out2, 22) == 0);
  hp[0] = src.pk[0]; hlen[0] = src.pklen[0];
  hp[1] = src.pk[1]; hlen[1] = src.pklen[1];
  hp[2] = src.pk[2]; hlen[2] = src.pklen[2];
  expect_frames(&src, &cut, 1, fr, flen, fkey, &nfr);
  TASK_CHECK(verify_stream(out1, 11, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  TASK_CHECK(verify_stream(out2, 22, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (out1) fclose(out1);
  if (out2) fclose(out2);
  pr_clear(&src);
  return rc;
}

/* ---------------------------------------------------------------- */
/* errors: malformed sources, bad cuts, I/O failures                 */

/* build a small valid single-stream image: pages are
   0=id, 1=comment+setup, then one frame page per drain */
static void build_simple(mbuf *file, const theora_headers *h,
                         const size_t *flen, const int *fkey, size_t nf,
                         int page_per_frame, unsigned tag0) {
  bld b;
  size_t i, cap = 1;
  unsigned char *pkt;
  for (i = 0; i < nf; i++) if (flen[i] > cap) cap = flen[i];
  pkt = malloc(cap);
  bld_open(&b, 9090, 2);
  bld_headers(&b, h, 0);
  for (i = 0; i < nf; i++) {
    make_frame(pkt, flen[i], fkey[i], tag0 + (unsigned)i * 7);
    bld_frame(&b, pkt, (long)flen[i], fkey[i], i + 1 == nf);
    if (page_per_frame) bld_drain(&b, 1);
  }
  bld_drain(&b, 1);
  bld_close(&b);
  mput(file, b.file.p, b.file.n);
  mfree(&b.file);
  free(pkt);
}

static int errors_bad_crc(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  mbuf file = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/crc", 900, 0x55);
  build_simple(&file, &h, flen, fkey, 4, 0, 600);
  TASK_CHECK(file.n > 20);
  file.p[file.n - 10] ^= 0xff; /* corrupt a frame page body byte */
  in = memfile(&file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  free_headers(&h);
  mfree(&file);
  return rc;
}

static int errors_dropped_page(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  mbuf file = {0, 0, 0}, cut_file = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  long off2, off3;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/drop", 900, 0x66);
  build_simple(&file, &h, flen, fkey, 4, 1, 700);
  /* pages: 0=id 1=comment+setup 2=frame0 3=frame1 4=frame2 5=frame3 */
  off2 = page_offset(file.p, file.n, 2);
  off3 = page_offset(file.p, file.n, 3);
  TASK_CHECK(off2 >= 0 && off3 > off2);
  mput(&cut_file, file.p, (size_t)off2);              /* drop page 2 */
  mput(&cut_file, file.p + off3, file.n - (size_t)off3);
  in = memfile(&cut_file);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  free_headers(&h);
  mfree(&file);
  mfree(&cut_file);
  return rc;
}

static int errors_wrong_anchor(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  mbuf f1 = {0, 0, 0}, f2 = {0, 0, 0}, f3 = {0, 0, 0}, f4 = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  long off;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/anchor", 900, 0x77);
  build_simple(&f1, &h, flen, fkey, 4, 1, 800);
  /* pages: 0=id 1=headers 2=frame0 3=frame1 4=frame2 5=frame3 */

  /* (a) a frame page anchored at the wrong granule */
  off = page_offset(f1.p, f1.n, 3);
  TASK_CHECK(off >= 0);
  put_le64(f1.p + off + 6, 999);
  fix_crc(f1.p, off);
  in = memfile(&f1);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (b) a header-only page anchored at a nonzero granule */
  build_simple(&f2, &h, flen, fkey, 4, 1, 800);
  off = page_offset(f2.p, f2.n, 1);
  TASK_CHECK(off >= 0);
  put_le64(f2.p + off + 6, 3);
  fix_crc(f2.p, off);
  in = memfile(&f2);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (c) a page that completes no packet must anchor at -1 */
  {
    static const size_t blen[2] = {70000, 15};
    static const int bkey[2] = {1, 0};
    build_simple(&f3, &h, blen, bkey, 2, 1, 810);
    /* pages: 0=id 1=headers 2=frame0(part) 3=frame0(rest) 4=frame1 */
    off = page_offset(f3.p, f3.n, 2);
    TASK_CHECK(off >= 0);
    TASK_CHECK((int64_t)get_le64(f3.p + off + 6) == -1);
    put_le64(f3.p + off + 6, 0);
    fix_crc(f3.p, off);
    in = memfile(&f3);
    TASK_CHECK(in != NULL);
    TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
    TASK_CHECK(pl == NULL);
    fclose(in); in = NULL;
  }

  /* (d) a wrong anchor on the final page of a stream */
  build_simple(&f4, &h, flen, fkey, 4, 1, 800);
  off = page_offset(f4.p, f4.n, 5);
  TASK_CHECK(off >= 0);
  put_le64(f4.p + off + 6, 0);
  fix_crc(f4.p, off);
  {
    ogg_theora_cut c4 = {0, 0, 4};
    in = memfile(&f4);
    TASK_CHECK(in != NULL);
    TASK_CHECK(ogg_theora_plan_create(in, &c4, 1, &pl) != 0);
    TASK_CHECK(pl == NULL);
    fclose(in); in = NULL;
  }
  rc = 0;
  ogg_theora_plan_destroy(pl);
  free_headers(&h);
  mfree(&f1);
  mfree(&f2);
  mfree(&f3);
  mfree(&f4);
  return rc;
}

static int errors_bad_cut(void) {
  static const size_t flen[6] = {40, 15, 15, 40, 15, 15};
  static const int fkey[6] = {1, 0, 0, 1, 0, 0};
  theora_headers h;
  mbuf file = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_plan *pl = NULL;
  ogg_theora_cut c;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/cut", 900, 0x88);
  build_simple(&file, &h, flen, fkey, 6, 0, 900);
  in = memfile(&file);
  TASK_CHECK(in != NULL);

  c.stream = 0; c.begin = 1; c.end = 3; /* begin not on a keyframe */
  TASK_CHECK(ogg_theora_plan_create(in, &c, 1, &pl) != 0 && pl == NULL);
  c.stream = 0; c.begin = 2; c.end = 2; /* empty segment */
  TASK_CHECK(ogg_theora_plan_create(in, &c, 1, &pl) != 0 && pl == NULL);
  c.stream = 0; c.begin = 4; c.end = 2; /* inverted segment */
  TASK_CHECK(ogg_theora_plan_create(in, &c, 1, &pl) != 0 && pl == NULL);
  c.stream = 0; c.begin = 0; c.end = 7; /* end past the last frame */
  TASK_CHECK(ogg_theora_plan_create(in, &c, 1, &pl) != 0 && pl == NULL);
  c.stream = 1; c.begin = 0; c.end = 2; /* no such stream */
  TASK_CHECK(ogg_theora_plan_create(in, &c, 1, &pl) != 0 && pl == NULL);
  c.stream = 0; c.begin = 0; c.end = 2;
  TASK_CHECK(ogg_theora_plan_create(in, &c, 0, &pl) != 0 && pl == NULL);
  TASK_CHECK(ogg_theora_plan_create(in, NULL, 1, &pl) != 0 && pl == NULL);
  TASK_CHECK(ogg_theora_plan_create(NULL, &c, 1, &pl) != 0 && pl == NULL);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  free_headers(&h);
  mfree(&file);
  return rc;
}

static int errors_continuation(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  mbuf f1 = {0, 0, 0}, f2 = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  long off;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/cont", 900, 0x99);

  /* (a) orphaned continued packet: page claims a continuation that
     nothing started */
  build_simple(&f1, &h, flen, fkey, 4, 1, 1000);
  off = page_offset(f1.p, f1.n, 3);
  TASK_CHECK(off >= 0);
  TASK_CHECK(!(f1.p[off + 5] & 1));
  f1.p[off + 5] |= 1;
  fix_crc(f1.p, off);
  in = memfile(&f1);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (b) lost continuation: a packet spans into a page that does not
     mark itself continued */
  {
    static const size_t blen[2] = {70000, 15};
    static const int bkey[2] = {1, 0};
    build_simple(&f2, &h, blen, bkey, 2, 1, 1010);
    off = page_offset(f2.p, f2.n, 3); /* the continuation page */
    TASK_CHECK(off >= 0);
    TASK_CHECK(f2.p[off + 5] & 1);
    f2.p[off + 5] &= ~1;
    fix_crc(f2.p, off);
    in = memfile(&f2);
    TASK_CHECK(in != NULL);
    TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
    TASK_CHECK(pl == NULL);
    fclose(in); in = NULL;
  }
  rc = 0;
  ogg_theora_plan_destroy(pl);
  free_headers(&h);
  mfree(&f1);
  mfree(&f2);
  return rc;
}

static int errors_truncated(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h;
  mbuf file = {0, 0, 0}, t1 = {0, 0, 0}, t2 = {0, 0, 0}, t3 = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  gen_headers(&h, 2, 30000, 1000, "errors/trunc", 900, 0xaa);
  build_simple(&file, &h, flen, fkey, 4, 0, 1100);

  /* (a) file ends in the middle of the final page */
  mput(&t1, file.p, file.n - 10);
  in = memfile(&t1);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (b) trailing garbage after the last page */
  mput(&t2, file.p, file.n);
  mput(&t2, "garbage!", 8);
  in = memfile(&t2);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (c) trailing junk large enough to hold a fake page header */
  mput(&t3, file.p, file.n);
  mput(&t3, "OggS-not-really-a-page-padded-to-64-bytes............", 52);
  in = memfile(&t3);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;
  rc = 0;
  ogg_theora_plan_destroy(pl);
  free_headers(&h);
  mfree(&file);
  mfree(&t1);
  mfree(&t2);
  mfree(&t3);
  return rc;
}

static int errors_bad_headers(void) {
  static const size_t flen[4] = {40, 15, 15, 15};
  static const int fkey[4] = {1, 0, 0, 0};
  theora_headers h1, h2;
  mbuf f1 = {0, 0, 0}, f2 = {0, 0, 0}, f3 = {0, 0, 0};
  FILE *in = NULL;
  ogg_theora_cut cut = {0, 0, 4};
  ogg_theora_cut both[2] = {{0, 0, 2}, {1, 0, 2}};
  ogg_theora_plan *pl = NULL;
  int rc = 1;

  /* (a) unsupported Theora version */
  gen_headers(&h1, 2, 30000, 1000, "errors/ver", 900, 0xbb);
  h1.id[9] = 2; /* 3.2.2 */
  build_simple(&f1, &h1, flen, fkey, 4, 0, 1200);
  in = memfile(&f1);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (b) zero frame rate */
  h1.id[9] = 1;
  put_be32(h1.id + 22, 0);
  build_simple(&f2, &h1, flen, fkey, 4, 0, 1200);
  in = memfile(&f2);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;

  /* (c) chained streams whose setup headers differ */
  gen_headers(&h1, 2, 30000, 1000, "errors/mismatch", 900, 0xbb);
  gen_headers(&h2, 2, 30000, 1000, "errors/mismatch", 900, 0xcc);
  {
    mbuf tmp = {0, 0, 0};
    build_simple(&tmp, &h1, flen, fkey, 4, 0, 1300);
    mput(&f3, tmp.p, tmp.n);
    mfree(&tmp);
    build_simple(&tmp, &h2, flen, fkey, 4, 0, 1400);
    mput(&f3, tmp.p, tmp.n);
    mfree(&tmp);
  }
  in = memfile(&f3);
  TASK_CHECK(in != NULL);
  TASK_CHECK(ogg_theora_plan_create(in, both, 2, &pl) != 0);
  TASK_CHECK(pl == NULL);
  fclose(in); in = NULL;
  rc = 0;
  ogg_theora_plan_destroy(pl);
  free_headers(&h1);
  free_headers(&h2);
  mfree(&f1);
  mfree(&f2);
  mfree(&f3);
  return rc;
}

static int errors_write_retry(void) {
  /* a failed write reports an error immediately, and the same plan
     can then be written from the start to a working output */
  pr src;
  FILE *in = NULL, *bad = NULL, *good = NULL;
  ogg_theora_cut cut = {0, 0, 3};
  ogg_theora_plan *pl = NULL;
  const unsigned char *hp[3];
  size_t hlen[3];
  const unsigned char *fr[16];
  size_t flen[16];
  int fkey[16];
  size_t nfr = 0;
  unsigned shift;
  int rc = 1;

  memset(&src, 0, sizeof(src));
  TASK_CHECK(load_fixture(&src, &in) == 0);
  shift = ((unsigned)(src.pk[0][40] & 3) << 3) | (src.pk[0][41] >> 5);
  TASK_CHECK(ogg_theora_plan_create(in, &cut, 1, &pl) == 0 && pl != NULL);

  /* output and source may not be the same FILE */
  TASK_CHECK(ogg_theora_plan_write(pl, in, 7) != 0);

  /* a stream that cannot be written fails the write, not the plan */
  bad = fopen(FIXTURE, "rb");
  TASK_CHECK(bad != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, bad, 7) != 0);
  fclose(bad);
  bad = NULL;

  /* once the output is fixed the plan writes from the start */
  good = tmpfile();
  TASK_CHECK(good != NULL);
  TASK_CHECK(ogg_theora_plan_write(pl, good, 7) == 0);
  hp[0] = src.pk[0]; hlen[0] = src.pklen[0];
  hp[1] = src.pk[1]; hlen[1] = src.pklen[1];
  hp[2] = src.pk[2]; hlen[2] = src.pklen[2];
  expect_frames(&src, &cut, 1, fr, flen, fkey, &nfr);
  TASK_CHECK(verify_stream(good, 7, hp, hlen, fr, flen, fkey, nfr,
                           shift) == 0);
  rc = 0;
  ogg_theora_plan_destroy(pl);
  if (in) fclose(in);
  if (bad) fclose(bad);
  if (good) fclose(good);
  pr_clear(&src);
  return rc;
}

/* ---------------------------------------------------------------- */

const struct task_case task_cases[] = {
  {"anchors", "multi_packet_page", anchors_multi_packet_page},
  {"anchors", "spanning_pages", anchors_spanning_pages},
  {"anchors", "split_headers", anchors_split_headers},
  {"montage", "fixture_head", montage_fixture_head},
  {"montage", "reverse_repeat", montage_reverse_repeat},
  {"montage", "mid_gop_overlap", montage_mid_gop_overlap},
  {"montage", "chained_comments", montage_chained_comments},
  {"montage", "repeat_frames", montage_repeat_frames},
  {"montage", "reserialize", montage_reserialize},
  {"errors", "bad_crc", errors_bad_crc},
  {"errors", "dropped_page", errors_dropped_page},
  {"errors", "wrong_anchor", errors_wrong_anchor},
  {"errors", "bad_cut", errors_bad_cut},
  {"errors", "continuation", errors_continuation},
  {"errors", "truncated", errors_truncated},
  {"errors", "bad_headers", errors_bad_headers},
  {"errors", "write_retry", errors_write_retry},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

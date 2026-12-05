/*
 * tests/theora_edit.c
 *
 * Self-contained test suite for the Ogg/Theora shot-list editor.  This file
 * has no main(): task_support/driver.c supplies it and registers the three
 * groups "anchors", "montage" and "errors" through task_cases /
 * task_case_count (see task_support/check.h).
 *
 * The suite builds Ogg/Theora files with its OWN page lacing, CRC and
 * granule code (it does not use libogg's writer), parses the library output
 * with an independent decoder, and compares every frame payload byte by
 * byte while independently decoding the rebased output granules.
 */
#define _DARWIN_C_SOURCE 1 /* funopen(3) failure injection on macOS */

#include "../task_support/check.h"
#include <ogg/theora_edit.h>
#include "../task_support/fixture_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>

/* ================================================================== */
/* Minimal byte buffer                                                 */
/* ================================================================== */

typedef struct {
    unsigned char *p;
    size_t n, cap;
} tb;

static void tb_init(tb *b) { b->p = NULL; b->n = b->cap = 0; }
static void tb_free(tb *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }
static void tb_reset(tb *b) { b->n = 0; }

static int tb_reserve(tb *b, size_t extra)
{
    if (b->n + extra <= b->cap) return 0;
    size_t nc = b->cap ? b->cap : 256;
    while (nc < b->n + extra) nc *= 2;
    unsigned char *np = realloc(b->p, nc);
    if (!np) return -1;
    b->p = np; b->cap = nc;
    return 0;
}

static void tb_bytes(tb *b, const void *d, size_t n)
{
    if (!n) return;
    if (tb_reserve(b, n)) abort();
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void tb_u8(tb *b, unsigned v) { unsigned char x = (unsigned char)v; tb_bytes(b, &x, 1); }

static void tb_le32(tb *b, uint32_t v)
{
    unsigned char x[4] = { (unsigned char)v, (unsigned char)(v >> 8),
                           (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    tb_bytes(b, x, 4);
}

static uint32_t t_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t t_le64(const unsigned char *p)
{
    uint64_t v = 0; int i;
    for (i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

/* ================================================================== */
/* Independent Ogg CRC                                                 */
/* ================================================================== */

static uint32_t t_crc_table[256];
static int t_crc_ready = 0;

static void t_crc_init(void)
{
    int i, j;
    for (i = 0; i < 256; ++i) {
        uint32_t c = (uint32_t)i << 24;
        for (j = 0; j < 8; ++j)
            c = (c & 0x80000000U) ? (c << 1) ^ 0x04c11db7U : (c << 1);
        t_crc_table[i] = c;
    }
    t_crc_ready = 1;
}

static uint32_t t_crc(const unsigned char *p, size_t n)
{
    uint32_t c = 0;
    size_t i;
    if (!t_crc_ready) t_crc_init();
    for (i = 0; i < n; ++i) c = (c << 8) ^ t_crc_table[((c >> 24) & 0xffU) ^ p[i]];
    return c;
}

/* ================================================================== */
/* Independent page writer / stream muxer                              */
/* ================================================================== */

typedef struct {
    size_t off, len;
    uint32_t pageno, serial;
    int64_t gp;
} tpage_rec;

typedef struct {
    tpage_rec *a;
    size_t n, cap;
} tpage_recs;

static void recs_push(tpage_recs *r, const tpage_rec *rec)
{
    if (r->n == r->cap) {
        size_t nc = r->cap ? r->cap * 2 : 16;
        tpage_rec *na = realloc(r->a, nc * sizeof(*na));
        if (!na) abort();
        r->a = na; r->cap = nc;
    }
    r->a[r->n++] = *rec;
}

/* Append one Ogg page with explicitly supplied lacing and body. */
static size_t tb_page(tb *out, uint32_t serial, uint32_t pageno, unsigned flags,
                      int64_t gp, const unsigned char *lace, int nlace,
                      const unsigned char *body, size_t bodylen, int crc_ok,
                      tpage_recs *recs)
{
    unsigned char hdr[27];
    size_t start = out->n;
    uint32_t crc;
    int i;
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr, "OggS", 4);
    hdr[4] = 0;
    hdr[5] = (unsigned char)flags;
    for (i = 0; i < 8; ++i)
        hdr[6 + i] = (unsigned char)(((uint64_t)gp) >> (8 * i));
    hdr[14] = (unsigned char)serial; hdr[15] = (unsigned char)(serial >> 8);
    hdr[16] = (unsigned char)(serial >> 16); hdr[17] = (unsigned char)(serial >> 24);
    hdr[18] = (unsigned char)pageno; hdr[19] = (unsigned char)(pageno >> 8);
    hdr[20] = (unsigned char)(pageno >> 16); hdr[21] = (unsigned char)(pageno >> 24);
    hdr[26] = (unsigned char)nlace;
    tb_bytes(out, hdr, 27);
    if (nlace > 0) tb_bytes(out, lace, (size_t)nlace);
    if (bodylen) tb_bytes(out, body, bodylen);

    crc = t_crc(out->p + start, out->n - start); /* crc field is still zero */
    if (!crc_ok) crc ^= 0xffffffffU;
    out->p[start + 22] = (unsigned char)crc;
    out->p[start + 23] = (unsigned char)(crc >> 8);
    out->p[start + 24] = (unsigned char)(crc >> 16);
    out->p[start + 25] = (unsigned char)(crc >> 24);

    if (recs) {
        tpage_rec r;
        memset(&r, 0, sizeof(r));
        r.off = start; r.len = out->n - start;
        r.pageno = pageno; r.serial = serial; r.gp = gp;
        recs_push(recs, &r);
    }
    return start;
}

typedef struct {
    const unsigned char *data;
    size_t len;
    int64_t gp;
} tpk;

typedef struct {
    uint8_t lv;
    const unsigned char *d;
    size_t len;
    int term;
    int start;
    int64_t gp;
} titem;

/*
 * Greedy independent muxer.  ppp = max completed packets per page
 * (0 = unlimited); maxseg = max lacing entries per page (0 -> 255).
 * BOS is set on the first page and EOS on the last.  Pages that complete
 * no packet (mid-packet continuation) are stamped granule -1; other pages
 * get the granule of their last completed packet.
 */
static int tb_mux(tb *out, uint32_t serial, const tpk *pk, int npk,
                  int ppp, int maxseg, int bos, int eos, tpage_recs *recs)
{
    titem *it;
    size_t nit = 0;
    size_t item_cap = (size_t)npk;
    size_t i, j;
    uint32_t pageno = 0;
    int p;
    if (!pk || npk <= 0) return -1;
    if (maxseg <= 0 || maxseg > 255) maxseg = 255;
    for (p = 0; p < npk; ++p) item_cap += pk[p].len / 255; /* lacing items */
    it = calloc(item_cap ? item_cap : 1, sizeof(*it));
    if (!it) return -1;

    for (p = 0; p < npk; ++p) {
        size_t L = pk[p].len;
        size_t nfull = L / 255;
        size_t rem = L % 255;
        size_t k;
        for (k = 0; k < nfull; ++k) {
            it[nit].lv = 255;
            it[nit].d = pk[p].data + k * 255;
            it[nit].len = 255;
            it[nit].term = 0;
            it[nit].start = (k == 0);
            it[nit].gp = pk[p].gp;
            ++nit;
        }
        it[nit].lv = (uint8_t)rem;
        it[nit].d = pk[p].data + nfull * 255;
        it[nit].len = rem;
        it[nit].term = 1;
        it[nit].start = (nfull == 0);
        it[nit].gp = pk[p].gp;
        ++nit;
    }

    i = 0;
    while (i < nit) {
        unsigned char lace[255];
        int nl = 0, done = 0;
        int first_start = it[i].start;
        tb body;
        int64_t page_gp = -1;
        size_t k2;
        unsigned flags = 0;
        tb_init(&body);

        j = i;
        while (j < nit) {
            if (nl >= maxseg) break;
            lace[nl++] = it[j].lv;
            if (it[j].len) tb_bytes(&body, it[j].d, it[j].len);
            if (it[j].term) {
                ++done;
                if (ppp > 0 && done >= ppp) { ++j; break; }
            }
            ++j;
        }
        for (k2 = j - 1; k2 >= i; --k2) {
            if (it[k2].term) { page_gp = it[k2].gp; break; }
        }
        if (bos && pageno == 0) flags |= 0x02u;
        if (eos && j == nit) flags |= 0x04u;
        if (!first_start) flags |= 0x01u; /* continuation page */

        tb_page(out, serial, pageno, flags, page_gp, lace, nl,
                body.p, body.n, 1, recs);
        tb_free(&body);
        ++pageno;
        i = j;
    }
    free(it);
    return 0;
}

/* ================================================================== */
/* Independent output parser                                           */
/* ================================================================== */

typedef struct {
    unsigned char *d;
    size_t n;
} tfpkt;

typedef struct {
    uint32_t serial, pageno;
    int64_t gp;
    unsigned flags;
    int crcok;
    int last_done; /* output packet index of last packet completed here */
} tfpage;

typedef struct {
    tfpkt *pk; size_t npk, cap_pk;
    tfpage *pg; size_t npg, cap_pg;
    uint32_t serial;
    int crc_all, bos, eos;
} tfile;

static void tf_init(tfile *t) { memset(t, 0, sizeof(*t)); t->crc_all = 1; }

static void tf_free(tfile *t)
{
    size_t i;
    for (i = 0; i < t->npk; ++i) free(t->pk[i].d);
    free(t->pk); free(t->pg);
    memset(t, 0, sizeof(*t));
}

static int t_parse(const unsigned char *d, size_t n, tfile *tf)
{
    size_t pos = 0;
    tb acc;
    tb_init(&acc);
    while (pos < n) {
        uint32_t nseg, hlen, bodylen = 0, total, i;
        uint32_t serial, pageno, crc_st, crc_c;
        int64_t gp;
        unsigned flags;
        unsigned char *tmp;
        tfpage *pg;
        int last_done = -1;
        size_t bo = 0;

        if (n - pos < 27) goto fail;
        if (memcmp(d + pos, "OggS", 4) != 0) goto fail;
        if (d[pos + 4] != 0) goto fail;
        flags = d[pos + 5];
        gp = (int64_t)t_le64(d + pos + 6);
        serial = t_le32(d + pos + 14);
        pageno = t_le32(d + pos + 18);
        crc_st = t_le32(d + pos + 22);
        nseg = d[pos + 26];
        hlen = 27 + nseg;
        if (n - pos < hlen) goto fail;
        for (i = 0; i < nseg; ++i) bodylen += d[pos + 27 + i];
        total = hlen + bodylen;
        if (pos + total > n) goto fail;

        tmp = malloc(total ? total : 1);
        if (!tmp) goto fail;
        memcpy(tmp, d + pos, total);
        tmp[22] = tmp[23] = tmp[24] = tmp[25] = 0;
        crc_c = t_crc(tmp, total);
        free(tmp);
        tf->crc_all &= (crc_c == crc_st);

        if (tf->npg == 0) tf->serial = serial;
        if (tf->npg == tf->cap_pg) {
            size_t nc = tf->cap_pg ? tf->cap_pg * 2 : 16;
            tfpage *np = realloc(tf->pg, nc * sizeof(*np));
            if (!np) goto fail;
            tf->pg = np; tf->cap_pg = nc;
        }
        pg = &tf->pg[tf->npg++];
        memset(pg, 0, sizeof(*pg));
        pg->serial = serial; pg->pageno = pageno; pg->gp = gp;
        pg->flags = flags; pg->crcok = (crc_c == crc_st); pg->last_done = -1;
        if (flags & 0x02u) tf->bos++;
        if (flags & 0x04u) tf->eos++;

        for (i = 0; i < nseg; ++i) {
            unsigned lv = d[pos + 27 + i];
            if (lv) tb_bytes(&acc, d + pos + hlen + bo, lv);
            bo += lv;
            if (lv < 255) {
                tfpkt *p;
                if (tf->npk == tf->cap_pk) {
                    size_t nc = tf->cap_pk ? tf->cap_pk * 2 : 16;
                    tfpkt *np = realloc(tf->pk, nc * sizeof(*np));
                    if (!np) goto fail;
                    tf->pk = np; tf->cap_pk = nc;
                }
                p = &tf->pk[tf->npk++];
                p->n = acc.n;
                p->d = malloc(acc.n ? acc.n : 1);
                if (!p->d) goto fail;
                memcpy(p->d, acc.p, acc.n);
                last_done = (int)tf->npk - 1;
                tb_reset(&acc);
            }
        }
        pg->last_done = last_done;
        pos += total;
    }
    tb_free(&acc);
    return 0;
fail:
    tb_free(&acc);
    return -1;
}

/* ================================================================== */
/* Theora header builders (same big-endian field layout as the fixture) */
/* ================================================================== */

static const unsigned char TE_ID_TEMPLATE[42] = {
    0x80,0x74,0x68,0x65,0x6f,0x72,0x61,0x03,0x02,0x01,
    0x00,0x02,0x00,0x02,0x00,0x00,0x20,0x00,0x00,0x20,
    0x00,0x00,0x00,0x00,0x75,0x30,0x00,0x00,0x03,0xe9,
    0x00,0x00,0x01,0x00,0x00,0x01,0x00,0x00,0x00,0x00,
    0x80,0x40
};

static void mk_id(unsigned char id[42], uint32_t fpsn, uint32_t fpsd,
                  unsigned shift, unsigned vmaj, unsigned vmin, unsigned vrev)
{
    memcpy(id, TE_ID_TEMPLATE, 42);
    id[7] = vmaj; id[8] = vmin; id[9] = vrev;
    id[22] = (unsigned char)(fpsn >> 24); id[23] = (unsigned char)(fpsn >> 16);
    id[24] = (unsigned char)(fpsn >> 8);  id[25] = (unsigned char)fpsn;
    id[26] = (unsigned char)(fpsd >> 24); id[27] = (unsigned char)(fpsd >> 16);
    id[28] = (unsigned char)(fpsd >> 8);  id[29] = (unsigned char)fpsd;
    /* Big-endian 5-bit shift straddling bytes 40/41 (task formula). */
    id[40] = (unsigned char)((id[40] & 0xfc) | ((shift >> 3) & 0x03));
    id[41] = (unsigned char)((id[41] & 0x1f) | ((shift & 0x07) << 5));
}

static void build_comment(tb *b, const char *tag)
{
    const char *vendor = "te-test-vendor";
    tb_u8(b, 0x81);
    tb_bytes(b, "theora", 6);
    tb_le32(b, (uint32_t)strlen(vendor));
    tb_bytes(b, vendor, strlen(vendor));
    tb_le32(b, 1);
    tb_le32(b, (uint32_t)strlen(tag));
    tb_bytes(b, tag, strlen(tag));
}

static int frame_is_key(const unsigned char *d, size_t n)
{
    if (n == 0) return 0; /* zero-byte duplicate frames are non-key */
    return (d[0] & 0x40u) ? 0 : 1; /* bit7=0 video, bit6=0 keyframe */
}

static void mk_frame(unsigned char *buf, size_t len, int key, unsigned seed)
{
    size_t i;
    if (!len) return;
    buf[0] = key ? 0x20 : 0x60;
    for (i = 1; i < len; ++i)
        buf[i] = (unsigned char)(seed + (unsigned)i * 7u + (unsigned)(i >> 3));
}

static int t_gran(uint64_t n, uint64_t k, unsigned shift, uint64_t *g)
{
    uint64_t high = k + 1, sh;
    if (shift >= 64u) return -1;
    if (high > (UINT64_MAX >> shift)) return -1;
    sh = high << shift;
    if (sh > UINT64_MAX - (n - k)) return -1;
    *g = sh + (n - k);
    if (*g > 0x7fffffffffffffffULL) return -1;
    return 0;
}

/* Mux one stream from retained packet buffers; stamps source granules. */
static int mux_stream(tb *out, uint32_t serial,
                      const unsigned char *id, size_t idn,
                      const unsigned char *cm, size_t cmn,
                      const unsigned char *su, size_t sun,
                      unsigned char **fbuf, const size_t *flen, int nfr,
                      unsigned shift, int ppp, int maxseg, tpage_recs *recs)
{
    tpk *pk = calloc((size_t)(3 + nfr), sizeof(*pk));
    uint64_t n = 0, k = 0;
    int i;
    if (!pk) return -1;
    pk[0].data = id; pk[0].len = idn; pk[0].gp = 0;
    pk[1].data = cm; pk[1].len = cmn; pk[1].gp = 0;
    pk[2].data = su; pk[2].len = sun; pk[2].gp = 0;
    for (i = 0; i < nfr; ++i) {
        int key = frame_is_key(fbuf[i], flen[i]);
        uint64_t g = 0;
        if (key) k = n;
        if (t_gran(n, k, shift, &g)) { free(pk); return -1; }
        pk[3 + i].data = fbuf[i];
        pk[3 + i].len = flen[i];
        pk[3 + i].gp = (int64_t)g;
        ++n;
    }
    if (tb_mux(out, serial, pk, 3 + nfr, ppp, maxseg, 1, 1, recs)) {
        free(pk); return -1;
    }
    free(pk);
    return 0;
}

/* ================================================================== */
/* FILE / plan execution helpers                                       */
/* ================================================================== */

static int read_file_tb(const char *path, tb *out)
{
    FILE *f = fopen(path, "rb");
    unsigned char buf[4096];
    size_t r;
    if (!f) return -1;
    while ((r = fread(buf, 1, sizeof(buf), f)) > 0) tb_bytes(out, buf, r);
    if (ferror(f)) { fclose(f); return -1; }
    return fclose(f) ? -1 : 0;
}

static int create_blob(const unsigned char *src, size_t sn,
                       const ogg_theora_cut *cuts, size_t nc,
                       ogg_theora_plan **plan_out, FILE **src_out)
{
    FILE *in = tmpfile();
    ogg_theora_plan *p = (ogg_theora_plan *)0x1;
    int rc;
    if (!in) return OGG_THEORA_ERR_IO;
    if (fwrite(src, 1, sn, in) != sn) { fclose(in); return OGG_THEORA_ERR_IO; }
    fflush(in);
    fseek(in, 0, SEEK_SET);
    rc = ogg_theora_plan_create(in, cuts, nc, &p);
    if (rc != OGG_THEORA_OK) {
        ogg_theora_plan_destroy(p); /* p is NULL after failed create */
        fclose(in);
        if (plan_out) *plan_out = NULL;
        if (src_out) *src_out = NULL;
        return rc;
    }
    if (plan_out) *plan_out = p;
    else ogg_theora_plan_destroy(p);
    if (src_out) *src_out = in;
    else fclose(in);
    return OGG_THEORA_OK;
}

static int create_path(const char *path,
                       const ogg_theora_cut *cuts, size_t nc,
                       ogg_theora_plan **plan_out, FILE **src_out)
{
    FILE *in = fopen(path, "rb");
    ogg_theora_plan *p = (ogg_theora_plan *)0x1;
    int rc;
    if (!in) return OGG_THEORA_ERR_IO;
    rc = ogg_theora_plan_create(in, cuts, nc, &p);
    if (rc != OGG_THEORA_OK) {
        ogg_theora_plan_destroy(p);
        fclose(in);
        if (plan_out) *plan_out = NULL;
        if (src_out) *src_out = NULL;
        return rc;
    }
    if (plan_out) *plan_out = p;
    else ogg_theora_plan_destroy(p);
    if (src_out) *src_out = in;
    else fclose(in);
    return OGG_THEORA_OK;
}

static int write_plan_parse(ogg_theora_plan *plan, int serial, tfile *tf)
{
    FILE *out = tmpfile();
    unsigned char *buf;
    long sz;
    size_t rd;
    int rc;
    if (!out) return OGG_THEORA_ERR_IO;
    rc = ogg_theora_plan_write(plan, out, serial);
    if (rc != OGG_THEORA_OK) { fclose(out); return rc; }
    fflush(out);
    fseek(out, 0, SEEK_END);
    sz = ftell(out);
    fseek(out, 0, SEEK_SET);
    if (sz < 0) { fclose(out); return OGG_THEORA_ERR_IO; }
    buf = malloc((size_t)sz ? (size_t)sz : 1);
    rd = sz ? fread(buf, 1, (size_t)sz, out) : 0;
    fclose(out);
    if (rd != (size_t)sz) { free(buf); return OGG_THEORA_ERR_IO; }
    if (t_parse(buf, (size_t)sz, tf) != 0) { free(buf); return OGG_THEORA_ERR_FORMAT; }
    free(buf);
    return OGG_THEORA_OK;
}

/* Full success path: blob source -> create -> write -> independent parse. */
static int run_cuts_blob(const unsigned char *src, size_t sn,
                        const ogg_theora_cut *cuts, size_t nc, int serial,
                        tfile *tf)
{
    ogg_theora_plan *plan = NULL;
    FILE *in = NULL;
    int rc = create_blob(src, sn, cuts, nc, &plan, &in);
    if (rc != OGG_THEORA_OK) return rc;
    rc = write_plan_parse(plan, serial, tf);
    ogg_theora_plan_destroy(plan);
    fclose(in);
    return rc;
}

static int run_cuts_path(const char *path,
                        const ogg_theora_cut *cuts, size_t nc, int serial,
                        tfile *tf)
{
    tb blob;
    int rc;
    tb_init(&blob);
    if (read_file_tb(path, &blob)) { tb_free(&blob); return OGG_THEORA_ERR_IO; }
    rc = run_cuts_blob(blob.p, blob.n, cuts, nc, serial, tf);
    tb_free(&blob);
    return rc;
}

/* ================================================================== */
/* Independent output verification (payloads + granules + structure)    */
/* ================================================================== */

struct ef {
    const unsigned char *d;
    size_t n;
    int key;
};

static int check_output(const tfile *tf,
                        const unsigned char *id, size_t idn,
                        const unsigned char *cm, size_t cmn,
                        const unsigned char *su, size_t sun,
                        const struct ef *fr, size_t nfr, unsigned shift)
{
    size_t i;

    TASK_CHECK(tf->crc_all);
    TASK_CHECK(tf->bos == 1);
    TASK_CHECK(tf->eos == 1);
    TASK_CHECK(tf->npg >= 1);
    TASK_CHECK(tf->npk == 3 + nfr);

    for (i = 0; i < tf->npg; ++i) {
        TASK_CHECK(tf->pg[i].pageno == (uint32_t)i);
        TASK_CHECK(tf->pg[i].serial == tf->serial);
        TASK_CHECK(tf->pg[i].crcok);
    }

    TASK_CHECK(tf->pk[0].n == idn && memcmp(tf->pk[0].d, id, idn) == 0);
    TASK_CHECK(tf->pk[1].n == cmn && memcmp(tf->pk[1].d, cm, cmn) == 0);
    TASK_CHECK(tf->pk[2].n == sun && memcmp(tf->pk[2].d, su, sun) == 0);

    for (i = 0; i < nfr; ++i) {
        const tfpkt *p = &tf->pk[3 + i];
        TASK_CHECK(p->n == fr[i].n);
        if (fr[i].n) TASK_CHECK(memcmp(p->d, fr[i].d, fr[i].n) == 0);
    }

    /* Independently decode every page anchor against the rebased clock. */
    {
        uint64_t n = 0, k = 0;
        int have = 0;
        for (i = 0; i < tf->npg; ++i) {
            const tfpage *pg = &tf->pg[i];
            if (pg->last_done < 3) {
                if (pg->last_done < 0) TASK_CHECK(pg->gp == -1);
                continue;
            }
            {
                uint32_t target = (uint32_t)(pg->last_done - 3);
                uint64_t eg = 0;
                uint64_t mask = shift ? ((1ULL << shift) - 1) : 0ULL;
                uint64_t hi, lo;
                while (n <= target) {
                    if (fr[n].key) { k = n; have = 1; }
                    ++n;
                }
                TASK_CHECK(have);
                TASK_CHECK(pg->gp >= 0);
                TASK_CHECK(t_gran(target, k, shift, &eg) == 0);
                TASK_CHECK((uint64_t)pg->gp == eg);
                /* Split the granule back into key index and offset. */
                hi = (uint64_t)pg->gp >> shift;
                lo = (uint64_t)pg->gp & mask;
                TASK_CHECK(hi == k + 1);
                TASK_CHECK(lo == target - k);
            }
        }
        /* The new clock is strictly continuous across cuts/repeats. */
        {
            uint64_t nn = 0, kk = 0, prev = 0;
            for (i = 0; i < nfr; ++i) {
                uint64_t g = 0;
                if (fr[i].key) kk = nn;
                TASK_CHECK(t_gran(nn, kk, shift, &g) == 0);
                if (nn) TASK_CHECK(g > prev);
                prev = g;
                ++nn;
            }
        }
    }
    return 0;
}

/* ================================================================== */
/* Shared three-stream montage fixture (retained frame buffers)        */
/* ================================================================== */

struct three {
    tb blob;
    unsigned char id[42];
    tb cA, cB, cC;
    unsigned char setup[64];
    size_t setup_len;
    unsigned char *fA[12]; size_t lA[12];
    unsigned char *fB[8];  size_t lB[8];
    unsigned char *fC[6];  size_t lC[6];
};

static void three_free(struct three *t)
{
    int i;
    tb_free(&t->blob);
    tb_free(&t->cA); tb_free(&t->cB); tb_free(&t->cC);
    for (i = 0; i < 12; ++i) free(t->fA[i]);
    for (i = 0; i < 8; ++i) free(t->fB[i]);
    for (i = 0; i < 6; ++i) free(t->fC[i]);
    memset(t, 0, sizeof(*t));
}

static int three_build(struct three *t, int maxseg)
{
    static const size_t lA0[12] = {36,13,11,13,36,11,11,13,36,11,11,13};
    static const size_t lB0[8]  = {12,11,13,11,30,11,11,13};
    static const size_t lC0[6]  = {20,10,10,10,20,10};
    int i;
    tb_init(&t->blob); tb_init(&t->cA); tb_init(&t->cB); tb_init(&t->cC);
    mk_id(t->id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&t->cA, "TAG=STREAM-A");
    build_comment(&t->cB, "TAG=STREAM-B-DIFFERENT");
    build_comment(&t->cC, "TAG=STREAM-C");
    t->setup_len = 48;
    memset(t->setup, 0x5a, sizeof(t->setup));
    t->setup[0] = 0x82; memcpy(t->setup + 1, "theora", 6);
    for (i = 0; i < 12; ++i) {
        t->lA[i] = lA0[i];
        t->fA[i] = malloc(lA0[i]);
        mk_frame(t->fA[i], lA0[i], (i % 4 == 0), (unsigned)(0x10 + i));
    }
    for (i = 0; i < 8; ++i) {
        t->lB[i] = lB0[i];
        t->fB[i] = malloc(lB0[i]);
        mk_frame(t->fB[i], lB0[i], (i % 4 == 0), (unsigned)(0x40 + i));
    }
    for (i = 0; i < 6; ++i) {
        t->lC[i] = lC0[i];
        t->fC[i] = malloc(lC0[i]);
        mk_frame(t->fC[i], lC0[i], (i % 4 == 0), (unsigned)(0x80 + i));
    }
    if (mux_stream(&t->blob, 100, t->id, 42, t->cA.p, t->cA.n,
                   t->setup, t->setup_len, t->fA, t->lA, 12, 2, 1, maxseg, NULL) ||
        mux_stream(&t->blob, 200, t->id, 42, t->cB.p, t->cB.n,
                   t->setup, t->setup_len, t->fB, t->lB, 8, 2, 1, maxseg, NULL) ||
        mux_stream(&t->blob, 300, t->id, 42, t->cC.p, t->cC.n,
                   t->setup, t->setup_len, t->fC, t->lC, 6, 2, 1, maxseg, NULL))
        return -1;
    return 0;
}

static void ef_from_bufs(struct ef *ef, unsigned char **f, const size_t *l,
                         const uint32_t *idx, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        ef[i].d = f[idx[i]];
        ef[i].n = l[idx[i]];
        ef[i].key = frame_is_key(f[idx[i]], l[idx[i]]);
    }
}

/* ================================================================== */
/* GROUP: anchors                                                      */
/* ================================================================== */

static int case_anchors_fixture_02(void)
{
    struct fixture fx;
    tfile tf;
    ogg_theora_cut cut = {0, 0, 2};
    struct ef ef[2];
    int rc;
    TASK_CHECK(fixture_read("tests/fixtures/frames.ogv", &fx) == 0);
    TASK_CHECK(fx.count == 15);
    tf_init(&tf);
    rc = run_cuts_path("tests/fixtures/frames.ogv", &cut, 1, 0x1234, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    ef[0].d = fx.data[3]; ef[0].n = (size_t)fx.bytes[3]; ef[0].key = 1;
    ef[1].d = fx.data[4]; ef[1].n = (size_t)fx.bytes[4]; ef[1].key = 0;
    if (rc == 0)
        TASK_CHECK(check_output(&tf, fx.data[0], (size_t)fx.bytes[0],
                                fx.data[1], (size_t)fx.bytes[1],
                                fx.data[2], (size_t)fx.bytes[2],
                                ef, 2, 2) == 0);
    tf_free(&tf);
    fixture_free(&fx);
    return 0;
}

static int case_anchors_fixture_gop_end(void)
{
    struct fixture fx;
    tfile tf;
    ogg_theora_cut cut = {0, 0, 4}; /* ends exactly at the next key boundary */
    struct ef ef[4];
    int i, rc;
    TASK_CHECK(fixture_read("tests/fixtures/frames.ogv", &fx) == 0);
    tf_init(&tf);
    rc = run_cuts_path("tests/fixtures/frames.ogv", &cut, 1, 7, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    for (i = 0; i < 4; ++i) {
        ef[i].d = fx.data[3 + i];
        ef[i].n = (size_t)fx.bytes[3 + i];
        ef[i].key = frame_is_key(fx.data[3 + i], (size_t)fx.bytes[3 + i]);
    }
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, fx.data[0], (size_t)fx.bytes[0],
                                fx.data[1], (size_t)fx.bytes[1],
                                fx.data[2], (size_t)fx.bytes[2],
                                ef, 4, 2) == 0);
        /* Last output frame is n=3, k=0 -> granule ((0+1)<<2)+3 = 7. */
        TASK_CHECK(tf.pg[tf.npg - 1].gp == 7);
    }
    tf_free(&tf);
    fixture_free(&fx);
    return 0;
}

static int case_anchors_fixture_all12(void)
{
    struct fixture fx;
    tfile tf;
    ogg_theora_cut cut = {0, 0, 12};
    struct ef ef[12];
    int i, rc;
    TASK_CHECK(fixture_read("tests/fixtures/frames.ogv", &fx) == 0);
    tf_init(&tf);
    rc = run_cuts_path("tests/fixtures/frames.ogv", &cut, 1, 4242, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    for (i = 0; i < 12; ++i) {
        ef[i].d = fx.data[3 + i];
        ef[i].n = (size_t)fx.bytes[3 + i];
        ef[i].key = frame_is_key(fx.data[3 + i], (size_t)fx.bytes[3 + i]);
    }
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, fx.data[0], (size_t)fx.bytes[0],
                                fx.data[1], (size_t)fx.bytes[1],
                                fx.data[2], (size_t)fx.bytes[2],
                                ef, 12, 2) == 0);
        /* All 12 tiny frames share one EOS data page; anchor is frame 11
         * with latest key at output frame 8 -> 39 (same as source). */
        TASK_CHECK(tf.npg == 4);
        TASK_CHECK(tf.pg[tf.npg - 1].gp == 39);
        TASK_CHECK(tf.pg[tf.npg - 1].flags & 0x04);
    }
    tf_free(&tf);
    fixture_free(&fx);
    return 0;
}

static int case_anchors_multipage_output(void)
{
    tb blob;
    unsigned char id[42], su[32];
    tb cb;
    unsigned char *fb[10]; size_t fl[10];
    struct ef ef[10];
    ogg_theora_cut cut = {0, 0, 10};
    tfile tf;
    int i, rc, datapages = 0;
    tb_init(&blob); tb_init(&cb); tf_init(&tf);
    mk_id(id, 30000, 1001, 4, 3, 2, 1);
    build_comment(&cb, "TAG=BIGFRAMES");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x11, 25);
    for (i = 0; i < 10; ++i) {
        fl[i] = 700;
        fb[i] = malloc(fl[i]);
        mk_frame(fb[i], fl[i], (i % 4 == 0), (unsigned)(i * 3));
        ef[i].d = fb[i]; ef[i].n = fl[i]; ef[i].key = (i % 4 == 0);
    }
    TASK_CHECK(mux_stream(&blob, 1001, id, 42, cb.p, cb.n, su, 32,
                          fb, fl, 10, 4, 1, 255, NULL) == 0);
    rc = run_cuts_blob(blob.p, blob.n, &cut, 1, 0xABC, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, id, 42, cb.p, cb.n, su, 32, ef, 10, 4) == 0);
        for (i = 0; i < (int)tf.npg; ++i)
            if (tf.pg[i].last_done >= 3) ++datapages;
        TASK_CHECK(datapages >= 2); /* libogg split the large frames */
    }
    for (i = 0; i < 10; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob); tf_free(&tf);
    return 0;
}

static int case_anchors_minus_one_continuation(void)
{
    tb blob, cb;
    unsigned char id[42];
    unsigned char *bigsetup;
    size_t bigsetup_len = 9000;
    unsigned char *fb[4]; size_t fl[4];
    struct ef ef[1];
    tfile inpf, tf;
    ogg_theora_cut cut = {0, 0, 1};
    int i, rc, saw_cont_minus_one = 0;
    tb_init(&blob); tb_init(&cb); tf_init(&inpf); tf_init(&tf);
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cb, "TAG=SPAN-SETUP");
    bigsetup = malloc(bigsetup_len);
    memset(bigsetup, 0x77, bigsetup_len);
    bigsetup[0] = 0x82; memcpy(bigsetup + 1, "theora", 6);
    for (i = 0; i < 4; ++i) {
        fl[i] = 16; fb[i] = malloc(16);
        mk_frame(fb[i], 16, (i == 0), (unsigned)i);
    }
    ef[0].d = fb[0]; ef[0].n = 16; ef[0].key = 1;

    /* maxseg=4 forces the 9000-byte setup across several pages. */
    TASK_CHECK(mux_stream(&blob, 77, id, 42, cb.p, cb.n, bigsetup, bigsetup_len,
                          fb, fl, 4, 2, 1, 4, NULL) == 0);
    TASK_CHECK(t_parse(blob.p, blob.n, &inpf) == 0);
    for (i = 0; i < (int)inpf.npg; ++i) {
        if ((inpf.pg[i].flags & 0x01) && inpf.pg[i].last_done < 0 &&
            inpf.pg[i].gp == -1)
            saw_cont_minus_one = 1;
    }
    TASK_CHECK(saw_cont_minus_one);
    rc = run_cuts_blob(blob.p, blob.n, &cut, 1, 9, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0)
        TASK_CHECK(check_output(&tf, id, 42, cb.p, cb.n, bigsetup, bigsetup_len,
                                ef, 1, 2) == 0);

    for (i = 0; i < 4; ++i) free(fb[i]);
    free(bigsetup);
    tb_free(&cb); tb_free(&blob);
    tf_free(&inpf); tf_free(&tf);
    return 0;
}

static int case_anchors_shift5_midgop(void)
{
    tb blob, cb;
    unsigned char id[42];
    unsigned char su[16];
    unsigned char *fb[8]; size_t fl[8];
    struct ef ef[6];
    ogg_theora_cut cut = {0, 0, 6}; /* frames 0..5; key at 0 and 4 */
    tfile tf;
    int i, rc;
    tb_init(&blob); tb_init(&cb); tf_init(&tf);
    mk_id(id, 24000, 1001, 5, 3, 2, 1);
    build_comment(&cb, "TAG=SHIFT5");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x33, 9);
    for (i = 0; i < 8; ++i) {
        fl[i] = 20; fb[i] = malloc(20);
        mk_frame(fb[i], 20, (i % 4 == 0), (unsigned)i);
    }
    for (i = 0; i < 6; ++i) {
        ef[i].d = fb[i]; ef[i].n = 20; ef[i].key = (i % 4 == 0);
    }
    TASK_CHECK(mux_stream(&blob, 55, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 8, 5, 1, 255, NULL) == 0);
    rc = run_cuts_blob(blob.p, blob.n, &cut, 1, 5, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, id, 42, cb.p, cb.n, su, 16, ef, 6, 5) == 0);
        /* n=5, latest key k=4 -> ((4+1)<<5)+(5-4) = 161. */
        TASK_CHECK(tf.pg[tf.npg - 1].gp == 161);
    }
    for (i = 0; i < 8; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob); tf_free(&tf);
    return 0;
}

/* ================================================================== */
/* GROUP: anchors (cross-page frame packet)                            */
/* ================================================================== */

static int case_anchors_cross_page_frame(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb;
    size_t fl = 3000; /* 12 lacing items; maxseg=5 splits the frame */
    struct ef ef[1];
    tfile inpf, tf;
    ogg_theora_cut cut = {0, 0, 1};
    int i, rc, saw_cont = 0, saw_minus = 0;
    tb_init(&blob); tb_init(&cb); tf_init(&inpf); tf_init(&tf);
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cb, "TAG=SPAN-FRAME");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x08, 9);
    fb = malloc(fl);
    mk_frame(fb, fl, 1, 0x2a); /* frame 0 is the keyframe */
    ef[0].d = fb; ef[0].n = fl; ef[0].key = 1;

    {
        unsigned char *fbuf[1] = { fb };
        size_t flen[1] = { fl };
        /* Force the single frame across several pages; intermediate pages
         * complete no packet and must carry granule -1. */
        TASK_CHECK(mux_stream(&blob, 88, id, 42, cb.p, cb.n, su, 16,
                              fbuf, flen, 1, 2, 1, 5, NULL) == 0);
    }
    TASK_CHECK(t_parse(blob.p, blob.n, &inpf) == 0);
    for (i = 0; i < (int)inpf.npg; ++i) {
        if (inpf.pg[i].flags & 0x01) saw_cont = 1;
        if (inpf.pg[i].last_done < 0 && inpf.pg[i].gp == -1) saw_minus = 1;
    }
    TASK_CHECK(saw_cont && saw_minus);
    rc = run_cuts_blob(blob.p, blob.n, &cut, 1, 888, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0)
        TASK_CHECK(check_output(&tf, id, 42, cb.p, cb.n, su, 16, ef, 1, 2) == 0);

    free(fb);
    tb_free(&cb); tb_free(&blob);
    tf_free(&inpf); tf_free(&tf);
    return 0;
}

/* ================================================================== */
/* GROUP: montage                                                      */
/* ================================================================== */

static int case_montage_three_comments(void)
{
    struct three t;
    ogg_theora_cut cuts[3] = { {0, 0, 2}, {1, 0, 2}, {2, 0, 2} };
    struct ef ef[6];
    tfile tf;
    int rc;
    TASK_CHECK(three_build(&t, 255) == 0);
    tf_init(&tf);
    ef_from_bufs(ef, t.fA, t.lA, (uint32_t[]){0, 1}, 2);
    ef_from_bufs(ef + 2, t.fB, t.lB, (uint32_t[]){0, 1}, 2);
    ef_from_bufs(ef + 4, t.fC, t.lC, (uint32_t[]){0, 1}, 2);
    rc = run_cuts_blob(t.blob.p, t.blob.n, cuts, 3, 31337, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    /* First cut names stream 0 -> its comment is the output comment. */
    if (rc == 0)
        TASK_CHECK(check_output(&tf, t.id, 42, t.cA.p, t.cA.n,
                                t.setup, t.setup_len, ef, 6, 2) == 0);
    tf_free(&tf);
    three_free(&t);
    return 0;
}

static int case_montage_reverse_overlap_repeat(void)
{
    struct three t;
    /* Deliberately unordered: stream B prefix, A late GOP, B prefix again,
     * C full, A middle GOP.  Ranges overlap across cuts and repeat B[0,2). */
    ogg_theora_cut cuts[5] = {
        {1, 0, 4}, {0, 8, 12}, {1, 0, 2}, {2, 0, 6}, {0, 4, 8}
    };
    static const uint32_t idxB1[4] = {0, 1, 2, 3};
    static const uint32_t idxA2[4] = {8, 9, 10, 11};
    static const uint32_t idxB3[2] = {0, 1};
    static const uint32_t idxC4[6] = {0, 1, 2, 3, 4, 5};
    static const uint32_t idxA5[4] = {4, 5, 6, 7};
    struct ef ef[20];
    tfile tf;
    int rc, pos = 0;
    TASK_CHECK(three_build(&t, 255) == 0);
    tf_init(&tf);
    ef_from_bufs(ef + pos, t.fB, t.lB, idxB1, 4); pos += 4;
    ef_from_bufs(ef + pos, t.fA, t.lA, idxA2, 4); pos += 4;
    ef_from_bufs(ef + pos, t.fB, t.lB, idxB3, 2); pos += 2;
    ef_from_bufs(ef + pos, t.fC, t.lC, idxC4, 6); pos += 6;
    ef_from_bufs(ef + pos, t.fA, t.lA, idxA5, 4); pos += 4;
    TASK_CHECK(pos == 20);
    rc = run_cuts_blob(t.blob.p, t.blob.n, cuts, 5, 8080, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    /* Header comes from the first cut's stream (B) with its own comment. */
    if (rc == 0)
        TASK_CHECK(check_output(&tf, t.id, 42, t.cB.p, t.cB.n,
                                t.setup, t.setup_len, ef, 20, 2) == 0);
    tf_free(&tf);
    three_free(&t);
    return 0;
}

static int case_montage_gop_end_and_empty(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb[6]; size_t fl[6];
    struct ef ef[7];
    ogg_theora_cut cuts[2] = { {0, 0, 5}, {0, 4, 6} }; /* includes zero frame */
    tfile tf;
    int i, rc, zero_seen = 0;
    tb_init(&blob); tb_init(&cb); tf_init(&tf);
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cb, "TAG=EMPTY");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x09, 9);
    fl[0] = 24; fb[0] = malloc(24); mk_frame(fb[0], 24, 1, 1);
    fl[1] = 12; fb[1] = malloc(12); mk_frame(fb[1], 12, 0, 2);
    fl[2] = 0;  fb[2] = NULL;                 /* zero-byte duplicate frame */
    fl[3] = 12; fb[3] = malloc(12); mk_frame(fb[3], 12, 0, 4);
    fl[4] = 24; fb[4] = malloc(24); mk_frame(fb[4], 24, 1, 5);
    fl[5] = 12; fb[5] = malloc(12); mk_frame(fb[5], 12, 0, 6);
    /* Output order: cut1 frames 0..4 then cut2 frames 4..5. */
    ef[0].d = fb[0]; ef[0].n = 24; ef[0].key = 1;
    ef[1].d = fb[1]; ef[1].n = 12; ef[1].key = 0;
    ef[2].d = NULL; ef[2].n = 0;   ef[2].key = 0;
    ef[3].d = fb[3]; ef[3].n = 12; ef[3].key = 0;
    ef[4].d = fb[4]; ef[4].n = 24; ef[4].key = 1;
    ef[5].d = fb[4]; ef[5].n = 24; ef[5].key = 1; /* cut2 begin key again */
    ef[6].d = fb[5]; ef[6].n = 12; ef[6].key = 0;
    TASK_CHECK(mux_stream(&blob, 6, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 6, 2, 1, 255, NULL) == 0);
    rc = run_cuts_blob(blob.p, blob.n, cuts, 2, 606, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, id, 42, cb.p, cb.n, su, 16, ef, 7, 2) == 0);
        for (i = 0; i < (int)tf.npk; ++i)
            if (tf.pk[i].n == 0) zero_seen = 1;
        TASK_CHECK(zero_seen);
    }
    for (i = 0; i < 6; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob); tf_free(&tf);
    return 0;
}

static int case_montage_serial_reuse(void)
{
    struct three t;
    ogg_theora_cut cut = {0, 0, 3};
    ogg_theora_plan *plan = NULL;
    FILE *in = NULL;
    tfile tf1, tf2;
    struct ef ef[3];
    int rc;
    TASK_CHECK(three_build(&t, 255) == 0);
    tf_init(&tf1); tf_init(&tf2);
    ef_from_bufs(ef, t.fA, t.lA, (uint32_t[]){0, 1, 2}, 3);
    rc = create_blob(t.blob.p, t.blob.n, &cut, 1, &plan, &in);
    TASK_CHECK(rc == OGG_THEORA_OK && plan && in);
    if (rc == 0) {
        TASK_CHECK(write_plan_parse(plan, 111, &tf1) == 0);
        TASK_CHECK(write_plan_parse(plan, 0x7fffffff, &tf2) == 0);
        TASK_CHECK(tf1.serial == 111);
        TASK_CHECK(tf2.serial == (uint32_t)0x7fffffff);
        TASK_CHECK(check_output(&tf1, t.id, 42, t.cA.p, t.cA.n,
                                t.setup, t.setup_len, ef, 3, 2) == 0);
        TASK_CHECK(check_output(&tf2, t.id, 42, t.cA.p, t.cA.n,
                                t.setup, t.setup_len, ef, 3, 2) == 0);
        /* A third write after the parses still works. */
        {
            tfile tf3; tf_init(&tf3);
            TASK_CHECK(write_plan_parse(plan, 42, &tf3) == 0);
            TASK_CHECK(tf3.serial == 42);
            tf_free(&tf3);
        }
    }
    ogg_theora_plan_destroy(plan);
    fclose(in);
    tf_free(&tf1); tf_free(&tf2);
    three_free(&t);
    return 0;
}

static int case_montage_fixture_reverse(void)
{
    struct fixture fx;
    ogg_theora_cut cuts[3] = { {0, 8, 12}, {0, 0, 4}, {0, 4, 8} };
    struct ef ef[12];
    tfile tf;
    int rc, pos = 0, k;
    static const uint32_t g1[4] = {11, 12, 13, 14}; /* fixture packets: frames 8..11 */
    static const uint32_t g2[4] = {3, 4, 5, 6};     /* frames 0..3 */
    static const uint32_t g3[4] = {7, 8, 9, 10};    /* frames 4..7 */
    TASK_CHECK(fixture_read("tests/fixtures/frames.ogv", &fx) == 0);
    tf_init(&tf);
    for (k = 0; k < 4; ++k) ef[pos++] = (struct ef){ fx.data[g1[k]], (size_t)fx.bytes[g1[k]],
                                                     frame_is_key(fx.data[g1[k]], (size_t)fx.bytes[g1[k]]) };
    for (k = 0; k < 4; ++k) ef[pos++] = (struct ef){ fx.data[g2[k]], (size_t)fx.bytes[g2[k]],
                                                     frame_is_key(fx.data[g2[k]], (size_t)fx.bytes[g2[k]]) };
    for (k = 0; k < 4; ++k) ef[pos++] = (struct ef){ fx.data[g3[k]], (size_t)fx.bytes[g3[k]],
                                                     frame_is_key(fx.data[g3[k]], (size_t)fx.bytes[g3[k]]) };
    TASK_CHECK(pos == 12);
    rc = run_cuts_path("tests/fixtures/frames.ogv", cuts, 3, 2024, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    if (rc == 0)
        TASK_CHECK(check_output(&tf, fx.data[0], (size_t)fx.bytes[0],
                                fx.data[1], (size_t)fx.bytes[1],
                                fx.data[2], (size_t)fx.bytes[2], ef, 12, 2) == 0);
    tf_free(&tf);
    fixture_free(&fx);
    return 0;
}

/* ================================================================== */
/* GROUP: errors                                                       */
/* ================================================================== */

static int case_errors_bad_crc(void)
{
    struct three t;
    ogg_theora_cut cut = {0, 0, 2};
    int rc;
    TASK_CHECK(three_build(&t, 255) == 0);
    /* Flip a non-header body byte in an early page's body. */
    if (t.blob.n > 60) t.blob.p[60] ^= 0xff;
    rc = create_blob(t.blob.p, t.blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_CRC);
    three_free(&t);
    return 0;
}

static int case_errors_bad_anchor(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb[4]; size_t fl[4];
    tpage_recs recs;
    ogg_theora_cut cut = {0, 0, 4};
    int i, rc;
    tb_init(&blob); tb_init(&cb); memset(&recs, 0, sizeof(recs));
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cb, "TAG=BADANCHOR");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x01, 9);
    for (i = 0; i < 4; ++i) { fl[i] = 16; fb[i] = malloc(16); mk_frame(fb[i], 16, i == 0, i); }
    TASK_CHECK(mux_stream(&blob, 31, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 4, 2, 1, 255, &recs) == 0);
    /* Pages: 0 id(BOS), 1 comment, 2 setup, 3..6 frames.  Corrupt the
     * anchor of the page completing frame 2 (page pageno 5) and repair
     * the CRC so the granule check is what fails. */
    for (i = 0; i < (int)recs.n; ++i) {
        if (recs.a[i].pageno == 5) {
            size_t gpoff = recs.a[i].off + 6;
            uint64_t bad = (uint64_t)recs.a[i].gp + 100;
            int b;
            for (b = 0; b < 8; ++b) blob.p[gpoff + b] = (unsigned char)(bad >> (8 * b));
            /* recompute page CRC with the crc field zeroed */
            size_t po = recs.a[i].off, pl = recs.a[i].len;
            uint32_t crc;
            blob.p[po + 22] = blob.p[po + 23] = blob.p[po + 24] = blob.p[po + 25] = 0;
            crc = t_crc(blob.p + po, pl);
            blob.p[po + 22] = (unsigned char)crc; blob.p[po + 23] = (unsigned char)(crc >> 8);
            blob.p[po + 24] = (unsigned char)(crc >> 16); blob.p[po + 25] = (unsigned char)(crc >> 24);
        }
    }
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_GRANULE);
    for (i = 0; i < 4; ++i) free(fb[i]);
    free(recs.a);
    tb_free(&cb); tb_free(&blob);
    return 0;
}

static int case_errors_lost_page(void)
{
    tb blob, cb, mixed;
    unsigned char id[42], su[16];
    unsigned char *fb[6]; size_t fl[6];
    tpage_recs recs;
    ogg_theora_cut cut = {0, 0, 6};
    int i, rc, removed = 0;
    tb_init(&blob); tb_init(&cb); tb_init(&mixed); memset(&recs, 0, sizeof(recs));
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cb, "TAG=LOST");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x02, 9);
    for (i = 0; i < 6; ++i) { fl[i] = 16; fb[i] = malloc(16); mk_frame(fb[i], 16, i == 0, i); }
    TASK_CHECK(mux_stream(&blob, 41, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 6, 2, 1, 255, &recs) == 0);
    /* Rebuild the file without page index 4 (a frame page -> pageno gap). */
    for (i = 0; i < (int)recs.n; ++i) {
        if (i == 4) { removed = 1; continue; }
        tb_bytes(&mixed, blob.p + recs.a[i].off, recs.a[i].len);
    }
    TASK_CHECK(removed);
    rc = create_blob(mixed.p, mixed.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_HOLE);
    for (i = 0; i < 6; ++i) free(fb[i]);
    free(recs.a);
    tb_free(&cb); tb_free(&blob); tb_free(&mixed);
    return 0;
}

static int case_errors_non_key_begin(void)
{
    ogg_theora_cut c1 = {0, 1, 3}; /* frame 1 is a P-frame */
    ogg_theora_cut c2 = {0, 2, 4}; /* frame 2 is a P-frame */
    ogg_theora_plan *p = NULL;
    FILE *in = NULL;
    int rc1 = create_path("tests/fixtures/frames.ogv", &c1, 1, &p, &in);
    TASK_CHECK(rc1 == OGG_THEORA_ERR_NOKEY);
    TASK_CHECK(p == NULL && in == NULL);
    rc1 = create_path("tests/fixtures/frames.ogv", &c2, 1, &p, &in);
    TASK_CHECK(rc1 == OGG_THEORA_ERR_NOKEY);
    TASK_CHECK(p == NULL && in == NULL);
    return 0;
}

static int case_errors_empty_inverted(void)
{
    ogg_theora_cut empty = {0, 2, 2};
    ogg_theora_cut inverted = {0, 3, 1};
    TASK_CHECK(create_path("tests/fixtures/frames.ogv", &empty, 1, NULL, NULL)
               == OGG_THEORA_ERR_RANGE);
    TASK_CHECK(create_path("tests/fixtures/frames.ogv", &inverted, 1, NULL, NULL)
               == OGG_THEORA_ERR_RANGE);
    return 0;
}

static int case_errors_out_of_range(void)
{
    ogg_theora_cut too_end = {0, 0, 13};
    ogg_theora_cut past_end = {0, 12, 13};
    TASK_CHECK(create_path("tests/fixtures/frames.ogv", &too_end, 1, NULL, NULL)
               == OGG_THEORA_ERR_RANGE);
    TASK_CHECK(create_path("tests/fixtures/frames.ogv", &past_end, 1, NULL, NULL)
               == OGG_THEORA_ERR_RANGE);
    return 0;
}

static int case_errors_bad_version(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb[2]; size_t fl[2];
    ogg_theora_cut cut = {0, 0, 2};
    int i, rc;
    tb_init(&blob); tb_init(&cb);
    mk_id(id, 30000, 1001, 2, 3, 2, 0); /* unsupported 3.2.0 */
    build_comment(&cb, "TAG=VER");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x03, 9);
    for (i = 0; i < 2; ++i) { fl[i] = 16; fb[i] = malloc(16); mk_frame(fb[i], 16, i == 0, i); }
    TASK_CHECK(mux_stream(&blob, 51, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 2, 2, 1, 255, NULL) == 0);
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_VERSION);
    for (i = 0; i < 2; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob);
    return 0;
}

static int case_errors_zero_fps(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb[2]; size_t fl[2];
    ogg_theora_cut cut = {0, 0, 2};
    int i, rc;
    tb_init(&blob); tb_init(&cb);
    mk_id(id, 0, 1001, 2, 3, 2, 1);      /* zero numerator */
    build_comment(&cb, "TAG=FPS0");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x04, 9);
    for (i = 0; i < 2; ++i) { fl[i] = 16; fb[i] = malloc(16); mk_frame(fb[i], 16, i == 0, i); }
    TASK_CHECK(mux_stream(&blob, 61, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 2, 2, 1, 255, NULL) == 0);
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_FORMAT);
    /* Zero denominator is rejected too. */
    tb_free(&blob); tb_reset(&cb);
    tb_init(&blob);
    mk_id(id, 30000, 0, 2, 3, 2, 1);
    TASK_CHECK(mux_stream(&blob, 62, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 2, 2, 1, 255, NULL) == 0);
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_FORMAT);
    for (i = 0; i < 2; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob);
    return 0;
}

static int case_errors_illegal_shift(void)
{
    tb blob, cb;
    unsigned char id[42], su[16];
    unsigned char *fb[4]; size_t fl[4];
    ogg_theora_cut cut = {0, 0, 4};
    int i, rc;
    tb_init(&blob); tb_init(&cb);
    /* shift 0 cannot encode the GOP offsets of the P-frames below. */
    mk_id(id, 30000, 1001, 0, 3, 2, 1);
    build_comment(&cb, "TAG=BADSHIFT");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x05, 9);
    for (i = 0; i < 4; ++i) { fl[i] = 16; fb[i] = malloc(16); mk_frame(fb[i], 16, i == 0, i); }
    TASK_CHECK(mux_stream(&blob, 71, id, 42, cb.p, cb.n, su, 16,
                          fb, fl, 4, 0, 1, 255, NULL) == 0);
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc == OGG_THEORA_ERR_GRANULE);
    for (i = 0; i < 4; ++i) free(fb[i]);
    tb_free(&cb); tb_free(&blob);
    return 0;
}

static int case_errors_orphan_continuation(void)
{
    tb blob;
    unsigned char id[42];
    unsigned char lace_id[1] = {42};
    unsigned char lace_cont[1] = {255};
    unsigned char body255[255];
    ogg_theora_cut cut = {0, 0, 1};
    int rc;
    memset(body255, 0xAB, sizeof(body255));
    tb_init(&blob);
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    /* BOS page carrying the identification packet only. */
    tb_page(&blob, 99, 0, 0x02, 0, lace_id, 1, id, 42, 1, NULL);
    /* Orphan CONT page (pageno 1) with no packet in progress. */
    tb_page(&blob, 99, 1, 0x01, -1, lace_cont, 1, body255, 255, 1, NULL);
    rc = create_blob(blob.p, blob.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc != OGG_THEORA_OK);
    tb_free(&blob);
    return 0;
}

static int case_errors_trailing_and_truncated(void)
{
    struct three t;
    ogg_theora_cut cut = {0, 0, 2};
    tb trail;
    unsigned char *half;
    int rc;
    TASK_CHECK(three_build(&t, 255) == 0);
    tb_init(&trail);
    tb_bytes(&trail, "GARBAGE_TRAILING_BYTES_XXX", 27);
    /* Valid stream followed by bytes that do not form a page. */
    {
        tb both; tb_init(&both);
        tb_bytes(&both, t.blob.p, t.blob.n);
        tb_bytes(&both, trail.p, trail.n);
        rc = create_blob(both.p, both.n, &cut, 1, NULL, NULL);
        TASK_CHECK(rc != OGG_THEORA_OK);
        tb_free(&both);
    }
    /* Truncated prefix of a valid file. */
    half = malloc(t.blob.n / 2);
    memcpy(half, t.blob.p, t.blob.n / 2);
    rc = create_blob(half, t.blob.n / 2, &cut, 1, NULL, NULL);
    TASK_CHECK(rc != OGG_THEORA_OK);
    free(half);
    tb_free(&trail);
    three_free(&t);
    return 0;
}

static int case_errors_interleaved_streams(void)
{
    tb a, b, mix;
    unsigned char id[42], su[16];
    tb cA, cB;
    unsigned char *fa[2], *fb2[2]; size_t la[2], lb[2];
    tpage_recs ra, rb;
    ogg_theora_cut cut = {0, 0, 2};
    size_t i;
    int rc;
    tb_init(&a); tb_init(&b); tb_init(&mix);
    tb_init(&cA); tb_init(&cB); memset(&ra, 0, sizeof(ra)); memset(&rb, 0, sizeof(rb));
    mk_id(id, 30000, 1001, 2, 3, 2, 1);
    build_comment(&cA, "TAG=INTERLEAVE-A");
    build_comment(&cB, "TAG=INTERLEAVE-B");
    su[0] = 0x82; memcpy(su + 1, "theora", 6); memset(su + 7, 0x06, 9);
    for (i = 0; i < 2; ++i) {
        la[i] = lb[i] = 16;
        fa[i] = malloc(16); fb2[i] = malloc(16);
        mk_frame(fa[i], 16, i == 0, 1); mk_frame(fb2[i], 16, i == 0, 2);
    }
    TASK_CHECK(mux_stream(&a, 111, id, 42, cA.p, cA.n, su, 16, fa, la, 2, 2, 1, 255, &ra) == 0);
    TASK_CHECK(mux_stream(&b, 222, id, 42, cB.p, cB.n, su, 16, fb2, lb, 2, 2, 1, 255, &rb) == 0);
    /* Interleave page-by-page: A0,B0,A1,B1,... */
    for (i = 0; i < ra.n || i < rb.n; ++i) {
        if (i < ra.n) tb_bytes(&mix, a.p + ra.a[i].off, ra.a[i].len);
        if (i < rb.n) tb_bytes(&mix, b.p + rb.a[i].off, rb.a[i].len);
    }
    rc = create_blob(mix.p, mix.n, &cut, 1, NULL, NULL);
    TASK_CHECK(rc != OGG_THEORA_OK);
    for (i = 0; i < 2; ++i) { free(fa[i]); free(fb2[i]); }
    free(ra.a); free(rb.a);
    tb_free(&cA); tb_free(&cB); tb_free(&a); tb_free(&b); tb_free(&mix);
    return 0;
}

/* Failure-injecting FILE via funopen (macOS) / a callback stream. */
struct fail_cookie { int fail; long writes; };

static int fail_write(void *cookie, const char *buf, int n)
{
    struct fail_cookie *c = (struct fail_cookie *)cookie;
    (void)buf;
    ++c->writes;
    if (c->fail) { errno = EIO; return -1; }
    return n;
}

static int case_errors_write_failure_retry(void)
{
    ogg_theora_plan *plan = NULL;
    FILE *in = NULL;
    FILE *bad = NULL;
    struct fail_cookie ck = {1, 0};
    tfile tf;
    struct fixture fx;
    struct ef ef[2];
    ogg_theora_cut cut = {0, 0, 2};
    int rc;
    tf_init(&tf);
    TASK_CHECK(fixture_read("tests/fixtures/frames.ogv", &fx) == 0);
    rc = create_path("tests/fixtures/frames.ogv", &cut, 1, &plan, &in);
    TASK_CHECK(rc == OGG_THEORA_OK && plan && in);
    if (rc != OGG_THEORA_OK) { fixture_free(&fx); tf_free(&tf); return 0; }

    bad = funopen(&ck, NULL, fail_write, NULL, NULL);
    TASK_CHECK(bad != NULL);
    if (bad) {
        rc = ogg_theora_plan_write(plan, bad, 901);
        TASK_CHECK(rc != OGG_THEORA_OK); /* immediate I/O failure */
        TASK_CHECK(ck.writes >= 1);
        fclose(bad);
    }

    /* Plan is intact: retry to a healthy output from the plan start. */
    rc = write_plan_parse(plan, 901, &tf);
    TASK_CHECK(rc == OGG_THEORA_OK);
    ef[0].d = fx.data[3]; ef[0].n = (size_t)fx.bytes[3]; ef[0].key = 1;
    ef[1].d = fx.data[4]; ef[1].n = (size_t)fx.bytes[4]; ef[1].key = 0;
    if (rc == 0) {
        TASK_CHECK(check_output(&tf, fx.data[0], (size_t)fx.bytes[0],
                                fx.data[1], (size_t)fx.bytes[1],
                                fx.data[2], (size_t)fx.bytes[2], ef, 2, 2) == 0);
        TASK_CHECK(tf.pg[tf.npg - 1].gp == 5);
    }
    ogg_theora_plan_destroy(plan);
    fclose(in);
    tf_free(&tf);
    fixture_free(&fx);
    return 0;
}

static int case_errors_alias_and_null(void)
{
    ogg_theora_cut cut = {0, 0, 2};
    ogg_theora_plan *plan = NULL;
    FILE *in = NULL, *out = tmpfile();
    int rc;
    TASK_CHECK(out != NULL);
    /* NULL / bad arguments. */
    TASK_CHECK(ogg_theora_plan_create(NULL, &cut, 1, &plan) != OGG_THEORA_OK);
    TASK_CHECK(ogg_theora_plan_create(out, NULL, 1, &plan) != OGG_THEORA_OK);
    TASK_CHECK(ogg_theora_plan_create(out, &cut, 0, &plan) != OGG_THEORA_OK);
    TASK_CHECK(ogg_theora_plan_write(NULL, out, 1) != OGG_THEORA_OK);
    ogg_theora_plan_destroy(NULL);
    /* Same FILE pointer as source/output is rejected. */
    rc = create_path("tests/fixtures/frames.ogv", &cut, 1, &plan, &in);
    TASK_CHECK(rc == OGG_THEORA_OK && plan && in);
    if (rc == 0) {
        TASK_CHECK(ogg_theora_plan_write(plan, in, 1) != OGG_THEORA_OK);
        TASK_CHECK(ogg_theora_plan_write(plan, NULL, 1) != OGG_THEORA_OK);
        /* A normal output still works after the rejected alias call. */
        {
            tfile tf; tf_init(&tf);
            TASK_CHECK(write_plan_parse(plan, 7, &tf) == 0);
            TASK_CHECK(tf.npk == 5);
            tf_free(&tf);
        }
        ogg_theora_plan_destroy(plan);
        fclose(in);
    }
    fclose(out);
    return 0;
}

/* ================================================================== */
/* Registration                                                         */
/* ================================================================== */

const struct task_case task_cases[] = {
    /* anchors */
    { "anchors", "fixture_cut_0_2_payload_clock",   case_anchors_fixture_02 },
    { "anchors", "fixture_gop_end_boundary",         case_anchors_fixture_gop_end },
    { "anchors", "fixture_all_12_frames_anchor",     case_anchors_fixture_all12 },
    { "anchors", "synthetic_multipage_output",      case_anchors_multipage_output },
    { "anchors", "minus_one_continuation_setup",     case_anchors_minus_one_continuation },
    { "anchors", "shift5_mid_gop_granule",           case_anchors_shift5_midgop },
    { "anchors", "cross_page_frame_minus_one",       case_anchors_cross_page_frame },

    /* montage */
    { "montage", "three_streams_distinct_comments",  case_montage_three_comments },
    { "montage", "reverse_overlap_repeat_cuts",       case_montage_reverse_overlap_repeat },
    { "montage", "gop_end_zero_duplicate_frame",    case_montage_gop_end_and_empty },
    { "montage", "same_plan_different_serials",      case_montage_serial_reuse },
    { "montage", "fixture_reverse_cut_order",        case_montage_fixture_reverse },

    /* errors */
    { "errors", "bad_crc_rejected",                  case_errors_bad_crc },
    { "errors", "bad_anchor_rejected",                case_errors_bad_anchor },
    { "errors", "lost_page_hole_rejected",           case_errors_lost_page },
    { "errors", "non_key_begin_rejected",            case_errors_non_key_begin },
    { "errors", "empty_and_inverted_cut",            case_errors_empty_inverted },
    { "errors", "out_of_range_cut",                  case_errors_out_of_range },
    { "errors", "bad_theora_version",                case_errors_bad_version },
    { "errors", "zero_frame_rate",                  case_errors_zero_fps },
    { "errors", "illegal_shift_gop_fit",             case_errors_illegal_shift },
    { "errors", "orphan_continuation_page",          case_errors_orphan_continuation },
    { "errors", "trailing_bytes_and_truncation",     case_errors_trailing_and_truncated },
    { "errors", "interleaved_streams_rejected",      case_errors_interleaved_streams },
    { "errors", "write_failure_then_retry",          case_errors_write_failure_retry },
    { "errors", "null_args_and_source_output_alias", case_errors_alias_and_null },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

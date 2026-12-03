/*
 * FLVMeta --stitch task test suite.
 *
 * Three groups registered through task_support/check.h:
 *
 *   namespace  independent parsing of the merged configuration record,
 *              parameter set / slice identifiers, Exp-Golomb bit-length
 *              changes and the 1/2/4-byte NAL length field variants
 *   media      end-to-end CLI stitching followed by single-context h264bsd
 *              boundary decoding, comparing every frame against the
 *              per-segment reference streams, including POC type 0, DPB
 *              capacity changes and coded-size/cropping differences
 *   index      AMF keyframe indices, rewritten lengths, timing and the
 *              rule that a rejected stitch leaves the old output in place
 *
 * The h264bsd driving logic lives in task_support/stitch_decode.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "check.h"
#include "stitch_decode.h"

#define FLVMETA "./.task-build/cmake/src/flvmeta"
#define WORKDIR ".task-build/stitch-tests"
#define FIX "task_tests/fixtures"

/* hard invariant for test helpers whose signature cannot return an int */
#define REQUIRE(x) do { if (!(x)) { \
        fprintf(stderr, "REQUIRE failed: %s (%s:%d)\n", #x, __FILE__, __LINE__); \
        exit(2); } } while (0)

/* --------------------------- small utilities --------------------------- */

static void run_cmd(const char *cmd) {
    int rc = system(cmd);
    if (rc != 0) {
        fprintf(stderr, "command failed (%d): %s\n", rc, cmd);
        exit(2);
    }
}

static int run_cmd_rc(const char *cmd) {
    int rc = system(cmd);
    if (rc == -1) return -1;
#ifdef WEXITSTATUS
    return WEXITSTATUS(rc);
#else
    return (rc >> 8) & 0xFF;
#endif
}

static void write_manifest(const char *path, const char *a, unsigned da,
                           const char *b, unsigned db) {
    FILE *f = fopen(path, "wb");
    REQUIRE(f != NULL);
    fprintf(f, "%s\t%u\n%s\t%u\n", a, da, b, db);
    fclose(f);
}

static unsigned be24(const unsigned char *p) {
    return ((unsigned)p[0] << 16) | ((unsigned)p[1] << 8) | p[2];
}
static unsigned be32(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16)
         | ((unsigned)p[2] << 8) | p[3];
}
static int32_t sbe24(const unsigned char *p) {
    unsigned v = be24(p);
    return v & 0x800000 ? (int32_t)(v | 0xFF000000) : (int32_t)v;
}

static unsigned char *read_all(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long n;
    unsigned char *b;
    REQUIRE(f != NULL);
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (unsigned char *)malloc((size_t)n);
    REQUIRE(b != NULL && fread(b, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    *len = (size_t)n;
    return b;
}

/* ----------------------- FLV structure inspection ---------------------- */

typedef struct flv_packet {
    unsigned char type;
    unsigned ts;
    unsigned body_len;
    const unsigned char *body;
} flv_packet;

typedef struct flv_scan {
    flv_packet *pk;
    unsigned count;
} flv_scan;

static flv_scan scan_flv(const unsigned char *buf, size_t len) {
    flv_scan s;
    size_t pos = 13;
    unsigned cap = 16;
    REQUIRE(len >= 13 && !memcmp(buf, "FLV", 3));
    s.pk = (flv_packet *)malloc(cap * sizeof(flv_packet));
    s.count = 0;
    while (pos + 11 + 4 <= len) {
        const unsigned char *tag = buf + pos;
        flv_packet p;
        unsigned body_len = be24(tag + 1);
        unsigned prev;
        if (pos + 11 + body_len + 4 > len) break;
        prev = be32(tag + 11 + body_len);
        REQUIRE(prev == body_len + 11);
        p.type = tag[0];
        p.ts = be24(tag + 4) | ((unsigned)tag[7] << 24);
        p.body_len = body_len;
        p.body = tag + 11;
        if (s.count == cap) {
            cap *= 2;
            s.pk = (flv_packet *)realloc(s.pk, cap * sizeof(flv_packet));
            REQUIRE(s.pk != NULL);
        }
        s.pk[s.count++] = p;
        pos += 11 + body_len + 4;
    }
    REQUIRE(pos == len);
    return s;
}

/* locate the sole configuration record body payload (after the 5-byte
   video tag prefix) */
static const unsigned char *find_avcc(const flv_scan *s, size_t *avcc_len) {
    unsigned i;
    for (i = 0; i < s->count; i++) {
        if (s->pk[i].type == 9 && s->pk[i].body_len >= 12
            && s->pk[i].body[1] == 0) {
            *avcc_len = s->pk[i].body_len - 5;
            return s->pk[i].body + 5;
        }
    }
    return NULL;
}

/* parse an avcC into flat SPS/PPS byte arrays (2-byte length prefixed in
   the record) */
typedef struct ps_entry {
    const unsigned char *nal;
    unsigned len;
} ps_entry;

typedef struct avcc_parse {
    unsigned nal_len_size;
    ps_entry sps[32]; unsigned nsps;
    ps_entry pps[256]; unsigned npps;
} avcc_parse;

static avcc_parse parse_avcc(const unsigned char *r, size_t len) {
    avcc_parse a;
    size_t pos = 6;
    unsigned i, c;
    memset(&a, 0, sizeof(a));
    REQUIRE(len >= 7 && r[0] == 1);
    a.nal_len_size = (r[4] & 3) + 1;
    c = r[5] & 31;
    REQUIRE(c > 0 && c <= 32);
    for (i = 0; i < c; i++) {
        unsigned L;
        REQUIRE(pos + 2 <= len);
        L = (r[pos] << 8) | r[pos + 1]; pos += 2;
        REQUIRE(pos + L <= len);
        a.sps[a.nsps].nal = r + pos;
        a.sps[a.nsps].len = L;
        a.nsps++;
        pos += L;
    }
    REQUIRE(pos < len);
    c = r[pos++];
    REQUIRE(c > 0);
    for (i = 0; i < c; i++) {
        unsigned L;
        REQUIRE(pos + 2 <= len);
        L = (r[pos] << 8) | r[pos + 1]; pos += 2;
        REQUIRE(pos + L <= len);
        a.pps[a.npps].nal = r + pos;
        a.pps[a.npps].len = L;
        a.npps++;
        pos += L;
    }
    REQUIRE(pos == len);
    return a;
}

/* minimal AMF0 reader for the fields asserted by the index group */
static const unsigned char *amf_skip(const unsigned char *p,
                                     const unsigned char *end);

static double amf_number(const unsigned char *p) {
    /* assemble the big-endian IEEE-754 value through an integer first;
       direct memcpy would rely on the host's byte order */
    unsigned long long bits = 0;
    double d;
    int i;
    for (i = 0; i < 8; i++)
        bits = (bits << 8) | p[i];
    memcpy(&d, &bits, 8);
    return d;
}

static int double_near(double a, double b) {
    double d = a - b;
    if (d < 0) d = -d;
    return d < 1e-9;
}

/* find a named number property inside an AMF0 ECMA array region */
static int amf_find_number(const unsigned char *p, const unsigned char *end,
                           const char *name, double *value) {
    if (p + 5 <= end && *p == 0x08)
        p += 5; /* AMF0 ECMA array marker + count */
    while (p + 3 <= end) {
        unsigned nlen;
        if (p + 3 <= end && p[0] == 0 && p[1] == 0 && p[2] == 9)
            return 0; /* object end */
        if (p + 2 > end) return 0;
        nlen = (p[0] << 8) | p[1];
        p += 2;
        if (p + nlen > end) return 0;
        if (nlen == strlen(name) && !memcmp(p, name, nlen)) {
            p += nlen;
            if (p >= end || *p != 0x00) return 0;
            *value = amf_number(p + 1);
            return 1;
        }
        p += nlen;
        p = amf_skip(p, end);
        if (p == NULL) return 0;
    }
    return 0;
}

static const unsigned char *amf_skip(const unsigned char *p,
                                     const unsigned char *end) {
    unsigned char type;
    if (p >= end) return NULL;
    type = *p++;
    switch (type) {
        case 0x00: return p + 8;
        case 0x01: return p + 1;
        case 0x02: {
            unsigned n = (p[0] << 8) | p[1];
            return p + 2 + n;
        }
        case 0x03:
        case 0x08: {
            unsigned long count = 0;
            if (type == 0x08) {
                if (p + 4 > end) return NULL;
                count = ((unsigned long)p[0] << 24) | (p[1] << 16)
                      | (p[2] << 8) | p[3];
                p += 4;
            }
            for (;;) {
                if (p + 3 <= end && p[0] == 0 && p[1] == 0 && p[2] == 9)
                    return p + 3;
                if (p + 2 > end) return NULL;
                {
                    unsigned nlen = (p[0] << 8) | p[1];
                    p += 2 + nlen;
                    p = amf_skip(p, end);
                    if (p == NULL) return NULL;
                }
                if (type == 0x03) {
                    if (p + 3 <= end && p[0] == 0 && p[1] == 0 && p[2] == 9)
                        return p + 3;
                }
                (void)count;
            }
        }
        case 0x0A: {
            unsigned long count = ((unsigned long)p[0] << 24) | (p[1] << 16)
                                | (p[2] << 8) | p[3];
            unsigned long i;
            p += 4;
            for (i = 0; i < count; i++) {
                p = amf_skip(p, end);
                if (p == NULL) return NULL;
            }
            return p;
        }
        case 0x05:
        case 0x06: return p;
        default: return NULL;
    }
}

/* --------------------------- per-group helpers -------------------------- */

static void setup_workdir(void) {
    run_cmd("rm -rf " WORKDIR " && mkdir -p " WORKDIR);
}

static void stitch_ok(const char *manifest, const char *out) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), FLVMETA " --stitch %s %s", manifest, out);
    REQUIRE(run_cmd_rc(cmd) == 0);
}

static void stitch_fail(const char *manifest, const char *out) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), FLVMETA " --stitch %s %s", manifest, out);
    REQUIRE(run_cmd_rc(cmd) != 0);
}

#include "stitch_cases_namespace.inc"
#include "stitch_cases_media.inc"
#include "stitch_cases_index.inc"

/* ------------------------------- registry ------------------------------- */

/* label is the printed group name; fn is the C identifier prefix */
#define CASE(label, fn, n) { #label, #n, case_##fn##_##n },

const struct task_case task_cases[] = {
    NAMESPACE_CASES
    MEDIA_CASES
    INDEX_CASES
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

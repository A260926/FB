/*
 * Contract and memory-safety regression for the bounds-checked MQTT5
 * property decoder and the MQTT5 PUBLISH receive path.
 *
 * All work is in local, guarded buffers; nothing opens a socket or a file.
 * Expected bytes are hand-written or produced by the independent model in
 * mqtt_property_fuzz.h, never by the codec under test.
 */
#include "mongoose.h"
#include "mqtt_property_fuzz.h"
#include "../task_support/check.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>

#define GUARD 8
#define OFF 16  /* Offset of the property section inside guarded buffers */

/* ---- small independent byte builders ------------------------------------ */

struct pb {
  uint8_t *buf;
  size_t len;
};

static void pb_u16(struct pb *b, uint16_t v) {
  mf_put16(b->buf + b->len, v);
  b->len += 2;
}

static void pb_raw(struct pb *b, const void *p, size_t n) {
  memcpy(b->buf + b->len, p, n);
  b->len += n;
}

/* ---- guard helpers ------------------------------------------------------- */

static void guards_fill(uint8_t *b, size_t n) {
  size_t i;
  for (i = 0; i < GUARD; i++) {
    b[i] = (uint8_t) (0xC0 + i);
    b[n - GUARD + i] = (uint8_t) (0xD0 + i);
  }
}

static int guards_ok(const uint8_t *b, size_t n) {
  size_t i;
  for (i = 0; i < GUARD; i++) {
    if (b[i] != (uint8_t) (0xC0 + i)) return 0;
    if (b[n - GUARD + i] != (uint8_t) (0xD0 + i)) return 0;
  }
  return 1;
}

static struct mg_mqtt_message msg_over(uint8_t *buf, size_t buflen,
                                       size_t start, size_t size) {
  struct mg_mqtt_message m;
  memset(&m, 0, sizeof(m));
  m.dgram.buf = (char *) buf;
  m.dgram.len = buflen;
  m.props_start = start;
  m.props_size = size;
  return m;
}

/* Place a hand-written section into a guarded buffer and describe it. */
static struct mg_mqtt_message section_msg(const uint8_t *sec, size_t sec_len,
                                          uint8_t *buf, size_t buflen,
                                          size_t *out_start) {
  memset(buf, 0, buflen);
  guards_fill(buf, buflen);
  memcpy(buf + OFF, sec, sec_len);
  if (out_start) *out_start = OFF;
  return msg_over(buf, buflen, OFF, sec_len);
}

static int prop_is_blank(const struct mg_mqtt_prop *p) {
  return p->iv == 0 && p->key.buf == NULL && p->key.len == 0 &&
         p->val.buf == NULL && p->val.len == 0;
}

/* A property output bracketed by canaries, so an over/under-write of the
 * output struct is caught just like an over-read of the input buffer. */
struct prop_canary {
  uint64_t pre;
  struct mg_mqtt_prop prop;
  uint64_t post;
};

static void canary_arm(struct prop_canary *c, uint8_t fill) {
  c->pre = 0x5152535455565758ULL;
  c->post = 0x6162636465666768ULL;
  memset(&c->prop, fill, sizeof(c->prop));
}

static int canary_ok(const struct prop_canary *c) {
  return c->pre == 0x5152535455565758ULL &&
         c->post == 0x6162636465666768ULL;
}

/* ============================= values ==================================== */

static int case_values_byte_short_int(void) {
  static const uint8_t sec[] = {
      0x01, 0xCD,                         /* byte: payload format indicator */
      0x13, 0x12, 0x34,                   /* short: server keep alive       */
      0x02, 0xDE, 0xAD, 0xBE, 0xEF};      /* int: message expiry interval   */
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0;
  int rc;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  memset(&p, 0, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 1 && ofs == 2);
  TASK_CHECK(p.id == 0x01 && p.iv == 0xCD && prop_is_blank(&p) == 0);
  TASK_CHECK(p.key.len == 0 && p.val.len == 0);
  memset(&p, 0, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 1 && ofs == 5);
  TASK_CHECK(p.id == 0x13 && p.iv == 0x1234 && p.key.len == 0 &&
             p.val.len == 0);
  memset(&p, 0, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 1 && ofs == 10);
  TASK_CHECK(p.id == 0x02 && p.iv == 0xDEADBEEFu && p.key.len == 0 &&
             p.val.len == 0);
  memset(&p, 0x55, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 0 && ofs == sizeof(sec));  /* Clean end, prop untouched */
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_varint_widths(void) {
  static const struct {
    uint8_t wire[5];
    size_t wire_len;
    uint32_t value;
  } cases[] = {
      {{0x00}, 1, 0u},
      {{0x7F}, 1, 127u},
      {{0x80, 0x01}, 2, 128u},
      {{0xFF, 0x7F}, 2, 16383u},
      {{0x80, 0x80, 0x01}, 3, 16384u},
      {{0xFF, 0xFF, 0x7F}, 3, 2097151u},
      {{0x80, 0x80, 0x80, 0x01}, 4, 2097152u},
      {{0xFF, 0xFF, 0xFF, 0x7F}, 4, 268435455u},
  };
  uint8_t sec[64];
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t i, ofs = 0, sec_len = 0;

  for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    sec[sec_len++] = 0x0B;  /* subscription identifier */
    memcpy(sec + sec_len, cases[i].wire, cases[i].wire_len);
    sec_len += cases[i].wire_len;
  }
  m = section_msg(sec, sec_len, buf, sizeof(buf), NULL);
  for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    memset(&p, 0, sizeof(p));
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
    TASK_CHECK(p.id == 0x0B && p.iv == cases[i].value);
  }
  TASK_CHECK(ofs == sec_len);
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0);
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_strings(void) {
  static const uint8_t sec[] = {
      0x03, 0x00, 0x02, 'h', 'i',        /* content type "hi" */
      0x03, 0x00, 0x00};                 /* empty content type */
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0;
  int rc;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  memset(&p, 0, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 1 && ofs == 5);
  TASK_CHECK(p.id == 0x03 && p.iv == 0 && p.key.len == 0);
  TASK_CHECK(p.val.len == 2 && p.val.buf == (char *) buf + OFF + 3);
  TASK_CHECK(memcmp(p.val.buf, "hi", 2) == 0);
  memset(&p, 0, sizeof(p));
  rc = mg_mqtt_prop_next(&m, &p, &ofs);
  TASK_CHECK(rc == 1 && ofs == sizeof(sec));
  TASK_CHECK(p.id == 0x03 && p.val.len == 0 &&
             p.val.buf == (char *) buf + OFF + 8);  /* Zero length is valid */
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_binary_zeros(void) {
  /* Correlation data with embedded NUL bytes that must be preserved. */
  static const uint8_t sec[] = {
      0x09, 0x00, 0x03, 0x00, 0x41, 0x00,
      0x09, 0x00, 0x00};
  static const uint8_t want[] = {0x00, 0x41, 0x00};
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 && ofs == 6);
  TASK_CHECK(p.id == 0x09 && p.val.len == 3);
  TASK_CHECK(memcmp(p.val.buf, want, 3) == 0);  /* NUL bytes retained */
  TASK_CHECK(p.iv == 0 && p.key.len == 0);
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 &&
             ofs == sizeof(sec));
  TASK_CHECK(p.id == 0x09 && p.val.len == 0);  /* Empty binary is valid */
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_pairs(void) {
  static const uint8_t sec[] = {
      0x26, 0x00, 0x02, 'k', '1', 0x00, 0x02, 'v', '1', /* ("k1","v1") */
      0x26, 0x00, 0x00, 0x00, 0x01, 'x',                 /* ("","x")    */
      0x26, 0x00, 0x01, 'y', 0x00, 0x00,                 /* ("y","")    */
      0x26, 0x00, 0x00, 0x00, 0x00};                     /* ("","")     */
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 && ofs == 9);
  TASK_CHECK(p.id == 0x26 && p.iv == 0);
  TASK_CHECK(p.key.len == 2 && memcmp(p.key.buf, "k1", 2) == 0);
  TASK_CHECK(p.val.len == 2 && memcmp(p.val.buf, "v1", 2) == 0);
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 && ofs == 15);
  TASK_CHECK(p.key.len == 0 && p.val.len == 1 && p.val.buf[0] == 'x');
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 && ofs == 21);
  TASK_CHECK(p.key.len == 1 && p.key.buf[0] == 'y' && p.val.len == 0);
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 &&
             ofs == sizeof(sec));
  TASK_CHECK(p.key.len == 0 && p.val.len == 0);
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_mixed_and_repeated(void) {
  /* byte, user prop, int, repeated same user prop, short, string. */
  static const uint8_t sec[] = {
      0x01, 0x01,
      0x26, 0x00, 0x01, 'a', 0x00, 0x01, 'b',
      0x02, 0x00, 0x00, 0x00, 0x64,
      0x26, 0x00, 0x01, 'a', 0x00, 0x01, 'b',
      0x13, 0x00, 0x0A,
      0x03, 0x00, 0x01, 'z'};
  static const uint8_t ids[] = {0x01, 0x26, 0x02, 0x26, 0x13, 0x03};
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0, i;
  size_t legacy = 0, legacy_prev = 0;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  for (i = 0; i < sizeof(ids); i++) {
    memset(&p, 0, sizeof(p));
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
    TASK_CHECK(p.id == ids[i]);
    if (ids[i] == 0x26) {  /* Repeated user property with identical bytes */
      TASK_CHECK(p.key.len == 1 && p.key.buf[0] == 'a');
      TASK_CHECK(p.val.len == 1 && p.val.buf[0] == 'b');
    }
    /* The legacy iterator follows the same safe path and offsets. */
    {
      struct mg_mqtt_prop lp;
      memset(&lp, 0, sizeof(lp));
      legacy = mg_mqtt_next_prop(&m, &lp, legacy_prev);
      TASK_CHECK(legacy > 0 && legacy == ofs && lp.id == ids[i]);
      legacy_prev = legacy;
    }
  }
  TASK_CHECK(ofs == sizeof(sec));
  TASK_CHECK(mg_mqtt_next_prop(&m, &p, legacy) == 0);  /* End: returns 0 */
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_values_no_stale_views(void) {
  uint8_t buf[OFF + 32 + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs;
  static const uint8_t byte_sec[] = {0x01, 0x07};
  static const uint8_t str_sec[] = {0x03, 0x00, 0x01, 'q'};
  static const uint8_t pair_sec[] = {0x26, 0x00, 0x01, 'k',
                                     0x00, 0x01, 'v'};

  /* A numeric property clears string views left from a previous decode. */
  m = section_msg(str_sec, sizeof(str_sec), buf, sizeof(buf), NULL);
  ofs = 0;
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
  TASK_CHECK(p.val.len == 1 && p.val.buf[0] == 'q');
  m = section_msg(byte_sec, sizeof(byte_sec), buf, sizeof(buf), NULL);
  ofs = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
  TASK_CHECK(p.id == 0x01 && p.iv == 0x07);
  TASK_CHECK(p.val.buf == NULL && p.val.len == 0 && p.key.buf == NULL &&
             p.key.len == 0);

  /* A string property clears the integer and any key. */
  m = section_msg(pair_sec, sizeof(pair_sec), buf, sizeof(buf), NULL);
  ofs = 0;
  memset(&p, 0, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
  TASK_CHECK(p.key.buf[0] == 'k' && p.val.buf[0] == 'v');
  m = section_msg(str_sec, sizeof(str_sec), buf, sizeof(buf), NULL);
  ofs = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
  TASK_CHECK(p.iv == 0 && p.key.buf == NULL && p.key.len == 0);
  TASK_CHECK(p.val.len == 1 && p.val.buf[0] == 'q');
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

/* ============================ boundaries ================================= */

/* One representative, non-trivial property of each of the seven kinds. */
static const uint8_t b_byte[] = {0x01, 0xAB};
static const uint8_t b_short[] = {0x13, 0x12, 0x34};
static const uint8_t b_int[] = {0x02, 0x01, 0x02, 0x03, 0x04};
static const uint8_t b_varint[] = {0x0B, 0x80, 0x80, 0x01};
static const uint8_t b_string[] = {0x03, 0x00, 0x03, 'a', 'b', 'c'};
static const uint8_t b_binary[] = {0x09, 0x00, 0x02, 0x00, 0xFF};
static const uint8_t b_pair[] = {0x26, 0x00, 0x01, 'k', 0x00, 0x01, 'v'};

struct b_case {
  const uint8_t *sec;
  size_t len;
};

static int case_boundaries_truncation(void) {
  static const struct b_case cases[] = {
      {b_byte, sizeof(b_byte)},     {b_short, sizeof(b_short)},
      {b_int, sizeof(b_int)},       {b_varint, sizeof(b_varint)},
      {b_string, sizeof(b_string)}, {b_binary, sizeof(b_binary)},
      {b_pair, sizeof(b_pair)}};
  size_t ci;
  for (ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
    const uint8_t *sec = cases[ci].sec;
    size_t full = cases[ci].len, cut;
    for (cut = 0; cut < full; cut++) {
      /* Logical end: payload bytes stay physically present but outside the
       * declared section and must never be borrowed to finish a property. */
      size_t buflen = OFF + full + 16 + GUARD;
      uint8_t *big = (uint8_t *) malloc(buflen);
      uint8_t *tight;
      struct mg_mqtt_message m, tm;
      struct prop_canary out, tout;
      size_t ofs = 0, tofs = 0;
      int rc;
      TASK_CHECK(big != NULL);
      memset(big, 0, buflen);
      guards_fill(big, buflen);
      memcpy(big + OFF, sec, full);
      memset(big + OFF + full, 0xEE, 16);  /* Payload / next-packet bytes */
      m = msg_over(big, buflen, OFF, cut);
      canary_arm(&out, 0x33);
      rc = mg_mqtt_prop_next(&m, &out.prop, &ofs);
      if (cut == 0) {
        TASK_CHECK(rc == 0 && ofs == 0);  /* Empty section: clean end */
      } else {
        struct mg_mqtt_prop snap;
        memset(&snap, 0x33, sizeof(snap));
        TASK_CHECK(rc == -1 && ofs == 0); /* Incomplete: atomic failure */
        TASK_CHECK(memcmp(&out.prop, &snap, sizeof(snap)) == 0);
      }
      TASK_CHECK(canary_ok(&out));        /* Output canaries untouched */
      /* Physical end: exactly-sized allocation, ASan must see no over-read. */
      if (cut > 0) {
        tight = (uint8_t *) malloc(cut);
        TASK_CHECK(tight != NULL);
        memcpy(tight, sec, cut);
        memset(&tm, 0, sizeof(tm));
        tm.dgram.buf = (char *) tight;
        tm.dgram.len = cut;
        tm.props_start = 0;
        tm.props_size = cut;
        canary_arm(&tout, 0x44);
        rc = mg_mqtt_prop_next(&tm, &tout.prop, &tofs);
        TASK_CHECK(rc == -1 && tofs == 0);
        {
          struct mg_mqtt_prop snap;
          memset(&snap, 0x44, sizeof(snap));
          TASK_CHECK(memcmp(&tout.prop, &snap, sizeof(snap)) == 0);
        }
        TASK_CHECK(canary_ok(&tout));
        free(tight);
      }
      TASK_CHECK(guards_ok(big, buflen));
      free(big);
    }
    /* A full section ending exactly at the logical end decodes, and the
     * returned view stays inside the section despite following payload. */
    {
      size_t buflen = OFF + full + 16 + GUARD;
      uint8_t *big = (uint8_t *) malloc(buflen);
      struct mg_mqtt_message m;
      struct prop_canary out;
      size_t ofs = 0;
      const uint8_t *lo, *hi;
      TASK_CHECK(big != NULL);
      memset(big, 0, buflen);
      guards_fill(big, buflen);
      memcpy(big + OFF, sec, full);
      memset(big + OFF + full, 0xEE, 16);
      m = msg_over(big, buflen, OFF, full);
      canary_arm(&out, 0x55);
      TASK_CHECK(mg_mqtt_prop_next(&m, &out.prop, &ofs) == 1 &&
                 ofs == full);
      TASK_CHECK(canary_ok(&out));  /* Successful write stays in its struct */
      lo = big + OFF;
      hi = big + OFF + full;
      if (out.prop.val.len)
        TASK_CHECK((const uint8_t *) out.prop.val.buf >= lo &&
                   (const uint8_t *) out.prop.val.buf + out.prop.val.len <=
                       hi);
      if (out.prop.key.len)
        TASK_CHECK((const uint8_t *) out.prop.key.buf >= lo &&
                   (const uint8_t *) out.prop.key.buf + out.prop.key.len <=
                       hi);
      TASK_CHECK(guards_ok(big, buflen));
      free(big);
    }
  }
  return 0;
}

static int case_boundaries_ends_and_offsets(void) {
  static const uint8_t sec[] = {0x01, 0x07};  /* One two-byte property */
  uint8_t buf[OFF + sizeof(sec) + 32];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p, snap;
  size_t ofs;

  m = section_msg(sec, sizeof(sec), buf, sizeof(buf), NULL);
  /* Empty section: offset 0 is a clean end. */
  {
    struct mg_mqtt_message empty = m;
    empty.props_size = 0;
    ofs = 0;
    memset(&p, 0x55, sizeof(p));
    snap = p;
    TASK_CHECK(mg_mqtt_prop_next(&empty, &p, &ofs) == 0 && ofs == 0);
    TASK_CHECK(memcmp(&p, &snap, sizeof(p)) == 0);
    ofs = 1;  /* Any offset inside an empty section is past the end. */
    TASK_CHECK(mg_mqtt_prop_next(&empty, &p, &ofs) == -1 && ofs == 1);
  }
  /* Exact end and one-past-the-end on a real section. */
  ofs = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1 && ofs == 2);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0 && ofs == 2);
  ofs = 3;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1 && ofs == 3);
  ofs = SIZE_MAX;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1 && ofs == SIZE_MAX);
  TASK_CHECK(guards_ok(buf, sizeof(buf)));
  return 0;
}

static int case_boundaries_huge_descriptions(void) {
  uint8_t buf[64];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs;
  static const size_t huge[] = {SIZE_MAX, SIZE_MAX - 1, SIZE_MAX / 2,
                                (SIZE_MAX >> 1) + 1u};
  size_t i;

  memset(buf, 0x11, sizeof(buf));
  for (i = 0; i < sizeof(huge) / sizeof(huge[0]); i++) {
    /* Huge props_start must be rejected by count comparison, not pointer math. */
    memset(&m, 0, sizeof(m));
    m.dgram.buf = (char *) buf;
    m.dgram.len = sizeof(buf);
    m.props_start = huge[i];
    m.props_size = 0;
    ofs = 0;
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1);
    /* Huge props_size on a small, valid props_start. */
    m.props_start = 8;
    m.props_size = huge[i];
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1);
    /* Section that would start inside the dgram but run past its end. */
    m.props_start = sizeof(buf);
    m.props_size = 1;
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1);
  }
  /* props_start exactly at dgram.len with an empty section is a clean end. */
  memset(&m, 0, sizeof(m));
  m.dgram.buf = (char *) buf;
  m.dgram.len = sizeof(buf);
  m.props_start = sizeof(buf);
  m.props_size = 0;
  ofs = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0);
  return 0;
}

static int case_boundaries_null_and_bad_ids(void) {
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0;
  uint8_t buf[OFF + 16];

  memset(&m, 0, sizeof(m));
  m.dgram.buf = (char *) buf;
  m.dgram.len = sizeof(buf);
  m.props_start = OFF;
  /* NULL pointer arguments are rejected without dereferencing. */
  TASK_CHECK(mg_mqtt_prop_next(NULL, &p, &ofs) == -1);
  TASK_CHECK(mg_mqtt_prop_next(&m, NULL, &ofs) == -1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, NULL) == -1);
  TASK_CHECK(mg_mqtt_next_prop(NULL, &p, 0) == 0);
  TASK_CHECK(mg_mqtt_next_prop(&m, NULL, 0) == 0);
  /* NULL dgram with zero length and an empty section: clean end, no deref. */
  memset(&m, 0, sizeof(m));
  m.dgram.buf = NULL;
  m.dgram.len = 0;
  m.props_start = 0;
  m.props_size = 0;
  ofs = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0);
  /* NULL dgram but a non-empty section must fail, not dereference. */
  m.props_size = 1;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == -1);

  /* Unknown identifier, identifier-only section, and a non-terminating
   * variable integer are all malformed and leave the output untouched. */
  {
    static const uint8_t unknown[] = {0x7F};
    static const uint8_t only_id[] = {0x02};
    static const uint8_t runaway[] = {0x0B, 0x80, 0x80, 0x80, 0x80};
    static const struct {
      const uint8_t *s;
      size_t n;
    } bad[] = {{unknown, 1}, {only_id, 1}, {runaway, 5}};
    size_t i;
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
      struct mg_mqtt_message bm =
          section_msg(bad[i].s, bad[i].n, buf, sizeof(buf), NULL);
      struct mg_mqtt_prop snap;
      ofs = 0;
      memset(&p, 0x66, sizeof(p));
      snap = p;
      TASK_CHECK(mg_mqtt_prop_next(&bm, &p, &ofs) == -1 && ofs == 0);
      TASK_CHECK(memcmp(&p, &snap, sizeof(p)) == 0);
    }
  }
  return 0;
}

/* ============================== framing ================================== */

/* Build a PUBLISH packet: fixed header, topic, optional packet id, property
 * length + section, and payload. */
static size_t build_publish(uint8_t *out, uint8_t qos, const char *topic,
                            uint16_t pkt_id, const uint8_t *props,
                            size_t props_len_with_length,
                            const uint8_t *payload, size_t payload_len) {
  uint8_t body[256];
  struct pb b = {body, 0};
  size_t tlen = strlen(topic);
  pb_u16(&b, (uint16_t) tlen);
  pb_raw(&b, topic, tlen);
  if (qos > 0) pb_u16(&b, pkt_id);
  pb_raw(&b, props, props_len_with_length);
  pb_raw(&b, payload, payload_len);
  out[0] = (uint8_t) (0x30 | (qos << 1));
  {
    size_t h = 1 + mf_enc_vbi(out + 1, (uint32_t) b.len);
    memcpy(out + h, body, b.len);
    return h + b.len;
  }

}

static int case_framing_zero_prop_empty_payload(void) {
  uint8_t pkt[64];
  static const uint8_t props[] = {0x00};  /* Property length = 0 */
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0, n;

  n = build_publish(pkt, 0, "a", 0, props, sizeof(props), NULL, 0);
  TASK_CHECK(n == 6);
  TASK_CHECK(mg_mqtt_parse(pkt, n, 5, &m) == MQTT_OK);
  TASK_CHECK(m.cmd == MQTT_CMD_PUBLISH && m.qos == 0);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.props_size == 0 && m.data.len == 0);
  TASK_CHECK(m.dgram.len == n);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0);

  /* Zero properties with a single-byte payload: the property length is still
   * decoded, never skipped because only one byte remains. */
  n = build_publish(pkt, 0, "a", 0, props, sizeof(props),
                    (const uint8_t *) "q", 1);
  TASK_CHECK(mg_mqtt_parse(pkt, n, 5, &m) == MQTT_OK);
  TASK_CHECK(m.props_size == 0 && m.data.len == 1 && m.data.buf[0] == 'q');
  TASK_CHECK(m.dgram.len == n);
  return 0;
}

static int case_framing_malformed_fields(void) {
  struct mg_mqtt_message m;
  /* Complete fixed-header packets whose variable header is broken. */
  static const uint8_t bad_proplen[] = {0x30, 0x04, 0x00, 0x01, 'a',
                                        0x80}; /* varint never terminates */
  static const uint8_t topic_overrun[] = {0x30, 0x04, 0x00, 0x05, 'a',
                                          'b'}; /* topic claims 5 bytes   */
  static const uint8_t missing_pktid[] = {0x32, 0x03, 0x00, 0x01,
                                          'a'}; /* QoS1, no packet id     */
  size_t i;
  static const struct {
    const uint8_t *pkt;
    size_t len;
  } mal[] = {{bad_proplen, sizeof(bad_proplen)},
             {topic_overrun, sizeof(topic_overrun)},
             {missing_pktid, sizeof(missing_pktid)}};

  for (i = 0; i < sizeof(mal) / sizeof(mal[0]); i++) {
    /* Every strict prefix is still in transit (INCOMPLETE)... */
    size_t k;
    for (k = 1; k < mal[i].len; k++)
      TASK_CHECK(mg_mqtt_parse(mal[i].pkt, k, 5, &m) == MQTT_INCOMPLETE);
    /* ...while the fully collected packet is MALFORMED, not OK. */
    TASK_CHECK(mg_mqtt_parse(mal[i].pkt, mal[i].len, 5, &m) ==
               MQTT_MALFORMED);
  }
  return 0;
}

static int case_framing_qos_packet_id(void) {
  uint8_t pkt[128];
  /* Property length 2, then a byte property (id 1, value 1). */
  static const uint8_t props[] = {0x02, 0x01, 0x01};
  static const uint8_t payload[] = {'Z'};
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t ofs = 0, n;

  n = build_publish(pkt, 1, "t", 0x0005, props, sizeof(props), payload,
                    sizeof(payload));
  TASK_CHECK(mg_mqtt_parse(pkt, n, 5, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 1 && m.id == 5);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 't');
  TASK_CHECK(m.props_size == 2);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 1);
  TASK_CHECK(p.id == 1 && p.iv == 1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &ofs) == 0);
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'Z');
  TASK_CHECK(m.dgram.len == n);

  /* QoS 2 keeps the same layout (topic, packet id, properties, payload). */
  n = build_publish(pkt, 2, "t", 0x0102, props, sizeof(props), payload,
                    sizeof(payload));
  TASK_CHECK(mg_mqtt_parse(pkt, n, 5, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 2 && m.id == 0x0102);
  TASK_CHECK(m.props_size == 2 && m.data.len == 1);
  return 0;
}

static int case_framing_malformed_vs_incomplete(void) {
  uint8_t pkt[128];
  /* Property length claims 2 bytes but the section holds an unknown id. */
  static const uint8_t bad_props[] = {0x01, 0x7F};
  struct mg_mqtt_message m;
  size_t full, k;

  full = build_publish(pkt, 0, "a", 0, bad_props, sizeof(bad_props), NULL, 0);
  /* The whole fixed-header packet is present, but its property is bad. */
  TASK_CHECK(mg_mqtt_parse(pkt, full, 5, &m) == MQTT_MALFORMED);
  /* Every strict prefix is merely not-yet-received, never malformed. */
  for (k = 1; k < full; k++)
    TASK_CHECK(mg_mqtt_parse(pkt, k, 5, &m) == MQTT_INCOMPLETE);

  /* A section that declares more bytes than the packet contains, while the
   * fixed-header packet itself is fully collected, is malformed. */
  {
    uint8_t over[64];
    static const uint8_t over_props[] = {0x05, 0x01, 0x01};
    size_t on =
        build_publish(over, 0, "a", 0, over_props, sizeof(over_props), NULL,
                      0);
    TASK_CHECK(mg_mqtt_parse(over, on, 5, &m) == MQTT_MALFORMED);
  }
  return 0;
}

static int case_framing_concatenated_packets(void) {
  uint8_t stream[256];
  static const uint8_t good_props[] = {0x02, 0x01, 0x01};
  static const uint8_t bad_props[] = {0x01, 0x7F};
  struct mg_mqtt_message m;
  size_t first, second, total;

  /* Two good packets: only the first is parsed, with its true length. */
  first = build_publish(stream, 0, "a", 0, good_props, sizeof(good_props),
                        (const uint8_t *) "x", 1);
  second = build_publish(stream + first, 0, "b", 0, good_props,
                         sizeof(good_props), (const uint8_t *) "yy", 2);
  total = first + second;
  TASK_CHECK(mg_mqtt_parse(stream, total, 5, &m) == MQTT_OK);
  TASK_CHECK(m.dgram.len == first);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');

  /* A bad first property cannot be repaired by the bytes of packet two. */
  first = build_publish(stream, 0, "a", 0, bad_props, sizeof(bad_props), NULL,
                        0);
  second = build_publish(stream + first, 0, "b", 0, good_props,
                         sizeof(good_props), (const uint8_t *) "zzzz", 4);
  total = first + second;
  TASK_CHECK(mg_mqtt_parse(stream, total, 5, &m) == MQTT_MALFORMED);
  (void) total;
  return 0;
}

static int case_framing_prefix_enumeration(void) {
  uint8_t pkt[128];
  static const uint8_t props[] = {0x02, 0x01, 0x01};
  struct mg_mqtt_message m;
  size_t full, k;

  full = build_publish(pkt, 1, "top", 0xABCD, props, sizeof(props),
                       (const uint8_t *) "payload", 7);
  for (k = 1; k < full; k++)
    TASK_CHECK(mg_mqtt_parse(pkt, k, 5, &m) == MQTT_INCOMPLETE);
  TASK_CHECK(mg_mqtt_parse(pkt, full, 5, &m) == MQTT_OK);
  TASK_CHECK(m.dgram.len == full);
  TASK_CHECK(m.topic.len == 3 && memcmp(m.topic.buf, "top", 3) == 0);
  TASK_CHECK(m.qos == 1 && m.id == 0xABCD);
  TASK_CHECK(m.props_size == 2 && m.data.len == 7);
  TASK_CHECK(memcmp(m.data.buf, "payload", 7) == 0);
  return 0;
}

static int case_framing_mqtt4_compat(void) {
  /* Hand-written MQTT 3.1.1 packets, including one whose post-topic bytes
   * resemble an MQTT5 property length but must be treated as payload. */
  static const uint8_t v4_basic[] = {0x30, 4, 0x00, 0x01, 'a', 'x'};
  static const uint8_t v4_qos1[] = {0x32, 5, 0x00, 0x01, 'a', 0x00, 0x07};
  static const uint8_t v4_rawzero[] = {0x30, 5, 0x00, 0x01, 'a',
                                       0x00, 'x'};
  struct mg_mqtt_message m;

  TASK_CHECK(mg_mqtt_parse(v4_basic, sizeof(v4_basic), 4, &m) == MQTT_OK);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');
  TASK_CHECK(m.props_size == 0 && m.props_start == 0 && m.dgram.len == 6);

  TASK_CHECK(mg_mqtt_parse(v4_qos1, sizeof(v4_qos1), 4, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 1 && m.id == 7 && m.data.len == 0);

  TASK_CHECK(mg_mqtt_parse(v4_rawzero, sizeof(v4_rawzero), 4, &m) ==
             MQTT_OK);
  TASK_CHECK(m.props_size == 0);  /* No property-length decoding in v4 */
  TASK_CHECK(m.data.len == 2 && m.data.buf[0] == 0x00 &&
             m.data.buf[1] == 'x');
  return 0;
}

/* =============================== fuzz ==================================== */

static int fuzz_partition(unsigned part, unsigned per_part,
                          struct mqtt_fuzz_stats *total) {
  struct mqtt_fuzz_stats st;
  unsigned i;
  memset(&st, 0, sizeof(st));
  for (i = 0; i < per_part; i++) {
    uint32_t seed = 0x9E3779B9u * (uint32_t) (part * per_part + i + 1u) +
                    0x85EBCA77u;
    mqtt_fuzz_run_seed(seed, &st);
    if (st.failed) {
      /* Report the seed and the smallest relevant byte fragment. */
      size_t j;
      fprintf(stderr, "fuzz fail seed=%u index=%zu bytes=", st.seed,
              st.byte_index);
      for (j = 0; j < st.snippet_len; j++)
        fprintf(stderr, "%02x", st.snippet[j]);
      fputc('\n', stderr);
    }
    TASK_CHECK(st.failed == 0);  /* One real assertion per executed input */
  }
  TASK_CHECK(st.inputs == per_part && st.checks > 0);
  printf("FUZZ_PART %u inputs=%zu checks=%zu\n", part, st.inputs, st.checks);
  total->inputs += st.inputs;
  total->checks += st.checks;
  total->failed |= st.failed;
  return 0;
}

static int case_fuzz_0(void) {
  struct mqtt_fuzz_stats total;
  memset(&total, 0, sizeof(total));
  TASK_CHECK(fuzz_partition(0, 64, &total) == 0);
  TASK_CHECK(total.failed == 0);
  return 0;
}

static int case_fuzz_1(void) {
  struct mqtt_fuzz_stats total;
  memset(&total, 0, sizeof(total));
  TASK_CHECK(fuzz_partition(1, 64, &total) == 0);
  TASK_CHECK(total.failed == 0);
  return 0;
}

static int case_fuzz_2(void) {
  struct mqtt_fuzz_stats total;
  memset(&total, 0, sizeof(total));
  TASK_CHECK(fuzz_partition(2, 64, &total) == 0);
  TASK_CHECK(total.failed == 0);
  return 0;
}

static int case_fuzz_3(void) {
  struct mqtt_fuzz_stats total;
  memset(&total, 0, sizeof(total));
  TASK_CHECK(fuzz_partition(3, 64, &total) == 0);
  TASK_CHECK(total.failed == 0);
  return 0;
}

/* ============================ registration ============================== */

const struct task_case task_cases[] = {
    {"values", "byte_short_int", case_values_byte_short_int},
    {"values", "varint_widths", case_values_varint_widths},
    {"values", "strings", case_values_strings},
    {"values", "binary_zeros", case_values_binary_zeros},
    {"values", "string_pairs", case_values_pairs},
    {"values", "mixed_repeated", case_values_mixed_and_repeated},
    {"values", "no_stale_views", case_values_no_stale_views},

    {"boundaries", "truncation", case_boundaries_truncation},
    {"boundaries", "ends_and_offsets", case_boundaries_ends_and_offsets},
    {"boundaries", "huge_descriptions", case_boundaries_huge_descriptions},
    {"boundaries", "null_and_bad_ids", case_boundaries_null_and_bad_ids},

    {"framing", "zero_prop_empty_payload", case_framing_zero_prop_empty_payload},
    {"framing", "malformed_fields", case_framing_malformed_fields},
    {"framing", "qos_packet_id", case_framing_qos_packet_id},
    {"framing", "malformed_vs_incomplete", case_framing_malformed_vs_incomplete},
    {"framing", "concatenated_packets", case_framing_concatenated_packets},
    {"framing", "prefix_enumeration", case_framing_prefix_enumeration},
    {"framing", "mqtt4_compat", case_framing_mqtt4_compat},

    {"fuzz", "partition_0", case_fuzz_0},
    {"fuzz", "partition_1", case_fuzz_1},
    {"fuzz", "partition_2", case_fuzz_2},
    {"fuzz", "partition_3", case_fuzz_3},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

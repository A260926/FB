/*
 * Standalone, in-memory fuzzing core for the bounds-checked MQTT5 property
 * decoder, shared by test/mqtt_property_contract.c (the "fuzz" group) and
 * test/mqtt_property_fuzz.c (which exports LLVMFuzzerTestOneInput).
 *
 * It is deliberately header-only and does no networking and no file access:
 * every input is mapped into a local buffer of at most MF_MAX_BUF bytes and
 * every length perturbation is bounded. The expected values and their wire
 * encoding are produced by the independent model below (its own integer and
 * variable-integer writers and its own type table); the tested mongoose
 * encoder/decoder is never used to generate an expectation.
 */
#ifndef MQTT_PROPERTY_FUZZ_H
#define MQTT_PROPERTY_FUZZ_H

#include "mongoose.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MQTT_FUZZ_SEEDS
/* Fixed corpus size exercised by the normal (non-libFuzzer) test driver. */
#define MQTT_FUZZ_SEEDS 256
#endif

#define MF_MAX_BUF 4096
#define MF_GUARD 8
#define MF_SNIPPET 24
#define MF_MAX_PROPS 8

/* The seven representations supported by mqtt_prop_type_by_id(). */
enum {
  MF_BYTE,
  MF_SHORT,
  MF_INT,
  MF_VARINT,
  MF_STRING,
  MF_BINARY,
  MF_PAIR,
  MF_KINDS
};

/* Independently chosen MQTT5 property identifier for each representation. */
static const uint8_t mf_kind_id[MF_KINDS] = {
    0x01, /* byte   : payload format indicator */
    0x13, /* short  : server keep alive        */
    0x02, /* int    : message expiry interval   */
    0x0B, /* varint : subscription identifier   */
    0x03, /* string : content type              */
    0x09, /* binary : correlation data          */
    0x26  /* pair   : user property              */
};

struct mf_entry {
  unsigned kind;
  uint8_t id;
  uint32_t iv;              /* Numeric value                          */
  size_t start, len;        /* Encoded span inside the section buffer */
  size_t koff, klen;        /* Key span (pair only)                   */
  size_t voff, vlen;        /* Value span (string/binary/pair)        */
};

struct mqtt_fuzz_stats {
  size_t inputs;            /* Inputs actually exercised              */
  size_t checks;            /* Field-level comparisons actually made  */
  int failed;               /* Set once on the first mismatch         */
  uint32_t seed;            /* Seed in play when the failure happened */
  size_t byte_index;        /* Relevant byte index, when known        */
  uint8_t snippet[MF_SNIPPET];
  size_t snippet_len;
};

/* Independent deterministic PRNG: xorshift32, not part of mongoose. */
static inline uint32_t mf_rng(uint32_t *state) {
  uint32_t x = *state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return x;
}

static inline void mf_put16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t) (v >> 8);
  p[1] = (uint8_t) v;
}

static inline void mf_put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t) (v >> 24);
  p[1] = (uint8_t) (v >> 16);
  p[2] = (uint8_t) (v >> 8);
  p[3] = (uint8_t) v;
}

/* Independent variable byte integer encoder; returns the byte count. */
static inline size_t mf_enc_vbi(uint8_t *p, uint32_t v) {
  size_t n = 0;
  do {
    uint8_t b = (uint8_t) (v % 128);
    v /= 128;
    if (v != 0) b |= 0x80;
    p[n++] = b;
  } while (v != 0 && n < 4);
  return n;
}

static inline void mf_record_failure(struct mqtt_fuzz_stats *st, uint32_t seed,
                                     size_t idx, const uint8_t *buf,
                                     size_t len) {
  size_t i, n, start;
  if (st->failed) return;
  st->failed = 1;
  st->seed = seed;
  st->byte_index = idx;
  /* Keep the smallest useful window around the failing byte. */
  start = (idx >= MF_SNIPPET / 2) ? idx - MF_SNIPPET / 2 : 0;
  if (start >= len) start = len ? len - 1 : 0;
  n = len - start;
  if (n > MF_SNIPPET) n = MF_SNIPPET;
  for (i = 0; i < n; i++) st->snippet[i] = buf[start + i];
  st->snippet_len = n;
}

/* One comparison that also counts toward the executed-check total. */
static inline int mf_check(struct mqtt_fuzz_stats *st, int cond, uint32_t seed,
                           size_t idx, const uint8_t *buf, size_t len) {
  st->checks++;
  if (!cond) mf_record_failure(st, seed, idx, buf, len);
  return cond;
}

/* Lengths deliberately straddling the 127/128 one-byte/two-byte boundary. */
static const uint16_t mf_lengths[] = {0, 1, 2, 126, 127, 128, 129, 255};

/* Variable integer values straddling every encoding-width boundary. */
static const uint32_t mf_vbi_values[] = {
    0u,          1u,          127u,        128u,
    255u,        16383u,      16384u,      2097151u,
    2097152u,    268435455u};

/*
 * Build a valid, independently modelled property section. Returns the
 * section length and fills entries[] with the exact expected spans. The
 * buffer has MF_GUARD guard bytes on both sides; *section points at the
 * first section byte.
 */
static inline size_t mf_build_section(uint32_t *rng, uint8_t *buffer,
                                      uint8_t **section,
                                      struct mf_entry *entries,
                                      size_t max_entries, size_t *out_count) {
  uint8_t *p = buffer + MF_GUARD;
  size_t count = 1 + (size_t) (mf_rng(rng) % MF_MAX_PROPS), i;
  if (count > max_entries) count = max_entries;
  for (i = 0; i < count; i++) {
    struct mf_entry *e = &entries[i];
    unsigned kind = (unsigned) (mf_rng(rng) % MF_KINDS);
    size_t start = (size_t) (p - (buffer + MF_GUARD));
    if ((size_t) (p - buffer) + 8 >= MF_MAX_BUF - MF_GUARD) break;
    e->kind = kind;
    e->id = mf_kind_id[kind];
    e->start = start;
    e->koff = e->klen = e->voff = e->vlen = 0;
    e->iv = 0;
    *p++ = e->id;
    switch (kind) {
      case MF_BYTE:
        e->iv = mf_rng(rng) & 0xFFu;
        *p++ = (uint8_t) e->iv;
        break;
      case MF_SHORT:
        e->iv = mf_rng(rng) & 0xFFFFu;
        mf_put16(p, (uint16_t) e->iv);
        p += 2;
        break;
      case MF_INT:
        e->iv = mf_rng(rng);
        mf_put32(p, e->iv);
        p += 4;
        break;
      case MF_VARINT:
        e->iv = mf_vbi_values[mf_rng(rng) %
                              (sizeof(mf_vbi_values) /
                               sizeof(mf_vbi_values[0]))];
        p += mf_enc_vbi(p, e->iv);
        break;
      case MF_STRING:
      case MF_BINARY: {
        size_t l = mf_lengths[mf_rng(rng) %
                              (sizeof(mf_lengths) / sizeof(mf_lengths[0]))];
        size_t j;
        if ((size_t) (p - buffer) + 2 + l >= MF_MAX_BUF - MF_GUARD) l = 0;
        mf_put16(p, (uint16_t) l);
        p += 2;
        e->voff = (size_t) (p - (buffer + MF_GUARD));
        for (j = 0; j < l; j++) *p++ = (uint8_t) mf_rng(rng);
        e->vlen = l;
        break;
      }
      case MF_PAIR: {
        size_t kl = mf_lengths[mf_rng(rng) %
                               (sizeof(mf_lengths) / sizeof(mf_lengths[0]))];
        size_t vl = mf_lengths[mf_rng(rng) %
                               (sizeof(mf_lengths) / sizeof(mf_lengths[0]))];
        size_t j;
        if ((size_t) (p - buffer) + 4 + kl + vl >= MF_MAX_BUF - MF_GUARD)
          kl = vl = 0;
        mf_put16(p, (uint16_t) kl);
        p += 2;
        e->koff = (size_t) (p - (buffer + MF_GUARD));
        for (j = 0; j < kl; j++) *p++ = (uint8_t) mf_rng(rng);
        e->klen = kl;
        mf_put16(p, (uint16_t) vl);
        p += 2;
        e->voff = (size_t) (p - (buffer + MF_GUARD));
        for (j = 0; j < vl; j++) *p++ = (uint8_t) mf_rng(rng);
        e->vlen = vl;
        break;
      }
    }
    e->len = (size_t) (p - (buffer + MF_GUARD)) - start;
  }
  *out_count = i;
  *section = buffer + MF_GUARD;
  return (size_t) (p - (buffer + MF_GUARD));
}

/* Verify one successfully decoded property against the independent model. */
static inline void mf_compare(const struct mf_entry *e,
                              const struct mg_mqtt_prop *got,
                              size_t next_offset, const uint8_t *base,
                              size_t section_len, uint32_t seed,
                              struct mqtt_fuzz_stats *st) {
  const uint8_t *begin = base, *end = base + section_len;
  mf_check(st, got->id == e->id, seed, e->start, base, section_len);
  mf_check(st, next_offset == e->start + e->len, seed, e->start, base,
           section_len);
  switch (e->kind) {
    case MF_BYTE:
    case MF_SHORT:
    case MF_INT:
    case MF_VARINT:
      mf_check(st, got->iv == e->iv, seed, e->start, base, section_len);
      mf_check(st, got->key.len == 0 && got->val.len == 0, seed, e->start,
               base, section_len);
      break;
    case MF_STRING:
    case MF_BINARY:
      mf_check(st, got->iv == 0 && got->key.len == 0, seed, e->start, base,
               section_len);
      mf_check(st, got->val.len == e->vlen, seed, e->voff, base, section_len);
      mf_check(st, (const uint8_t *) got->val.buf >= begin &&
                       (const uint8_t *) got->val.buf + got->val.len <= end,
               seed, e->voff, base, section_len);
      if (e->vlen)
        mf_check(st, memcmp(got->val.buf, base + e->voff, e->vlen) == 0, seed,
                 e->voff, base, section_len);
      break;
    case MF_PAIR:
      mf_check(st, got->iv == 0, seed, e->start, base, section_len);
      mf_check(st, got->key.len == e->klen, seed, e->koff, base, section_len);
      mf_check(st, got->val.len == e->vlen, seed, e->voff, base, section_len);
      mf_check(st, (const uint8_t *) got->key.buf >= begin &&
                       (const uint8_t *) got->key.buf + got->key.len <= end,
               seed, e->koff, base, section_len);
      mf_check(st, (const uint8_t *) got->val.buf >= begin &&
                       (const uint8_t *) got->val.buf + got->val.len <= end,
               seed, e->voff, base, section_len);
      if (e->klen)
        mf_check(st, memcmp(got->key.buf, base + e->koff, e->klen) == 0, seed,
                 e->koff, base, section_len);
      if (e->vlen)
        mf_check(st, memcmp(got->val.buf, base + e->voff, e->vlen) == 0, seed,
                 e->voff, base, section_len);
      break;
  }
}

static inline void mf_set_guards(uint8_t *buffer) {
  size_t i;
  for (i = 0; i < MF_GUARD; i++) {
    buffer[i] = (uint8_t) (0xA0 + i);
    buffer[MF_MAX_BUF - MF_GUARD + i] = (uint8_t) (0xB0 + i);
  }
}

static inline int mf_guards_intact(const uint8_t *buffer) {
  size_t i;
  for (i = 0; i < MF_GUARD; i++) {
    if (buffer[i] != (uint8_t) (0xA0 + i)) return 0;
    if (buffer[MF_MAX_BUF - MF_GUARD + i] != (uint8_t) (0xB0 + i)) return 0;
  }
  return 1;
}

/*
 * Exercise one fully valid section through the public iterator, then run the
 * bounded perturbations and require atomic, in-bounds failure handling.
 */
static inline void mf_run_one(uint32_t seed, struct mqtt_fuzz_stats *st) {
  uint8_t buffer[MF_MAX_BUF];
  uint8_t work[MF_MAX_BUF];
  struct mf_entry entries[MF_MAX_PROPS];
  struct mg_mqtt_message msg;
  struct mg_mqtt_prop prop, snapshot;
  uint8_t *section;
  uint32_t rng = seed ? seed : 1u;
  size_t section_len, count, i, offset, mode;
  int rc;

  st->inputs++;
  mf_set_guards(buffer);
  section_len =
      mf_build_section(&rng, buffer, &section, entries, MF_MAX_PROPS, &count);
  memset(&msg, 0, sizeof(msg));
  msg.dgram.buf = (char *) buffer;
  msg.dgram.len = MF_MAX_BUF;
  msg.props_start = (size_t) (section - buffer);
  msg.props_size = section_len;

  /* Happy path: every modelled property, then a clean 0 at the end. */
  offset = 0;
  for (i = 0; i < count; i++) {
    memset(&prop, 0, sizeof(prop));
    rc = mg_mqtt_prop_next(&msg, &prop, &offset);
    if (!mf_check(st, rc == 1, seed, entries[i].start, section, section_len))
      return;
    mf_compare(&entries[i], &prop, offset, section, section_len, seed, st);
    if (st->failed) return;
  }
  memset(&prop, 0x55, sizeof(prop));
  rc = mg_mqtt_prop_next(&msg, &prop, &offset);
  mf_check(st, rc == 0 && offset == section_len, seed, section_len, section,
           section_len);
  mf_check(st, mf_guards_intact(buffer), seed, 0, section, section_len);

  mode = mf_rng(&rng) % 4;
  if (mode == 0) return;  /* Unperturbed input fully validated above. */

  /* Work on a copy so the modelled section stays available for comparison. */
  memcpy(work, buffer, sizeof(work));
  if (mode == 1 || mode == 3) {
    /* Bounded truncation: a few representative cuts, never the full length.
     * A cut is only "incomplete" while it sits inside the first property;
     * once the whole first property fits, that property must decode. */
    size_t first_len = entries[0].len;
    size_t cuts[4] = {0, 1, section_len / 2, section_len - 1};
    size_t k;
    for (k = 0; k < 4; k++) {
      size_t cut = cuts[k];
      if (cut >= section_len) continue;
      /* Logical end: payload bytes remain physically present but outside the
       * declared section; they must never be borrowed to complete a prop. */
      offset = 0;
      msg.props_size = cut;
      memset(&prop, 0x33, sizeof(prop));
      snapshot = prop;
      rc = mg_mqtt_prop_next(&msg, &prop, &offset);
      if (cut == 0) {
        mf_check(st, rc == 0 && offset == 0, seed, cut, section, section_len);
      } else if (cut < first_len) {
        mf_check(st, rc == -1, seed, cut, section, section_len);
        mf_check(st, memcmp(&prop, &snapshot, sizeof(prop)) == 0 &&
                         offset == 0,
                 seed, cut, section, section_len);
      } else {
        mf_check(st, rc == 1 && offset == first_len, seed, cut, section,
                 section_len);
        mf_compare(&entries[0], &prop, offset, section, section_len, seed, st);
      }
      /* Physical end: an exactly-sized allocation so ASan catches over-read. */
      if (cut > 0) {
        uint8_t *tight = (uint8_t *) malloc(cut);
        struct mg_mqtt_message tmsg;
        struct mg_mqtt_prop tprop, tsnap;
        size_t toff = 0;
        if (!mf_check(st, tight != NULL, seed, cut, section, section_len))
          return;
        memcpy(tight, section, cut);
        memset(&tmsg, 0, sizeof(tmsg));
        tmsg.dgram.buf = (char *) tight;
        tmsg.dgram.len = cut;
        tmsg.props_start = 0;
        tmsg.props_size = cut;
        memset(&tprop, 0x44, sizeof(tprop));
        tsnap = tprop;
        rc = mg_mqtt_prop_next(&tmsg, &tprop, &toff);
        if (cut < first_len) {
          mf_check(st, rc == -1 && toff == 0, seed, cut, section,
                   section_len);
          mf_check(st, memcmp(&tprop, &tsnap, sizeof(tprop)) == 0, seed, cut,
                   section, section_len);
        } else {
          mf_check(st, rc == 1 && toff == first_len && tprop.id == entries[0].id,
                   seed, cut, section, section_len);
        }
        free(tight);
      }
    }
    msg.props_size = section_len;
  } else if (mode == 2) {
    /* Unknown property identifier at the first property boundary. */
    struct mg_mqtt_message bmsg;
    struct mg_mqtt_prop bprop, bsnap;
    size_t boff = 0;
    work[MF_GUARD + entries[0].start] = 0x7F;  /* Unassigned identifier. */
    memset(&bmsg, 0, sizeof(bmsg));
    bmsg.dgram.buf = (char *) work;
    bmsg.dgram.len = sizeof(work);
    bmsg.props_start = MF_GUARD;
    bmsg.props_size = section_len;
    memset(&bprop, 0x22, sizeof(bprop));
    bsnap = bprop;
    rc = mg_mqtt_prop_next(&bmsg, &bprop, &boff);
    mf_check(st, rc == -1 && boff == 0, seed, entries[0].start, section,
             section_len);
    mf_check(st, memcmp(&bprop, &bsnap, sizeof(bprop)) == 0, seed,
             entries[0].start, section, section_len);
  }
  mf_check(st, mf_guards_intact(work), seed, 0, section, section_len);
  mf_check(st, mf_guards_intact(buffer), seed, 0, section, section_len);
}

/* Build one independently modelled input for seed and check the decoder. */
static inline void mqtt_fuzz_run_seed(uint32_t seed,
                                      struct mqtt_fuzz_stats *st) {
  mf_run_one(seed, st);
}

#endif /* MQTT_PROPERTY_FUZZ_H */

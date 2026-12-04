// Shared independent model and check core for MQTT5 property decoding.
// Included by test/mqtt_property_contract.c (fixed-seed fuzz group) and by
// test/mqtt_property_fuzz.c (the libFuzzer entry point). All functions are
// static: each translation unit carries its own copy. The model generates
// property values and encodings on its own; expectations are never produced
// by calling the library's encoder or decoder. C99, local buffers only,
// no network, no files.
#ifndef MQTT_PROPERTY_MODEL_H
#define MQTT_PROPERTY_MODEL_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../mongoose.h"

#define MPM_MAX_PROPS 8
#define MPM_STR_MAX 200
#define MPM_AREA_MAX (MPM_MAX_PROPS * (5 + 2 * MPM_STR_MAX))
#define MPM_BUF_MAX 4096

struct mpm_rng {
  uint64_t s;
};

static uint64_t mpm_next(struct mpm_rng *r) {
  uint64_t z = (r->s += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

static size_t mpm_below(struct mpm_rng *r, size_t n) {
  return n == 0 ? 0 : (size_t) (mpm_next(r) % (uint64_t) n);
}

struct mpm_prop {
  uint8_t id;
  uint8_t type;    // MQTT_PROP_TYPE_*
  uint32_t iv;     // integer value for BYTE/SHORT/INT/VARIABLE_INT
  uint16_t alen;   // string/binary length, or pair key length
  uint16_t blen;   // pair value length
  uint8_t a[MPM_STR_MAX];
  uint8_t b[MPM_STR_MAX];
  size_t enc_off;  // offset of this property within the area
  size_t enc_len;  // encoded length of this property
};

struct mpm_vec {
  struct mpm_prop props[MPM_MAX_PROPS];
  size_t nprops;
  uint8_t area[MPM_AREA_MAX];
  size_t area_len;  // full encoded length of the area
  size_t declared;  // props_size after bounded length perturbation
  size_t pad;       // zero bytes following the area in the datagram
  int mode;         // 0 exact, 1 truncated, 2 extended past the area
  size_t good;      // properties fully inside [0, declared)
  int clean_end;    // decoding stops exactly at `declared`
  size_t fail_off;  // offset of the first decode failure when !clean_end
};

// The model's own encoders, written from the MQTT5 spec, independent of
// the library under test.
static size_t mpm_enc_varint(uint8_t *out, uint32_t v) {
  size_t n = 0;
  do {
    uint8_t b = (uint8_t) (v & 0x7f);
    v >>= 7;
    if (v != 0) b |= 0x80;
    out[n++] = b;
  } while (v != 0);
  return n;
}

static size_t mpm_varint_len(uint32_t v) {
  size_t n = 1;
  while (v >= 128) n++, v >>= 7;
  return n;
}

static size_t mpm_enc_u16(uint8_t *out, uint16_t v) {
  out[0] = (uint8_t) (v >> 8);
  out[1] = (uint8_t) (v & 0xff);
  return 2;
}

static size_t mpm_enc_prop(uint8_t *out, const struct mpm_prop *p) {
  size_t n = 0;
  out[n++] = p->id;
  switch (p->type) {
    case MQTT_PROP_TYPE_BYTE:
      out[n++] = (uint8_t) p->iv;
      break;
    case MQTT_PROP_TYPE_SHORT:
      n += mpm_enc_u16(out + n, (uint16_t) p->iv);
      break;
    case MQTT_PROP_TYPE_INT:
      out[n++] = (uint8_t) (p->iv >> 24);
      out[n++] = (uint8_t) (p->iv >> 16);
      out[n++] = (uint8_t) (p->iv >> 8);
      out[n++] = (uint8_t) p->iv;
      break;
    case MQTT_PROP_TYPE_VARIABLE_INT:
      n += mpm_enc_varint(out + n, p->iv);
      break;
    case MQTT_PROP_TYPE_STRING:
    case MQTT_PROP_TYPE_BINARY_DATA:
      n += mpm_enc_u16(out + n, p->alen);
      memcpy(out + n, p->a, p->alen);
      n += p->alen;
      break;
    case MQTT_PROP_TYPE_STRING_PAIR:
      n += mpm_enc_u16(out + n, p->alen);
      memcpy(out + n, p->a, p->alen);
      n += p->alen;
      n += mpm_enc_u16(out + n, p->blen);
      memcpy(out + n, p->b, p->blen);
      n += p->blen;
      break;
  }
  return n;
}

static uint16_t mpm_gen_strlen(struct mpm_rng *r) {
  static const uint16_t edge[] = {0, 1, 2, 127, 128, 129, 200};
  if (mpm_below(r, 4) == 0) return edge[mpm_below(r, 7)];
  return (uint16_t) mpm_below(r, 40);
}

static void mpm_gen_bytes(struct mpm_rng *r, uint8_t *out, uint16_t n) {
  uint16_t i;
  for (i = 0; i < n; i++) out[i] = (uint8_t) mpm_next(r);  // zeros included
}

static void mpm_gen(uint64_t seed, struct mpm_vec *v) {
  static const uint8_t id_byte[] = {
      MQTT_PROP_PAYLOAD_FORMAT_INDICATOR, MQTT_PROP_REQUEST_PROBLEM_INFORMATION,
      MQTT_PROP_REQUEST_RESPONSE_INFORMATION, MQTT_PROP_MAXIMUM_QOS,
      MQTT_PROP_RETAIN_AVAILABLE, MQTT_PROP_WILDCARD_SUBSCRIPTION_AVAILABLE,
      MQTT_PROP_SUBSCRIPTION_IDENTIFIER_AVAILABLE,
      MQTT_PROP_SHARED_SUBSCRIPTION_AVAILABLE};
  static const uint8_t id_short[] = {
      MQTT_PROP_SERVER_KEEP_ALIVE, MQTT_PROP_RECEIVE_MAXIMUM,
      MQTT_PROP_TOPIC_ALIAS_MAXIMUM, MQTT_PROP_TOPIC_ALIAS};
  static const uint8_t id_int[] = {
      MQTT_PROP_MESSAGE_EXPIRY_INTERVAL, MQTT_PROP_SESSION_EXPIRY_INTERVAL,
      MQTT_PROP_WILL_DELAY_INTERVAL, MQTT_PROP_MAXIMUM_PACKET_SIZE};
  static const uint8_t id_string[] = {
      MQTT_PROP_CONTENT_TYPE, MQTT_PROP_RESPONSE_TOPIC,
      MQTT_PROP_ASSIGNED_CLIENT_IDENTIFIER, MQTT_PROP_AUTHENTICATION_METHOD,
      MQTT_PROP_RESPONSE_INFORMATION, MQTT_PROP_SERVER_REFERENCE,
      MQTT_PROP_REASON_STRING};
  static const uint8_t id_binary[] = {MQTT_PROP_CORRELATION_DATA,
                                      MQTT_PROP_AUTHENTICATION_DATA};
  struct mpm_rng r;
  size_t i, off = 0, stop;
  r.s = seed;
  memset(v, 0, sizeof(*v));
  v->nprops = 1 + mpm_below(&r, MPM_MAX_PROPS);
  for (i = 0; i < v->nprops; i++) {
    struct mpm_prop *p = &v->props[i];
    switch (mpm_below(&r, 7)) {
      case 0:
        p->type = MQTT_PROP_TYPE_BYTE;
        p->id = id_byte[mpm_below(&r, sizeof(id_byte))];
        p->iv = (uint32_t) mpm_below(&r, 256);
        break;
      case 1:
        p->type = MQTT_PROP_TYPE_SHORT;
        p->id = id_short[mpm_below(&r, sizeof(id_short))];
        p->iv = (uint32_t) mpm_below(&r, 65536);
        break;
      case 2:
        p->type = MQTT_PROP_TYPE_INT;
        p->id = id_int[mpm_below(&r, sizeof(id_int))];
        p->iv = (uint32_t) mpm_next(&r);
        break;
      case 3:
        p->type = MQTT_PROP_TYPE_VARIABLE_INT;
        p->id = MQTT_PROP_SUBSCRIPTION_IDENTIFIER;
        switch (mpm_below(&r, 4)) {  // cross every varint length boundary
          case 0:
            p->iv = (uint32_t) mpm_below(&r, 128);
            break;
          case 1:
            p->iv = 128 + (uint32_t) mpm_below(&r, 16384 - 128);
            break;
          case 2:
            p->iv = 16384 + (uint32_t) mpm_below(&r, 2097152 - 16384);
            break;
          default:
            p->iv = 2097152 + (uint32_t) mpm_below(&r, 268435456u - 2097152);
            break;
        }
        break;
      case 4:
        p->type = MQTT_PROP_TYPE_STRING;
        p->id = id_string[mpm_below(&r, sizeof(id_string))];
        p->alen = mpm_gen_strlen(&r);
        mpm_gen_bytes(&r, p->a, p->alen);
        break;
      case 5:
        p->type = MQTT_PROP_TYPE_BINARY_DATA;
        p->id = id_binary[mpm_below(&r, sizeof(id_binary))];
        p->alen = mpm_gen_strlen(&r);
        mpm_gen_bytes(&r, p->a, p->alen);
        break;
      default:
        p->type = MQTT_PROP_TYPE_STRING_PAIR;
        p->id = MQTT_PROP_USER_PROPERTY;
        p->alen = mpm_gen_strlen(&r);
        p->blen = mpm_gen_strlen(&r);
        mpm_gen_bytes(&r, p->a, p->alen);
        mpm_gen_bytes(&r, p->b, p->blen);
        break;
    }
    p->enc_off = off;
    p->enc_len = mpm_enc_prop(v->area + off, p);
    off += p->enc_len;
  }
  v->area_len = off;
  switch (mpm_below(&r, 10)) {  // bounded length perturbation
    case 0:
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
      v->mode = 0;
      v->declared = v->area_len;
      break;
    case 6:
    case 7:
    case 8:
      v->mode = 1;
      v->declared = mpm_below(&r, v->area_len + 1);
      break;
    default:
      v->mode = 2;
      v->pad = 1 + mpm_below(&r, 8);
      v->declared = v->area_len + v->pad;
      break;
  }
  v->good = 0;
  while (v->good < v->nprops &&
         v->props[v->good].enc_off + v->props[v->good].enc_len <= v->declared)
    v->good++;
  stop = v->good == 0
             ? 0
             : v->props[v->good - 1].enc_off + v->props[v->good - 1].enc_len;
  v->clean_end = (stop == v->declared);
  v->fail_off = stop;
}

// Build a full MQTT5 PUBLISH packet (QoS 0, topic "t", payload "PAY")
// carrying exactly `declared` property bytes: the encoded area, zero
// padding when the declared size extends past it.
static size_t mpm_build_packet(const struct mpm_vec *v, uint8_t *pkt) {
  uint8_t tmp[8];
  size_t plen = 0, pllen, tl, n;
  pllen = mpm_enc_varint(tmp, (uint32_t) v->declared);
  tl = mpm_enc_varint(tmp + 4, (uint32_t) (3 + pllen + v->declared + 3));
  pkt[plen++] = 0x30;
  memcpy(pkt + plen, tmp + 4, tl);
  plen += tl;
  pkt[plen++] = 0x00;
  pkt[plen++] = 0x01;
  pkt[plen++] = 't';
  memcpy(pkt + plen, tmp, pllen);
  plen += pllen;
  n = v->declared < v->area_len ? v->declared : v->area_len;
  memcpy(pkt + plen, v->area, n);
  plen += n;
  if (v->declared > v->area_len) {
    memset(pkt + plen, 0, v->declared - v->area_len);
    plen += v->declared - v->area_len;
  }
  pkt[plen++] = 'P';
  pkt[plen++] = 'A';
  pkt[plen++] = 'Y';
  return plen;
}

static size_t mpm_hdr_len(const struct mpm_vec *v) {
  size_t pllen = mpm_varint_len((uint32_t) v->declared);
  return 1 + mpm_varint_len((uint32_t) (3 + pllen + v->declared + 3)) + 3 +
         pllen;
}

static int mpm_fail(uint64_t seed, const char *stage, size_t off,
                    const struct mpm_vec *v, const char *why) {
  size_t from = off > 4 ? off - 4 : 0, n, i;
  if (from > v->area_len) from = v->area_len;
  n = v->area_len - from > 32 ? 32 : v->area_len - from;
  fprintf(stderr,
          "MPM_FAIL seed=%llu stage=%s why=%s off=%lu declared=%lu frag=",
          (unsigned long long) seed, stage, why, (unsigned long) off,
          (unsigned long) v->declared);
  for (i = 0; i < n; i++) fprintf(stderr, "%02x", v->area[from + i]);
  fprintf(stderr, "\n");
  return 1;
}

static int mpm_prop_matches(const struct mg_mqtt_prop *g,
                            const struct mpm_prop *e, const char *base) {
  if (g->id != e->id) return 0;
  switch (e->type) {
    case MQTT_PROP_TYPE_BYTE:
    case MQTT_PROP_TYPE_SHORT:
    case MQTT_PROP_TYPE_INT:
    case MQTT_PROP_TYPE_VARIABLE_INT:
      return g->iv == e->iv && g->key.buf == NULL && g->key.len == 0 &&
             g->val.buf == NULL && g->val.len == 0;
    case MQTT_PROP_TYPE_STRING:
    case MQTT_PROP_TYPE_BINARY_DATA:
      return g->iv == 0 && g->key.buf == NULL && g->key.len == 0 &&
             g->val.len == e->alen && g->val.buf == base + e->enc_off + 3 &&
             memcmp(g->val.buf, e->a, e->alen) == 0;
    case MQTT_PROP_TYPE_STRING_PAIR:
      return g->iv == 0 && g->key.len == e->alen &&
             g->key.buf == base + e->enc_off + 3 &&
             memcmp(g->key.buf, e->a, e->alen) == 0 &&
             g->val.len == e->blen &&
             g->val.buf == base + e->enc_off + 5 + e->alen &&
             memcmp(g->val.buf, e->b, e->blen) == 0;
  }
  return 0;
}

// Iterate msg's properties with mg_mqtt_prop_next and compare values,
// view positions, progress and failure atomicity against the model.
static int mpm_iter_model(const struct mg_mqtt_message *msg,
                          const struct mpm_vec *v, const char *stage,
                          uint64_t seed) {
  const char *base = msg->dgram.buf + msg->props_start;
  size_t off = 0, i;
  for (i = 0; i < v->good; i++) {
    struct mg_mqtt_prop got;
    size_t o = off;
    memset(&got, 0xa5, sizeof(got));
    if (mg_mqtt_prop_next(msg, &got, &o) != 1)
      return mpm_fail(seed, stage, off, v, "decode");
    if (off != v->props[i].enc_off)
      return mpm_fail(seed, stage, off, v, "start");
    if (o != v->props[i].enc_off + v->props[i].enc_len)
      return mpm_fail(seed, stage, off, v, "offset");
    if (!mpm_prop_matches(&got, &v->props[i], base))
      return mpm_fail(seed, stage, off, v, "value");
    off = o;
  }
  {
    struct mg_mqtt_prop got, before;
    size_t o = off;
    int rc;
    memset(&before, 0x5a, sizeof(before));
    memset(&got, 0x5a, sizeof(got));
    rc = mg_mqtt_prop_next(msg, &got, &o);
    if (v->clean_end && rc != 0) return mpm_fail(seed, stage, off, v, "end");
    if (!v->clean_end && (rc != -1 || off != v->fail_off))
      return mpm_fail(seed, stage, off, v, "fail-at");
    if (o != off) return mpm_fail(seed, stage, off, v, "offset-moved");
    if (memcmp(&got, &before, sizeof(got)) != 0)
      return mpm_fail(seed, stage, off, v, "prop-mutated");
  }
  return 0;
}

// Full vector check: direct iteration over a datagram with prefix and
// payload suffix, legacy API agreement, and framing through mg_mqtt_parse.
static int mpm_check_vec(const struct mpm_vec *v, uint64_t seed) {
  uint8_t dgram[MPM_BUF_MAX];
  uint8_t pkt[MPM_BUF_MAX];
  struct mg_mqtt_message msg, pm;
  size_t k = (size_t) (seed % 8), dlen, plen, i, pos;
  int prc;

  memset(dgram, 0, sizeof(dgram));
  for (i = 0; i < k; i++) dgram[i] = (uint8_t) (0xa0 + i);
  memcpy(dgram + k, v->area, v->area_len);
  dlen = k + v->area_len + v->pad;
  dgram[dlen++] = 'P';  // payload bytes right after the logical area
  dgram[dlen++] = 'A';
  dgram[dlen++] = 'Y';

  memset(&msg, 0, sizeof(msg));
  msg.dgram.buf = (char *) dgram;
  msg.dgram.len = dlen;
  msg.props_start = k;
  msg.props_size = v->declared;
  if (mpm_iter_model(&msg, v, "dgram", seed)) return 1;

  pos = 0;  // the legacy iterator must agree on every offset
  for (i = 0; i < v->good; i++) {
    struct mg_mqtt_prop got;
    memset(&got, 0xa5, sizeof(got));
    pos = mg_mqtt_next_prop(&msg, &got, pos);
    if (pos != v->props[i].enc_off + v->props[i].enc_len)
      return mpm_fail(seed, "legacy", pos, v, "offset");
    if (!mpm_prop_matches(&got, &v->props[i], (char *) dgram + k))
      return mpm_fail(seed, "legacy", pos, v, "value");
  }
  {
    struct mg_mqtt_prop got, before;
    memset(&before, 0x5a, sizeof(before));
    memset(&got, 0x5a, sizeof(got));
    if (mg_mqtt_next_prop(&msg, &got, pos) != 0)
      return mpm_fail(seed, "legacy", pos, v, "end");
    if (memcmp(&got, &before, sizeof(got)) != 0)
      return mpm_fail(seed, "legacy", pos, v, "prop-mutated");
  }

  plen = mpm_build_packet(v, pkt);
  prc = mg_mqtt_parse(pkt, plen, 5, &pm);
  if (v->clean_end) {
    if (prc != MQTT_OK) return mpm_fail(seed, "frame", 0, v, "parse");
    if (pm.cmd != MQTT_CMD_PUBLISH || pm.qos != 0)
      return mpm_fail(seed, "frame", 0, v, "header");
    if (pm.props_start != mpm_hdr_len(v) || pm.props_size != v->declared)
      return mpm_fail(seed, "frame", 0, v, "props-range");
    if (pm.dgram.len != plen) return mpm_fail(seed, "frame", 0, v, "dgram");
    if (pm.topic.len != 1 || pm.topic.buf[0] != 't')
      return mpm_fail(seed, "frame", 0, v, "topic");
    if (pm.data.len != 3 || memcmp(pm.data.buf, "PAY", 3) != 0)
      return mpm_fail(seed, "frame", 0, v, "data");
    if (mpm_iter_model(&pm, v, "frame-iter", seed)) return 1;
    if (mg_mqtt_parse(pkt, plen - 1, 5, &pm) != MQTT_INCOMPLETE)
      return mpm_fail(seed, "frame", 0, v, "chopped");
  } else {
    if (prc != MQTT_MALFORMED)
      return mpm_fail(seed, "frame", 0, v, "parse-not-malformed");
  }
  if (mg_mqtt_parse(pkt, plen, 4, &pm) != MQTT_OK)
    return mpm_fail(seed, "frame", 0, v, "parse-v4");
  return 0;
}

static int mpm_view_ok(const struct mg_mqtt_message *m, struct mg_str s) {
  uintptr_t b, e, db, de;
  if (s.len == 0) return 1;  // empty view: nothing can be dereferenced
  if (s.buf == NULL) return 0;
  b = (uintptr_t) s.buf, e = b + (uintptr_t) s.len;
  db = (uintptr_t) m->dgram.buf, de = db + (uintptr_t) m->dgram.len;
  return b >= db && e <= de && e >= b;
}

// Invariants that must hold for arbitrary input: a parsed PUBLISH always
// iterates to the exact end of the validated properties area, offsets make
// progress, and every returned view stays inside the datagram.
static int mpm_check_raw(const uint8_t *d, size_t n) {
  static const uint8_t dummy = 0;
  struct mg_mqtt_message m;
  int rc;
  if (d == NULL) d = &dummy, n = 0;
  rc = mg_mqtt_parse(d, n, 5, &m);
  if (rc == MQTT_OK && m.cmd == MQTT_CMD_PUBLISH) {
    struct mg_mqtt_prop p, q;
    size_t off = 0, it = 0, pos = 0, npos;
    int prc;
    if (!mpm_view_ok(&m, m.topic) || !mpm_view_ok(&m, m.data)) return 1;
    if (m.props_start > m.dgram.len) return 1;
    if (m.props_size > m.dgram.len - m.props_start) return 1;
    while ((prc = mg_mqtt_prop_next(&m, &p, &off)) == 1) {
      if (++it > m.props_size || off > m.props_size) return 1;
      if (!mpm_view_ok(&m, p.key) || !mpm_view_ok(&m, p.val)) return 1;
    }
    if (prc != 0 || off != m.props_size) return 1;
    while ((npos = mg_mqtt_next_prop(&m, &q, pos)) != 0) {
      if (npos <= pos || npos > m.props_size) return 1;
      pos = npos;
    }
    if (pos != m.props_size) return 1;
  }
  (void) mg_mqtt_parse(d, n, 4, &m);
  return 0;
}

#endif  // MQTT_PROPERTY_MODEL_H

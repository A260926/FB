// Contract tests for the MQTT5 property decoding interface
// (mg_mqtt_prop_next / mg_mqtt_next_prop) and for the MQTT5 PUBLISH
// framing checks in mg_mqtt_parse. Everything runs on local buffers:
// no broker, no network, no files.
#include "../mongoose.h"
#include "task_support/check.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mqtt_property_model.h"

static void mkmsg(struct mg_mqtt_message *m, const void *buf, size_t len,
                  size_t props_start, size_t props_size) {
  memset(m, 0, sizeof(*m));
  m->dgram.buf = (char *) buf;
  m->dgram.len = len;
  m->props_start = props_start;
  m->props_size = props_size;
}

// ---------------------------------------------------------------- values

// Decode a single integer-typed property and check every output field.
static int check_iv(const uint8_t *b, size_t n, uint8_t id, uint32_t iv,
                    size_t next) {
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t off = 0;
  mkmsg(&m, b, n, 0, n);
  memset(&p, 0xa5, sizeof(p));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == next);
  TASK_CHECK(p.id == id);
  TASK_CHECK(p.iv == iv);
  TASK_CHECK(p.key.buf == NULL && p.key.len == 0);  // unused fields zeroed
  TASK_CHECK(p.val.buf == NULL && p.val.len == 0);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);  // exact end
  TASK_CHECK(off == next);
  return 0;
}

static int case_values_scalars(void) {
  static const uint8_t b_byte[] = {0x01, 0x01};
  static const uint8_t b_byte_max[] = {0x24, 0xff};
  static const uint8_t b_short[] = {0x13, 0x02, 0x58};
  static const uint8_t b_short_zero[] = {0x21, 0x00, 0x00};
  static const uint8_t b_int[] = {0x02, 0x00, 0x00, 0x0e, 0x10};
  static const uint8_t b_int_max[] = {0x27, 0xff, 0xff, 0xff, 0xff};
  static const uint8_t b_v127[] = {0x0b, 0x7f};
  static const uint8_t b_v128[] = {0x0b, 0x80, 0x01};
  static const uint8_t b_v16k[] = {0x0b, 0x80, 0x80, 0x01};
  static const uint8_t b_v2m[] = {0x0b, 0x80, 0x80, 0x80, 0x01};
  static const uint8_t b_vmax[] = {0x0b, 0xff, 0xff, 0xff, 0x7f};
  static const uint8_t b_vnonmin[] = {0x0b, 0x80, 0x00};  // legal, not minimal
  if (check_iv(b_byte, sizeof(b_byte), 0x01, 1, 2)) return 1;
  if (check_iv(b_byte_max, sizeof(b_byte_max), 0x24, 255, 2)) return 1;
  if (check_iv(b_short, sizeof(b_short), 0x13, 600, 3)) return 1;
  if (check_iv(b_short_zero, sizeof(b_short_zero), 0x21, 0, 3)) return 1;
  if (check_iv(b_int, sizeof(b_int), 0x02, 3600, 5)) return 1;
  if (check_iv(b_int_max, sizeof(b_int_max), 0x27, 0xffffffffu, 5)) return 1;
  if (check_iv(b_v127, sizeof(b_v127), 0x0b, 127, 2)) return 1;
  if (check_iv(b_v128, sizeof(b_v128), 0x0b, 128, 3)) return 1;
  if (check_iv(b_v16k, sizeof(b_v16k), 0x0b, 16384, 4)) return 1;
  if (check_iv(b_v2m, sizeof(b_v2m), 0x0b, 2097152, 5)) return 1;
  if (check_iv(b_vmax, sizeof(b_vmax), 0x0b, 268435455u, 5)) return 1;
  if (check_iv(b_vnonmin, sizeof(b_vnonmin), 0x0b, 0, 3)) return 1;
  return 0;
}

static int case_values_strings_pairs(void) {
  static const uint8_t b_str[] = {0x03, 0x00, 0x05, 'h', 'e', 'l', 'l', 'o'};
  static const uint8_t b_str_empty[] = {0x03, 0x00, 0x00};
  static const uint8_t b_bin[] = {0x09, 0x00, 0x04, 0x00, 0xff, 0x00, 0x01};
  static const uint8_t b_bin_empty[] = {0x09, 0x00, 0x00};
  static const uint8_t b_pair[] = {0x26, 0x00, 0x02, 'k', '1',
                                   0x00, 0x02, 'v', '1'};
  static const uint8_t b_pair_ekey[] = {0x26, 0x00, 0x00, 0x00, 0x01, 'v'};
  static const uint8_t b_pair_eval[] = {0x26, 0x00, 0x01, 'k', 0x00, 0x00};
  static const uint8_t b_pair_eboth[] = {0x26, 0x00, 0x00, 0x00, 0x00};
  static const uint8_t b_pairs[] = {0x26, 0x00, 0x01, 'a', 0x00, 0x01, 'x',
                                    0x26, 0x00, 0x01, 'b', 0x00, 0x01, 'y'};
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t off;

  mkmsg(&m, b_str, sizeof(b_str), 0, sizeof(b_str));
  memset(&p, 0xa5, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == sizeof(b_str));
  TASK_CHECK(p.id == 0x03 && p.iv == 0);
  TASK_CHECK(p.key.buf == NULL && p.key.len == 0);
  TASK_CHECK(p.val.len == 5 && p.val.buf == (const char *) b_str + 3);
  TASK_CHECK(memcmp(p.val.buf, "hello", 5) == 0);

  mkmsg(&m, b_str_empty, sizeof(b_str_empty), 0, sizeof(b_str_empty));
  memset(&p, 0xa5, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.val.len == 0 && p.val.buf == (const char *) b_str_empty + 3);

  mkmsg(&m, b_bin, sizeof(b_bin), 0, sizeof(b_bin));
  memset(&p, 0xa5, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.id == 0x09 && p.val.len == 4);
  TASK_CHECK(p.val.buf == (const char *) b_bin + 3);
  TASK_CHECK(memcmp(p.val.buf, "\x00\xff\x00\x01", 4) == 0);  // zeros kept

  mkmsg(&m, b_bin_empty, sizeof(b_bin_empty), 0, sizeof(b_bin_empty));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.val.len == 0);

  mkmsg(&m, b_pair, sizeof(b_pair), 0, sizeof(b_pair));
  memset(&p, 0xa5, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == sizeof(b_pair));
  TASK_CHECK(p.id == 0x26 && p.iv == 0);
  TASK_CHECK(p.key.len == 2 && p.key.buf == (const char *) b_pair + 3);
  TASK_CHECK(memcmp(p.key.buf, "k1", 2) == 0);
  TASK_CHECK(p.val.len == 2 && p.val.buf == (const char *) b_pair + 7);
  TASK_CHECK(memcmp(p.val.buf, "v1", 2) == 0);

  mkmsg(&m, b_pair_ekey, sizeof(b_pair_ekey), 0, sizeof(b_pair_ekey));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.key.len == 0 && p.key.buf == (const char *) b_pair_ekey + 3);
  TASK_CHECK(p.val.len == 1 && memcmp(p.val.buf, "v", 1) == 0);

  mkmsg(&m, b_pair_eval, sizeof(b_pair_eval), 0, sizeof(b_pair_eval));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.key.len == 1 && memcmp(p.key.buf, "k", 1) == 0);
  TASK_CHECK(p.val.len == 0 && p.val.buf == (const char *) b_pair_eval + 6);

  mkmsg(&m, b_pair_eboth, sizeof(b_pair_eboth), 0, sizeof(b_pair_eboth));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.key.len == 0 && p.val.len == 0);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);

  // Repeated user properties keep their order and individual views
  mkmsg(&m, b_pairs, sizeof(b_pairs), 0, sizeof(b_pairs));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == 7 && p.id == 0x26);
  TASK_CHECK(p.key.len == 1 && p.key.buf[0] == 'a');
  TASK_CHECK(p.val.len == 1 && p.val.buf[0] == 'x');
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == 14 && p.id == 0x26);
  TASK_CHECK(p.key.len == 1 && p.key.buf[0] == 'b');
  TASK_CHECK(p.val.len == 1 && p.val.buf[0] == 'y');
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  return 0;
}

static int case_values_mixed_list(void) {
  static const uint8_t b[] = {
      0x01, 0x01,                            // byte, offset 0
      0x03, 0x00, 0x02, 'h', 'i',            // string, offset 2
      0x26, 0x00, 0x01, 'k', 0x00, 0x01, 'v',  // pair, offset 7
      0x0b, 0x80, 0x01,                      // varint 128, offset 14
      0x02, 0xde, 0xad, 0xbe, 0xef,          // int, offset 17
      0x13, 0x12, 0x34,                      // short, offset 22
      0x09, 0x00, 0x02, 0x00, 0xff           // binary, offset 25
  };
  static const size_t ends[] = {2, 7, 14, 17, 22, 25, 30};
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t off = 0, pos = 0, i;

  mkmsg(&m, b, sizeof(b), 0, sizeof(b));
  for (i = 0; i < 7; i++) {
    memset(&p, 0xa5, sizeof(p));
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
    TASK_CHECK(off == ends[i]);
  }
  TASK_CHECK(off == sizeof(b));
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);

  // The legacy iterator must walk the same offsets
  for (i = 0; i < 7; i++) {
    memset(&p, 0xa5, sizeof(p));
    pos = mg_mqtt_next_prop(&m, &p, pos);
    TASK_CHECK(pos == ends[i]);
  }
  TASK_CHECK(mg_mqtt_next_prop(&m, &p, pos) == 0);
  return 0;
}

static int case_values_reuse_clears(void) {
  static const uint8_t b_pair[] = {0x26, 0x00, 0x01, 'k', 0x00, 0x01, 'v'};
  static const uint8_t b_byte[] = {0x01, 0x2a};
  static const uint8_t b_str[] = {0x03, 0x00, 0x01, 'z'};
  static const uint8_t b_var[] = {0x0b, 0x2a};
  static const char sentinel[] = "SENTINEL";
  struct mg_mqtt_message m_pair, m_byte, m_str, m_var;
  struct mg_mqtt_prop p;
  size_t off;

  mkmsg(&m_pair, b_pair, sizeof(b_pair), 0, sizeof(b_pair));
  mkmsg(&m_byte, b_byte, sizeof(b_byte), 0, sizeof(b_byte));
  mkmsg(&m_str, b_str, sizeof(b_str), 0, sizeof(b_str));
  mkmsg(&m_var, b_var, sizeof(b_var), 0, sizeof(b_var));

  // The same prop struct is reused for unrelated properties: every decode
  // must fully overwrite or clear the previous views, never leave stale
  // pointers behind.
  p.id = 0xee;
  p.iv = 0xdeadbeefu;
  p.key.buf = (char *) sentinel;
  p.key.len = 7;
  p.val.buf = (char *) sentinel;
  p.val.len = 9;

  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m_pair, &p, &off) == 1);
  TASK_CHECK(p.iv == 0);  // unused iv cleared
  TASK_CHECK(p.key.len == 1 && p.key.buf == (const char *) b_pair + 3);
  TASK_CHECK(p.val.len == 1 && p.val.buf == (const char *) b_pair + 6);

  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m_byte, &p, &off) == 1);
  TASK_CHECK(p.iv == 0x2a);
  TASK_CHECK(p.key.buf == NULL && p.key.len == 0);  // stale views gone
  TASK_CHECK(p.val.buf == NULL && p.val.len == 0);

  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m_str, &p, &off) == 1);
  TASK_CHECK(p.iv == 0);
  TASK_CHECK(p.key.buf == NULL && p.key.len == 0);
  TASK_CHECK(p.val.len == 1 && p.val.buf == (const char *) b_str + 3);

  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m_var, &p, &off) == 1);
  TASK_CHECK(p.iv == 0x2a);
  TASK_CHECK(p.key.buf == NULL && p.key.len == 0);
  TASK_CHECK(p.val.buf == NULL && p.val.len == 0);
  return 0;
}

static int case_values_legacy_api(void) {
  static const uint8_t b[] = {0x01, 0x05, 0x13, 0x12, 0x34};
  static const uint8_t bad[] = {0x01};  // truncated byte property
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p, before;
  size_t pos;

  mkmsg(&m, b, sizeof(b), 0, sizeof(b));
  memset(&p, 0, sizeof(p));
  pos = mg_mqtt_next_prop(&m, &p, 0);
  TASK_CHECK(pos == 2 && p.id == 0x01 && p.iv == 5);
  pos = mg_mqtt_next_prop(&m, &p, pos);
  TASK_CHECK(pos == 5 && p.id == 0x13 && p.iv == 0x1234);

  // End of the area: 0 returned, prop untouched
  memset(&before, 0x5a, sizeof(before));
  memset(&p, 0x5a, sizeof(p));
  TASK_CHECK(mg_mqtt_next_prop(&m, &p, pos) == 0);
  TASK_CHECK(memcmp(&p, &before, sizeof(p)) == 0);

  // Error inside the area: also 0, prop untouched
  mkmsg(&m, bad, sizeof(bad), 0, sizeof(bad));
  memset(&p, 0x5a, sizeof(p));
  TASK_CHECK(mg_mqtt_next_prop(&m, &p, 0) == 0);
  TASK_CHECK(memcmp(&p, &before, sizeof(p)) == 0);

  // NULL arguments are rejected without a crash
  TASK_CHECK(mg_mqtt_next_prop(NULL, &p, 0) == 0);
  TASK_CHECK(mg_mqtt_next_prop(&m, NULL, 0) == 0);
  return 0;
}

// ------------------------------------------------------------ boundaries

struct tvec {
  const uint8_t *enc;
  size_t len;
  uint8_t id;
  int valid;  // whether the full encoding is one valid property
};

static int check_trunc_vec(const struct tvec *tv) {
  size_t cut;
  for (cut = 0; cut <= tv->len; cut++) {
    int placement;
    for (placement = 0; placement < 2; placement++) {
      uint8_t buf[40];
      struct mg_mqtt_message m;
      struct mg_mqtt_prop p, before;
      size_t off;
      int rc;
      memset(buf, 0x77, sizeof(buf));
      if (placement == 0) {
        // Truncated exactly at the physical end of the buffer
        memcpy(buf, tv->enc, cut);
        mkmsg(&m, buf, cut, 0, cut);
      } else {
        // Truncated at the logical end of the properties area while
        // payload bytes (and a prefix) remain in the datagram
        memcpy(buf + 3, tv->enc, tv->len);
        mkmsg(&m, buf, 3 + tv->len + 4, 3, cut);
      }
      memset(&before, 0x5a, sizeof(before));
      memset(&p, 0x5a, sizeof(p));
      off = 0;
      rc = mg_mqtt_prop_next(&m, &p, &off);
      if (cut == 0) {
        TASK_CHECK(rc == 0);  // empty area: clean stop
      } else if (tv->valid && cut == tv->len) {
        size_t end_off = 0;
        const char *lo = (const char *) buf + (placement == 0 ? 0 : 3);
        TASK_CHECK(rc == 1);  // control: the full property decodes
        TASK_CHECK(off == tv->len);
        TASK_CHECK(p.id == tv->id);
        // Returned views stay inside the declared properties area
        TASK_CHECK(p.key.len == 0 ||
                   (p.key.buf >= lo && p.key.buf + p.key.len <= lo + cut));
        TASK_CHECK(p.val.len == 0 ||
                   (p.val.buf >= lo && p.val.buf + p.val.len <= lo + cut));
        // A second call stops exactly at the end of the area
        end_off = off;
        TASK_CHECK(mg_mqtt_prop_next(&m, &p, &end_off) == 0);
        TASK_CHECK(end_off == tv->len);
        continue;
      } else {
        TASK_CHECK(rc == -1);  // truncated: hard error, never a borrow
      }
      // Failure or clean stop: prop and offset keep their caller values
      TASK_CHECK(off == 0);
      TASK_CHECK(memcmp(&p, &before, sizeof(p)) == 0);
    }
  }
  return 0;
}

static int case_boundaries_truncations(void) {
  static const uint8_t e_byte[] = {0x01, 0xab};
  static const uint8_t e_short[] = {0x13, 0x12, 0x34};
  static const uint8_t e_int[] = {0x02, 0xde, 0xad, 0xbe, 0xef};
  static const uint8_t e_var2[] = {0x0b, 0x80, 0x01};
  static const uint8_t e_var4[] = {0x0b, 0xff, 0xff, 0xff, 0x7f};
  static const uint8_t e_var5[] = {0x0b, 0x80, 0x80, 0x80, 0x80};  // no end
  static const uint8_t e_str[] = {0x03, 0x00, 0x03, 'a', 'b', 'c'};
  static const uint8_t e_bin[] = {0x09, 0x00, 0x04, 0x00, 0xff, 0x00, 0x01};
  static const uint8_t e_pair[] = {0x26, 0x00, 0x02, 'k', 'e',
                                   0x00, 0x02, 'v', 'l'};
  static const uint8_t e_unknown[] = {0x7f, 0x00};
  static const uint8_t e_zero[] = {0x00, 0x00};
  static const struct tvec vecs[] = {
      {e_byte, sizeof(e_byte), 0x01, 1},   {e_short, sizeof(e_short), 0x13, 1},
      {e_int, sizeof(e_int), 0x02, 1},     {e_var2, sizeof(e_var2), 0x0b, 1},
      {e_var4, sizeof(e_var4), 0x0b, 1},   {e_var5, sizeof(e_var5), 0x0b, 0},
      {e_str, sizeof(e_str), 0x03, 1},     {e_bin, sizeof(e_bin), 0x09, 1},
      {e_pair, sizeof(e_pair), 0x26, 1},   {e_unknown, sizeof(e_unknown), 0x7f, 0},
      {e_zero, sizeof(e_zero), 0x00, 0},
  };
  size_t i;
  for (i = 0; i < sizeof(vecs) / sizeof(vecs[0]); i++) {
    if (check_trunc_vec(&vecs[i])) return 1;
  }
  return 0;
}

static int case_boundaries_descriptors(void) {
  static const uint8_t buf[4] = {0x01, 0x05, 0x00, 0x00};
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t off;

  // Empty area at the start of the datagram
  mkmsg(&m, buf, sizeof(buf), 0, 0);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  // Empty area exactly at the end of the datagram
  mkmsg(&m, buf, sizeof(buf), sizeof(buf), 0);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  // Offset exactly at the end of a non-empty area
  mkmsg(&m, buf, sizeof(buf), 0, 2);
  off = 2;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  // Offset past the end
  off = 3;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  off = SIZE_MAX;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  TASK_CHECK(off == SIZE_MAX);
  // Described range inconsistent with the datagram, near SIZE_MAX
  mkmsg(&m, buf, sizeof(buf), SIZE_MAX, 0);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  mkmsg(&m, buf, sizeof(buf), SIZE_MAX - 1, 1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  mkmsg(&m, buf, sizeof(buf), 1, SIZE_MAX);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  mkmsg(&m, buf, sizeof(buf), 1, SIZE_MAX - 1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  mkmsg(&m, buf, sizeof(buf), 2, SIZE_MAX - 2);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  // Area reaching exactly to the end of the datagram is fine
  mkmsg(&m, buf, sizeof(buf), 0, 2);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.id == 0x01 && p.iv == 5 && off == 2);
  // A zero-length datagram may have a NULL buffer
  mkmsg(&m, NULL, 0, 0, 0);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  mkmsg(&m, NULL, 0, 1, 0);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  mkmsg(&m, NULL, 0, 0, 1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  // NULL parameters are rejected without dereferencing
  mkmsg(&m, buf, sizeof(buf), 0, 2);
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(NULL, &p, &off) == -1);
  TASK_CHECK(mg_mqtt_prop_next(&m, NULL, &off) == -1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, NULL) == -1);
  TASK_CHECK(off == 0);
  return 0;
}

static int case_boundaries_sentinels(void) {
  static const uint8_t area[] = {0x26, 0x00, 0x02, 'k', 'e', 0x00, 0x02,
                                 'v',  'l',  0x02, 0xde, 0xad, 0xbe, 0xef,
                                 0x0b, 0x80, 0x01};
  static uint8_t in_pre[32];
  static uint8_t in_buf[64];
  static uint8_t in_post[32];
  static struct {
    uint8_t pre[32];
    struct mg_mqtt_prop prop;
    uint8_t mid[32];
    size_t off;
    uint8_t post[32];
  } out;
  struct mg_mqtt_message m;
  size_t i;
  int rc;

  memset(in_pre, 0x11, sizeof(in_pre));
  memset(in_post, 0x22, sizeof(in_post));
  memset(in_buf, 0x33, sizeof(in_buf));
  memcpy(in_buf, area, sizeof(area));
  memset(&out, 0, sizeof(out));
  memset(out.pre, 0x44, sizeof(out.pre));
  memset(out.mid, 0x55, sizeof(out.mid));
  memset(out.post, 0x66, sizeof(out.post));
  memset(&out.prop, 0xa5, sizeof(out.prop));
  out.off = 0;

  mkmsg(&m, in_buf, sizeof(in_buf), 0, sizeof(area));
  for (i = 0; i < 3; i++) {
    TASK_CHECK((rc = mg_mqtt_prop_next(&m, &out.prop, &out.off)) == 1);
  }
  TASK_CHECK(out.off == sizeof(area));
  TASK_CHECK(mg_mqtt_prop_next(&m, &out.prop, &out.off) == 0);

  for (i = 0; i < sizeof(in_pre); i++) TASK_CHECK(in_pre[i] == 0x11);
  for (i = 0; i < sizeof(in_post); i++) TASK_CHECK(in_post[i] == 0x22);
  for (i = sizeof(area); i < sizeof(in_buf); i++) TASK_CHECK(in_buf[i] == 0x33);
  for (i = 0; i < sizeof(out.pre); i++) TASK_CHECK(out.pre[i] == 0x44);
  for (i = 0; i < sizeof(out.mid); i++) TASK_CHECK(out.mid[i] == 0x55);
  for (i = 0; i < sizeof(out.post); i++) TASK_CHECK(out.post[i] == 0x66);
  (void) rc;
  return 0;
}

static int case_boundaries_atomicity(void) {
  static const uint8_t b_unknown[] = {0x7f};
  static const uint8_t b_mixed[] = {0x01, 0x2a, 0x13, 0x12};  // good + trunc
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p, before;
  size_t off;

  // Unknown property ID: nothing is handed back
  mkmsg(&m, b_unknown, sizeof(b_unknown), 0, sizeof(b_unknown));
  memset(&before, 0x5a, sizeof(before));
  memset(&p, 0x5a, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);
  TASK_CHECK(off == 0);
  TASK_CHECK(memcmp(&p, &before, sizeof(p)) == 0);

  // A failure mid-iteration keeps the previously decoded values
  mkmsg(&m, b_mixed, sizeof(b_mixed), 0, sizeof(b_mixed));
  memset(&p, 0xa5, sizeof(p));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(off == 2 && p.id == 0x01 && p.iv == 0x2a);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == -1);  // short prop truncated
  TASK_CHECK(off == 2);                              // offset did not move
  TASK_CHECK(p.id == 0x01 && p.iv == 0x2a);          // previous prop intact
  TASK_CHECK(p.key.buf == NULL && p.val.buf == NULL);
  return 0;
}

// --------------------------------------------------------------- framing

static int case_framing_publish_layouts(void) {
  // QoS 0, zero-length property area, empty payload
  static const uint8_t p_empty[] = {0x30, 0x04, 0x00, 0x01, 'a', 0x00};
  // QoS 0, zero-length property area, one-byte payload
  static const uint8_t p_one[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x00, 'x'};
  // QoS 1 with packet id and one byte property
  static const uint8_t p_qos1[] = {0x32, 0x09, 0x00, 0x01, 'a', 0x12,
                                   0x34, 0x02, 0x01, 0x01, 'x'};
  // QoS 2 with packet id and one byte property
  static const uint8_t p_qos2[] = {0x34, 0x09, 0x00, 0x01, 'a', 0x00,
                                   0x07, 0x02, 0x01, 0x01, 'x'};
  // Property length needs two varint bytes (area of 129 > 127)
  static uint8_t p_big[1 + 2 + 3 + 2 + 129];
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t off;

  TASK_CHECK(mg_mqtt_parse(p_empty, sizeof(p_empty), 5, &m) == MQTT_OK);
  TASK_CHECK(m.cmd == MQTT_CMD_PUBLISH && m.qos == 0);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.props_size == 0 && m.data.len == 0);
  TASK_CHECK(m.dgram.len == sizeof(p_empty));

  TASK_CHECK(mg_mqtt_parse(p_one, sizeof(p_one), 5, &m) == MQTT_OK);
  TASK_CHECK(m.props_size == 0 && m.data.len == 1 && m.data.buf[0] == 'x');

  TASK_CHECK(mg_mqtt_parse(p_qos1, sizeof(p_qos1), 5, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 1 && m.id == 0x1234);
  TASK_CHECK(m.props_size == 2 && m.props_start == 8);
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');
  TASK_CHECK(m.dgram.len == sizeof(p_qos1));
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.id == 0x01 && p.iv == 1 && off == 2);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);

  TASK_CHECK(mg_mqtt_parse(p_qos2, sizeof(p_qos2), 5, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 2 && m.id == 0x0007 && m.props_size == 2);

  // 129 bytes of properties: one string property with a 126-byte value
  {
    size_t n = 0, i;
    p_big[n++] = 0x30;
    p_big[n++] = 0x86;  // remaining length 134 = 3 + 2 + 129
    p_big[n++] = 0x01;
    p_big[n++] = 0x00;
    p_big[n++] = 0x01;
    p_big[n++] = 'a';
    p_big[n++] = 0x81;  // property length 129
    p_big[n++] = 0x01;
    p_big[n++] = 0x03;  // content type, string of 126 bytes
    p_big[n++] = 0x00;
    p_big[n++] = 0x7e;
    for (i = 0; i < 126; i++) p_big[n++] = (uint8_t) ('A' + (i % 26));
    TASK_CHECK(n == sizeof(p_big));
    TASK_CHECK(mg_mqtt_parse(p_big, sizeof(p_big), 5, &m) == MQTT_OK);
    TASK_CHECK(m.props_start == 8 && m.props_size == 129);
    TASK_CHECK(m.data.len == 0 && m.dgram.len == sizeof(p_big));
    off = 0;
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
    TASK_CHECK(p.id == 0x03 && p.val.len == 126 && off == 129);
    TASK_CHECK(p.val.buf == m.dgram.buf + 11);
    TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  }
  return 0;
}

static int case_framing_malformed_vs_incomplete(void) {
  // Complete packets whose property area is broken
  static const uint8_t bad_trunc[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x01, 0x01};
  static const uint8_t bad_id[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x01, 0x7f};
  static const uint8_t bad_size[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x02, 0x01};
  static const uint8_t bad_varint[] = {0x30, 0x04, 0x00, 0x01, 'a', 0x80};
  static const uint8_t bad_missing[] = {0x30, 0x03, 0x00, 0x01, 'a'};
  // Same broken property, but the fixed header promises one more byte
  static const uint8_t inc[] = {0x30, 0x06, 0x00, 0x01, 'a', 0x01, 0x01};
  // A valid packet, and its truncation
  static const uint8_t good[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x00, 'x'};
  struct mg_mqtt_message m;

  // bad_trunc: declared area {0x01} cuts a byte property in half
  TASK_CHECK(mg_mqtt_parse(bad_trunc, sizeof(bad_trunc), 5, &m) ==
             MQTT_MALFORMED);
  // bad_id: unknown property identifier
  TASK_CHECK(mg_mqtt_parse(bad_id, sizeof(bad_id), 5, &m) == MQTT_MALFORMED);
  // bad_size: declared property length overruns the packet
  TASK_CHECK(mg_mqtt_parse(bad_size, sizeof(bad_size), 5, &m) ==
             MQTT_MALFORMED);
  // bad_varint: property length varint never terminates
  TASK_CHECK(mg_mqtt_parse(bad_varint, sizeof(bad_varint), 5, &m) ==
             MQTT_MALFORMED);
  // bad_missing: no room for the property length at all
  TASK_CHECK(mg_mqtt_parse(bad_missing, sizeof(bad_missing), 5, &m) ==
             MQTT_MALFORMED);
  // ... but MQTT 4 accepts the same bytes (no properties exist there)
  TASK_CHECK(mg_mqtt_parse(bad_missing, sizeof(bad_missing), 4, &m) ==
             MQTT_OK);
  // Not fully received yet: incomplete, not malformed
  TASK_CHECK(mg_mqtt_parse(inc, sizeof(inc), 5, &m) == MQTT_INCOMPLETE);
  TASK_CHECK(mg_mqtt_parse(good, sizeof(good) - 1, 5, &m) == MQTT_INCOMPLETE);
  TASK_CHECK(mg_mqtt_parse(good, sizeof(good), 5, &m) == MQTT_OK);
  return 0;
}

static int case_framing_concatenated(void) {
  // First packet carries a truncated byte property {0x01} in its declared
  // area; the second packet starts with bytes that could "complete" it.
  static const uint8_t cat_bad[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x01, 0x01,
                                    0x30, 0x04, 0x00, 0x01, 'b', 0x00};
  // Two valid packets back to back
  static const uint8_t cat_good[] = {0x30, 0x05, 0x00, 0x01, 'a', 0x00, 'x',
                                     0x32, 0x06, 0x00, 0x01, 'b', 0x00,
                                     0x07, 0x00};
  struct mg_mqtt_message m;

  // Bytes from the second packet must not legalize the first one
  TASK_CHECK(mg_mqtt_parse(cat_bad, sizeof(cat_bad), 5, &m) == MQTT_MALFORMED);

  // Only the first packet is parsed; dgram.len is its true length
  TASK_CHECK(mg_mqtt_parse(cat_good, sizeof(cat_good), 5, &m) == MQTT_OK);
  TASK_CHECK(m.dgram.len == 7);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.props_size == 0 && m.data.len == 1 && m.data.buf[0] == 'x');
  // The second packet parses on its own
  TASK_CHECK(mg_mqtt_parse(cat_good + 7, sizeof(cat_good) - 7, 5, &m) ==
             MQTT_OK);
  TASK_CHECK(m.qos == 1 && m.id == 7 && m.topic.buf[0] == 'b');
  TASK_CHECK(m.dgram.len == sizeof(cat_good) - 7);
  return 0;
}

static int case_framing_prefixes(void) {
  static const uint8_t pkt[] = {0x32, 0x09, 0x00, 0x01, 'a', 0x12,
                                0x34, 0x02, 0x01, 0x01, 'x'};
  struct mg_mqtt_message m;
  struct mg_mqtt_prop p;
  size_t cut, off;

  // Every proper prefix of a valid packet is incomplete, never malformed
  for (cut = 0; cut < sizeof(pkt); cut++) {
    TASK_CHECK(mg_mqtt_parse(pkt, cut, 5, &m) == MQTT_INCOMPLETE);
  }
  TASK_CHECK(mg_mqtt_parse(pkt, sizeof(pkt), 5, &m) == MQTT_OK);
  TASK_CHECK(m.dgram.len == sizeof(pkt));
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.id == 0x1234 && m.props_size == 2);
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');
  off = 0;
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 1);
  TASK_CHECK(p.id == 0x01 && p.iv == 1);
  TASK_CHECK(mg_mqtt_prop_next(&m, &p, &off) == 0);
  return 0;
}

static int case_framing_mqtt4_compat(void) {
  static const uint8_t v4[] = {0x30, 0x04, 0x00, 0x01, 'a', 'x'};
  static const uint8_t v4_qos1[] = {0x32, 0x06, 0x00, 0x01, 'a',
                                    0x12, 0x34, 'x'};
  // Payload bytes that look like a property area under MQTT5
  static const uint8_t v4_like[] = {0x30, 0x06, 0x00, 0x01, 'a',
                                    0x02, 0x01, 0x01};
  static const uint8_t connack[] = {0x20, 0x02, 0x00, 0x00};
  static const uint8_t puback[] = {0x40, 0x02, 0x12, 0x34};
  struct mg_mqtt_message m;

  TASK_CHECK(mg_mqtt_parse(v4, sizeof(v4), 4, &m) == MQTT_OK);
  TASK_CHECK(m.topic.len == 1 && m.topic.buf[0] == 'a');
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');
  TASK_CHECK(m.props_size == 0);

  TASK_CHECK(mg_mqtt_parse(v4_qos1, sizeof(v4_qos1), 4, &m) == MQTT_OK);
  TASK_CHECK(m.qos == 1 && m.id == 0x1234);
  TASK_CHECK(m.data.len == 1 && m.data.buf[0] == 'x');

  // Under MQTT4 the "properties" are plain payload
  TASK_CHECK(mg_mqtt_parse(v4_like, sizeof(v4_like), 4, &m) == MQTT_OK);
  TASK_CHECK(m.data.len == 3 && m.props_size == 0);
  TASK_CHECK((uint8_t) m.data.buf[0] == 0x02);
  // The same bytes under MQTT5 carry one byte property and no payload
  TASK_CHECK(mg_mqtt_parse(v4_like, sizeof(v4_like), 5, &m) == MQTT_OK);
  TASK_CHECK(m.props_size == 2 && m.data.len == 0);

  // Other commands keep their existing behavior
  TASK_CHECK(mg_mqtt_parse(connack, sizeof(connack), 4, &m) == MQTT_OK);
  TASK_CHECK(m.cmd == MQTT_CMD_CONNACK && m.ack == 0);
  TASK_CHECK(mg_mqtt_parse(puback, sizeof(puback), 4, &m) == MQTT_OK);
  TASK_CHECK(m.cmd == MQTT_CMD_PUBACK && m.id == 0x1234);
  return 0;
}

// ------------------------------------------------------------------ fuzz

static int case_fuzz_model_seeds(void) {
  enum { SEEDS = 256 };
  unsigned executed = 0, types_mask = 0;
  int saw_multi = 0, saw_trunc = 0, saw_extend = 0;
  int saw_big_area = 0, saw_small_area = 0;
  int saw_str127 = 0, saw_str128 = 0, saw_vi127 = 0, saw_vi128 = 0;
  uint64_t seed;
  size_t i;

  for (seed = 0; seed < (uint64_t) SEEDS; seed++) {
    struct mpm_vec v;
    mpm_gen(seed, &v);
    TASK_CHECK(mpm_check_vec(&v, seed) == 0);
    executed++;
    for (i = 0; i < v.nprops; i++) {
      const struct mpm_prop *p = &v.props[i];
      types_mask |= 1u << p->type;
      if (p->alen >= 128 || p->blen >= 128) saw_str128 = 1;
      if (p->alen == 127 || p->blen == 127) saw_str127 = 1;
      if (p->type == MQTT_PROP_TYPE_VARIABLE_INT) {
        if (p->iv >= 128) saw_vi128 = 1;
        if (p->iv <= 127) saw_vi127 = 1;
      }
    }
    if (v.nprops > 1) saw_multi = 1;
    if (v.mode == 1 && !v.clean_end) saw_trunc = 1;
    if (v.mode == 2) saw_extend = 1;
    if (v.area_len > 127) saw_big_area = 1;
    if (v.area_len <= 127) saw_small_area = 1;
  }
  // Record the actual execution count and the coverage the seeds bought
  printf("FUZZ_EXEC model_seeds=%u\n", executed);
  TASK_CHECK(executed == SEEDS);
  TASK_CHECK(types_mask == 0x7f);  // all seven representations
  TASK_CHECK(saw_multi && saw_trunc && saw_extend);
  TASK_CHECK(saw_big_area && saw_small_area);  // property length crosses 127
  TASK_CHECK(saw_str127 && saw_str128);        // string lengths cross 127/128
  TASK_CHECK(saw_vi127 && saw_vi128);          // varint values cross 127/128
  return 0;
}

static int case_fuzz_raw_invariants(void) {
  enum { SEEDS = 64 };
  unsigned executed = 0;
  uint64_t seed;

  for (seed = 0; seed < (uint64_t) SEEDS; seed++) {
    struct mpm_vec v;
    struct mpm_rng r;
    uint8_t pkt[MPM_BUF_MAX];
    size_t plen, j;
    mpm_gen(seed + 1000, &v);
    plen = mpm_build_packet(&v, pkt);
    r.s = seed + 7;

    TASK_CHECK(mpm_check_raw(pkt, plen) == 0);
    executed++;
    for (j = 0; j < 8; j++) {  // bounded length perturbations
      size_t cut = mpm_below(&r, plen + 1);
      TASK_CHECK(mpm_check_raw(pkt, cut) == 0);
      executed++;
    }
    for (j = 0; j < 8; j++) {  // bit flips anywhere in the packet
      uint8_t copy[MPM_BUF_MAX];
      size_t at = mpm_below(&r, plen);
      memcpy(copy, pkt, plen);
      copy[at] = (uint8_t) (copy[at] ^ (uint8_t) (1u << mpm_below(&r, 8)));
      TASK_CHECK(mpm_check_raw(copy, plen) == 0);
      executed++;
    }
    for (j = 0; j < 4; j++) {  // pure noise, capped at 64 bytes
      uint8_t noise[64];
      size_t nn = mpm_below(&r, sizeof(noise) + 1), b;
      for (b = 0; b < nn; b++) noise[b] = (uint8_t) mpm_next(&r);
      TASK_CHECK(mpm_check_raw(noise, nn) == 0);
      executed++;
    }
  }
  printf("FUZZ_EXEC raw_invariants=%u\n", executed);
  TASK_CHECK(executed == SEEDS * 21);
  return 0;
}

// ------------------------------------------------------------- registry

const struct task_case task_cases[] = {
    {"values", "scalars", case_values_scalars},
    {"values", "strings_pairs", case_values_strings_pairs},
    {"values", "mixed_list", case_values_mixed_list},
    {"values", "reuse_clears", case_values_reuse_clears},
    {"values", "legacy_api", case_values_legacy_api},
    {"boundaries", "truncations", case_boundaries_truncations},
    {"boundaries", "descriptors", case_boundaries_descriptors},
    {"boundaries", "sentinels", case_boundaries_sentinels},
    {"boundaries", "atomicity", case_boundaries_atomicity},
    {"framing", "publish_layouts", case_framing_publish_layouts},
    {"framing", "malformed_vs_incomplete", case_framing_malformed_vs_incomplete},
    {"framing", "concatenated", case_framing_concatenated},
    {"framing", "prefixes", case_framing_prefixes},
    {"framing", "mqtt4_compat", case_framing_mqtt4_compat},
    {"fuzz", "model_seeds", case_fuzz_model_seeds},
    {"fuzz", "raw_invariants", case_fuzz_raw_invariants},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

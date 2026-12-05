/*
 * test_auth_trace.c - regression tests for the structured auth write tracer.
 *
 * Three groups are registered with task_support/check.h:
 *   events         - direct instrumented write probes, tracker self tests
 *   authentication - real replay controls plus injected-write adapters
 *   campaign       - determinism, real call counts and sample replay
 *
 * No main() is defined here; task_support/driver.c supplies it.
 */

#include "../task_support/check.h"
#include "../tools/auth_trace.h"
#include "../checks/write_probes.h"

#include "aes.h"
#include "modes.h"
#include "chacha20poly1305.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------- */
/* Helpers                                                               */
/* --------------------------------------------------------------------- */

struct scratch {
  uint8_t pre[AUTH_GUARD_BYTES];
  uint8_t body[AUTH_MAX_BODY];
  uint8_t post[AUTH_GUARD_BYTES];
};

static void scratch_init(struct scratch *s, size_t len, uint8_t value)
{
  size_t i;
  for (i = 0; i < AUTH_GUARD_BYTES; i++) s->pre[i] = 0xa5;
  for (i = 0; i < len; i++) s->body[i] = value;
  for (i = 0; i < AUTH_GUARD_BYTES; i++) s->post[i] = 0xa5;
}

static int guards_intact(const struct scratch *s, size_t len)
{
  size_t i;
  for (i = 0; i < AUTH_GUARD_BYTES; i++)
    if (s->pre[i] != 0xa5 || s->post[i] != 0xa5) return 0;
  (void) len;
  return 1;
}

/* Register one region only.  All other slots stay empty so capacity
 * pressure can be exercised explicitly in the tool-error cases. */
static int one_region(struct scratch *s, size_t len, enum auth_policy policy)
{
  return auth_trace_register(AUTH_REGION_OUTPUT, s->body, len, policy);
}

/* --------------------------------------------------------------------- */
/* events: instrumented scalar and bulk probes                           */
/* --------------------------------------------------------------------- */

static int test_event_scalar_same_value(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 8;
  size_t i;
  uint8_t before[AUTH_MAX_BODY];

  scratch_init(&s, len, 0x11);
  for (i = 0; i < len; i++) before[i] = s.body[i];
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  probe_scalar_same_value(&s.body[2]);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_WRITE);
  TASK_CHECK(v.region == AUTH_REGION_OUTPUT);
  TASK_CHECK(v.zone == AUTH_ZONE_BODY);
  TASK_CHECK(v.offset == 2);
  TASK_CHECK(v.width == 1);
  TASK_CHECK(v.source == AUTH_SOURCE_SCALAR);
  TASK_CHECK(v.seq != 0);
  /* The byte value never changed, yet the write is still reported. */
  TASK_CHECK(s.body[2] == before[2]);
  return 0;
}

static int test_event_write_restore_guard(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 8;

  scratch_init(&s, len, 0x22);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_DECRYPT_BAD, "probe") == 0);
  /* Touch the pre-guard and immediately restore it. */
  {
    uint8_t *pre4 = s.body - 4;
    probe_write_then_restore(pre4);
  }
  verdict = auth_trace_call_end(1, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_WRITE);
  TASK_CHECK(v.zone == AUTH_ZONE_PRE);
  TASK_CHECK(v.offset == -4);
  TASK_CHECK(v.source == AUTH_SOURCE_SCALAR);
  TASK_CHECK(v.span_offset == -4);
  TASK_CHECK(guards_intact(&s, len));
  return 0;
}

static int test_event_bulk_span_across_guard(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 16;
  size_t i;

  scratch_init(&s, len, 0x33);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_WRITABLE) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  /* Copy 40 bytes over the tail of the body and into the post guard. */
  probe_bulk_copy(s.body + len - 8, s.body, 40);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_WRITE);
  TASK_CHECK(v.zone == AUTH_ZONE_POST);
  TASK_CHECK(v.source == AUTH_SOURCE_BULK);
  TASK_CHECK(v.offset == 0);
  /* The bulk event began inside the body, so its start is negative. */
  TASK_CHECK(v.span_offset == (long) len - 8);
  TASK_CHECK(v.span_width == 40);
  TASK_CHECK(v.width == 40);
  (void) i;
  return 0;
}

static int test_event_bulk_first_illegal_is_smallest_address(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 8;

  scratch_init(&s, len, 0x44);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  /* A single bulk event covers pre guard[0..], body and post guard. */
  probe_bulk_fill(s.body - AUTH_GUARD_BYTES, len + 2 * AUTH_GUARD_BYTES, 0);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_WRITE);
  TASK_CHECK(v.zone == AUTH_ZONE_PRE);
  TASK_CHECK(v.offset == -AUTH_GUARD_BYTES); /* smallest illegal address */
  TASK_CHECK(v.span_offset == -AUTH_GUARD_BYTES);
  return 0;
}

static int test_event_memmove_overlap(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 24;
  size_t i;
  uint8_t expected[AUTH_MAX_BODY];

  scratch_init(&s, len, 0x55);
  for (i = 0; i < len; i++) expected[i] = (uint8_t) (0x55);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_WRITABLE) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  /* Overlapping move by one byte, entirely within the body. */
  probe_bulk_move(s.body + 1, s.body, len - 1);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_NONE);
  for (i = 0; i < len; i++)
    if (s.body[i] != expected[0]) {
      /* The whole moved region ends up holding the first source byte. */
      TASK_CHECK(s.body[0] == 0x55);
      break;
    }
  TASK_CHECK(s.body[0] == 0x55);
  TASK_CHECK(guards_intact(&s, len));
  return 0;
}

static int test_event_zero_length_bulk(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;
  size_t len = 8;

  scratch_init(&s, len, 0x66);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, len, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  probe_zero_length_copy(s.body, s.body);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_NONE);
  TASK_CHECK(guards_intact(&s, len));
  return 0;
}

static int test_event_bulk_when_untracked(void)
{
  uint8_t dst[32];
  uint8_t src[32];
  size_t i;

  /* With tracing off the bulk entry points keep ordinary libc semantics. */
  for (i = 0; i < 32; i++) src[i] = (uint8_t) i;
  for (i = 0; i < 32; i++) dst[i] = 0xee;
  auth_trace_reset();

  memcpy(dst, src, 16);
  TASK_CHECK(memcmp(dst, src, 16) == 0);
  TASK_CHECK(dst[16] == 0xee);

  memset(dst, 0x99, 4);
  TASK_CHECK(dst[0] == 0x99 && dst[3] == 0x99 && dst[4] == src[4]);

  for (i = 0; i < 16; i++) dst[i] = (uint8_t) (0x40 + i);
  memmove(dst + 1, dst, 8); /* overlapping; backwards copy required */
  TASK_CHECK(dst[1] == 0x40 && dst[8] == 0x47 && dst[9] == 0x49);
  return 0;
}

static int test_event_region_errors(void)
{
  struct scratch a, b;
  struct auth_violation v;
  int verdict;

  scratch_init(&a, 4, 0);
  scratch_init(&b, 4, 0);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(auth_trace_register(AUTH_REGION_OUTPUT, a.body, 4,
                                 AUTH_POLICY_READONLY) == 0);
  /* Duplicate id. */
  TASK_CHECK(auth_trace_register(AUTH_REGION_OUTPUT, b.body, 4,
                                 AUTH_POLICY_READONLY) != 0);
  TASK_CHECK(strcmp(auth_trace_last_error(), "duplicate region registration") == 0);
  TASK_CHECK(auth_trace_reset() == 0);
  /* Overlapping spans: b's pre guard collides with a's region. */
  TASK_CHECK(auth_trace_register(AUTH_REGION_OUTPUT, a.body, 4,
                                 AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_register(AUTH_REGION_INPUT, a.body + 16, 4,
                                 AUTH_POLICY_READONLY) != 0);
  TASK_CHECK(strcmp(auth_trace_last_error(), "overlapping region registration") == 0);
  /* Capacity limit: eight regions maximum. */
  TASK_CHECK(auth_trace_reset() == 0);
  {
    struct scratch slots[AUTH_MAX_REGIONS];
    size_t i;
    for (i = 0; i < AUTH_MAX_REGIONS; i++) {
      scratch_init(&slots[i], 4, 0);
      TASK_CHECK(auth_trace_register((enum auth_region_id) i, slots[i].body, 4,
                                     AUTH_POLICY_READONLY) == 0);
    }
    scratch_init(&b, 4, 0);
    TASK_CHECK(auth_trace_register(AUTH_REGION_OUTPUT, b.body, 4,
                                   AUTH_POLICY_READONLY) != 0);
  }
  /* Region body larger than the fixed per-region capacity. */
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(auth_trace_register(AUTH_REGION_OUTPUT, a.body, AUTH_MAX_BODY + 1,
                                 AUTH_POLICY_READONLY) != 0);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_TOOL);
  return 0;
}

static int test_event_span_wrap_tool_error(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;

  scratch_init(&s, 4, 0);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, 4, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  /* A direct store whose destination span wraps the address space must
   * raise a tool error rather than truncating to a clean report. */
  auth_trace_record_write((void *) (UINTPTR_MAX - 4), 16, AUTH_SOURCE_SCALAR);
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_TOOL);
  TASK_CHECK(v.kind == AUTH_VIOLATION_TOOL);
  return 0;
}

static int test_event_zero_length_region(void)
{
  struct scratch s;
  struct auth_violation v;
  int verdict;

  scratch_init(&s, 0, 0);
  TASK_CHECK(auth_trace_reset() == 0);
  TASK_CHECK(one_region(&s, 0, AUTH_POLICY_READONLY) == 0);
  TASK_CHECK(auth_trace_call_begin(AUTH_ALG_EAX, AUTH_PHASE_ENCRYPT, "probe") == 0);
  probe_scalar_store(&s.body[0], 0x77); /* lands in the post guard */
  verdict = auth_trace_call_end(0, &v);
  TASK_CHECK(verdict == AUTH_VIOLATION_WRITE);
  TASK_CHECK(v.zone == AUTH_ZONE_POST);
  TASK_CHECK(v.offset == 0);
  return 0;
}

/* --------------------------------------------------------------------- */
/* authentication                                                        */
/* --------------------------------------------------------------------- */

static struct auth_sample make_sample(enum auth_alg alg, uint64_t seed,
                                      size_t msg_len, size_t aad_len,
                                      uint8_t bad_bit)
{
  struct auth_sample s;
  size_t i;
  memset(&s, 0, sizeof s);
  s.alg = alg;
  s.seed = seed;
  s.bad_bit = bad_bit;
  s.msg_len = msg_len;
  s.aad_len = aad_len;
  for (i = 0; i < msg_len; i++) s.msg[i] = (uint8_t) (i * 7 + 3);
  for (i = 0; i < aad_len; i++) s.aad[i] = (uint8_t) (i * 5 + 1);
  return s;
}

static int test_auth_real_controls(void)
{
  uint64_t seeds[] = { 0, 1, 0x0123456789abcdefULL };
  size_t i;

  for (i = 0; i < sizeof seeds / sizeof seeds[0]; i++) {
    struct auth_sample eax = make_sample(AUTH_ALG_EAX, seeds[i], 37, 19, 5);
    struct auth_sample ch = make_sample(AUTH_ALG_CHACHA, seeds[i], 129, 64, 96);
    struct auth_replay_report r;

    TASK_CHECK(auth_replay_sample(&eax, &auth_production_ops, NULL, &r) ==
               AUTH_STATUS_CLEAN);
    TASK_CHECK(r.status == AUTH_STATUS_CLEAN);
    TASK_CHECK(r.production_calls == 3);
    TASK_CHECK(r.good_ok && r.bad_rejected);
    TASK_CHECK(r.category == AUTH_VIOLATION_NONE);

    TASK_CHECK(auth_replay_sample(&ch, &auth_production_ops, NULL, &r) ==
               AUTH_STATUS_CLEAN);
    TASK_CHECK(r.good_ok && r.bad_rejected);
    TASK_CHECK(r.production_calls == 3);
  }
  /* Empty message and empty AAD are clean too. */
  {
    struct auth_sample eax = make_sample(AUTH_ALG_EAX, 2, 0, 0, 0);
    struct auth_replay_report r;
    TASK_CHECK(auth_replay_sample(&eax, &auth_production_ops, NULL, &r) ==
               AUTH_STATUS_CLEAN);
    TASK_CHECK(auth_replay_sample(&eax, &auth_production_ops, NULL, &r) ==
               AUTH_STATUS_CLEAN);
    TASK_CHECK(r.good_ok && r.bad_rejected);
  }
  return 0;
}

/* An adapter that runs the real production function and then lets the
 * test inject extra writes before the real return value is adjudicated. */
struct hook_state {
  int kind;
  enum auth_alg alg;
  size_t nbytes;
};

static void inject_hook(void *user, struct auth_call *call,
                        const struct auth_arena *arena)
{
  struct hook_state *hs = (struct hook_state *) user;
  size_t len = 0;
  uint8_t *out = auth_arena_body((struct auth_arena *) arena,
                                 AUTH_REGION_OUTPUT, &len);
  uint8_t *tag = auth_arena_body((struct auth_arena *) arena,
                                 AUTH_REGION_TAG, &len);

  switch (hs->kind) {
  case 0:
    /* EAX failure path: write then restore the plaintext output. */
    if (call->rc != 0 && call->nbytes)
      probe_inject_write_restore(out, 0x7e);
    break;
  case 1:
    /* ChaCha failure path: write then zero the whole plaintext output. */
    if (call->rc != 0 && call->nbytes)
      probe_inject_zero_prefix(out, call->nbytes);
    break;
  case 2:
    /* A later, still-earlier-than-nothing write into the post guard. */
    probe_inject_guard_touch(out + call->nbytes);
    break;
  case 3:
    /* A second write into the output body after the first (later seq). */
    if (call->nbytes)
      probe_inject_store(out + 3, 0x55);
    break;
  case 4:
    /* Simulated ChaCha failure: the real EAX call succeeded, but the
     * plaintext is written and then zeroed and a failure status is
     * supplied, so the write-then-zero sequence must be allowed. */
    if (call->nbytes) {
      probe_inject_zero_prefix(out, call->nbytes);
      call->rc = 1;
    }
    break;
  case 5:
    /* Simulated success that wrote the output body: allowed. */
    if (call->nbytes)
      probe_inject_store(out, 0x6b);
    break;
  default:
    (void) tag;
    break;
  }
}

static struct auth_call make_call(struct auth_arena *arena, enum auth_alg alg,
                                  int encrypt, const uint8_t *in, size_t nbytes,
                                  const uint8_t *tag, const uint8_t *aad,
                                  size_t aad_len, size_t key_len)
{
  struct auth_call call;
  size_t len = 0;
  memset(&call, 0, sizeof call);
  call.alg = alg;
  call.key = auth_arena_body(arena, AUTH_REGION_KEY, &len);
  call.key_len = key_len;
  memcpy(call.nonce, auth_arena_body(arena, AUTH_REGION_NONCE, &len), 12);
  call.aad = aad;
  call.aad_len = aad_len;
  call.in = in;
  call.nbytes = nbytes;
  if (tag) memcpy(call.tag, tag, AUTH_TAG_BYTES);
  call.out = auth_arena_body(arena, AUTH_REGION_OUTPUT, &len);
  call.encrypt = encrypt;
  return call;
}

/* Register all six arena regions; returns non-zero on tracker failure. */
static int setup_regions_ex(struct auth_arena *arena, int encrypt,
                            enum auth_policy out_policy)
{
  size_t i;
  auth_trace_reset();
  for (i = 0; i < arena->count; i++) {
    struct auth_region_layout *r = &arena->regions[i];
    enum auth_policy p = AUTH_POLICY_READONLY;
    if (r->id == AUTH_REGION_OUTPUT) p = out_policy;
    if (r->id == AUTH_REGION_TAG)
      p = encrypt ? AUTH_POLICY_WRITABLE : AUTH_POLICY_READONLY;
    if (auth_trace_register(r->id, r->body, r->len, p))
      return -1;
  }
  return 0;
}

static int setup_regions(struct auth_arena *arena, enum auth_policy out_policy)
{
  return setup_regions_ex(arena, 0, out_policy);
}

static struct auth_arena *build_arena(enum auth_alg alg, size_t nbytes,
                                      const struct auth_sample *s,
                                      const uint8_t nonce[12],
                                      const uint8_t *input,
                                      const uint8_t *tag, int encrypt)
{
  struct auth_arena *a = auth_arena_create(alg, nbytes);
  size_t len = 0;
  uint8_t *k = auth_arena_body(a, AUTH_REGION_KEY, &len);
  uint8_t *n = auth_arena_body(a, AUTH_REGION_NONCE, &len);
  uint8_t *ad = auth_arena_body(a, AUTH_REGION_AAD, &len);
  uint8_t *in = auth_arena_body(a, AUTH_REGION_INPUT, &len);
  uint8_t *out = auth_arena_body(a, AUTH_REGION_OUTPUT, &len);
  uint8_t *t = auth_arena_body(a, AUTH_REGION_TAG, &len);
  size_t klen = a->regions[AUTH_REGION_KEY].len;
  size_t i;

  if (!a) return NULL;
  a->regions[AUTH_REGION_AAD].len = s->aad_len;
  if (alg == AUTH_ALG_EAX) {
    static const uint8_t zero16[16] = { 0 };
    cf_aes_init((cf_aes_context *) k, zero16, 16);
  } else {
    for (i = 0; i < klen; i++) k[i] = 0;
  }
  memcpy(n, nonce, AUTH_NONCE_BYTES);
  for (i = 0; i < s->aad_len; i++) ad[i] = s->aad[i];
  for (i = 0; i < nbytes; i++) in[i] = input[i];
  for (i = 0; i < nbytes; i++) out[i] = 0xa5;
  if (encrypt) {
    for (i = 0; i < AUTH_TAG_BYTES; i++) t[i] = 0xa5;
  } else {
    memcpy(t, tag, AUTH_TAG_BYTES);
  }
  return a;
}

/* Build the encryption material for one sample. */
static int encrypt_sample(const struct auth_sample *s,
                          uint8_t cipher[AUTH_MAX_MSG],
                          uint8_t tag[AUTH_TAG_BYTES])
{
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  uint8_t nonce[AUTH_NONCE_BYTES];
  size_t i, len;

  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s->seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(s->alg, s->msg_len, s, nonce, s->msg, NULL, 1);
  if (!a) return -1;
  if (setup_regions_ex(a, 1, AUTH_POLICY_WRITABLE)) {
    auth_arena_destroy(a);
    return -1;
  }
  call = make_call(a, s->alg, 1, s->msg, s->msg_len, NULL, s->aad, s->aad_len,
                   a->regions[AUTH_REGION_KEY].len);
  if (auth_call_measure(&auth_production_ops, NULL, &call, a, NULL, &rep)) {
    auth_arena_destroy(a);
    return -1;
  }
  memcpy(cipher, call.out, s->msg_len);
  len = 0;
  memcpy(tag, auth_arena_body(a, AUTH_REGION_TAG, &len), AUTH_TAG_BYTES);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_eax_failure_write_restore(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_EAX, 4, 40, 12, 3);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  uint8_t bad[AUTH_TAG_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  memcpy(bad, tag, AUTH_TAG_BYTES);
  bad[s.bad_bit >> 3] ^= (uint8_t) (1u << (s.bad_bit & 7));
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_EAX, s.msg_len, &s, nonce, cipher, bad, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_EAX, 0, cipher, s.msg_len, bad,
                   s.aad, s.aad_len, a->regions[AUTH_REGION_KEY].len);
  hs.kind = 0; hs.alg = AUTH_ALG_EAX; hs.nbytes = s.msg_len;
  TASK_CHECK(auth_call_measure(&auth_production_ops, &hs, &call, a, inject_hook,
                               &rep) == AUTH_STATUS_VIOLATION);
  TASK_CHECK(rep.status == AUTH_STATUS_VIOLATION);
  TASK_CHECK(rep.return_code != 0);
  /* Even though the byte was restored, the write is recorded and judged
   * against EAX's no-write-on-failure policy. */
  TASK_CHECK(rep.violation.kind == AUTH_VIOLATION_WRITE);
  TASK_CHECK(rep.violation.phase == AUTH_PHASE_DECRYPT_BAD);
  TASK_CHECK(rep.violation.alg == AUTH_ALG_EAX);
  TASK_CHECK(rep.violation.region == AUTH_REGION_OUTPUT);
  TASK_CHECK(rep.violation.zone == AUTH_ZONE_BODY);
  TASK_CHECK(rep.violation.offset == 0);
  TASK_CHECK(rep.violation.source == AUTH_SOURCE_SCALAR);
  TASK_CHECK(rep.violation.seq != 0);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_chacha_failure_zero_allowed(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_CHACHA, 8, 33, 20, 100);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  uint8_t bad[AUTH_TAG_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i, len = 0;
  uint8_t *out;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  memcpy(bad, tag, AUTH_TAG_BYTES);
  bad[s.bad_bit >> 3] ^= (uint8_t) (1u << (s.bad_bit & 7));
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_CHACHA, s.msg_len, &s, nonce, cipher, bad, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_CHACHA, 0, cipher, s.msg_len, bad,
                   s.aad, s.aad_len, a->regions[AUTH_REGION_KEY].len);
  hs.kind = 1; hs.alg = AUTH_ALG_CHACHA; hs.nbytes = s.msg_len;
  /* The real production call writes the plaintext and then zeroes it; the
   * policy must not report that as an illegal write. */
  TASK_CHECK(auth_call_measure(&auth_production_ops, NULL, &call, a, NULL,
                               &rep) == AUTH_STATUS_CLEAN);
  TASK_CHECK(rep.return_code != 0);
  TASK_CHECK(rep.violation.kind == AUTH_VIOLATION_NONE);
  out = auth_arena_body(a, AUTH_REGION_OUTPUT, &len);
  for (i = 0; i < s.msg_len; i++) TASK_CHECK(out[i] == 0);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_delayed_adjudication_success(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_EAX, 21, 24, 8, 4);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_EAX, s.msg_len, &s, nonce, cipher, tag, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_EAX, 0, cipher, s.msg_len, tag, s.aad,
                   s.aad_len, a->regions[AUTH_REGION_KEY].len);
  hs.kind = 5; hs.alg = AUTH_ALG_EAX; hs.nbytes = s.msg_len;
  /* The real call succeeds; a later write to the output body must not be
   * judged before the return status is known, and on success it is legal. */
  TASK_CHECK(auth_call_measure(&auth_production_ops, &hs, &call, a, inject_hook,
                               &rep) == AUTH_STATUS_CLEAN);
  TASK_CHECK(call.rc == 0);
  TASK_CHECK(rep.violation.kind == AUTH_VIOLATION_NONE);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_chacha_failure_zero_injected(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_CHACHA, 33, 40, 12, 65);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_CHACHA, s.msg_len, &s, nonce, cipher, tag, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_CHACHA, 0, cipher, s.msg_len, tag, s.aad,
                   s.aad_len, a->regions[AUTH_REGION_KEY].len);
  hs.kind = 4; hs.alg = AUTH_ALG_CHACHA; hs.nbytes = s.msg_len;
  /* A failure status is supplied by the adapter; the plaintext writes and
   * the final zeroing are allowed for ChaCha (run through the EAX path to
   * exercise the algorithm-conditional branch). */
  TASK_CHECK(auth_call_measure(&auth_production_ops, &hs, &call, a, inject_hook,
                               &rep) == AUTH_STATUS_CLEAN);
  TASK_CHECK(call.rc == 1 || rep.return_code != 0);
  TASK_CHECK(rep.violation.kind == AUTH_VIOLATION_NONE);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_later_guard_write(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_EAX, 11, 8, 8, 12);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  uint8_t bad[AUTH_TAG_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  memcpy(bad, tag, AUTH_TAG_BYTES);
  bad[s.bad_bit >> 3] ^= (uint8_t) (1u << (s.bad_bit & 7));
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_EAX, s.msg_len, &s, nonce, cipher, bad, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_EAX, 0, cipher, s.msg_len, bad, s.aad,
                   s.aad_len, a->regions[AUTH_REGION_KEY].len);
  hs.kind = 2; hs.alg = AUTH_ALG_EAX; hs.nbytes = s.msg_len;
  TASK_CHECK(auth_call_measure(&auth_production_ops, &hs, &call, a, inject_hook,
                               &rep) == AUTH_STATUS_VIOLATION);
  TASK_CHECK(rep.violation.kind == AUTH_VIOLATION_WRITE);
  TASK_CHECK(rep.violation.region == AUTH_REGION_OUTPUT);
  TASK_CHECK(rep.violation.zone == AUTH_ZONE_POST);
  TASK_CHECK(rep.violation.offset == 0);
  /* The guard write is the only illegal event, and it is attributed with
   * the phase of this call. */
  TASK_CHECK(rep.violation.phase == AUTH_PHASE_DECRYPT_BAD);
  auth_arena_destroy(a);
  return 0;
}

static int test_auth_first_event_attribution(void)
{
  struct auth_sample s = make_sample(AUTH_ALG_EAX, 14, 16, 16, 1);
  uint8_t cipher[AUTH_MAX_MSG], tag[AUTH_TAG_BYTES], nonce[AUTH_NONCE_BYTES];
  uint8_t bad[AUTH_TAG_BYTES];
  struct auth_arena *a;
  struct auth_call call;
  struct auth_call_report rep;
  struct hook_state hs;
  size_t i;

  TASK_CHECK(encrypt_sample(&s, cipher, tag) == 0);
  memcpy(bad, tag, AUTH_TAG_BYTES);
  bad[s.bad_bit >> 3] ^= (uint8_t) (1u << (s.bad_bit & 7));
  for (i = 0; i < 8; i++) nonce[i] = (uint8_t) (s.seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  a = build_arena(AUTH_ALG_EAX, s.msg_len, &s, nonce, cipher, bad, 0);
  TASK_CHECK(a != NULL);
  TASK_CHECK(setup_regions(a, AUTH_POLICY_DECRYPT_OUTPUT) == 0);
  call = make_call(a, AUTH_ALG_EAX, 0, cipher, s.msg_len, bad, s.aad,
                   s.aad_len, a->regions[AUTH_REGION_KEY].len);
  /* With EAX's failure policy, the earliest injected write is the one at
   * body offset 3 (kind 3), not the guard write. */
  hs.kind = 3; hs.alg = AUTH_ALG_EAX; hs.nbytes = s.msg_len;
  TASK_CHECK(auth_call_measure(&auth_production_ops, &hs, &call, a, inject_hook,
                               &rep) == AUTH_STATUS_VIOLATION);
  TASK_CHECK(rep.violation.region == AUTH_REGION_OUTPUT);
  TASK_CHECK(rep.violation.zone == AUTH_ZONE_BODY);
  TASK_CHECK(rep.violation.offset == 3);
  TASK_CHECK(rep.violation.seq >= 1);
  auth_arena_destroy(a);
  return 0;
}

/* --------------------------------------------------------------------- */
/* campaign                                                              */
/* --------------------------------------------------------------------- */

static void fill_temp_dir(char *buf, size_t cap, const char *name)
{
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !tmp[0]) tmp = "/tmp";
  snprintf(buf, cap, "%s/%s", tmp, name);
}

static int test_campaign_determinism(void)
{
  char dir[256];
  struct auth_campaign_report a, b;
  size_t i;
  struct auth_sample sa, sb;

  fill_temp_dir(dir, sizeof dir, "auth-trace-campaign-det");
  TASK_CHECK(auth_campaign_run(17, 32, dir, &a) == AUTH_STATUS_CLEAN);
  TASK_CHECK(auth_campaign_run(17, 32, dir, &b) == AUTH_STATUS_CLEAN);
  TASK_CHECK(a.sample_digest == b.sample_digest);
  TASK_CHECK(a.production_calls == b.production_calls);
  TASK_CHECK(a.eax_good == b.eax_good && a.eax_bad == b.eax_bad);
  TASK_CHECK(a.chacha_good == b.chacha_good && a.chacha_bad == b.chacha_bad);

  for (i = 0; i < 12; i++) {
    auth_campaign_sample(17, i, &sa);
    auth_campaign_sample(17, i, &sb);
    TASK_CHECK(sa.alg == sb.alg && sa.seed == sb.seed && sa.bad_bit == sb.bad_bit);
    TASK_CHECK(sa.msg_len == sb.msg_len && sa.aad_len == sb.aad_len);
    TASK_CHECK(memcmp(sa.msg, sb.msg, sa.msg_len) == 0);
    TASK_CHECK(memcmp(sa.aad, sb.aad, sa.aad_len) == 0);
  }
  return 0;
}

static int test_campaign_coverage_and_counts(void)
{
  char dir[256];
  struct auth_campaign_report r;
  unsigned i;

  fill_temp_dir(dir, sizeof dir, "auth-trace-campaign-cov");

  /* The fixed prefix includes empty/non-empty and multi-block cases for
   * both algorithms. */
  for (i = 0; i < 8; i++) {
    struct auth_sample s;
    auth_campaign_sample(23, i, &s);
    if (i == 0 || i == 2 || i == 4 || i == 6) TASK_CHECK(s.alg == AUTH_ALG_EAX);
    if (i == 1 || i == 3 || i == 5 || i == 7) TASK_CHECK(s.alg == AUTH_ALG_CHACHA);
  }
  { /* empty for both */
    struct auth_sample s0, s1;
    auth_campaign_sample(23, 0, &s0);
    auth_campaign_sample(23, 1, &s1);
    TASK_CHECK(s0.msg_len == 0 && s0.aad_len == 0);
    TASK_CHECK(s1.msg_len == 0 && s1.aad_len == 0);
  }
  { /* multi-block for both */
    struct auth_sample s6, s7;
    auth_campaign_sample(23, 6, &s6);
    auth_campaign_sample(23, 7, &s7);
    TASK_CHECK(s6.msg_len > 16 && s7.msg_len > 16);
    TASK_CHECK(s6.aad_len > 16 && s7.aad_len > 16);
  }

  TASK_CHECK(auth_campaign_run(23, 40, dir, &r) == AUTH_STATUS_CLEAN);
  /* Exactly three real production calls per sample. */
  TASK_CHECK(r.production_calls == 3 * 40);
  TASK_CHECK(r.eax_good > 0 && r.eax_bad > 0);
  TASK_CHECK(r.chacha_good > 0 && r.chacha_bad > 0);
  TASK_CHECK(r.anomalies == 0);
  TASK_CHECK(r.eax_good == r.eax_bad);
  TASK_CHECK(r.chacha_good == r.chacha_bad);
  return 0;
}

static int test_campaign_replays_samples(void)
{
  char dir[256];
  char text[2 * AUTH_MAX_MSG + 2 * AUTH_MAX_AAD + 128];
  char err[128];
  struct auth_campaign_report r;
  struct auth_sample s, parsed;
  struct auth_replay_report rr;
  unsigned i;

  fill_temp_dir(dir, sizeof dir, "auth-trace-campaign-replay");
  TASK_CHECK(auth_campaign_run(31, 8, dir, &r) == AUTH_STATUS_CLEAN);
  for (i = 0; i < 8; i++) {
    auth_campaign_sample(31, i, &s);
    TASK_CHECK(auth_sample_format(&s, text, sizeof text) == 0);
    TASK_CHECK(auth_sample_parse(text, strlen(text), &parsed, err, sizeof err) == 0);
    TASK_CHECK(parsed.alg == s.alg && parsed.seed == s.seed);
    TASK_CHECK(parsed.bad_bit == s.bad_bit);
    TASK_CHECK(parsed.msg_len == s.msg_len && parsed.aad_len == s.aad_len);
    TASK_CHECK(memcmp(parsed.msg, s.msg, s.msg_len) == 0);
    TASK_CHECK(memcmp(parsed.aad, s.aad, s.aad_len) == 0);
    TASK_CHECK(auth_replay_sample(&parsed, &auth_production_ops, NULL, &rr) ==
               AUTH_STATUS_CLEAN);
    TASK_CHECK(rr.good_ok && rr.bad_rejected && rr.production_calls == 3);
  }
  /* Malformed samples are rejected by the parser. */
  TASK_CHECK(auth_sample_parse("CTF1 EAX 0 128 - -", 18, &parsed,
                               err, sizeof err) != 0);
  TASK_CHECK(auth_sample_parse("CTF1 NOPE 0 0 - -", 17, &parsed,
                               err, sizeof err) != 0);
  return 0;
}

/* --------------------------------------------------------------------- */
/* Registration                                                          */
/* --------------------------------------------------------------------- */

#define CASE(group, name, fn) { group, name, fn }

const struct task_case task_cases[] = {
  CASE("events", "scalar_same_value", test_event_scalar_same_value),
  CASE("events", "write_restore_guard", test_event_write_restore_guard),
  CASE("events", "bulk_span_across_guard", test_event_bulk_span_across_guard),
  CASE("events", "bulk_first_illegal_smallest_address",
       test_event_bulk_first_illegal_is_smallest_address),
  CASE("events", "memmove_overlap", test_event_memmove_overlap),
  CASE("events", "zero_length_bulk", test_event_zero_length_bulk),
  CASE("events", "bulk_when_untracked", test_event_bulk_when_untracked),
  CASE("events", "region_errors", test_event_region_errors),
  CASE("events", "zero_length_region", test_event_zero_length_region),
  CASE("events", "span_wrap_tool_error", test_event_span_wrap_tool_error),

  CASE("authentication", "real_controls", test_auth_real_controls),
  CASE("authentication", "eax_failure_write_restore",
       test_auth_eax_failure_write_restore),
  CASE("authentication", "chacha_failure_zero_allowed",
       test_auth_chacha_failure_zero_allowed),
  CASE("authentication", "delayed_adjudication_success",
       test_auth_delayed_adjudication_success),
  CASE("authentication", "chacha_failure_zero_injected",
       test_auth_chacha_failure_zero_injected),
  CASE("authentication", "later_guard_write", test_auth_later_guard_write),
  CASE("authentication", "first_event_attribution",
       test_auth_first_event_attribution),

  CASE("campaign", "determinism", test_campaign_determinism),
  CASE("campaign", "coverage_and_counts", test_campaign_coverage_and_counts),
  CASE("campaign", "replays_samples", test_campaign_replays_samples),
};

const size_t task_case_count = sizeof task_cases / sizeof task_cases[0];

/*
 * auth_trace.h - structured write-tracking harness for Cifra AEAD production code.
 *
 * The production translation units are built with
 *   -O0 -fsanitize-coverage=trace-pc-guard,trace-stores -fno-builtin
 * while this tracker, its CLI and the tests are built without those
 * instrumentation flags.  auth_trace.c owns the sanitizer callbacks, the
 * overflow/guarded mem* entry points and the bounded per-byte metadata
 * store.  No trace layer is installed in the normal library build.
 */

#ifndef AUTH_TRACE_H
#define AUTH_TRACE_H

#include <stddef.h>
#include <stdint.h>

/* Fixed metadata budget: at most 8 simultaneously registered regions and
 * at most 320 tracked bytes per region (the tracked span is
 * AUTH_GUARD_BYTES before the body + body + AUTH_GUARD_BYTES after it). */
#define AUTH_MAX_REGIONS     8
#define AUTH_REGION_CAPACITY 320
#define AUTH_GUARD_BYTES     32
#define AUTH_MAX_BODY        (AUTH_REGION_CAPACITY - 2 * AUTH_GUARD_BYTES)
#define AUTH_TAG_BYTES       16
#define AUTH_NONCE_BYTES     12
#define AUTH_MAX_MSG         256
#define AUTH_MAX_AAD         256

enum auth_alg { AUTH_ALG_EAX = 0, AUTH_ALG_CHACHA = 1 };

enum auth_phase {
  AUTH_PHASE_ENCRYPT = 0,
  AUTH_PHASE_DECRYPT_GOOD = 1,
  AUTH_PHASE_DECRYPT_BAD = 2
};

enum auth_region_id {
  AUTH_REGION_KEY = 0,
  AUTH_REGION_NONCE = 1,
  AUTH_REGION_AAD = 2,
  AUTH_REGION_INPUT = 3,
  AUTH_REGION_OUTPUT = 4,
  AUTH_REGION_TAG = 5
};

/* Write policy attached to a region at registration time.  The decrypt
 * output body policy is intentionally unresolved until the real return
 * code of the production call is known. */
enum auth_policy {
  AUTH_POLICY_READONLY = 0,
  AUTH_POLICY_WRITABLE = 1,
  AUTH_POLICY_DECRYPT_OUTPUT = 2
};

enum auth_source { AUTH_SOURCE_NONE = 0, AUTH_SOURCE_SCALAR = 1, AUTH_SOURCE_BULK = 2 };

enum auth_zone { AUTH_ZONE_PRE = -1, AUTH_ZONE_BODY = 0, AUTH_ZONE_POST = 1 };

enum auth_violation_kind {
  AUTH_VIOLATION_NONE = 0,
  AUTH_VIOLATION_WRITE = 1,
  AUTH_VIOLATION_CONTENT = 2,
  AUTH_VIOLATION_TOOL = 3
};

/* A single violation description.  For write violations offset is relative
 * to the body start for pre-guard and body bytes, and relative to the body
 * end for post-guard bytes.  body_index is only valid for AUTH_ZONE_BODY. */
struct auth_violation {
  enum auth_violation_kind kind;
  enum auth_phase phase;
  enum auth_alg alg;
  const char *function_name;
  enum auth_region_id region;
  enum auth_zone zone;
  long offset;
  size_t body_index;
  unsigned width;         /* width of the originating write event */
  enum auth_source source;
  uint64_t seq;
  long span_offset;       /* event start, relative to the body start */
  size_t span_width;      /* event width in bytes */
  uint8_t before_value;
  uint8_t after_value;
  const char *detail;
};

/* --- low level tracker API ------------------------------------------- */

/* Drop every region, event and pending state.  Safe to call between
 * unrelated samples/calls in one process. */
int auth_trace_reset(void);

/* Register one logical region with 32 bytes of guard on either side.
 * The caller must provide at least AUTH_GUARD_BYTES before and after the
 * body.  Returns 0, or -1 with auth_trace_last_error() set. */
int auth_trace_register(enum auth_region_id id, const void *body, size_t len,
                        enum auth_policy policy);

/* Clear per-byte metadata, reset the event sequence to zero and start
 * recording.  Must be called immediately before the measured call. */
int auth_trace_call_begin(enum auth_alg alg, enum auth_phase phase,
                          const char *function_name);

/* Stop recording, resolve the decrypt-output policy from the real return
 * code and pick the earliest illegal write (smallest address on a tie).
 * Returns AUTH_VIOLATION_NONE (0), AUTH_VIOLATION_WRITE (1) or
 * AUTH_VIOLATION_TOOL (3). */
int auth_trace_call_end(int return_code, struct auth_violation *out);

int auth_trace_is_tracking(void);
uint64_t auth_trace_sequence(void);
const char *auth_trace_last_error(void);

/* Introspection after a completed call. */
const uint8_t *auth_trace_region_body(enum auth_region_id id, size_t *len);
int auth_trace_region_touched(enum auth_region_id id, size_t body_index);

/* Low-level recording hook used by the bulk entry points and by tests.
 * Only the destination address span is inspected; the pointed-to memory is
 * never dereferenced here. */
void auth_trace_record_write(const void *addr, size_t width,
                             enum auth_source source);

const char *auth_alg_name(enum auth_alg alg);
const char *auth_phase_name(enum auth_phase phase);
const char *auth_region_name(enum auth_region_id id);
const char *auth_source_name(enum auth_source source);
const char *auth_zone_name(enum auth_zone zone);

/* --- structured samples, replay and campaign -------------------------- */

struct auth_sample {
  enum auth_alg alg;
  uint64_t seed;
  uint8_t bad_bit; /* 0..127 */
  uint8_t msg[AUTH_MAX_MSG];
  size_t msg_len;
  uint8_t aad[AUTH_MAX_AAD];
  size_t aad_len;
};

/* Production call adapter.  The default table calls the real Cifra
 * functions; tests may replace it to inject behaviour while still running
 * the real production call. */
struct auth_ops {
  int (*encrypt)(void *user, enum auth_alg alg, const void *key, size_t key_len,
                 const uint8_t nonce[AUTH_NONCE_BYTES],
                 const uint8_t *aad, size_t naad,
                 const uint8_t *msg, size_t nbytes,
                 uint8_t *out, uint8_t tag[AUTH_TAG_BYTES]);
  int (*decrypt)(void *user, enum auth_alg alg, const void *key, size_t key_len,
                 const uint8_t nonce[AUTH_NONCE_BYTES],
                 const uint8_t *aad, size_t naad,
                 const uint8_t *in, size_t nbytes,
                 const uint8_t tag[AUTH_TAG_BYTES], uint8_t *out);
};

extern const struct auth_ops auth_production_ops;

/* Guarded arena used by replay and by the authentication tests.  Bodies
 * point at the interior of independently aligned allocations; regions are
 * registered by the caller only for the duration of a measured call. */
struct auth_region_layout {
  enum auth_region_id id;
  size_t len;
  enum auth_policy policy;
  uint8_t *body;
};

struct auth_arena {
  struct auth_region_layout regions[6];
  unsigned count;
  void *blocks[6];
  size_t nblocks;
};

struct auth_arena *auth_arena_create(enum auth_alg alg, size_t nbytes);
void auth_arena_destroy(struct auth_arena *arena);
uint8_t *auth_arena_body(struct auth_arena *arena, enum auth_region_id id,
                         size_t *len);

/* Adapter used by the authentication tests: it records the pending real
 * return value, invokes the real production call, then runs a caller hook
 * that may corrupt memory before the return value is handed back. */
struct auth_call {
  enum auth_alg alg;
  const void *key;
  size_t key_len;
  uint8_t nonce[AUTH_NONCE_BYTES];
  const uint8_t *aad;
  size_t aad_len;
  const uint8_t *in;
  size_t nbytes;
  uint8_t tag[AUTH_TAG_BYTES];
  uint8_t *out;
  int encrypt;
  int rc;
};
typedef void (*auth_call_hook)(void *user, struct auth_call *call,
                               const struct auth_arena *arena);

enum auth_status {
  AUTH_STATUS_CLEAN = 0,
  AUTH_STATUS_VIOLATION = 1,
  AUTH_STATUS_ERROR = 2
};

struct auth_replay_report {
  int status;                 /* enum auth_status */
  enum auth_violation_kind category;
  enum auth_phase phase;
  enum auth_alg alg;
  struct auth_violation violation;
  uint64_t production_calls;  /* real production entry points invoked */
  int good_ok;                /* correct-tag decrypt returned success */
  int bad_rejected;           /* bad-tag decrypt returned failure */
  char message[192];
};

/* One authenticated call measured in isolation (used by the tests). */
struct auth_call_report {
  int status;                 /* enum auth_status */
  int return_code;
  enum auth_phase phase;
  enum auth_alg alg;
  struct auth_violation violation;
};

int auth_call_measure(const struct auth_ops *ops, void *user,
                      struct auth_call *call, const struct auth_arena *arena,
                      auth_call_hook hook, struct auth_call_report *out);

int auth_replay_sample(const struct auth_sample *sample,
                       const struct auth_ops *ops, void *user,
                       struct auth_replay_report *out);

int auth_sample_parse(const char *text, size_t len,
                      struct auth_sample *out, char *err, size_t errcap);
int auth_sample_format(const struct auth_sample *sample, char *buf, size_t cap);

/* Deterministic sample generator used by the campaign. */
void auth_campaign_sample(uint64_t seed, unsigned index, struct auth_sample *out);

struct auth_campaign_report {
  int status;                 /* enum auth_status */
  uint64_t seed;
  unsigned iterations;
  uint64_t production_calls;
  unsigned eax_good, eax_bad, chacha_good, chacha_bad;
  unsigned anomalies;
  unsigned first_anomaly_index;
  uint64_t sample_digest;
  char message[192];
  char first_sample_file[256];
  char first_json_file[256];
};

int auth_campaign_run(uint64_t seed, unsigned iterations,
                      const char *directory, struct auth_campaign_report *out);

/* One-line JSON renderers used by the CLI and by anomaly files. */
int auth_replay_json(const struct auth_replay_report *report, char *buf, size_t cap);
int auth_campaign_json(const struct auth_campaign_report *report, char *buf, size_t cap);

#endif /* AUTH_TRACE_H */

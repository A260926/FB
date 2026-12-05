/*
 * auth_fuzz.c - structured sample replay and deterministic campaign for
 * the Cifra EAX and ChaCha20-Poly1305 authenticated-decryption paths.
 *
 * Every phase first runs the real production function, then adjudicates
 * recorded writes against the real return code.  Buffers are laid out in
 * guarded arenas so that the tracker only ever inspects memory it owns.
 */

#include "auth_trace.h"
#include "aes.h"
#include "chacha20poly1305.h"
#include "modes.h"
#include "prp.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <errno.h>

#define memcpy __auth_checked_memcpy
#define memmove __auth_checked_memmove
#define memset __auth_checked_memset
#include <string.h>
#undef memcpy
#undef memmove
#undef memset

/* Declared out of line so the tracked bulk entry points stay authoritative. */
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);

static const uint8_t zero_key16[16] = { 0 };

/* --------------------------------------------------------------------- */
/* Guarded arena                                                         */
/* --------------------------------------------------------------------- */

/* Each logical region lives in its own 16-byte-aligned block:
 *   [ 32 guard ][ AUTH_MAX_BODY body bytes ][ 32 guard ]
 * The body pointer is the interior, which keeps AES context alignment and
 * makes every guard byte belong to memory owned by this tool. */
#define AUTH_ARENA_BLOCK (AUTH_GUARD_BYTES + AUTH_REGION_CAPACITY + AUTH_GUARD_BYTES)
#define AUTH_ARENA_REGIONS 6

static void fill_bytes(uint8_t *p, size_t n, uint8_t v)
{
  size_t i;
  for (i = 0; i < n; i++) p[i] = v;
}

static void block_fill_guards(uint8_t *body, size_t len)
{
  fill_bytes(body - AUTH_GUARD_BYTES, AUTH_GUARD_BYTES, 0xa5);
  fill_bytes(body + len, AUTH_GUARD_BYTES, 0xa5);
}

struct auth_arena *auth_arena_create(enum auth_alg alg, size_t nbytes)
{
  struct auth_arena *arena = (struct auth_arena *) calloc(1, sizeof *arena);
  int i;

  if (!arena) return NULL;
  for (i = 0; i < AUTH_ARENA_REGIONS; i++) {
    void *p = NULL;
    if (posix_memalign(&p, 16, AUTH_ARENA_BLOCK) != 0) {
      auth_arena_destroy(arena);
      return NULL;
    }
    arena->blocks[arena->nblocks++] = p;
    arena->regions[i].id = (enum auth_region_id) i;
    arena->regions[i].body = (uint8_t *) p + AUTH_GUARD_BYTES;
    arena->regions[i].policy = AUTH_POLICY_READONLY;
  }
  arena->count = 6;
  arena->regions[AUTH_REGION_KEY].len =
      alg == AUTH_ALG_EAX ? sizeof(cf_aes_context) : 32;
  arena->regions[AUTH_REGION_NONCE].len = AUTH_NONCE_BYTES;
  arena->regions[AUTH_REGION_AAD].len = nbytes;
  arena->regions[AUTH_REGION_INPUT].len = nbytes;
  arena->regions[AUTH_REGION_OUTPUT].len = nbytes;
  arena->regions[AUTH_REGION_TAG].len = AUTH_TAG_BYTES;
  return arena;
}

void auth_arena_destroy(struct auth_arena *arena)
{
  size_t i;
  if (!arena) return;
  for (i = 0; i < arena->nblocks; i++)
    free(arena->blocks[i]);
  free(arena);
}

uint8_t *auth_arena_body(struct auth_arena *arena, enum auth_region_id id,
                         size_t *len)
{
  if ((unsigned) id >= arena->count) {
    if (len) *len = 0;
    return NULL;
  }
  if (len) *len = arena->regions[id].len;
  return arena->regions[id].body;
}

/* --------------------------------------------------------------------- */
/* Production adapter                                                    */
/* --------------------------------------------------------------------- */

static int prod_encrypt(void *user, enum auth_alg alg,
                        const void *key, size_t key_len,
                        const uint8_t nonce[AUTH_NONCE_BYTES],
                        const uint8_t *aad, size_t naad,
                        const uint8_t *msg, size_t nbytes,
                        uint8_t *out, uint8_t tag[AUTH_TAG_BYTES])
{
  (void) user;
  (void) key_len;

  if (alg == AUTH_ALG_EAX) {
    cf_eax_encrypt(&cf_aes, (void *) key, msg, nbytes,
                   aad, naad, nonce, AUTH_NONCE_BYTES, out, tag,
                   AUTH_TAG_BYTES);
    return 0;
  }
  cf_chacha20poly1305_encrypt((const uint8_t *) key, nonce,
                              aad, naad, msg, nbytes, out, tag);
  return 0;
}

static int prod_decrypt(void *user, enum auth_alg alg,
                        const void *key, size_t key_len,
                        const uint8_t nonce[AUTH_NONCE_BYTES],
                        const uint8_t *aad, size_t naad,
                        const uint8_t *in, size_t nbytes,
                        const uint8_t tag[AUTH_TAG_BYTES], uint8_t *out)
{
  (void) user;
  (void) key_len;
  if (alg == AUTH_ALG_EAX)
    return cf_eax_decrypt(&cf_aes, (void *) key, in, nbytes,
                          aad, naad, nonce, AUTH_NONCE_BYTES,
                          tag, AUTH_TAG_BYTES, out);
  return cf_chacha20poly1305_decrypt((const uint8_t *) key, nonce,
                                     aad, naad, in, nbytes, tag, out);
}

const struct auth_ops auth_production_ops = {
  prod_encrypt,
  prod_decrypt
};

/* --------------------------------------------------------------------- */
/* Names and diagnostics                                                 */
/* --------------------------------------------------------------------- */

const char *auth_alg_name(enum auth_alg alg)
{
  return alg == AUTH_ALG_CHACHA ? "CHACHA" : "EAX";
}

const char *auth_phase_name(enum auth_phase phase)
{
  switch (phase) {
  case AUTH_PHASE_ENCRYPT: return "encrypt";
  case AUTH_PHASE_DECRYPT_GOOD: return "decrypt-good";
  case AUTH_PHASE_DECRYPT_BAD: return "decrypt-bad";
  }
  return "unknown";
}

const char *auth_region_name(enum auth_region_id id)
{
  switch (id) {
  case AUTH_REGION_KEY: return "key";
  case AUTH_REGION_NONCE: return "nonce";
  case AUTH_REGION_AAD: return "aad";
  case AUTH_REGION_INPUT: return "input";
  case AUTH_REGION_OUTPUT: return "output";
  case AUTH_REGION_TAG: return "tag";
  }
  return "unknown";
}

const char *auth_source_name(enum auth_source source)
{
  switch (source) {
  case AUTH_SOURCE_SCALAR: return "scalar";
  case AUTH_SOURCE_BULK: return "bulk";
  default: return "none";
  }
}

const char *auth_zone_name(enum auth_zone zone)
{
  switch (zone) {
  case AUTH_ZONE_PRE: return "pre";
  case AUTH_ZONE_BODY: return "body";
  case AUTH_ZONE_POST: return "post";
  }
  return "unknown";
}

/* --------------------------------------------------------------------- */
/* Per-call setup                                                        */
/* --------------------------------------------------------------------- */

struct call_ctx {
  struct auth_arena *arena;
  enum auth_alg alg;
  enum auth_phase phase;
  const char *function_name;
  size_t key_len;
  uint8_t *key;
  uint8_t *nonce;
  uint8_t *aad;
  uint8_t *input;
  uint8_t *output;
  uint8_t *tag;
};

static int region_prepare(struct call_ctx *c, const struct auth_sample *s,
                          const uint8_t nonce[AUTH_NONCE_BYTES],
                          const uint8_t *input, size_t nbytes,
                          const uint8_t tag[AUTH_TAG_BYTES], int encrypt)
{
  (void) nbytes; /* region lengths come from the arena layout */
  if (auth_trace_reset())
    return -1;
  /* Key.  EAX uses an already expanded read-only AES-128 context. */
  {
    size_t klen = 0;
    uint8_t *kbody = auth_arena_body(c->arena, AUTH_REGION_KEY, &klen);
    c->key_len = klen;
    if (klen > AUTH_MAX_BODY)
      return -1;
    if (c->alg == AUTH_ALG_EAX)
      cf_aes_init((cf_aes_context *) kbody, zero_key16, 16);
    else
      fill_bytes(kbody, klen, 0);
    block_fill_guards(kbody, klen);
    if (auth_trace_register(AUTH_REGION_KEY, kbody, klen, AUTH_POLICY_READONLY))
      return -1;
    c->key = kbody;
  }

  /* Nonce. */
  {
    size_t nlen = 0;
    uint8_t *nbody = auth_arena_body(c->arena, AUTH_REGION_NONCE, &nlen);
    memcpy(nbody, nonce, AUTH_NONCE_BYTES);
    block_fill_guards(nbody, nlen);
    if (auth_trace_register(AUTH_REGION_NONCE, nbody, nlen, AUTH_POLICY_READONLY))
      return -1;
    c->nonce = nbody;
  }

  /* AAD.  Its length is the sample's AAD length, which may differ from the
   * message length; the body is still backed by the fixed 256-byte block. */
  {
    size_t alen = s->aad_len;
    uint8_t *abody = auth_arena_body(c->arena, AUTH_REGION_AAD, NULL);
    if (alen > AUTH_MAX_BODY)
      return -1;
    c->arena->regions[AUTH_REGION_AAD].len = alen;
    if (alen)
      memcpy(abody, s->aad, alen);
    block_fill_guards(abody, alen);
    if (auth_trace_register(AUTH_REGION_AAD, abody, alen, AUTH_POLICY_READONLY))
      return -1;
    c->aad = abody;
  }

  /* Input (plaintext for encryption, ciphertext for decryption). */
  {
    size_t ilen = 0;
    uint8_t *ibody = auth_arena_body(c->arena, AUTH_REGION_INPUT, &ilen);
    if (ilen)
      memcpy(ibody, input, ilen);
    block_fill_guards(ibody, ilen);
    if (auth_trace_register(AUTH_REGION_INPUT, ibody, ilen, AUTH_POLICY_READONLY))
      return -1;
    c->input = ibody;
  }

  /* Output. */
  {
    size_t olen = 0;
    uint8_t *obody = auth_arena_body(c->arena, AUTH_REGION_OUTPUT, &olen);
    fill_bytes(obody, olen, 0xa5);
    block_fill_guards(obody, olen);
    if (auth_trace_register(AUTH_REGION_OUTPUT, obody, olen,
                            encrypt ? AUTH_POLICY_WRITABLE
                                    : AUTH_POLICY_DECRYPT_OUTPUT))
      return -1;
    c->output = obody;
  }

  /* Tag: output on encryption, read-only input on decryption. */
  {
    size_t tlen = 0;
    uint8_t *tbody = auth_arena_body(c->arena, AUTH_REGION_TAG, &tlen);
    if (encrypt)
      fill_bytes(tbody, tlen, 0xa5);
    else
      memcpy(tbody, tag, AUTH_TAG_BYTES);
    block_fill_guards(tbody, tlen);
    if (auth_trace_register(AUTH_REGION_TAG, tbody, tlen,
                            encrypt ? AUTH_POLICY_WRITABLE
                                    : AUTH_POLICY_READONLY))
      return -1;
    c->tag = tbody;
  }

  return 0;
}

/* Run one measured production call.  Returns:
 *   AUTH_VIOLATION_NONE on a clean run (rc stored in *return_code),
 *   AUTH_VIOLATION_WRITE on an illegal write,
 *   AUTH_VIOLATION_TOOL on a tracker failure. */
static int run_phase(struct auth_replay_report *report, struct call_ctx *c,
                     const struct auth_sample *s,
                     const uint8_t nonce[AUTH_NONCE_BYTES],
                     const uint8_t *input, size_t nbytes,
                     const uint8_t tag[AUTH_TAG_BYTES],
                     const struct auth_ops *ops, void *user,
                     int encrypt, int *return_code)
{
  int verdict;
  int rc = -1;

  if (auth_trace_reset() ||
      region_prepare(c, s, nonce, input, nbytes, tag, encrypt)) {
    report->status = AUTH_STATUS_ERROR;
    report->category = AUTH_VIOLATION_TOOL;
    snprintf(report->message, sizeof report->message,
             "%s region setup failed: %s", auth_phase_name(c->phase),
             auth_trace_last_error());
    return AUTH_VIOLATION_TOOL;
  }
  if (auth_trace_call_begin(c->alg, c->phase, c->function_name)) {
    report->status = AUTH_STATUS_ERROR;
    report->category = AUTH_VIOLATION_TOOL;
    snprintf(report->message, sizeof report->message,
             "%s trace start failed: %s", auth_phase_name(c->phase),
             auth_trace_last_error());
    return AUTH_VIOLATION_TOOL;
  }

  if (encrypt) {
    rc = ops->encrypt(user, c->alg, c->key, c->key_len, nonce,
                      c->aad, s->aad_len, s->msg, s->msg_len,
                      c->output, c->tag);
  } else
    rc = ops->decrypt(user, c->alg, c->key, c->key_len, nonce,
                      c->aad, s->aad_len, c->input, nbytes, c->tag, c->output);
  report->production_calls++;

  verdict = auth_trace_call_end(rc, &report->violation);
  if (verdict == AUTH_VIOLATION_TOOL) {
    report->status = AUTH_STATUS_ERROR;
    report->category = AUTH_VIOLATION_TOOL;
    snprintf(report->message, sizeof report->message,
             "%s trace failed: %s", auth_phase_name(c->phase),
             auth_trace_last_error());
    return AUTH_VIOLATION_TOOL;
  }
  if (verdict == AUTH_VIOLATION_WRITE) {
    report->status = AUTH_STATUS_VIOLATION;
    report->category = AUTH_VIOLATION_WRITE;
    report->phase = c->phase;
    report->alg = c->alg;
    snprintf(report->message, sizeof report->message,
             "illegal %s write at %s %s offset %ld (width %u)",
             auth_source_name(report->violation.source),
             auth_region_name(report->violation.region),
             auth_zone_name(report->violation.zone),
             report->violation.offset, report->violation.width);
    return AUTH_VIOLATION_WRITE;
  }

  *return_code = rc;
  return AUTH_VIOLATION_NONE;
}

static void report_content(struct auth_replay_report *report,
                           enum auth_phase phase, enum auth_alg alg,
                           const char *fn, enum auth_region_id region,
                           size_t index, uint8_t before, uint8_t after,
                           const char *detail)
{
  struct auth_violation *v = &report->violation;
  memset(v, 0, sizeof *v);
  v->kind = AUTH_VIOLATION_CONTENT;
  v->phase = phase;
  v->alg = alg;
  v->function_name = fn;
  v->region = region;
  v->zone = AUTH_ZONE_BODY;
  v->offset = (long) index;
  v->body_index = index;
  v->before_value = before;
  v->after_value = after;
  v->detail = detail;
  report->status = AUTH_STATUS_VIOLATION;
  report->category = AUTH_VIOLATION_CONTENT;
  report->phase = phase;
  report->alg = alg;
  snprintf(report->message, sizeof report->message, "%s: %s at %s[%zu]",
           auth_phase_name(phase), detail, auth_region_name(region), index);
}

static int content_first_diff(const uint8_t *got, const uint8_t *want,
                              size_t n, size_t *index)
{
  size_t i;
  for (i = 0; i < n; i++) {
    if (got[i] != want[i]) {
      *index = i;
      return 1;
    }
  }
  return 0;
}

/* --------------------------------------------------------------------- */
/* Sample parsing and formatting                                         */
/* --------------------------------------------------------------------- */

static int hex_nibble(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static int hex_decode(const char *text, size_t n, uint8_t *out, size_t cap,
                      size_t *out_len)
{
  size_t i;
  if (n == 0 || n % 2) return -1;
  if (n / 2 > cap) return -1;
  for (i = 0; i < n / 2; i++) {
    int hi = hex_nibble(text[2 * i]);
    int lo = hex_nibble(text[2 * i + 1]);
    if (hi < 0 || lo < 0) return -1;
    out[i] = (uint8_t) ((hi << 4) | lo);
  }
  *out_len = n / 2;
  return 0;
}

static int token_eq(const char *tok, size_t n, const char *lit)
{
  size_t m = strlen(lit);
  return n == m && memcmp(tok, lit, n) == 0;
}

static int is_space(char c)
{
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int auth_sample_parse(const char *text, size_t len, struct auth_sample *out,
                      char *err, size_t errcap)
{
  struct auth_sample s;
  size_t pos = 0, end = len, i;
  const char *tokens[6];
  size_t tlen[6];
  unsigned ntokens = 0;

  if (err && errcap) err[0] = 0;
  memset(&s, 0, sizeof s);

  while (end > 0 && (text[end - 1] == '\n' || text[end - 1] == '\r')) end--;
  for (i = 0; i < end; i++) {
    if (text[i] == '\n' || text[i] == '\r') {
      if (err) snprintf(err, errcap, "sample must be one line");
      return -1;
    }
  }

  while (pos < end) {
    while (pos < end && is_space(text[pos])) pos++;
    if (pos == end) break;
    if (ntokens >= 6) {
      if (err) snprintf(err, errcap, "too many fields");
      return -1;
    }
    tokens[ntokens] = text + pos;
    while (pos < end && !is_space(text[pos])) pos++;
    tlen[ntokens] = (size_t) (text + pos - tokens[ntokens]);
    ntokens++;
  }
  if (ntokens != 6) {
    if (err) snprintf(err, errcap, "expected 6 fields");
    return -1;
  }

  if (!token_eq(tokens[0], tlen[0], "CTF1")) {
    if (err) snprintf(err, errcap, "bad magic");
    return -1;
  }
  if (token_eq(tokens[1], tlen[1], "EAX")) {
    s.alg = AUTH_ALG_EAX;
  } else if (token_eq(tokens[1], tlen[1], "CHACHA")) {
    s.alg = AUTH_ALG_CHACHA;
  } else {
    if (err) snprintf(err, errcap, "bad algorithm");
    return -1;
  }

  if (tlen[2] == 0 || tlen[2] > 16) {
    if (err) snprintf(err, errcap, "bad seed");
    return -1;
  }
  {
    uint64_t v = 0;
    for (i = 0; i < tlen[2]; i++) {
      int d = hex_nibble(tokens[2][i]);
      if (d < 0) {
        if (err) snprintf(err, errcap, "bad seed");
        return -1;
      }
      v = (v << 4) | (uint64_t) d;
    }
    s.seed = v;
  }

  if (tlen[3] == 0 || tlen[3] > 3) {
    if (err) snprintf(err, errcap, "bad bit");
    return -1;
  }
  {
    unsigned v = 0;
    for (i = 0; i < tlen[3]; i++) {
      char c = tokens[3][i];
      if (c < '0' || c > '9') {
        if (err) snprintf(err, errcap, "bad bit");
        return -1;
      }
      v = v * 10 + (unsigned) (c - '0');
    }
    if (v > 127) {
      if (err) snprintf(err, errcap, "bit out of range");
      return -1;
    }
    s.bad_bit = (uint8_t) v;
  }

  if (tlen[4] == 1 && tokens[4][0] == '-') {
    s.msg_len = 0;
  } else if (hex_decode(tokens[4], tlen[4], s.msg, AUTH_MAX_MSG,
                        &s.msg_len)) {
    if (err) snprintf(err, errcap, "bad message");
    return -1;
  }

  if (tlen[5] == 1 && tokens[5][0] == '-') {
    s.aad_len = 0;
  } else if (hex_decode(tokens[5], tlen[5], s.aad, AUTH_MAX_AAD,
                        &s.aad_len)) {
    if (err) snprintf(err, errcap, "bad aad");
    return -1;
  }

  *out = s;
  return 0;
}

int auth_sample_format(const struct auth_sample *s, char *buf, size_t cap)
{
  static const char hex[] = "0123456789abcdef";
  size_t n;
  size_t i;
  int w = snprintf(buf, cap, "CTF1 %s %016llx %u ",
                   auth_alg_name(s->alg),
                   (unsigned long long) s->seed, (unsigned) s->bad_bit);
  if (w < 0 || (size_t) w >= cap) return -1;
  n = (size_t) w;

  if (s->msg_len == 0) {
    if (n + 1 >= cap) return -1;
    buf[n++] = '-';
  } else {
    for (i = 0; i < s->msg_len; i++) {
      if (n + 2 >= cap) return -1;
      buf[n++] = hex[s->msg[i] >> 4];
      buf[n++] = hex[s->msg[i] & 15];
    }
  }

  if (n + 1 >= cap) return -1;
  buf[n++] = ' ';

  if (s->aad_len == 0) {
    if (n + 1 >= cap) return -1;
    buf[n++] = '-';
  } else {
    for (i = 0; i < s->aad_len; i++) {
      if (n + 2 >= cap) return -1;
      buf[n++] = hex[s->aad[i] >> 4];
      buf[n++] = hex[s->aad[i] & 15];
    }
  }
  if (n + 1 >= cap) return -1;
  buf[n] = 0;
  return 0;
}

/* --------------------------------------------------------------------- */
/* Replay                                                                */
/* --------------------------------------------------------------------- */

int auth_replay_sample(const struct auth_sample *sample,
                       const struct auth_ops *ops, void *user,
                       struct auth_replay_report *out)
{
  struct auth_arena *arenas[3];
  uint8_t nonce[AUTH_NONCE_BYTES];
  uint8_t good_tag[AUTH_TAG_BYTES], bad_tag[AUTH_TAG_BYTES];
  uint8_t *cipher, *body;
  size_t i, idx, len;
  int rc;
  const struct auth_ops *use_ops = ops ? ops : &auth_production_ops;
  struct call_ctx c;

  memset(out, 0, sizeof *out);
  arenas[0] = arenas[1] = arenas[2] = NULL;
  out->status = AUTH_STATUS_CLEAN;
  out->category = AUTH_VIOLATION_NONE;
  out->alg = sample->alg;
  out->message[0] = 0;
  auth_trace_reset();

  for (i = 0; i < 3; i++)
    if (!(arenas[i] = auth_arena_create(sample->alg, sample->msg_len))) {
      out->status = AUTH_STATUS_ERROR;
      out->category = AUTH_VIOLATION_TOOL;
      snprintf(out->message, sizeof out->message, "arena allocation failed");
      while (i) auth_arena_destroy(arenas[--i]);
      return AUTH_STATUS_ERROR;
    }

  for (i = 0; i < 8; i++)
    nonce[i] = (uint8_t) (sample->seed >> (8 * i));
  for (i = 8; i < AUTH_NONCE_BYTES; i++) nonce[i] = 0;

  cipher = (uint8_t *) malloc(sample->msg_len ? sample->msg_len : 1);
  if (!cipher) {
    out->status = AUTH_STATUS_ERROR;
    out->category = AUTH_VIOLATION_TOOL;
    snprintf(out->message, sizeof out->message, "cipher allocation failed");
    for (i = 0; i < 3; i++) auth_arena_destroy(arenas[i]);
    return AUTH_STATUS_ERROR;
  }

  /* --- phase 1: encryption ------------------------------------------ */
  c.arena = arenas[0];
  c.alg = sample->alg;
  c.phase = AUTH_PHASE_ENCRYPT;
  c.function_name = sample->alg == AUTH_ALG_EAX
                      ? "cf_eax_encrypt" : "cf_chacha20poly1305_encrypt";
  {
    int verdict = run_phase(out, &c, sample, nonce, sample->msg,
                            sample->msg_len, NULL, use_ops, user, 1, &rc);
    if (verdict != AUTH_VIOLATION_NONE) goto done;
  }
  if (rc != 0) {
    report_content(out, AUTH_PHASE_ENCRYPT, sample->alg, c.function_name,
                   AUTH_REGION_TAG, 0, 0, 0,
                   "encryption reported failure");
    goto done;
  }

  /* A real encryption must have produced a tag: every tag body byte shows
   * up as written in the tracker's earliest-write metadata. */
  body = auth_arena_body(arenas[0], AUTH_REGION_TAG, &len);
  for (i = 0; i < len; i++)
    if (!auth_trace_region_touched(AUTH_REGION_TAG, i)) break;
  if (i < len) {
    report_content(out, AUTH_PHASE_ENCRYPT, sample->alg, c.function_name,
                   AUTH_REGION_TAG, i, 0xa5, body[i],
                   "encryption did not write the tag");
    goto done;
  }
  body = auth_arena_body(arenas[0], AUTH_REGION_OUTPUT, &len);
  memcpy(cipher, body, sample->msg_len);
  body = auth_arena_body(arenas[0], AUTH_REGION_TAG, &len);
  memcpy(good_tag, body, AUTH_TAG_BYTES);

  /* --- phase 2: decryption with the correct tag --------------------- */
  c.arena = arenas[1];
  c.phase = AUTH_PHASE_DECRYPT_GOOD;
  c.function_name = sample->alg == AUTH_ALG_EAX
                      ? "cf_eax_decrypt" : "cf_chacha20poly1305_decrypt";
  {
    int verdict = run_phase(out, &c, sample, nonce, cipher, sample->msg_len,
                            good_tag, use_ops, user, 0, &rc);
    if (verdict != AUTH_VIOLATION_NONE) goto done;
  }
  if (rc != 0) {
    report_content(out, AUTH_PHASE_DECRYPT_GOOD, sample->alg, c.function_name,
                   AUTH_REGION_OUTPUT, 0, 0, 0, "correct tag was rejected");
    goto done;
  }
  out->good_ok = 1;
  body = auth_arena_body(arenas[1], AUTH_REGION_OUTPUT, &len);
  if (content_first_diff(body, sample->msg, sample->msg_len, &idx)) {
    report_content(out, AUTH_PHASE_DECRYPT_GOOD, sample->alg, c.function_name,
                   AUTH_REGION_OUTPUT, idx, sample->msg[idx], body[idx],
                   "decrypted plaintext mismatch");
    goto done;
  }

  /* --- phase 3: decryption with one flipped tag bit ------------------ */
  memcpy(bad_tag, good_tag, AUTH_TAG_BYTES);
  bad_tag[sample->bad_bit >> 3] ^= (uint8_t) (1u << (sample->bad_bit & 7));
  c.arena = arenas[2];
  c.phase = AUTH_PHASE_DECRYPT_BAD;
  c.function_name = sample->alg == AUTH_ALG_EAX
                      ? "cf_eax_decrypt" : "cf_chacha20poly1305_decrypt";
  {
    int verdict = run_phase(out, &c, sample, nonce, cipher, sample->msg_len,
                            bad_tag, use_ops, user, 0, &rc);
    if (verdict != AUTH_VIOLATION_NONE) goto done;
  }
  if (rc == 0) {
    report_content(out, AUTH_PHASE_DECRYPT_BAD, sample->alg, c.function_name,
                   AUTH_REGION_OUTPUT, 0, 0, 0, "flipped tag was accepted");
    goto done;
  }
  out->bad_rejected = 1;
  body = auth_arena_body(arenas[2], AUTH_REGION_OUTPUT, &len);
  if (sample->alg == AUTH_ALG_EAX) {
    /* EAX must not write the plaintext buffer on authentication failure;
     * every body byte must still hold the 0xa5 prefill. */
    for (idx = 0; idx < sample->msg_len; idx++)
      if (body[idx] != 0xa5) break;
    if (idx < sample->msg_len) {
      report_content(out, AUTH_PHASE_DECRYPT_BAD, sample->alg, c.function_name,
                     AUTH_REGION_OUTPUT, idx, 0xa5, body[idx],
                     "EAX failure modified plaintext output");
      goto done;
    }
  } else {
    for (idx = 0; idx < sample->msg_len; idx++)
      if (body[idx] != 0) break;
    if (idx < sample->msg_len) {
      report_content(out, AUTH_PHASE_DECRYPT_BAD, sample->alg, c.function_name,
                     AUTH_REGION_OUTPUT, idx, body[idx], 0,
                     "ChaCha failure did not zero plaintext output");
      goto done;
    }
  }

done:
  free(cipher);
  for (i = 0; i < 3; i++) auth_arena_destroy(arenas[i]);
  return out->status;
}

/* --------------------------------------------------------------------- */
/* JSON                                                                  */
/* --------------------------------------------------------------------- */

struct json_emit {
  char *buf;
  size_t cap;
  size_t n;
  int overflow;
};

static void json_raw(struct json_emit *e, const char *s)
{
  size_t n = strlen(s);
  if (e->n + n >= e->cap) { e->overflow = 1; return; }
  memcpy(e->buf + e->n, s, n);
  e->n += n;
}

static void json_str(struct json_emit *e, const char *s)
{
  const unsigned char *p = (const unsigned char *) s;
  if (e->n + 1 >= e->cap) { e->overflow = 1; return; }
  e->buf[e->n++] = '"';
  while (*p) {
    unsigned char c = *p++;
    if (c == '"' || c == '\\') {
      if (e->n + 2 >= e->cap) { e->overflow = 1; return; }
      e->buf[e->n++] = '\\';
      e->buf[e->n++] = (char) c;
    } else if (c < 0x20) {
      char tmp[8];
      if (e->n + 6 >= e->cap) { e->overflow = 1; return; }
      snprintf(tmp, sizeof tmp, "\\u%04x", c);
      memcpy(e->buf + e->n, tmp, 6);
      e->n += 6;
    } else {
      if (e->n + 1 >= e->cap) { e->overflow = 1; return; }
      e->buf[e->n++] = (char) c;
    }
  }
  if (e->n + 1 >= e->cap) { e->overflow = 1; return; }
  e->buf[e->n++] = '"';
}

static void json_num(struct json_emit *e, long long v)
{
  char tmp[64];
  snprintf(tmp, sizeof tmp, "%lld", v);
  json_raw(e, tmp);
}

static const char *status_name(int status)
{
  if (status == AUTH_STATUS_CLEAN) return "clean";
  if (status == AUTH_STATUS_VIOLATION) return "violation";
  return "error";
}

static const char *category_name(enum auth_violation_kind k)
{
  switch (k) {
  case AUTH_VIOLATION_WRITE: return "write";
  case AUTH_VIOLATION_CONTENT: return "content";
  case AUTH_VIOLATION_TOOL: return "tool";
  default: return "none";
  }
}

int auth_replay_json(const struct auth_replay_report *r, char *buf, size_t cap)
{
  struct json_emit e;
  e.buf = buf; e.cap = cap; e.n = 0; e.overflow = 0;

  json_raw(&e, "{");
  json_raw(&e, "\"status\":");     json_str(&e, status_name(r->status));
  json_raw(&e, ",\"category\":"); json_str(&e, category_name(r->category));
  json_raw(&e, ",\"phase\":");    json_str(&e, auth_phase_name(r->phase));
  json_raw(&e, ",\"algorithm\":"); json_str(&e, auth_alg_name(r->alg));
  json_raw(&e, ",\"function\":");
  json_str(&e, r->violation.function_name ? r->violation.function_name : "");
  json_raw(&e, ",\"region\":");   json_str(&e, auth_region_name(r->violation.region));
  json_raw(&e, ",\"zone\":");     json_str(&e, auth_zone_name(r->violation.zone));
  json_raw(&e, ",\"offset\":");   json_num(&e, r->violation.offset);
  json_raw(&e, ",\"width\":");    json_num(&e, (long long) r->violation.width);
  json_raw(&e, ",\"source\":");   json_str(&e, auth_source_name(r->violation.source));
  json_raw(&e, ",\"seq\":");      json_num(&e, (long long) r->violation.seq);
  json_raw(&e, ",\"span_offset\":"); json_num(&e, r->violation.span_offset);
  json_raw(&e, ",\"span_width\":");  json_num(&e, (long long) r->violation.span_width);
  json_raw(&e, ",\"production_calls\":"); json_num(&e, (long long) r->production_calls);
  json_raw(&e, ",\"good_ok\":");  json_raw(&e, r->good_ok ? "true" : "false");
  json_raw(&e, ",\"bad_rejected\":"); json_raw(&e, r->bad_rejected ? "true" : "false");
  json_raw(&e, ",\"message\":");  json_str(&e, r->message);
  json_raw(&e, "}\n");

  if (e.overflow) {
    if (cap) buf[cap - 1] = 0;
    return -1;
  }
  buf[e.n] = 0;
  return 0;
}

/* --------------------------------------------------------------------- */
/* Campaign                                                              */
/* --------------------------------------------------------------------- */

static uint64_t splitmix64(uint64_t *state)
{
  uint64_t z = (*state += UINT64_C(0x9e3779b97f4a7c15));
  z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
  z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
  return z ^ (z >> 31);
}

struct campaign_case {
  enum auth_alg alg;
  size_t msg_len;
  size_t aad_len;
};

/* The fixed prefix guarantees message/AAD empty, non-empty and multi-block
 * combinations for both algorithms; later iterations mutate all four
 * dimensions (algorithm, message, AAD and bad tag bit). */
static const struct campaign_case campaign_cases[8] = {
  { AUTH_ALG_EAX,    0,   0 },
  { AUTH_ALG_CHACHA, 0,   0 },
  { AUTH_ALG_EAX,    1,   1 },
  { AUTH_ALG_CHACHA, 15, 17 },
  { AUTH_ALG_EAX,   16,  16 },
  { AUTH_ALG_CHACHA, 65, 33 },
  { AUTH_ALG_EAX,   64,  64 },
  { AUTH_ALG_CHACHA, 129, 80 }
};

void auth_campaign_sample(uint64_t seed, unsigned index, struct auth_sample *out)
{
  uint64_t state, r;
  size_t i;

  memset(out, 0, sizeof *out);
  state = seed ^ (UINT64_C(0xd1b54a32d192ed03) * (uint64_t) (index + 1));
  r = splitmix64(&state);
  out->seed = splitmix64(&state);
  if (index < 8) {
    out->alg = campaign_cases[index].alg;
    out->msg_len = campaign_cases[index].msg_len;
    out->aad_len = campaign_cases[index].aad_len;
  } else {
    out->alg = (enum auth_alg) ((r >> 7) & 1u);
    out->msg_len = (size_t) (splitmix64(&state) % (AUTH_MAX_MSG + 1));
    out->aad_len = (size_t) (splitmix64(&state) % (AUTH_MAX_AAD + 1));
  }
  out->bad_bit = (uint8_t) (splitmix64(&state) & 127u);
  for (i = 0; i < out->msg_len; i++)
    out->msg[i] = (uint8_t) splitmix64(&state);
  for (i = 0; i < out->aad_len; i++)
    out->aad[i] = (uint8_t) splitmix64(&state);
}

static int ensure_directory(const char *dir)
{
  if (mkdir(dir, 0777) == 0 || errno == EEXIST) return 0;
  return -1;
}

static uint64_t digest_mix(uint64_t h, const uint8_t *p, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) {
    h ^= p[i];
    h *= UINT64_C(0x100000001b3);
  }
  return h;
}

int auth_campaign_run(uint64_t seed, unsigned iterations, const char *directory,
                      struct auth_campaign_report *out)
{
  unsigned i;
  uint64_t digest = UINT64_C(0xcbf29ce484222325);
  int overall = AUTH_STATUS_CLEAN;

  memset(out, 0, sizeof *out);
  out->status = AUTH_STATUS_CLEAN;
  out->seed = seed;
  out->iterations = iterations;
  out->first_anomaly_index = (unsigned) -1;
  out->message[0] = 0;

  if (!directory || ensure_directory(directory)) {
    snprintf(out->message, sizeof out->message, "bad output directory");
    out->status = AUTH_STATUS_ERROR;
    return AUTH_STATUS_ERROR;
  }

  for (i = 0; i < iterations; i++) {
    struct auth_sample sample;
    struct auth_replay_report rr;
    char text[2 * AUTH_MAX_MSG + 2 * AUTH_MAX_AAD + 128];

    auth_campaign_sample(seed, i, &sample);
    if (auth_sample_format(&sample, text, sizeof text)) {
      snprintf(out->message, sizeof out->message,
               "sample formatting failed at index %u", i);
      out->status = AUTH_STATUS_ERROR;
      return AUTH_STATUS_ERROR;
    }
    digest = digest_mix(digest, (const uint8_t *) text, strlen(text));

    auth_replay_sample(&sample, &auth_production_ops, NULL, &rr);
    out->production_calls += rr.production_calls;
    if (sample.alg == AUTH_ALG_EAX) {
      if (rr.good_ok) out->eax_good++;
      if (rr.bad_rejected) out->eax_bad++;
    } else {
      if (rr.good_ok) out->chacha_good++;
      if (rr.bad_rejected) out->chacha_bad++;
    }

    if (rr.status != AUTH_STATUS_CLEAN) {
      out->anomalies++;
      if (rr.status == AUTH_STATUS_ERROR) {
        if (overall == AUTH_STATUS_CLEAN) overall = AUTH_STATUS_ERROR;
      } else if (overall == AUTH_STATUS_CLEAN) {
        overall = AUTH_STATUS_VIOLATION;
      }
      if (out->first_anomaly_index == (unsigned) -1) {
        char json[1024];
        FILE *f;
        out->first_anomaly_index = i;
        snprintf(out->first_sample_file, sizeof out->first_sample_file,
                 "%s/first_sample.txt", directory);
        snprintf(out->first_json_file, sizeof out->first_json_file,
                 "%s/first_anomaly.json", directory);
        f = fopen(out->first_sample_file, "w");
        if (f) {
          fprintf(f, "%s\n", text);
          fclose(f);
        }
        if (auth_replay_json(&rr, json, sizeof json) == 0) {
          f = fopen(out->first_json_file, "w");
          if (f) {
            fputs(json, f);
            fclose(f);
          }
        }
        snprintf(out->message, sizeof out->message,
                 "first anomaly at iteration %u: %s", i, rr.message);
      }
      if (rr.status == AUTH_STATUS_ERROR) break;
    }
  }

  out->sample_digest = digest;
  out->status = overall;
  return overall;
}

int auth_campaign_json(const struct auth_campaign_report *r, char *buf, size_t cap)
{
  struct json_emit e;
  e.buf = buf; e.cap = cap; e.n = 0; e.overflow = 0;
  json_raw(&e, "{");
  json_raw(&e, "\"status\":");  json_str(&e, status_name(r->status));
  json_raw(&e, ",\"seed\":");   json_num(&e, (long long) r->seed);
  json_raw(&e, ",\"iterations\":"); json_num(&e, (long long) r->iterations);
  json_raw(&e, ",\"production_calls\":"); json_num(&e, (long long) r->production_calls);
  json_raw(&e, ",\"eax_good\":"); json_num(&e, (long long) r->eax_good);
  json_raw(&e, ",\"eax_bad\":");  json_num(&e, (long long) r->eax_bad);
  json_raw(&e, ",\"chacha_good\":"); json_num(&e, (long long) r->chacha_good);
  json_raw(&e, ",\"chacha_bad\":");  json_num(&e, (long long) r->chacha_bad);
  json_raw(&e, ",\"anomalies\":"); json_num(&e, (long long) r->anomalies);
  json_raw(&e, ",\"first_anomaly_index\":"); json_num(&e, (long long) r->first_anomaly_index);
  json_raw(&e, ",\"sample_digest\":"); json_num(&e, (long long) r->sample_digest);
  json_raw(&e, ",\"message\":"); json_str(&e, r->message);
  json_raw(&e, "}\n");
  if (e.overflow) {
    if (cap) buf[cap - 1] = 0;
    return -1;
  }
  buf[e.n] = 0;
  return 0;
}

/* --------------------------------------------------------------------- */
/* Adapter for the authentication tests                                  */
/* --------------------------------------------------------------------- */

int auth_call_measure(const struct auth_ops *ops, void *user,
                      struct auth_call *call, const struct auth_arena *arena,
                      auth_call_hook hook, struct auth_call_report *out)
{
  int verdict;
  int rc;
  const struct auth_ops *use_ops = ops ? ops : &auth_production_ops;

  memset(out, 0, sizeof *out);
  out->phase = call->encrypt ? AUTH_PHASE_ENCRYPT : AUTH_PHASE_DECRYPT_BAD;
  out->alg = call->alg;

  if (auth_trace_call_begin(call->alg, out->phase, NULL)) {
    out->status = AUTH_STATUS_ERROR;
    return AUTH_STATUS_ERROR;
  }
  if (call->encrypt) {
    /* Encryption produces a tag; write it into the arena's tag region when
     * one is supplied so the caller can inspect the real tag bytes. */
    uint8_t *tag_out = (uint8_t *) call->tag;
    if (arena) {
      size_t taglen = 0;
      uint8_t *t = auth_arena_body((struct auth_arena *) arena,
                                   AUTH_REGION_TAG, &taglen);
      if (t) tag_out = t;
    }
    rc = use_ops->encrypt(user, call->alg, call->key, call->key_len,
                          call->nonce, call->aad, call->aad_len,
                          call->in, call->nbytes, call->out, tag_out);
  } else
    rc = use_ops->decrypt(user, call->alg, call->key, call->key_len,
                          call->nonce, call->aad, call->aad_len,
                          call->in, call->nbytes, call->tag, call->out);
  call->rc = rc;

  /* The hook runs after the production call but before its real return
   * value is consumed.  It may revise call->rc to simulate a different
   * authentication outcome (for example a failing EAX call that still
   * wrote and then restored the plaintext); adjudication uses that value
   * so the policy is applied against the status the production call
   * actually reports. */
  if (hook)
    hook(user, call, arena);
  rc = call->rc;

  verdict = auth_trace_call_end(rc, &out->violation);
  out->return_code = rc;
  if (verdict == AUTH_VIOLATION_TOOL) {
    out->status = AUTH_STATUS_ERROR;
    return AUTH_STATUS_ERROR;
  }
  out->status = verdict == AUTH_VIOLATION_WRITE
                  ? AUTH_STATUS_VIOLATION : AUTH_STATUS_CLEAN;
  return out->status;
}


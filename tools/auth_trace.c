/*
 * auth_trace.c - bounded, per-byte write tracing for Cifra EAX and
 * ChaCha20-Poly1305 production calls.
 *
 * This file is built WITHOUT -fsanitize-coverage: it owns the sanitizer
 * callbacks and the overflow-checked bulk mem* entry points, so the
 * tracker's own metadata writes can never re-enter the recording path.
 * The production objects are built with trace-stores and call into here.
 */

#include "auth_trace.h"
#include "aes.h"
#include "chacha20poly1305.h"
#include "prp.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Darwin's <string.h> redirects memcpy/memmove/memset to fortified
 * __*_chk macros, so their prototypes live here instead of the header. */
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);

/* --------------------------------------------------------------------- */
/* Global tracker state                                                  */
/* --------------------------------------------------------------------- */

struct byte_meta {
  uint64_t seq;           /* 0 means never written during this call */
  unsigned width;         /* width of the earliest write event */
  enum auth_source source;
  long span_offset;       /* event start relative to the region body */
  size_t span_width;      /* event width in bytes */
};

struct region {
  int active;
  enum auth_region_id id;
  enum auth_policy policy;
  uint8_t *body;
  size_t len;             /* logical body length, <= AUTH_MAX_BODY */
  struct byte_meta meta[AUTH_REGION_CAPACITY];
};

static struct region g_regions[AUTH_MAX_REGIONS];
static unsigned g_nregions;
static int g_tracking;
static uint64_t g_seq;
static int g_seq_overflow;
static enum auth_alg g_call_alg;
static enum auth_phase g_call_phase;
static const char *g_call_function = "";
static char g_error[160];

static void set_error(const char *msg)
{
  if (!g_error[0]) {
    size_t i, n = 0;
    while (msg[n]) n++;
    if (n >= sizeof g_error) n = sizeof g_error - 1;
    /* Hand-written copy: never routes through the tracked bulk entry
     * points while recording is active. */
    for (i = 0; i < n; i++) g_error[i] = msg[i];
    g_error[n] = 0;
  }
}

const char *auth_trace_last_error(void)
{
  return g_error[0] ? g_error : "no error";
}

int auth_trace_reset(void)
{
  g_nregions = 0;
  g_tracking = 0;
  g_seq = 0;
  g_seq_overflow = 0;
  g_call_alg = AUTH_ALG_EAX;
  g_call_phase = AUTH_PHASE_ENCRYPT;
  g_call_function = "";
  g_error[0] = 0;
  memset(g_regions, 0, sizeof g_regions);
  return 0;
}

int auth_trace_is_tracking(void)
{
  return g_tracking;
}

uint64_t auth_trace_sequence(void)
{
  return g_seq;
}

/* --------------------------------------------------------------------- */
/* Registration                                                          */
/* --------------------------------------------------------------------- */

static uintptr_t span_start(const struct region *r)
{
  return (uintptr_t) r->body - AUTH_GUARD_BYTES;
}

static uintptr_t span_end(const struct region *r)
{
  return (uintptr_t) r->body + r->len + AUTH_GUARD_BYTES;
}

int auth_trace_register(enum auth_region_id id, const void *body, size_t len,
                        enum auth_policy policy)
{
  unsigned i;

  if (g_tracking) {
    set_error("register while tracking is active");
    return -1;
  }
  if (!body) {
    set_error("null region body");
    return -1;
  }
  if (len > AUTH_MAX_BODY) {
    set_error("region body exceeds fixed capacity");
    return -1;
  }
  if (g_nregions >= AUTH_MAX_REGIONS) {
    set_error("region capacity exceeded");
    return -1;
  }

  {
    uintptr_t start = (uintptr_t) body - AUTH_GUARD_BYTES;
    uintptr_t end = (uintptr_t) body + len + AUTH_GUARD_BYTES;
    if (start > (uintptr_t) body || end < (uintptr_t) body ||
        end > UINTPTR_MAX - 1) {
      set_error("region address span wraps");
      return -1;
    }
    for (i = 0; i < g_nregions; i++) {
      if (!g_regions[i].active) continue;
      if (g_regions[i].id == id) {
        set_error("duplicate region registration");
        return -1;
      }
      if (start < span_end(&g_regions[i]) && span_start(&g_regions[i]) < end) {
        set_error("overlapping region registration");
        return -1;
      }
    }
  }

  memset(&g_regions[g_nregions], 0, sizeof g_regions[g_nregions]);
  g_regions[g_nregions].active = 1;
  g_regions[g_nregions].id = id;
  g_regions[g_nregions].policy = policy;
  g_regions[g_nregions].body = (uint8_t *) body;
  g_regions[g_nregions].len = len;
  g_nregions++;
  return 0;
}

static struct region *find_region(enum auth_region_id id)
{
  unsigned i;
  for (i = 0; i < g_nregions; i++)
    if (g_regions[i].active && g_regions[i].id == id)
      return &g_regions[i];
  return NULL;
}

const uint8_t *auth_trace_region_body(enum auth_region_id id, size_t *len)
{
  struct region *r = find_region(id);
  if (!r) {
    if (len) *len = 0;
    return NULL;
  }
  if (len) *len = r->len;
  return r->body;
}

int auth_trace_region_touched(enum auth_region_id id, size_t body_index)
{
  struct region *r = find_region(id);
  if (!r || body_index >= r->len) return -1;
  return r->meta[AUTH_GUARD_BYTES + body_index].seq != 0;
}

/* --------------------------------------------------------------------- */
/* Recording                                                             */
/* --------------------------------------------------------------------- */

/* Record one write event.  Only the destination address span is used; no
 * pointed-to memory is ever dereferenced.  Every registered byte keeps
 * metadata for its earliest event only. */
void auth_trace_record_write(const void *vaddr, size_t width,
                             enum auth_source source)
{
  uintptr_t addr = (uintptr_t) vaddr;
  unsigned i;

  if (!g_tracking) return;
  if (width == 0) return; /* zero-length bulk performs no write */
  if (width > UINTPTR_MAX - addr) {
    g_seq_overflow = 1;
    set_error("write address span wraps");
    return;
  }
  if (g_seq == UINT64_MAX) {
    g_seq_overflow = 1;
    set_error("event sequence overflow");
    return;
  }
  g_seq++;

  for (i = 0; i < g_nregions; i++) {
    struct region *r = &g_regions[i];
    uintptr_t rs, re, lo, hi;
    size_t first, last, k;

    if (!r->active) continue;
    rs = span_start(r);
    re = span_end(r);
    /* Only the intersection of the write span and the region's tracked
     * span matters; the write's end never wraps because the check above
     * rejected it. */
    lo = addr > rs ? addr : rs;
    hi = addr + width;
    if (hi > re) hi = re;
    if (lo >= hi) continue;

    first = (size_t)(lo - rs);
    last = (size_t)(hi - rs);
    for (k = first; k < last; k++) {
      struct byte_meta *m = &r->meta[k];
      if (m->seq == 0) {
        m->seq = g_seq;
        m->width = (unsigned) width;
        m->source = source;
        m->span_offset = (long)(addr - (uintptr_t) r->body);
        m->span_width = width;
      }
    }
  }
}

/* --------------------------------------------------------------------- */
/* Sanitizer callbacks                                                   */
/* --------------------------------------------------------------------- */

void __sanitizer_cov_store1(uint8_t *p)
{ auth_trace_record_write(p, 1, AUTH_SOURCE_SCALAR); }
void __sanitizer_cov_store2(uint16_t *p)
{ auth_trace_record_write(p, 2, AUTH_SOURCE_SCALAR); }
void __sanitizer_cov_store4(uint32_t *p)
{ auth_trace_record_write(p, 4, AUTH_SOURCE_SCALAR); }
void __sanitizer_cov_store8(uint64_t *p)
{ auth_trace_record_write(p, 8, AUTH_SOURCE_SCALAR); }
void __sanitizer_cov_store16(__uint128_t *p)
{ auth_trace_record_write(p, 16, AUTH_SOURCE_SCALAR); }

void __sanitizer_cov_trace_pc_guard(uint32_t *guard)
{
  (void) guard;
}

void __sanitizer_cov_trace_pc_guard_init(uint32_t *start, uint32_t *stop)
{
  static uint32_t next = 1;
  if (start == stop || *start) return;
  while (start != stop) *start++ = next++;
}

/* --------------------------------------------------------------------- */
/* Bulk memory entry points                                              */
/*                                                                       */
/* The traced production objects (and the instrumented write probes)     */
/* call these symbols, including the Darwin fortified variants that the  */
/* compiler actually emits.  Implementations are hand written loops so   */
/* that they cannot recurse back into themselves; the tracker records the */
/* destination span itself and never dereferences an unknown address.   */
/* When tracking is off the ordinary copy / overlapping-move / fill      */
/* semantics are preserved.                                              */
/* --------------------------------------------------------------------- */

static void bulk_store(unsigned char *d, unsigned char v, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) d[i] = v;
}

static void bulk_copy_forward(unsigned char *restrict d,
                              const unsigned char *restrict s, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) d[i] = s[i];
}

static void bulk_copy_backward(unsigned char *d, const unsigned char *s,
                               size_t n)
{
  size_t i;
  for (i = n; i > 0; i--) d[i - 1] = s[i - 1];
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
  auth_trace_record_write(dst, n, AUTH_SOURCE_BULK);
  bulk_copy_forward((unsigned char *) dst, (const unsigned char *) src, n);
  return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
  unsigned char *d = (unsigned char *) dst;
  const unsigned char *s = (const unsigned char *) src;
  auth_trace_record_write(dst, n, AUTH_SOURCE_BULK);
  if (d <= s || d >= s + n)
    bulk_copy_forward(d, s, n);
  else
    bulk_copy_backward(d, s, n);
  return dst;
}

void *memset(void *dst, int c, size_t n)
{
  auth_trace_record_write(dst, n, AUTH_SOURCE_BULK);
  bulk_store((unsigned char *) dst, (unsigned char) c, n);
  return dst;
}

void *__memcpy_chk(void *dst, const void *src, size_t n, size_t dstlen)
{
  (void) dstlen;
  return memcpy(dst, src, n);
}

void *__memmove_chk(void *dst, const void *src, size_t n, size_t dstlen)
{
  (void) dstlen;
  return memmove(dst, src, n);
}

void *__memset_chk(void *dst, int c, size_t n, size_t dstlen)
{
  (void) dstlen;
  return memset(dst, c, n);
}

/* --------------------------------------------------------------------- */
/* Per-call lifecycle                                                    */
/* --------------------------------------------------------------------- */

int auth_trace_call_begin(enum auth_alg alg, enum auth_phase phase,
                          const char *function_name)
{
  unsigned i;

  if (g_nregions == 0) {
    set_error("no regions registered for call");
    return -1;
  }
  g_seq = 0;
  g_seq_overflow = 0;
  g_call_alg = alg;
  g_call_phase = phase;
  g_call_function = function_name ? function_name : "";
  for (i = 0; i < g_nregions; i++)
    if (g_regions[i].active)
      memset(g_regions[i].meta, 0, sizeof g_regions[i].meta);
  /* Start recording only after the metadata reset, so that the reset's
   * own stores can never consume sequence numbers. */
  g_tracking = 1;
  return 0;
}

static int body_write_illegal(const struct region *r, int rc, enum auth_alg alg)
{
  if (!r->active) return 0;
  if (r->policy == AUTH_POLICY_WRITABLE) return 0;
  if (r->policy == AUTH_POLICY_READONLY) return 1;
  /* AUTH_POLICY_DECRYPT_OUTPUT: resolved from the real return code. */
  if (rc == 0) return 0;
  /* ChaCha20-Poly1305 is allowed to write and then zero the output on
   * authentication failure; EAX must not touch it at all. */
  return alg == AUTH_ALG_EAX;
}

int auth_trace_call_end(int return_code, struct auth_violation *out)
{
  unsigned i;
  size_t k;
  uint64_t best_seq = 0;
  uintptr_t best_addr = 0;
  int found = 0;
  struct region *best_r = NULL;
  struct byte_meta best_m;
  size_t best_meta_index = 0;

  if (!g_tracking) {
    set_error("call_end without call_begin");
    return AUTH_VIOLATION_TOOL;
  }
  g_tracking = 0;

  if (out) memset(out, 0, sizeof *out);

  if (g_seq_overflow) {
    if (out) {
      out->kind = AUTH_VIOLATION_TOOL;
      out->detail = auth_trace_last_error();
    }
    return AUTH_VIOLATION_TOOL;
  }

  for (i = 0; i < g_nregions; i++) {
    struct region *r = &g_regions[i];
    size_t total;
    if (!r->active) continue;
    total = r->len + 2 * AUTH_GUARD_BYTES;
    for (k = 0; k < total; k++) {
      struct byte_meta *m = &r->meta[k];
      int illegal;

      if (m->seq == 0) continue;
      if (k < AUTH_GUARD_BYTES || k >= AUTH_GUARD_BYTES + r->len)
        illegal = 1;
      else
        illegal = body_write_illegal(r, return_code, g_call_alg);

      if (illegal) {
        uintptr_t addr = (uintptr_t) r->body + (ptrdiff_t) k
                         - (ptrdiff_t) AUTH_GUARD_BYTES;
        if (!found || m->seq < best_seq ||
            (m->seq == best_seq && addr < best_addr)) {
          found = 1;
          best_seq = m->seq;
          best_addr = addr;
          best_r = r;
          best_m = *m;
          best_meta_index = k;
        }
      }
    }
  }

  if (!found) return AUTH_VIOLATION_NONE;
  if (!out) return AUTH_VIOLATION_WRITE;

  out->kind = AUTH_VIOLATION_WRITE;
  out->phase = g_call_phase;
  out->alg = g_call_alg;
  out->function_name = g_call_function;
  out->region = best_r->id;
  if (best_meta_index < AUTH_GUARD_BYTES) {
    out->zone = AUTH_ZONE_PRE;
    out->offset = (long) best_meta_index - (long) AUTH_GUARD_BYTES;
  } else if (best_meta_index < AUTH_GUARD_BYTES + best_r->len) {
    out->zone = AUTH_ZONE_BODY;
    out->offset = (long)(best_meta_index - AUTH_GUARD_BYTES);
    out->body_index = best_meta_index - AUTH_GUARD_BYTES;
  } else {
    out->zone = AUTH_ZONE_POST;
    out->offset = (long)(best_meta_index - AUTH_GUARD_BYTES - best_r->len);
  }
  out->width = best_m.width;
  out->source = best_m.source;
  out->seq = best_m.seq;
  out->span_offset = best_m.span_offset;
  out->span_width = best_m.span_width;
  return AUTH_VIOLATION_WRITE;
}

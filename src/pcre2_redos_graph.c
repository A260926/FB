/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* Graph construction: a validated 8-bit PCRE2 byte-code program is rendered
as an epsilon NFA whose nodes are instruction offsets and whose edges carry
either no input (epsilon) or a uniform one-byte predicate (256 bit bitmap).

The program text is only read.  Nothing in the compiled object is modified.
Unknown or unsupported opcodes abort the build with PCRE2_REDOS_UNSUPPORTED;
they are never silently treated as sequential edges. */

#define PCRE2_REDOS_INTERNAL
#define PCRE2_CODE_UNIT_WIDTH 8

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "pcre2_redos.h"

#include <string.h>

/* ------------------------- allocator wrappers ---------------------------- */

/* The PCRE2 memctl interface exposes only malloc and free.  To provide
realloc semantics without tracking sizes at every call site, every block
handed out by these wrappers carries its usable size in a size_t header
stored immediately before the returned pointer.  All frees must therefore go
through redos_free_mem (which they do in this module set). */

#define REDOS_HDR sizeof(size_t)

void *redos_malloc(const pcre2_memctl *memctl, size_t size)
{
  unsigned char *raw;
  if (size == 0) size = 1;
  raw = memctl->malloc(size + REDOS_HDR, memctl->memory_data);
  if (raw == NULL) return NULL;
  memcpy(raw, &size, sizeof(size_t));
  return raw + REDOS_HDR;
}

void *redos_calloc(const pcre2_memctl *memctl, size_t size)
{
  void *p = redos_malloc(memctl, size);
  if (p != NULL) memset(p, 0, size == 0 ? 1 : size);
  return p;
}

void *redos_realloc(const pcre2_memctl *memctl, void *ptr, size_t size)
{
  unsigned char *raw;
  size_t old_size, copy;
  void *p;
  if (size == 0) size = 1;
  if (ptr == NULL) return redos_malloc(memctl, size);
  raw = (unsigned char *)ptr - REDOS_HDR;
  memcpy(&old_size, raw, sizeof(size_t));
  p = redos_malloc(memctl, size);
  if (p == NULL) return NULL;
  copy = old_size < size ? old_size : size;
  memcpy(p, ptr, copy);
  memctl->free(raw, memctl->memory_data);
  return p;
}

void redos_free_mem(const pcre2_memctl *memctl, void *ptr)
{
  if (ptr == NULL) return;
  memctl->free((unsigned char *)ptr - REDOS_HDR, memctl->memory_data);
}

unsigned char *redos_mem_dup(const pcre2_memctl *memctl,
  const unsigned char *src, size_t len)
{
  unsigned char *p = redos_malloc(memctl, len + 1);
  if (p == NULL) return NULL;
  if (len > 0) memcpy(p, src, len);
  p[len] = 0;
  return p;
}

/* ------------------------------ budget ----------------------------------- */

int redos_charge(redos_budget *budget, uint64_t amount)
{
  if (budget->exhausted || amount > budget->remaining)
    {
    budget->exhausted = 1;
    return PCRE2_REDOS_LIMIT;
    }
  budget->remaining -= amount;
  return 0;
}

/* --------------------------- sorted set helpers -------------------------- */

int redos_set_insert(uint32_t **set, uint32_t *count, uint32_t *cap,
  const pcre2_memctl *memctl, uint32_t value)
{
  uint32_t lo = 0, hi = *count;
  uint32_t i;
  while (lo < hi)
    {
    uint32_t mid = lo + (hi - lo) / 2;
    if ((*set)[mid] == value) return 0;
    if ((*set)[mid] < value) lo = mid + 1; else hi = mid;
    }
  if (*count == *cap)
    {
    uint32_t ncap = *cap ? *cap * 2 : 8;
    uint32_t *p = redos_realloc(memctl, *set, ncap * sizeof(uint32_t));
    if (p == NULL) return PCRE2_REDOS_ERROR;
    *set = p;
    *cap = ncap;
    }
  for (i = *count; i > lo; i--) (*set)[i] = (*set)[i - 1];
  (*set)[lo] = value;
  ++*count;
  return 0;
}

int redos_set_equal(const uint32_t *a, uint32_t na, const uint32_t *b,
  uint32_t nb)
{
  uint32_t i;
  if (na != nb) return 0;
  for (i = 0; i < na; i++) if (a[i] != b[i]) return 0;
  return 1;
}

int redos_set_contains(const uint32_t *set, uint32_t count, uint32_t value)
{
  uint32_t lo = 0, hi = count;
  while (lo < hi)
    {
    uint32_t mid = lo + (hi - lo) / 2;
    if (set[mid] == value) return 1;
    if (set[mid] < value) lo = mid + 1; else hi = mid;
    }
  return 0;
}

int redos_state_index(const redos_graph *g, uint32_t off)
{
  uint32_t lo = 0, hi = g->n_states;
  while (lo < hi)
    {
    uint32_t mid = lo + (hi - lo) / 2;
    if (g->offsets[mid] == off) return (int)mid;
    if (g->offsets[mid] < off) lo = mid + 1; else hi = mid;
    }
  return -1;
}

/* ------------------------- decode-time records --------------------------- */

typedef struct redos_node_info {
  uint32_t off;
  uint8_t  op;
  uint8_t  len;
  uint8_t  consuming;              /* has a one-byte predicate */
  uint8_t  label[REDOS_LABEL_BYTES];
} redos_node_info;

/* Predicate kinds understood for the compact TYPE* repeat opcodes. */

enum { REDOS_T_OTHER = 0, REDOS_T_ALL, REDOS_T_ANY, REDOS_T_TABLE };

/* Decoder state. */

typedef struct redos_decoder {
  const pcre2_memctl *memctl;
  const PCRE2_UCHAR *code;
  uint32_t code_size;              /* bytes available up to OP_END inclusive */
  redos_budget *budget;

  redos_node_info *nodes;
  uint32_t n_nodes;
  uint32_t cap_nodes;

  uint32_t sod_off;
  uint32_t eod_off;
  int saw_sod, saw_eod;

  const uint8_t *tables;           /* code object character tables */
  uint32_t newline_convention;
} redos_decoder;

static int decoder_push(redos_decoder *d, const redos_node_info *ni)
{
  if (redos_charge(d->budget, 1) == PCRE2_REDOS_LIMIT)
    return PCRE2_REDOS_LIMIT;
  if (d->n_nodes == d->cap_nodes)
    {
    uint32_t ncap = d->cap_nodes ? d->cap_nodes * 2 : 16;
    redos_node_info *p = redos_realloc(d->memctl, d->nodes,
      ncap * sizeof(redos_node_info));
    if (p == NULL) return PCRE2_REDOS_ERROR;
    d->nodes = p;
    d->cap_nodes = ncap;
    }
  d->nodes[d->n_nodes++] = *ni;
  return 0;
}

static void label_all(uint8_t *label)
{
  memset(label, 0xff, REDOS_LABEL_BYTES);
}

static void label_one(uint8_t *label, uint8_t b)
{
  memset(label, 0, REDOS_LABEL_BYTES);
  label[b >> 3] |= (uint8_t)(1u << (b & 7));
}

static void label_not_one(uint8_t *label, uint8_t b)
{
  label_all(label);
  label[b >> 3] &= (uint8_t)~(1u << (b & 7));
}

static void label_copy(uint8_t *dst, const uint8_t *src)
{
  memcpy(dst, src, REDOS_LABEL_BYTES);
}

/* Byte-level newline test for the supported newline conventions.  In 8-bit
non-UTF mode a newline code unit is always one of CR, LF, NUL (CRLF is a
two-unit sequence but each component is still a newline byte). */

static int redos_byte_is_newline(uint8_t b, uint32_t convention)
{
  switch (convention)
    {
    case PCRE2_NEWLINE_CR:
      return b == CHAR_CR;
    case PCRE2_NEWLINE_LF:
      return b == CHAR_LF;
    case PCRE2_NEWLINE_CRLF:
    case PCRE2_NEWLINE_ANYCRLF:
      return b == CHAR_CR || b == CHAR_LF;
    case PCRE2_NEWLINE_ANY:
      return b == CHAR_CR || b == CHAR_LF || b == CHAR_VT ||
             b == CHAR_FF || b == CHAR_NEL;
    case PCRE2_NEWLINE_NUL:
      return b == 0;
    default:
      return b == CHAR_LF;
    }
}

/* Build a predicate for a compact TYPE* repeat ctype.  Only byte-local type
tests are handled; property and newline-sequence types are rejected. */

static int type_label(redos_decoder *d, unsigned ctype, uint8_t *label)
{
  unsigned b;
  memset(label, 0, REDOS_LABEL_BYTES);
  switch (ctype)
    {
    case OP_ALLANY:
    case OP_ANYBYTE:
      label_all(label);
      return REDOS_T_ALL;

    case OP_ANY:
      label_all(label);
      for (b = 0; b < 256; b++)
        {
        if (redos_byte_is_newline((uint8_t)b, d->newline_convention))
          label[b >> 3] &= (uint8_t)~(1u << (b & 7));
        }
      return REDOS_T_ANY;

    case OP_DIGIT:
    case OP_NOT_DIGIT:
    case OP_WHITESPACE:
    case OP_NOT_WHITESPACE:
    case OP_WORDCHAR:
    case OP_NOT_WORDCHAR:
      break;

    default:
      return REDOS_T_OTHER;
    }

  for (b = 0; b < 256; b++)
    {
    int ok = 0;
    const uint8_t *ctypes = d->tables + ctypes_offset;
    switch (ctype)
      {
      case OP_DIGIT:
        ok = (ctypes[b] & ctype_digit) != 0;
        break;
      case OP_NOT_DIGIT:
        ok = (ctypes[b] & ctype_digit) == 0;
        break;
      case OP_WHITESPACE:
        ok = (ctypes[b] & ctype_space) != 0;
        break;
      case OP_NOT_WHITESPACE:
        ok = (ctypes[b] & ctype_space) == 0;
        break;
      case OP_WORDCHAR:
        ok = (ctypes[b] & ctype_word) != 0;
        break;
      case OP_NOT_WORDCHAR:
        ok = (ctypes[b] & ctype_word) == 0;
        break;
      default:
        return REDOS_T_OTHER;
      }
    if (ok) label[b >> 3] |= (uint8_t)(1u << (b & 7));
    }
  return REDOS_T_TABLE;
}

/* Validate and measure an OP_XCLASS instruction, extracting its bitmap. */

static int decode_xclass(redos_decoder *d, uint32_t off,
  redos_node_info *ni)
{
  const PCRE2_UCHAR *p = d->code + off;
  uint32_t total, pos;
  uint8_t flags;
  if (off + 1 + LINK_SIZE >= d->code_size) return PCRE2_REDOS_UNSUPPORTED;
  total = GET(p, 1);
  if (total < 1 + LINK_SIZE + 1 || off + total > d->code_size)
    return PCRE2_REDOS_UNSUPPORTED;
  flags = p[1 + LINK_SIZE];
  if (flags & XCL_HASPROP) return PCRE2_REDOS_UNSUPPORTED;
  if (!(flags & XCL_MAP)) return PCRE2_REDOS_UNSUPPORTED;

  pos = 1 + LINK_SIZE + 1;
  memcpy(ni->label, p + pos, REDOS_LABEL_BYTES);
  pos += REDOS_LABEL_BYTES;

  /* name table (always empty for an in-pattern class) */
  if (pos + IMM2_SIZE > total) return PCRE2_REDOS_UNSUPPORTED;
  {
  unsigned namelen = GET2(p, pos);
  pos += IMM2_SIZE + namelen;
  }

  /* item list: only SINGLE/RANGE bytes, terminated by XCL_END. */
  if (pos + IMM2_SIZE > total) return PCRE2_REDOS_UNSUPPORTED;
  {
  unsigned item_count = GET2(p, pos);
  unsigned i;
  pos += IMM2_SIZE;
  for (i = 0; i < item_count; i++)
    {
    if (pos >= total) return PCRE2_REDOS_UNSUPPORTED;
    unsigned kind = p[pos++];
    if (kind == XCL_SINGLE)
      {
      if (pos >= total) return PCRE2_REDOS_UNSUPPORTED;
      pos++;
      }
    else if (kind == XCL_RANGE)
      {
      if (pos + 2 > total) return PCRE2_REDOS_UNSUPPORTED;
      pos += 2;
      }
    else return PCRE2_REDOS_UNSUPPORTED;
    }
  if (pos >= total || p[pos] != XCL_END) return PCRE2_REDOS_UNSUPPORTED;
  if (pos + 1 != total) return PCRE2_REDOS_UNSUPPORTED;
  }
  ni->len = (uint8_t)total;
  ni->consuming = 1;
  return 0;
}

/* Whitelist test for one instruction; fills ni->len/consuming/label. */

static int decode_one(redos_decoder *d, uint32_t off, redos_node_info *ni)
{
  const PCRE2_UCHAR *p = d->code + off;
  unsigned op = p[0];
  int rc;

  ni->off = off;
  ni->op = (uint8_t)op;
  ni->len = 0;
  ni->consuming = 0;
  memset(ni->label, 0, sizeof(ni->label));

  switch (op)
    {
    case OP_END:
      ni->len = 1;
      return 0;

    case OP_SOD:
    case OP_EOD:
      ni->len = 1;
      return 0;

    /* Literal bytes and negated single bytes (from [^x]). */
    case OP_CHAR:
    case OP_NOT:
      if (off + 2 > d->code_size) return PCRE2_REDOS_UNSUPPORTED;
      ni->len = 2;
      ni->consuming = 1;
      if (op == OP_CHAR) label_one(ni->label, p[1]);
      else label_not_one(ni->label, p[1]);
      return 0;

    /* Dot family. */
    case OP_ALLANY:
    case OP_ANYBYTE:
      ni->len = 1;
      ni->consuming = 1;
      label_all(ni->label);
      return 0;
    case OP_ANY:
      ni->len = 1;
      ni->consuming = 1;
      label_all(ni->label);
      {
      unsigned b;
      for (b = 0; b < 256; b++)
        if (redos_byte_is_newline((uint8_t)b, d->newline_convention))
          ni->label[b >> 3] &= (uint8_t)~(1u << (b & 7));
      }
      return 0;

    /* Explicit bitmap classes. */
    case OP_CLASS:
    case OP_NCLASS:
      if (off + 33 > d->code_size) return PCRE2_REDOS_UNSUPPORTED;
      ni->len = 33;
      ni->consuming = 1;
      label_copy(ni->label, p + 1);
      return 0;
    case OP_XCLASS:
      rc = decode_xclass(d, off, ni);
      return rc;

    /* Compact single-byte repeats (greedy and lazy, never possessive). */
    case OP_STAR: case OP_MINSTAR:
    case OP_PLUS: case OP_MINPLUS:
    case OP_QUERY: case OP_MINQUERY:
    case OP_NOTSTAR: case OP_NOTMINSTAR:
    case OP_NOTPLUS: case OP_NOTMINPLUS:
    case OP_NOTQUERY: case OP_NOTMINQUERY:
      if (off + 2 > d->code_size) return PCRE2_REDOS_UNSUPPORTED;
      ni->len = 2;
      ni->consuming = 1;
      if (op >= OP_NOTSTAR) label_not_one(ni->label, p[1]);
      else label_one(ni->label, p[1]);
      return 0;

    /* Compact character-type repeats (greedy and lazy only). */
    case OP_TYPESTAR: case OP_TYPEMINSTAR:
    case OP_TYPEPLUS: case OP_TYPEMINPLUS:
    case OP_TYPEQUERY: case OP_TYPEMINQUERY:
      if (off + 2 > d->code_size) return PCRE2_REDOS_UNSUPPORTED;
      if (type_label(d, p[1], ni->label) == REDOS_T_OTHER)
        return PCRE2_REDOS_UNSUPPORTED;
      ni->len = 2;
      ni->consuming = 1;
      return 0;

    /* Repeats that follow a bitmap class (greedy and lazy only). */
    case OP_CRSTAR: case OP_CRMINSTAR:
    case OP_CRPLUS: case OP_CRMINPLUS:
    case OP_CRQUERY: case OP_CRMINQUERY:
      ni->len = 1;
      ni->consuming = 1;                   /* predicate inherited later */
      return 0;

    /* Groups, alternation and control flow. */
    case OP_BRA: case OP_SBRA:
      ni->len = (uint8_t)(1 + LINK_SIZE);
      return 0;
    case OP_CBRA: case OP_SCBRA:
      ni->len = (uint8_t)(1 + LINK_SIZE + IMM2_SIZE);
      return 0;
    case OP_ALT:
    case OP_KET:
    case OP_KETRMAX:
    case OP_KETRMIN:
      ni->len = (uint8_t)(1 + LINK_SIZE);
      return 0;
    case OP_BRAZERO:
    case OP_BRAMINZERO:
    case OP_SKIPZERO:
      ni->len = 1;
      return 0;

    default:
      return PCRE2_REDOS_UNSUPPORTED;
    }
}

/* Find the final KET of the bracket starting at b_off by walking ALT links. */

static uint32_t bracket_ket(const redos_decoder *d, uint32_t b_off)
{
  const PCRE2_UCHAR *p = d->code + b_off;
  uint32_t cur = b_off;
  for (;;)
    {
    uint32_t jump = GET(p, 1);
    if (jump == 0 || cur + jump >= d->code_size) return UINT32_MAX;
    cur += jump;
    if (d->code[cur] != OP_ALT) return cur;   /* OP_KET family */
    p = d->code + cur;
    }
}

/* Epsilon-only reachability test used to prove a repeated group cannot match
the empty string.  Only edges emitted by the builder are considered, so this
runs on the same NFA that backs the certificate. */

static int group_is_nullable(redos_graph *g, uint32_t b_idx,
  uint32_t ket_idx)
{
  uint32_t *mark = g->ws_mark;
  uint32_t stamp = ++g->ws_stamp;
  uint32_t *stack = g->ws_stack;
  uint32_t sp = 0, cap = g->ws_stack_cap;

  if (cap < 4)
    {
    stack = redos_realloc(&g->memctl, stack, g->n_states * sizeof(uint32_t) + 4);
    if (stack == NULL) return 2;
    g->ws_stack = stack;
    g->ws_stack_cap = g->n_states + 1;
    cap = g->ws_stack_cap;
    }

  mark[b_idx] = stamp;
  stack[sp++] = b_idx;
  while (sp > 0)
    {
    redos_edge *e;
    uint32_t s = stack[--sp];
    if (s == ket_idx) return 1;
    for (e = g->heads[s]; e != NULL; e = e->next)
      {
      if (!e->epsilon) continue;
      if (mark[e->to] == stamp) continue;
      mark[e->to] = stamp;
      if (sp >= cap) return 2;
      stack[sp++] = e->to;
      }
    }
  return 0;
}

/* ------------------------------- builder --------------------------------- */

void redos_graph_free(redos_graph *g)
{
  if (g == NULL) return;
  redos_free_mem(&g->memctl, g->offsets);
  redos_free_mem(&g->memctl, g->heads);
  redos_free_mem(&g->memctl, g->edges);
  redos_free_mem(&g->memctl, g->ws_mark);
  redos_free_mem(&g->memctl, g->ws_stack);
  redos_free_mem(&g->memctl, g);
}

static int add_edge(redos_graph *g, redos_budget *budget,
  uint32_t from_idx, uint32_t to_idx, int epsilon, const uint8_t *label,
  uint32_t *edge_count)
{
  redos_edge *e;
  if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT) return PCRE2_REDOS_LIMIT;
  if (*edge_count == g->n_edges)
    {
    uint32_t ncap = g->n_edges ? g->n_edges * 2 : 32;
    redos_edge *p = redos_realloc(&g->memctl, g->edges,
      ncap * sizeof(redos_edge));
    if (p == NULL) return PCRE2_REDOS_ERROR;
    g->edges = p;
    g->n_edges = ncap;
    }
  e = &g->edges[(*edge_count)++];
  e->from = from_idx;
  e->to = to_idx;
  e->id = *edge_count - 1;
  e->epsilon = (uint8_t)(epsilon != 0);
  if (label != NULL) label_copy(e->label, label);
  else memset(e->label, 0, sizeof(e->label));
  e->next = g->heads[from_idx];
  g->heads[from_idx] = e;
  return 0;
}

int redos_graph_build(const pcre2_code *code, redos_budget *budget,
  redos_graph **out)
{
  const pcre2_real_code *rc = (const pcre2_real_code *)code;
  redos_decoder d;
  redos_graph *g = NULL;
  uint32_t i;
  int rc_result;
  int r;
  uint32_t edge_count = 0;

  if (out != NULL) *out = NULL;
  if (code == NULL || budget == NULL || out == NULL)
    return PCRE2_REDOS_ERROR;
  if (rc->magic_number != MAGIC_NUMBER) return PCRE2_REDOS_ERROR;
  if ((rc->flags & PCRE2_MODE_MASK) != PCRE2_MODE8)
    return PCRE2_REDOS_UNSUPPORTED;
  if (rc->compile_options &
      (PCRE2_CASELESS | PCRE2_UTF | PCRE2_UCP))
    return PCRE2_REDOS_UNSUPPORTED;
  if ((rc->compile_options &
      (PCRE2_DOTALL | PCRE2_NO_AUTO_POSSESS | PCRE2_NO_START_OPTIMIZE))
      != (PCRE2_DOTALL | PCRE2_NO_AUTO_POSSESS | PCRE2_NO_START_OPTIMIZE))
    return PCRE2_REDOS_UNSUPPORTED;

  memset(&d, 0, sizeof(d));
  d.memctl = &rc->memctl;
  d.budget = budget;
  d.tables = rc->tables;
  d.newline_convention = rc->newline_convention;
  d.sod_off = d.eod_off = UINT32_MAX;
  d.code = (const PCRE2_UCHAR *)(const char *)code + rc->code_start;
  if (rc->blocksize <= rc->code_start) return PCRE2_REDOS_UNSUPPORTED;
  if (rc->blocksize - rc->code_start > UINT32_MAX)
    return PCRE2_REDOS_UNSUPPORTED;
  d.code_size = (uint32_t)(rc->blocksize - rc->code_start);

  /* Pass 1: linear decode and validation. */
  {
  uint32_t pos = 0;
  int saw_end = 0;
  while (pos < d.code_size)
    {
    redos_node_info ni;
    int r = decode_one(&d, pos, &ni);
    if (r != 0)
      {
      redos_free_mem(d.memctl, d.nodes);
      return r;
      }
    if (ni.op == OP_SOD)
      {
      if (d.saw_sod) { redos_free_mem(d.memctl, d.nodes); return PCRE2_REDOS_UNSUPPORTED; }
      d.saw_sod = 1; d.sod_off = pos;
      }
    if (ni.op == OP_EOD)
      {
      if (d.saw_eod) { redos_free_mem(d.memctl, d.nodes); return PCRE2_REDOS_UNSUPPORTED; }
      d.saw_eod = 1; d.eod_off = pos;
      }
    r = decoder_push(&d, &ni);
    if (r != 0) { redos_free_mem(d.memctl, d.nodes); return r; }
    if (ni.op == OP_END) { saw_end = 1; pos += ni.len; break; }
    if (ni.len == 0) { redos_free_mem(d.memctl, d.nodes); return PCRE2_REDOS_UNSUPPORTED; }
    pos += ni.len;
    }
  if (!saw_end || pos != d.code_size)
    {
    redos_free_mem(d.memctl, d.nodes);
    return PCRE2_REDOS_UNSUPPORTED;
    }
  }

  if (!d.saw_sod || !d.saw_eod)
    {
    redos_free_mem(d.memctl, d.nodes);
    return PCRE2_REDOS_UNSUPPORTED;
    }

  /* Structural full-match anchoring: every consuming instruction lies
  between the unique \A and \z markers; only wrapper KETs follow \z. */
  for (i = 0; i < d.n_nodes; i++)
    {
    redos_node_info *ni = &d.nodes[i];
    if (ni->consuming &&
        (ni->off <= d.sod_off || ni->off >= d.eod_off))
      {
      redos_free_mem(d.memctl, d.nodes);
      return PCRE2_REDOS_UNSUPPORTED;
      }
    if (ni->off < d.sod_off)
      {
      if (ni->op != OP_BRA && ni->op != OP_SBRA &&
          ni->op != OP_CBRA && ni->op != OP_SCBRA)
        {
        redos_free_mem(d.memctl, d.nodes);
        return PCRE2_REDOS_UNSUPPORTED;
        }
      }
    if (ni->off > d.eod_off && ni->op != OP_KET && ni->op != OP_END)
      {
      redos_free_mem(d.memctl, d.nodes);
      return PCRE2_REDOS_UNSUPPORTED;
      }
    }

  g = redos_calloc(d.memctl, sizeof(redos_graph));
  if (g == NULL) { redos_free_mem(d.memctl, d.nodes); return PCRE2_REDOS_ERROR; }
  g->memctl = rc->memctl;
  g->code = d.code;
  g->code_len = d.code_size;
  g->n_states = d.n_nodes;
  g->accept_off = d.code_size - 1;

  g->offsets = redos_malloc(d.memctl, d.n_nodes * sizeof(uint32_t));
  g->heads = redos_calloc(d.memctl, d.n_nodes * sizeof(redos_edge *));
  g->ws_mark = redos_calloc(d.memctl, d.n_nodes * sizeof(uint32_t));
  g->ws_stack = redos_malloc(d.memctl, (d.n_nodes + 1) * sizeof(uint32_t));
  g->ws_stack_cap = d.n_nodes + 1;
  g->ws_stamp = 0;
  if (g->offsets == NULL || g->heads == NULL || g->ws_mark == NULL ||
      g->ws_stack == NULL)
    {
    redos_graph_free(g);
    redos_free_mem(d.memctl, d.nodes);
    return PCRE2_REDOS_ERROR;
    }
  for (i = 0; i < d.n_nodes; i++) g->offsets[i] = d.nodes[i].off;

  /* Pass 2: emit edges.  Every jump target must land on an instruction
  boundary. */
  for (i = 0; i < d.n_nodes; i++)
    {
    redos_node_info *ni = &d.nodes[i];
    uint32_t next_off = ni->off + ni->len;

    switch (ni->op)
      {
      case OP_END:
        break;

      case OP_ALT:
        {
        /* Falling through a branch body: skip to the next ALT or the final
        KET.  (The role of an ALT offset as an alternative entry point is
        handled by the bracket's fan-out edges.) */
        uint32_t t = ni->off + GET(g->code + ni->off, 1);
        int ti = redos_state_index(g, t);
        if (ti < 0) goto bad;
        r = add_edge(g, budget, i, (uint32_t)ti, 1, NULL, &edge_count);
        if (r) goto fail_r;
        }
        break;

      case OP_BRA: case OP_SBRA:
      case OP_CBRA: case OP_SCBRA:
        {
        /* A bracket start is an NFA branch point with an epsilon edge to the
        body of every alternative. */
        uint32_t body0 = ni->off + 1 + LINK_SIZE +
          ((ni->op == OP_CBRA || ni->op == OP_SCBRA) ? IMM2_SIZE : 0);
        uint32_t cur = ni->off;
        int bi;
        bi = redos_state_index(g, body0);
        if (bi < 0) goto bad;
        r = add_edge(g, budget, i, (uint32_t)bi, 1, NULL, &edge_count);
        if (r) goto fail_r;
        cur += GET(g->code + cur, 1);
        while (cur < d.code_size && d.code[cur] == OP_ALT)
          {
          uint32_t body = cur + 1 + LINK_SIZE;
          bi = redos_state_index(g, body);
          if (bi < 0) goto bad;
          r = add_edge(g, budget, i, (uint32_t)bi, 1, NULL, &edge_count);
          if (r) goto fail_r;
          cur += GET(g->code + cur, 1);
          }
        if (cur >= d.code_size ||
            (d.code[cur] != OP_KET && d.code[cur] != OP_KETRMAX &&
             d.code[cur] != OP_KETRMIN && d.code[cur] != OP_KETRPOS))
          goto bad;
        }
        break;

      case OP_KET:
        {
        int ti = redos_state_index(g, next_off);
        if (ti < 0) goto bad;
        r = add_edge(g, budget, i, (uint32_t)ti, 1, NULL, &edge_count);
        if (r) goto fail_r;
        }
        break;

      case OP_KETRMAX:
      case OP_KETRMIN:
        {
        uint32_t back = ni->off - GET(g->code + ni->off, 1);
        int bi, ti;
        const redos_node_info *bn;
        if (back >= ni->off) goto bad;
        bi = redos_state_index(g, back);
        ti = redos_state_index(g, next_off);
        if (bi < 0 || ti < 0) goto bad;
        bn = &d.nodes[bi];
        if (bn->op != OP_BRA && bn->op != OP_SBRA &&
            bn->op != OP_CBRA && bn->op != OP_SCBRA)
          goto bad;
        r = add_edge(g, budget, i, (uint32_t)bi, 1, NULL, &edge_count);
        if (r) goto fail_r;
        r = add_edge(g, budget, i, (uint32_t)ti, 1, NULL, &edge_count);
        if (r) goto fail_r;
        }
        break;

      case OP_BRAZERO:
      case OP_BRAMINZERO:
      case OP_SKIPZERO:
        {
        uint32_t boff = ni->off + 1;
        uint32_t ket;
        int bi, ki, ai;
        if (redos_state_index(g, boff) < 0) goto bad;
        ket = bracket_ket(&d, boff);
        if (ket == UINT32_MAX) goto bad;
        ki = redos_state_index(g, ket);
        if (ki < 0) goto bad;
        /* skipping the group lands after its KET */
        ai = redos_state_index(g, d.nodes[ki].off + d.nodes[ki].len);
        if (ai < 0) goto bad;
        r = add_edge(g, budget, i, (uint32_t)ai, 1, NULL, &edge_count);
        if (r) goto fail_r;
        if (ni->op != OP_SKIPZERO)
          {
          bi = redos_state_index(g, boff);
          r = add_edge(g, budget, i, (uint32_t)bi, 1, NULL, &edge_count);
          if (r) goto fail_r;
          }
        }
        break;

      case OP_CRSTAR: case OP_CRMINSTAR:
      case OP_CRPLUS: case OP_CRMINPLUS:
      case OP_CRQUERY: case OP_CRMINQUERY:
        {
        /* predicate is that of the immediately preceding class node */
        const redos_node_info *prev;
        uint8_t lab[REDOS_LABEL_BYTES];
        int ti;
        if (i == 0 || !d.nodes[i - 1].consuming) goto bad;
        prev = &d.nodes[i - 1];
        if (prev->op != OP_CLASS && prev->op != OP_NCLASS &&
            prev->op != OP_XCLASS)
          goto bad;
        label_copy(lab, prev->label);
        ti = redos_state_index(g, next_off);
        if (ti < 0) goto bad;
        if (ni->op == OP_CRSTAR || ni->op == OP_CRMINSTAR ||
            ni->op == OP_CRQUERY || ni->op == OP_CRMINQUERY)
          {
          r = add_edge(g, budget, i, (uint32_t)ti, 1, NULL, &edge_count);
          if (r) goto fail_r;
          }
        if (ni->op != OP_CRQUERY && ni->op != OP_CRMINQUERY)
          {
          r = add_edge(g, budget, i, i, 0, lab, &edge_count);
          if (r) goto fail_r;
          }
        r = add_edge(g, budget, i, (uint32_t)ti, 0, lab, &edge_count);
        if (r) goto fail_r;
        }
        break;

      case OP_STAR: case OP_MINSTAR: case OP_PLUS: case OP_MINPLUS:
      case OP_QUERY: case OP_MINQUERY:
      case OP_NOTSTAR: case OP_NOTMINSTAR:
      case OP_NOTPLUS: case OP_NOTMINPLUS:
      case OP_NOTQUERY: case OP_NOTMINQUERY:
      case OP_TYPESTAR: case OP_TYPEMINSTAR:
      case OP_TYPEPLUS: case OP_TYPEMINPLUS:
      case OP_TYPEQUERY: case OP_TYPEMINQUERY:
        {
        int ti = redos_state_index(g, next_off);
        if (ti < 0) goto bad;
        if (ni->op == OP_STAR || ni->op == OP_MINSTAR ||
            ni->op == OP_QUERY || ni->op == OP_MINQUERY ||
            ni->op == OP_NOTSTAR || ni->op == OP_NOTMINSTAR ||
            ni->op == OP_NOTQUERY || ni->op == OP_NOTMINQUERY ||
            ni->op == OP_TYPESTAR || ni->op == OP_TYPEMINSTAR ||
            ni->op == OP_TYPEQUERY || ni->op == OP_TYPEMINQUERY)
          {
          r = add_edge(g, budget, i, (uint32_t)ti, 1, NULL, &edge_count);
          if (r) goto fail_r;
          }
        if (!(ni->op == OP_QUERY || ni->op == OP_MINQUERY ||
              ni->op == OP_NOTQUERY || ni->op == OP_NOTMINQUERY ||
              ni->op == OP_TYPEQUERY || ni->op == OP_TYPEMINQUERY))
          {
          r = add_edge(g, budget, i, i, 0, ni->label, &edge_count);
          if (r) goto fail_r;
          }
        r = add_edge(g, budget, i, (uint32_t)ti, 0, ni->label, &edge_count);
        if (r) goto fail_r;
        }
        break;

      default:
        {
        /* plain sequential instruction (consuming atom or epsilon marker) */
        int ti = redos_state_index(g, next_off);
        if (ti < 0) goto bad;
        r = add_edge(g, budget, i, (uint32_t)ti,
          ni->consuming ? 0 : 1, ni->consuming ? ni->label : NULL,
          &edge_count);
        if (r) goto fail_r;
        }
        break;
      }
    }

  /* Pass 3: every unbounded group repeat must have a non-nullable operand;
  compact one-byte repeats are non-nullable by construction. */
  for (i = 0; i < d.n_nodes; i++)
    {
    redos_node_info *ni = &d.nodes[i];
    if (ni->op == OP_KETRMAX || ni->op == OP_KETRMIN)
      {
      uint32_t back = ni->off - GET(g->code + ni->off, 1);
      int bi = redos_state_index(g, back);
      int nullable;
      if (bi < 0) goto bad;
      nullable = group_is_nullable(g, (uint32_t)bi, i);
      if (nullable == 2) goto fail_mem;
      if (nullable == 1) goto bad;
      }
    }

  g->start_off = 0;
  g->n_edges = edge_count;
  redos_free_mem(d.memctl, d.nodes);
  *out = g;
  return 0;

bad:
  rc_result = PCRE2_REDOS_UNSUPPORTED;
  goto cleanup;
fail_r:
  rc_result = r;
  goto cleanup;
fail_mem:
  rc_result = PCRE2_REDOS_ERROR;
cleanup:
  redos_graph_free(g);
  redos_free_mem(d.memctl, d.nodes);
  return rc_result;
}

/* ---------------------- epsilon closure primitives ----------------------- */

/* Compute the epsilon closure of one ordinal, returned as a newly allocated
sorted unique set. */

int redos_closure_state(redos_graph *g, redos_budget *budget,
  uint32_t seed, uint32_t **set_out, uint32_t *count_out)
{
  uint32_t stamp = ++g->ws_stamp;
  uint32_t *stack = g->ws_stack;
  uint32_t sp = 0, i;
  uint32_t *result;
  uint32_t count = 0;

  if (g->ws_stack_cap < g->n_states + 1)
    {
    stack = redos_realloc(&g->memctl, stack,
      (g->n_states + 1) * sizeof(uint32_t));
    if (stack == NULL) return PCRE2_REDOS_ERROR;
    g->ws_stack = stack;
    g->ws_stack_cap = g->n_states + 1;
    }
  result = redos_malloc(&g->memctl, (g->n_states + 1) * sizeof(uint32_t));
  if (result == NULL) return PCRE2_REDOS_ERROR;

  g->ws_mark[seed] = stamp;
  stack[sp++] = seed;
  while (sp > 0)
    {
    redos_edge *e;
    uint32_t s = stack[--sp];
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      {
      redos_free_mem(&g->memctl, result);
      return PCRE2_REDOS_LIMIT;
      }
    result[count++] = s;
    for (e = g->heads[s]; e != NULL; e = e->next)
      {
      if (!e->epsilon || g->ws_mark[e->to] == stamp) continue;
      g->ws_mark[e->to] = stamp;
      stack[sp++] = e->to;
      }
    }

  /* insertion sort (sets are small) */
  for (i = 1; i < count; i++)
    {
    uint32_t key = result[i], j = i;
    while (j > 0 && result[j - 1] > key)
      {
      result[j] = result[j - 1];
      j--;
      }
    result[j] = key;
    }
  *set_out = result;
  *count_out = count;
  return 0;
}

/* Epsilon closure of an existing sorted set, in place via a new allocation. */

int redos_closure_set(redos_graph *g, redos_budget *budget,
  uint32_t **set, uint32_t *count)
{
  uint32_t stamp = ++g->ws_stamp;
  uint32_t *stack = g->ws_stack;
  uint32_t sp = 0, i;
  uint32_t *result;
  uint32_t rcount = 0, rcap = *count ? *count : 4;

  if (g->ws_stack_cap < g->n_states + 1)
    {
    stack = redos_realloc(&g->memctl, stack,
      (g->n_states + 1) * sizeof(uint32_t));
    if (stack == NULL) return PCRE2_REDOS_ERROR;
    g->ws_stack = stack;
    g->ws_stack_cap = g->n_states + 1;
    }
  result = redos_malloc(&g->memctl, (rcap + 1) * sizeof(uint32_t));
  if (result == NULL) return PCRE2_REDOS_ERROR;

  for (i = 0; i < *count; i++)
    {
    g->ws_mark[(*set)[i]] = stamp;
    stack[sp++] = (*set)[i];
    }
  while (sp > 0)
    {
    redos_edge *e;
    uint32_t s = stack[--sp];
    uint32_t lo = 0, hi = rcount, k;
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      {
      redos_free_mem(&g->memctl, result);
      return PCRE2_REDOS_LIMIT;
      }
    while (lo < hi)
      {
      uint32_t mid = lo + (hi - lo) / 2;
      if (result[mid] == s) { hi = 0xffffffff; break; }
      if (result[mid] < s) lo = mid + 1; else hi = mid;
      }
    if (hi != 0xffffffff)
      {
      if (rcount == rcap)
        {
        uint32_t ncap = rcap * 2;
        uint32_t *p = redos_realloc(&g->memctl, result,
          ncap * sizeof(uint32_t));
        if (p == NULL) { redos_free_mem(&g->memctl, result); return PCRE2_REDOS_ERROR; }
        result = p;
        rcap = ncap;
        }
      for (k = rcount; k > lo; k--) result[k] = result[k - 1];
      result[lo] = s;
      rcount++;
      }
    for (e = g->heads[s]; e != NULL; e = e->next)
      {
      if (!e->epsilon || g->ws_mark[e->to] == stamp) continue;
      g->ws_mark[e->to] = stamp;
      stack[sp++] = e->to;
      }
    }
  redos_free_mem(&g->memctl, *set);
  *set = result;
  *count = rcount;
  return 0;
}

/* Determinized one-byte transition of a subset, epsilon closed. */

int redos_subset_apply_byte(redos_graph *g, redos_budget *budget,
  const uint32_t *set, uint32_t count, uint8_t b,
  uint32_t **out, uint32_t *out_count)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t *next = NULL;
  uint32_t ncount = 0, ncap = 0;
  uint32_t i;
  int r;

  for (i = 0; i < count; i++)
    {
    redos_edge *e;
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { redos_free_mem(m, next); return PCRE2_REDOS_LIMIT; }
    for (e = g->heads[set[i]]; e != NULL; e = e->next)
      {
      if (e->epsilon) continue;
      if ((e->label[b >> 3] & (1u << (b & 7))) == 0) continue;
      r = redos_set_insert(&next, &ncount, &ncap, m, e->to);
      if (r != 0) { redos_free_mem(m, next); return r; }
      }
    }
  r = redos_closure_set(g, budget, &next, &ncount);
  if (r != 0) { redos_free_mem(m, next); return r; }
  *out = next;
  *out_count = ncount;
  return 0;
}

/* Apply a whole byte string to a subset. */

int redos_subset_apply_string(redos_graph *g, redos_budget *budget,
  const uint32_t *set, uint32_t count,
  const unsigned char *s, uint32_t slen,
  uint32_t **out, uint32_t *out_count)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t *cur;
  uint32_t ccount, ccap;
  uint32_t i;
  int r;

  ccap = count ? count : 4;
  cur = redos_malloc(m, (ccap + 1) * sizeof(uint32_t));
  if (cur == NULL) return PCRE2_REDOS_ERROR;
  memcpy(cur, set, count * sizeof(uint32_t));
  ccount = count;

  for (i = 0; i < slen; i++)
    {
    uint32_t *nxt = NULL;
    uint32_t ncount = 0;
    r = redos_subset_apply_byte(g, budget, cur, ccount, s[i],
      &nxt, &ncount);
    redos_free_mem(m, cur);
    if (r != 0) return r;
    cur = nxt;
    ccount = ncount;
    }
  *out = cur;
  *out_count = ccount;
  return 0;
}

/* --------------------------- public introspection ------------------------- */

int pcre2_redos_code_length(const pcre2_code *code, uint32_t *length_out)
{
  const pcre2_real_code *rc = (const pcre2_real_code *)code;
  redos_budget budget;
  redos_graph *g = NULL;
  int gr;

  if (code == NULL || length_out == NULL) return 0;
  if (rc->magic_number != MAGIC_NUMBER) return 0;
  budget.remaining = UINT64_MAX;
  budget.exhausted = 0;
  gr = redos_graph_build(code, &budget, &g);
  if (gr != 0) return 0;
  *length_out = g->code_len;
  redos_graph_free(g);
  return 1;
}

int pcre2_redos_inspect(const pcre2_code *code, uint32_t offset,
  pcre2_redos_opinfo *out)
{
  const pcre2_real_code *rc = (const pcre2_real_code *)code;
  redos_budget budget;
  redos_graph *g = NULL;
  int idx;
  uint32_t op;
  int gr;

  if (code == NULL || out == NULL) return 0;
  if (rc->magic_number != MAGIC_NUMBER) return 0;
  budget.remaining = UINT64_MAX;
  budget.exhausted = 0;
  gr = redos_graph_build(code, &budget, &g);
  if (gr != 0) return 0;

  idx = redos_state_index(g, offset);
  if (idx < 0) { redos_graph_free(g); return 0; }
  op = g->code[offset];

  memset(out, 0, sizeof(*out));
  out->offset = offset;
  out->length = PRIV(OP_lengths)[op];
  if (out->length == 0)
    {
    /* variable-length instruction: measure to the next instruction or END */
    uint32_t next = g->code_len;
    uint32_t i;
    for (i = 0; i < g->n_states; i++)
      if (g->offsets[i] > offset) { next = g->offsets[i]; break; }
    out->length = next - offset;
    }

  switch (op)
    {
    case OP_CHAR: case OP_NOT: case OP_ANY: case OP_ALLANY:
    case OP_ANYBYTE: case OP_CLASS: case OP_NCLASS: case OP_XCLASS:
    case OP_STAR: case OP_MINSTAR: case OP_PLUS: case OP_MINPLUS:
    case OP_QUERY: case OP_MINQUERY:
    case OP_NOTSTAR: case OP_NOTMINSTAR: case OP_NOTPLUS:
    case OP_NOTMINPLUS: case OP_NOTQUERY: case OP_NOTMINQUERY:
    case OP_TYPESTAR: case OP_TYPEMINSTAR: case OP_TYPEPLUS:
    case OP_TYPEMINPLUS: case OP_TYPEQUERY: case OP_TYPEMINQUERY:
    case OP_CRSTAR: case OP_CRMINSTAR: case OP_CRPLUS:
    case OP_CRMINPLUS: case OP_CRQUERY: case OP_CRMINQUERY:
      out->consuming = 1;
      break;
    default:
      out->consuming = 0;
      break;
    }

  switch (op)
    {
    case OP_ALT: case OP_BRA: case OP_SBRA: case OP_CBRA: case OP_SCBRA:
      /* forward link to the next ALT or the group's KET */
      out->has_link = 1;
      out->link_target = offset + GET(g->code + offset, 1);
      break;
    case OP_KET: case OP_KETRMAX: case OP_KETRMIN:
      /* backward link to the opening bracket */
      out->has_link = 1;
      out->link_target = offset - GET(g->code + offset, 1);
      break;
    default:
      out->has_link = 0;
      break;
    }

  switch (op)
    {
    case OP_STAR: case OP_MINSTAR: case OP_PLUS: case OP_MINPLUS:
    case OP_QUERY: case OP_MINQUERY:
    case OP_NOTSTAR: case OP_NOTMINSTAR: case OP_NOTPLUS:
    case OP_NOTMINPLUS: case OP_NOTQUERY: case OP_NOTMINQUERY:
    case OP_TYPESTAR: case OP_TYPEMINSTAR: case OP_TYPEPLUS:
    case OP_TYPEMINPLUS: case OP_TYPEQUERY: case OP_TYPEMINQUERY:
    case OP_CRSTAR: case OP_CRMINSTAR: case OP_CRPLUS:
    case OP_CRMINPLUS: case OP_CRQUERY: case OP_CRMINQUERY:
    case OP_KETRMAX: case OP_KETRMIN:
      out->repeating = 1;
      break;
    default:
      out->repeating = 0;
      break;
    }

  out->group_repeat = (op == OP_KETRMAX || op == OP_KETRMIN);

  redos_graph_free(g);
  return 1;
}

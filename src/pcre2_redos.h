/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* This module analyzes the byte code of a normally compiled 8-bit PCRE2
pattern (it never re-parses the pattern text and never modifies the compiled
object) and tries to produce a witness certificate for exponential-time
backtracking behaviour.  The analysis is a sound, incomplete static test:
failure to produce a certificate means INCONCLUSIVE, never "safe".

The public API below is the only surface that ordinary consumers need.  The
section guarded by PCRE2_REDOS_INTERNAL is shared by the three implementation
units and is not part of the stable API. */

#ifndef PCRE2_REDOS_H
#define PCRE2_REDOS_H

/* The analysis is defined for the 8 bit library only. */

#ifndef PCRE2_CODE_UNIT_WIDTH
#define PCRE2_CODE_UNIT_WIDTH 8
#endif

#include "pcre2.h"
#include <stddef.h>
#include <stdint.h>

/* Result codes.  Only PCRE2_REDOS_WITNESS yields a certificate. */

#define PCRE2_REDOS_WITNESS      1
#define PCRE2_REDOS_INCONCLUSIVE 0
#define PCRE2_REDOS_UNSUPPORTED (-1)
#define PCRE2_REDOS_LIMIT       (-2)
#define PCRE2_REDOS_ERROR       (-3)

/* Maximum number of bytes in any of the three witness strings. */

#define PCRE2_REDOS_MAX_PART 16u

/* A witness certificate.  The three byte strings are owned by the certificate
(independently allocated) and are NOT NUL terminated: all lengths are explicit
byte counts.  The proof pointer is private to the implementation.  The
certificate remembers the allocator of the compiled object it came from, so it
can be freed after that object has itself been freed. */

typedef struct pcre2_redos_certificate {
  unsigned char *prefix;
  unsigned char *pump;
  unsigned char *suffix;
  size_t         prefix_len;
  size_t         pump_len;
  size_t         suffix_len;
  void          *proof;       /* pcre2_redos_proof *, private */
} pcre2_redos_certificate;

/* Analyze a compiled 8-bit pattern.  On success *out receives a newly
allocated certificate and PCRE2_REDOS_WITNESS is returned.  On every other
result *out (when non-NULL) is set to NULL.  The compiled object is never
modified and remains usable for normal matching. */

int pcre2_redos_find(const pcre2_code *code, uint64_t max_work,
  pcre2_redos_certificate **out);

/* Independently re-check a certificate against a compiled object, re-deriving
every path and the full universal rejection proof from the byte code.
Returns 1 when the certificate holds, 0 otherwise.  Does not call find() and
does not use the matcher to enumerate strings. */

int pcre2_redos_verify(const pcre2_code *code,
  const pcre2_redos_certificate *cert);

/* Free a certificate.  Accepts NULL.  The compiled object need not be alive
any more. */

void pcre2_redos_free(pcre2_redos_certificate *cert);

/* Read-only inspection of the private proof, without exposing its layout.
Copies the ring-entry byte-code offset and the two concrete q->q walks (each
as a sequence of byte-code offsets) into caller supplied arrays.  Every
returned path starts and ends at the ring offset and contains at least one
consuming step.  Returns 1 on success, 0 on a NULL/invalid argument or an
undersized buffer.  Buffer capacity PCRE2_REDOS_MAX_PATH is always sufficient. */

#define PCRE2_REDOS_MAX_PATH 256u

int pcre2_redos_cert_proof(const pcre2_redos_certificate *cert,
  uint32_t *ring_offset,
  uint32_t *path1, uint32_t *path1_len,
  uint32_t *path2, uint32_t *path2_len);

/* Read-only byte-code introspection for external contract tests.  The graph
is rebuilt and validated from the compiled object; opcode categories are
reported as flags so callers never depend on internal enum values.  Returns 1
on success, 0 when the object/offset is invalid or the pattern is
unsupported. */

typedef struct pcre2_redos_opinfo {
  uint32_t offset;        /* instruction offset within the byte code */
  uint32_t length;        /* instruction length in bytes */
  uint32_t consuming;     /* 1 if the instruction consumes one byte */
  uint32_t has_link;      /* 1 if the instruction carries a jump target */
  uint32_t link_target;   /* jump target offset (valid when has_link) */
  uint32_t repeating;     /* 1 if it is a repeat/back-edge instruction */
  uint32_t group_repeat;  /* 1 for an unbounded group repeat KET (back edge) */
} pcre2_redos_opinfo;

int pcre2_redos_inspect(const pcre2_code *code, uint32_t offset,
  pcre2_redos_opinfo *out);

/* Total byte-code length (number of bytes up to and including OP_END). */

int pcre2_redos_code_length(const pcre2_code *code, uint32_t *length_out);

/* ====================== private implementation section ==================== */

#ifdef PCRE2_REDOS_INTERNAL

#include "pcre2_internal.h"

/* Edge labels are uniform byte predicates represented as a 256 bit bitmap:
bit b is set iff the edge consumes byte b.  An epsilon edge consumes nothing
(its predicate is all zero). */

#define REDOS_LABEL_BYTES 32u

typedef struct redos_edge {
  uint32_t from;             /* instruction offset */
  uint32_t to;               /* instruction offset */
  uint32_t id;               /* unique edge identity */
  uint8_t  epsilon;          /* non-zero for an epsilon edge */
  uint8_t  label[REDOS_LABEL_BYTES];
  struct redos_edge *next;   /* per-source linked list */
} redos_edge;

/* A parsed byte-code program rendered as an epsilon NFA.  Nodes are byte
offsets inside the compiled code. */

typedef struct redos_graph {
  pcre2_memctl memctl;        /* copy of the code object's allocator */
  const PCRE2_UCHAR *code;    /* byte code base */
  uint32_t code_len;          /* number of code units, up to and incl OP_END */
  uint32_t start_off;         /* always 0 relative to code_start */
  uint32_t accept_off;        /* offset of OP_END */
  uint32_t n_states;          /* number of instruction offsets */
  uint32_t *offsets;          /* sorted instruction offsets */
  redos_edge **heads;         /* head edge list per instruction ordinal */
  redos_edge *edges;          /* owning array of all edges */
  uint32_t n_edges;
  uint32_t *ws_mark;          /* per-state visitation stamps */
  uint32_t ws_stamp;
  uint32_t *ws_stack;         /* DFS worklist */
  uint32_t ws_stack_cap;
} redos_graph;

/* Shared work budget.  It is accumulated across every phase (graph build,
product states, subset states) and is never reset between phases. */

typedef struct redos_budget {
  uint64_t remaining;
  int      exhausted;
} redos_budget;

/* The private proof stored inside a certificate.  The two pump paths are
sequences of instruction offsets (q = path[0] = path[last]); consuming steps
are identified by the edge identity recorded alongside. */

typedef struct redos_path_step {
  uint32_t state;
  uint32_t edge_id;           /* edge taken from this state, UINT32_MAX for
                                 the final state that takes no edge */
} redos_path_step;

typedef struct redos_proof {
  pcre2_memctl memctl;        /* allocator copy, used by pcre2_redos_free */
  uint32_t q;
  redos_path_step *path1;
  redos_path_step *path2;
  uint32_t path1_len;
  uint32_t path2_len;
} redos_proof;

/* graph module */

int redos_graph_build(const pcre2_code *code, redos_budget *budget,
  redos_graph **out);
void redos_graph_free(redos_graph *g);

/* ordinal of an instruction offset, or -1 */
int redos_state_index(const redos_graph *g, uint32_t off);

/* epsilon closure of one state / of a sorted state set (in place worklist).
The graph carries reusable scratch space, so these take a non-const graph. */
int redos_closure_state(redos_graph *g, redos_budget *budget,
  uint32_t seed, uint32_t **set_out, uint32_t *count_out);
int redos_closure_set(redos_graph *g, redos_budget *budget,
  uint32_t **set, uint32_t *count);

/* determinized byte transition: result is the epsilon-closed set of all
b-edge successors of every state in (*set); returns 0 on success */
int redos_subset_apply_byte(redos_graph *g, redos_budget *budget,
  const uint32_t *set, uint32_t count, uint8_t b,
  uint32_t **out, uint32_t *out_count);

/* apply a whole string to a subset */
int redos_subset_apply_string(redos_graph *g, redos_budget *budget,
  const uint32_t *set, uint32_t count,
  const unsigned char *s, uint32_t slen,
  uint32_t **out, uint32_t *out_count);

/* sorted unique set helpers (allocated through memctl) */
int redos_set_insert(uint32_t **set, uint32_t *count, uint32_t *cap,
  const pcre2_memctl *memctl, uint32_t value);
int redos_set_equal(const uint32_t *a, uint32_t na, const uint32_t *b,
  uint32_t nb);
int redos_set_contains(const uint32_t *set, uint32_t count, uint32_t value);

/* budget accounting; returns PCRE2_REDOS_LIMIT on exhaustion */
int redos_charge(redos_budget *budget, uint64_t amount);

/* allocator wrappers; NULL on failure */
void *redos_malloc(const pcre2_memctl *memctl, size_t size);
void *redos_calloc(const pcre2_memctl *memctl, size_t size);
void *redos_realloc(const pcre2_memctl *memctl, void *ptr, size_t size);
void redos_free_mem(const pcre2_memctl *memctl, void *ptr);
unsigned char *redos_mem_dup(const pcre2_memctl *memctl,
  const unsigned char *src, size_t len);

/* search module */

int redos_search(redos_graph *g, redos_budget *budget,
  pcre2_redos_certificate **out);

/* verify module */

int redos_verify_graph(redos_graph *g, redos_budget *budget,
  const pcre2_redos_certificate *cert);

#endif /* PCRE2_REDOS_INTERNAL */

#endif /* PCRE2_REDOS_H */

/*
 * Verification and copy-loading tests for the validated bcode entry points.
 *
 * Coverage groups:
 *   decode    - accepted compiler products, every-prefix truncation,
 *               overlong varint, jump into string interior, corrupted line
 *               maps and unknown opcodes
 *   flow      - missing branch value, nested ARGS merge conflicts, loop
 *               back-edge stability, break/continue/scope discipline,
 *               validation of never-called function bodies, plus accepted
 *               short-circuit / nested-call / recursive programs and the
 *               controlled for-in rejection
 *   ownership - caller buffers releasable after loading, loading alongside
 *               existing parts, and zero residue after rejection
 *
 * Scope / limitations of this mode (also stated in the public header):
 *   - structural and interpreter-stack guarantees only; this is NOT a sandbox
 *     against FFI, memory-mapping APIs or any other host-visible side effect;
 *   - for-in parts are refused because OP_FOR_IN_NEXT drives a native
 *     property iterator whose provenance cannot be proven from stack shape;
 *   - termination is not proven and runtime type errors stay with mjs_exec;
 *   - corrupted bytes are only ever handed to the validator / validated
 *     loader, never to the raw executor.
 */

#include "src/common/cs_varint.h"
#include "src/mjs_bcode.h"
#include "src/mjs_core.h"
#include "src/mjs_exec.h"
#include "src/mjs_exec_public.h"
#include "src/mjs_object_public.h"
#include "src/mjs_primitive_public.h"
#include "task_support/check.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Like TASK_CHECK but for helpers that return a pointer. */
#define TASK_CHECK_NULL(x)                                                    \
  do {                                                                        \
    if (!task_check(!!(x), #x, __FILE__, __LINE__)) return NULL;             \
  } while (0)

/* ---- compiler-product helpers ------------------------------------------ */

static uint8_t *compile_buf(const char *src, size_t *out_len) {
  struct mjs *m = mjs_create();
  struct mjs_bcode_part *p;
  uint8_t *buf;
  mjs_val_t r;
  TASK_CHECK_NULL(m != NULL);
  if (mjs_exec(m, src, &r) != MJS_OK) {
    mjs_destroy(m);
    return NULL;
  }
  p = mjs_bcode_part_get(m, mjs_bcode_parts_cnt(m) - 1);
  buf = (uint8_t *) malloc(p->data.len);
  TASK_CHECK_NULL(buf != NULL);
  memcpy(buf, p->data.p, p->data.len);
  *out_len = p->data.len;
  mjs_destroy(m);
  return buf;
}

/*
 * Like compile_buf, but the part is kept even when the throwaway compiler VM
 * hits a runtime error (e.g. an unresolved global that the destination VM
 * will define). Parse failures leave no committed part and return NULL.
 */
static uint8_t *compile_part_src(const char *src, size_t *out_len) {
  struct mjs *m = mjs_create();
  struct mjs_bcode_part *p;
  uint8_t *buf;
  mjs_val_t r;
  TASK_CHECK_NULL(m != NULL);
  (void) mjs_exec(m, src, &r);
  if (mjs_bcode_parts_cnt(m) == 0) {
    mjs_destroy(m);
    return NULL;
  }
  p = mjs_bcode_part_get(m, mjs_bcode_parts_cnt(m) - 1);
  buf = (uint8_t *) malloc(p->data.len);
  TASK_CHECK_NULL(buf != NULL);
  memcpy(buf, p->data.p, p->data.len);
  *out_len = p->data.len;
  mjs_destroy(m);
  return buf;
}

static uint32_t hdr_item(const uint8_t *b, int item) {
  uint32_t v;
  memcpy(&v, b + 1 + sizeof(v) * item, sizeof(v));
  return v;
}

static size_t code_start(const uint8_t *b) {
  return 1 + hdr_item(b, MJS_HDR_ITEM_BCODE_OFFSET);
}

static size_t map_start(const uint8_t *b) {
  return 1 + hdr_item(b, MJS_HDR_ITEM_MAP_OFFSET);
}

/*
 * Builds a well-formed part around a caller-supplied code area and a raw map
 * body (a sequence of offset/line varint pairs), so individual bytes can be
 * controlled without going through the compiler.
 */
static uint8_t *make_part(const uint8_t *code, size_t clen,
                          const uint8_t *map_body, size_t map_body_len,
                          size_t *out_len) {
  static const char fname[] = "<t>";
  size_t fn_len = sizeof(fname); /* includes NUL */
  size_t bcode_off = 3 * sizeof(uint32_t) + fn_len;
  size_t map_off = bcode_off + clen;
  size_t ml_len = cs_varint_llen(map_body_len);
  size_t total = bcode_off + clen + ml_len + map_body_len;
  size_t len = total + 1;
  uint8_t *b = (uint8_t *) calloc(1, len);
  uint32_t hdr[MJS_HDR_ITEMS_CNT];
  size_t pos;
  TASK_CHECK_NULL(b != NULL);
  b[0] = OP_BCODE_HEADER;
  hdr[MJS_HDR_ITEM_TOTAL_SIZE] = (uint32_t) total;
  hdr[MJS_HDR_ITEM_BCODE_OFFSET] = (uint32_t) bcode_off;
  hdr[MJS_HDR_ITEM_MAP_OFFSET] = (uint32_t) map_off;
  memcpy(b + 1, hdr, sizeof(hdr));
  memcpy(b + 1 + sizeof(hdr), fname, fn_len);
  memcpy(b + 1 + bcode_off, code, clen);
  pos = 1 + map_off;
  cs_varint_encode(map_body_len, b + pos, ml_len);
  pos += ml_len;
  memcpy(b + pos, map_body, map_body_len);
  *out_len = len;
  return b;
}

/* Replaces the map region of an otherwise valid part, fixing TOTAL_SIZE. */
static uint8_t *replace_map(const uint8_t *b, const uint8_t *map_body,
                            size_t map_body_len, size_t *out_len) {
  size_t ms = map_start(b);
  size_t ml_len = cs_varint_llen(map_body_len);
  size_t len = ms + ml_len + map_body_len;
  uint8_t *nb = (uint8_t *) malloc(len);
  uint32_t total;
  TASK_CHECK_NULL(nb != NULL);
  memcpy(nb, b, ms);
  cs_varint_encode(map_body_len, nb + ms, ml_len);
  memcpy(nb + ms + ml_len, map_body, map_body_len);
  total = (uint32_t)(len - 1);
  memcpy(nb + 1 + sizeof(uint32_t) * MJS_HDR_ITEM_TOTAL_SIZE, &total,
         sizeof(total));
  *out_len = len;
  return nb;
}

/* Locates OP_PUSH_FUNC in a valid compiler part and reports its entry. */
static int find_pushfunc_entry(const uint8_t *b, size_t len,
                               size_t *out_entry) {
  size_t cs = code_start(b), ms = map_start(b), i = cs;
  while (i < ms) {
    size_t start = i;
    uint8_t op = b[i++];
    int llen;
    uint64_t n = 0, n2 = 0;
    switch (op) {
      case OP_JMP:
      case OP_JMP_NEUTRAL_TRUE:
      case OP_JMP_NEUTRAL_FALSE:
      case OP_JMP_FALSE:
      case OP_PUSH_STR:
      case OP_PUSH_INT:
      case OP_PUSH_DBL:
      case OP_PUSH_FUNC:
        n = cs_varint_decode_unsafe(&b[i], &llen);
        i += (size_t) llen;
        if (op == OP_PUSH_STR || op == OP_PUSH_DBL) i += (size_t) n;
        if (op == OP_PUSH_FUNC) {
          *out_entry = start - (size_t) n;
          return 1;
        }
        break;
      case OP_SET_ARG:
        n = cs_varint_decode_unsafe(&b[i], &llen);
        i += (size_t) llen;
        n2 = cs_varint_decode_unsafe(&b[i], &llen);
        i += (size_t) llen;
        i += (size_t) n2;
        break;
      case OP_LOOP:
        n = cs_varint_decode_unsafe(&b[i], &llen);
        i += (size_t) llen;
        n2 = cs_varint_decode_unsafe(&b[i], &llen);
        i += (size_t) llen;
        break;
      case OP_EXPR:
        i++;
        break;
      default:
        break;
    }
  }
  (void) len;
  return 0;
}

static int expect_reject(const uint8_t *b, size_t len, size_t want_bad) {
  size_t bad = 0;
  mjs_err_t e = mjs_validate_bcode(b, len, &bad);
  TASK_CHECK(e != MJS_OK);
  TASK_CHECK(bad == want_bad);
  return 0;
}

/* ---- decode group ------------------------------------------------------- */

static int decode_accept_products(void) {
  static const char *srcs[] = {
      "6*7;",
      "let f=function(x){return x*2;}; f(21);",
      "let o={a:1,b:2}; o.a+o.b;",
      "let a=[1,2,3]; let t=0; for(let i=0;i<3;i++){t+=a[i];} t;",
      "1.5 + 2.25;",
      "let n=-5; -n + 2;",
      NULL};
  size_t i;
  for (i = 0; srcs[i] != NULL; i++) {
    size_t len, bad = 1;
    uint8_t *b = compile_buf(srcs[i], &len);
    struct mjs *m = mjs_create();
    mjs_val_t r;
    TASK_CHECK(b != NULL);
    TASK_CHECK(mjs_validate_bcode(b, len, &bad) == MJS_OK);
    TASK_CHECK(bad == SIZE_MAX);
    TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
    free(b);
    mjs_destroy(m);
  }
  return 0;
}

static int decode_three_plain_fors(void) {
  /* The exact three programs from task_support/map_baseline.c. */
  static const char *srcs[] = {
      "let sum=0;for(let i=0;i<3;i++){sum+=i;}sum;",
      "let sum=0;\nfor (\nlet i=0;\ni<(1+1+1);\ni++\n) {sum+=i;}\nsum;\n",
      "let sum=0;\nfor (\nlet i=0;\ni < (1+\n1+\n1);\ni++\n) {sum+=i;}\nsum;\n",
      NULL};
  size_t i;
  for (i = 0; i < 3; i++) {
    size_t len;
    uint8_t *b = compile_buf(srcs[i], &len);
    struct mjs *m = mjs_create();
    mjs_val_t r;
    TASK_CHECK(b != NULL);
    TASK_CHECK(mjs_validate_bcode(b, len, NULL) == MJS_OK);
    TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
    TASK_CHECK(mjs_get_double(m, r) == 3.0);
    free(b);
    mjs_destroy(m);
  }
  return 0;
}

static int decode_every_truncation(void) {
  size_t len, at, bad;
  uint8_t *b = compile_buf("let f=function(x){return x+1;}; f(9)+100;", &len);
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(NULL, 0, &bad) != MJS_OK && bad == 0);
  TASK_CHECK(mjs_validate_bcode(b, 0, &bad) != MJS_OK && bad == 0);
  for (at = 1; at < len; at++) {
    bad = 999;
    TASK_CHECK(mjs_validate_bcode(b, at, &bad) != MJS_OK);
    TASK_CHECK(bad != SIZE_MAX);
  }
  free(b);
  return 0;
}

static int decode_overlong_varint(void) {
  /* PUSH_INT followed by a 10-byte overlong encoding (10th byte > bit 63). */
  uint8_t code[] = {OP_PUSH_INT, 0x80, 0x80, 0x80, 0x80, 0x80,
                    0x80,         0x80, 0x80, 0x80, 0x02, OP_EXIT};
  uint8_t map[] = {0x00, 0x01}; /* offset 0, line 1 */
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b));
  free(b);
  return 0;
}

static int decode_jump_into_string(void) {
  /* JMP targets the interior of the following PUSH_STR payload. */
  uint8_t code[] = {OP_JMP, 2, OP_PUSH_STR, 3, 'a', 'b', 'c', OP_EXIT};
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b)); /* edge emitted by the JMP opcode */
  free(b);
  return 0;
}

static int decode_bad_maps(void) {
  size_t good_len, len;
  uint8_t *good = compile_buf("let sum=0; for(let i=0;i<3;i++){sum+=i;} sum;",
                              &good_len);
  size_t map_data = map_start(good) + cs_varint_llen(0) +
                    0; /* recomputed per case below */
  uint8_t *bad_part;

  /* 1. truncated offset/line pair: line varint never terminates. */
  {
    uint8_t body[] = {0x00, 0x00, 0x80};
    size_t ml = cs_varint_llen(sizeof(body));
    size_t data_off;
    bad_part = replace_map(good, body, sizeof(body), &len);
    data_off = map_start(bad_part) + ml;
    expect_reject(bad_part, len, data_off);
    free(bad_part);
  }

  /* 2. offset outside the code area. */
  {
    uint32_t code_sz = (uint32_t)(map_start(good) - code_start(good));
    uint8_t body[16];
    size_t n = 0;
    n += cs_varint_encode((uint64_t) code_sz, body + n, sizeof(body) - n);
    n += cs_varint_encode(1, body + n, sizeof(body) - n);
    bad_part = replace_map(good, body, n, &len);
    expect_reject(bad_part, len, map_start(bad_part) +
                                    cs_varint_llen(n));
    free(bad_part);
  }

  /* 3. illegal (zero) line number, localized to the second pair. */
  {
    /* pair 0: (0,1) valid; pair 1: (0,0) illegal line */
    uint8_t body[] = {0x00, 0x01, 0x00, 0x00};
    size_t ml = cs_varint_llen(sizeof(body));
    size_t data_off;
    bad_part = replace_map(good, body, sizeof(body), &len);
    data_off = map_start(bad_part) + ml;
    expect_reject(bad_part, len, data_off + 2);
    free(bad_part);
  }

  /* A reordered-but-in-range map stays legal: production order is kept. */
  {
    uint8_t body[] = {0x02, 0x02, 0x01, 0x01}; /* offsets 2 then 1 */
    size_t bad = 1;
    bad_part = replace_map(good, body, sizeof(body), &len);
    TASK_CHECK(mjs_validate_bcode(bad_part, len, &bad) == MJS_OK);
    TASK_CHECK(bad == SIZE_MAX);
    free(bad_part);
  }

  (void) map_data;
  free(good);
  return 0;
}

static int decode_unknown_opcode(void) {
  size_t len, bad;
  uint8_t *b = compile_buf("1;", &len);
  size_t cs = code_start(b);
  b[cs] = 200; /* opcode value never assigned in enum mjs_opcode */
  TASK_CHECK(mjs_validate_bcode(b, len, &bad) != MJS_OK);
  TASK_CHECK(bad == cs);
  free(b);
  return 0;
}

static int decode_header_corruption(void) {
  size_t len, bad;
  uint8_t *b = compile_buf("1;", &len);
  uint8_t *copy;

  /* wrong leading byte and a too-short header both localize to offset 0 */
  copy = (uint8_t *) malloc(len);
  TASK_CHECK(copy != NULL);
  memcpy(copy, b, len);
  copy[0] = 0;
  TASK_CHECK(mjs_validate_bcode(copy, len, &bad) != MJS_OK && bad == 0);
  TASK_CHECK(mjs_validate_bcode(copy, 4, &bad) != MJS_OK && bad == 0);
  free(copy);

  /* TOTAL_SIZE no longer matches len - 1: bad field starts at offset 1 */
  copy = (uint8_t *) malloc(len);
  TASK_CHECK(copy != NULL);
  memcpy(copy, b, len);
  {
    uint32_t wrong = hdr_item(copy, MJS_HDR_ITEM_TOTAL_SIZE) + 1;
    memcpy(copy + 1, &wrong, sizeof(wrong));
  }
  TASK_CHECK(mjs_validate_bcode(copy, len, &bad) != MJS_OK && bad == 1);
  free(copy);
  free(b);
  return 0;
}

static int decode_jump_into_operand(void) {
  /* JMP rel=1 lands on the operand byte of the following PUSH_INT. */
  uint8_t code[] = {OP_JMP, 1, OP_PUSH_INT, 0x00, OP_EXIT};
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b));
  free(b);
  return 0;
}

/* ---- flow group --------------------------------------------------------- */

static int flow_branch_missing_value(void) {
  /* JMP_FALSE with an empty data stack. */
  uint8_t code[] = {OP_JMP_FALSE, 0, OP_EXIT};
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b));
  free(b);
  return 0;
}

static int flow_args_merge_conflict(void) {
  /*
   * PUSH_UNDEF; JMP_FALSE L1; ARGS; JMP L2; L1: PUSH_UNDEF; L2: EXIT
   * The two edges reaching L2 carry different ARGS counts and stack heights.
   */
  uint8_t code[] = {OP_PUSH_UNDEF, OP_JMP_FALSE, 3,        OP_ARGS,
                    OP_JMP,        1,           OP_PUSH_UNDEF, OP_EXIT};
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b) + 7 /* L2 */);
  free(b);
  return 0;
}

static int flow_loop_backedge_unstable(void) {
  /*
   * LOOP(brk->EXIT, cont->T); T: PUSH_UNDEF; CONTINUE; EXIT
   * Every lap grows the data stack, so the back edge cannot merge.
   */
  uint8_t code[] = {OP_LOOP, 3, 0, OP_PUSH_UNDEF, OP_CONTINUE, OP_EXIT};
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
  expect_reject(b, len, code_start(b) + 3 /* T */);
  free(b);
  return 0;
}

static int flow_break_continue_scope(void) {
  /* BREAK / CONTINUE outside any LOOP, and DEL_SCOPE into the base scope. */
  uint8_t map[] = {0x00, 0x01};
  size_t len;
  {
    uint8_t code[] = {OP_BREAK, OP_EXIT};
    uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
    expect_reject(b, len, code_start(b));
    free(b);
  }
  {
    uint8_t code[] = {OP_CONTINUE, OP_EXIT};
    uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
    expect_reject(b, len, code_start(b));
    free(b);
  }
  {
    uint8_t code[] = {OP_DEL_SCOPE, OP_EXIT};
    uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
    expect_reject(b, len, code_start(b));
    free(b);
  }
  {
    uint8_t code[] = {OP_RETURN, OP_EXIT};
    uint8_t *b = make_part(code, sizeof(code), map, sizeof(map), &len);
    expect_reject(b, len, code_start(b));
    free(b);
  }
  return 0;
}

static int flow_uncalled_function_body(void) {
  /*
   * Corrupt the never-called nested function body itself; its root is still
   * analyzed and the part must be rejected at the patched instruction.
   */
  size_t len, entry, bad;
  uint8_t *b = compile_buf("let f=function(){return 1;}; 0;", &len);
  TASK_CHECK(find_pushfunc_entry(b, len, &entry));
  b[entry] = OP_BREAK; /* function starts with NEW_SCOPE; BREAK has no LOOP */
  TASK_CHECK(mjs_validate_bcode(b, len, &bad) != MJS_OK);
  TASK_CHECK(bad == entry);
  free(b);
  return 0;
}

static int flow_valid_short_circuit(void) {
  size_t len;
  uint8_t *b = compile_buf("(1 && 0) || 7;", &len);
  struct mjs *m = mjs_create();
  mjs_val_t r;
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(b, len, NULL) == MJS_OK);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 7.0);
  free(b);
  mjs_destroy(m);
  return 0;
}

static int flow_valid_nested_calls(void) {
  size_t len;
  uint8_t *b =
      compile_buf("let g=function(x){return x+1;}; let f=function(x){return "
                  "g(x)*2;}; f(20);",
                  &len);
  struct mjs *m = mjs_create();
  mjs_val_t r;
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(b, len, NULL) == MJS_OK);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 42.0);
  free(b);
  mjs_destroy(m);
  return 0;
}

static int flow_valid_recursion(void) {
  size_t len;
  uint8_t *b = compile_buf(
      "let fact=function(n){if(n<=1){return 1;}return n*fact(n-1);}; "
      "fact(6);",
      &len);
  struct mjs *m = mjs_create();
  mjs_val_t r;
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(b, len, NULL) == MJS_OK);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 720.0);
  free(b);
  mjs_destroy(m);
  return 0;
}

static int flow_valid_loop_discipline(void) {
  /* break/continue scope restoration and stable back edges, with values. */
  size_t len;
  uint8_t *b = compile_buf(
      "let s=0; for(let i=0;i<7;i++){if(i===3)continue; if(i===5)break; "
      "s+=i;} s;",
      &len);
  struct mjs *m = mjs_create();
  mjs_val_t r;
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(b, len, NULL) == MJS_OK);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 7.0); /* 0+1+2+4 (3 skipped, 5 breaks) */
  free(b);
  mjs_destroy(m);
  return 0;
}

static int flow_for_in_rejected(void) {
  size_t len, bad;
  uint8_t *b =
      compile_buf("let o={a:1,b:2}; let s=0; for(let k in o){s++;} s;", &len);
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_validate_bcode(b, len, &bad) != MJS_OK);
  TASK_CHECK(bad != SIZE_MAX);
  /* The raw executor still accepts for-in; only the new entry refuses it. */
  free(b);
  return 0;
}

/* ---- ownership group ---------------------------------------------------- */

static int own_free_then_recall(void) {
  size_t len;
  uint8_t *b = compile_buf("let f=function(x){return x+10;}; f(32);", &len);
  struct mjs *m = mjs_create();
  mjs_val_t r, r2;
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 42.0);
  free(b); /* the owned VM copy must keep working regardless */
  TASK_CHECK(mjs_exec(m, "f(10);", &r2) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r2) == 20.0);
  mjs_destroy(m);
  return 0;
}

static int own_load_after_existing_parts(void) {
  struct mjs *m = mjs_create();
  size_t len;
  uint8_t *b;
  mjs_val_t r;
  int parts_before;
  TASK_CHECK(mjs_exec(m, "let base=function(x){return x*2;};", &r) == MJS_OK);
  parts_before = mjs_bcode_parts_cnt(m);
  b = compile_part_src("base(21);", &len);
  TASK_CHECK(b != NULL);
  TASK_CHECK(mjs_exec_bcode(m, b, len, &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 42.0);
  free(b);
  TASK_CHECK(mjs_bcode_parts_cnt(m) == parts_before + 1);
  TASK_CHECK(mjs_exec(m, "base(5);", &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 10.0);
  mjs_destroy(m);
  return 0;
}

static int own_rejection_leaves_no_residue(void) {
  struct mjs *m = mjs_create();
  size_t len, bad;
  uint8_t *corrupt;
  mjs_val_t r = MJS_UNDEFINED;
  int parts_before;
  size_t bcode_before, stack_len, call_len, arg_len, scope_len, loop_len;
  mjs_val_t global;
  TASK_CHECK(
      mjs_exec(m, "let keep=7; let kf=function(){return 5;};", &r) == MJS_OK);
  parts_before = mjs_bcode_parts_cnt(m);
  bcode_before = m->bcode_len;
  stack_len = m->stack.len;
  call_len = m->call_stack.len;
  arg_len = m->arg_stack.len;
  scope_len = m->scopes.len;
  loop_len = m->loop_addresses.len;

  corrupt = compile_buf("1;", &len);
  corrupt[code_start(corrupt)] = 200; /* unknown opcode */
  TASK_CHECK(mjs_exec_bcode(m, corrupt, len, &r) != MJS_OK);
  TASK_CHECK(r == MJS_UNDEFINED);
  free(corrupt);

  TASK_CHECK(mjs_bcode_parts_cnt(m) == parts_before);
  TASK_CHECK(m->bcode_len == bcode_before);
  TASK_CHECK(m->stack.len == stack_len);
  TASK_CHECK(m->call_stack.len == call_len);
  TASK_CHECK(m->arg_stack.len == arg_len);
  TASK_CHECK(m->scopes.len == scope_len);
  TASK_CHECK(m->loop_addresses.len == loop_len);

  global = mjs_get_global(m);
  TASK_CHECK(mjs_get_double(m, mjs_get(m, global, "keep", 4)) == 7.0);
  TASK_CHECK(mjs_exec(m, "kf();", &r) == MJS_OK);
  TASK_CHECK(mjs_get_double(m, r) == 5.0);
  mjs_destroy(m);
  (void) bad;
  return 0;
}

/* ---- registry ----------------------------------------------------------- */

const struct task_case task_cases[] = {
    {"decode", "accept_products", decode_accept_products},
    {"decode", "three_plain_fors", decode_three_plain_fors},
    {"decode", "every_truncation", decode_every_truncation},
    {"decode", "overlong_varint", decode_overlong_varint},
    {"decode", "jump_into_string", decode_jump_into_string},
    {"decode", "bad_maps", decode_bad_maps},
    {"decode", "unknown_opcode", decode_unknown_opcode},
    {"decode", "header_corruption", decode_header_corruption},
    {"decode", "jump_into_operand", decode_jump_into_operand},

    {"flow", "branch_missing_value", flow_branch_missing_value},
    {"flow", "args_merge_conflict", flow_args_merge_conflict},
    {"flow", "loop_backedge_unstable", flow_loop_backedge_unstable},
    {"flow", "break_continue_scope", flow_break_continue_scope},
    {"flow", "uncalled_function_body", flow_uncalled_function_body},
    {"flow", "valid_short_circuit", flow_valid_short_circuit},
    {"flow", "valid_nested_calls", flow_valid_nested_calls},
    {"flow", "valid_recursion", flow_valid_recursion},
    {"flow", "valid_loop_discipline", flow_valid_loop_discipline},
    {"flow", "for_in_rejected", flow_for_in_rejected},

    {"ownership", "free_then_recall", own_free_then_recall},
    {"ownership", "load_after_existing_parts", own_load_after_existing_parts},
    {"ownership", "rejection_leaves_no_residue", own_rejection_leaves_no_residue},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

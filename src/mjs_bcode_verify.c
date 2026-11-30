/*
 * Copyright (c) 2017 Cesanta Software Limited
 * All rights reserved
 *
 * Structural verification and copy-loading of serialized mJS bcode parts.
 *
 * The verifier proves two things about a part:
 *
 *  1. Its bytes are a well-formed compiler product: the header, file name,
 *     code area and line map are complete, every variable-length operand is
 *     fully present, and every numeric, jump and function-reference operand
 *     is in range.
 *  2. Its control flow respects the interpreter's stack discipline: merges
 *     carry identical data-stack heights, argument markers, scope depths and
 *     loop records; call regions are folded at OP_ARGS/OP_CALL; break,
 *     continue and return stay inside their saved scopes and functions.
 *
 * It deliberately does NOT provide sandboxing: FFI, memory-mapped APIs and
 * any other host-visible side effect reachable from the code are out of
 * scope here.
 */

#include "common/cs_varint.h"

#include "mjs_bcode.h"
#include "mjs_core.h"
#include "mjs_exec.h"
#include "mjs_internal.h"
#include "mjs_primitive_public.h"
#include "mjs_tok.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define V_MAX_PART 1048576u       /* 1 MiB part size limit */
#define V_MAX_INSNS 65536u        /* code instructions per part */
#define V_MAX_NESTING 256u        /* simultaneous nested ARGS / LOOP */
#define V_MAX_STACK 65536u        /* relative data stack height */
#define V_MAX_SCOPES 256u         /* relative scope depth */

#define V_SLOT_UNVISITED 0
#define V_SLOT_VISITED 1
#define V_NO_MARKER (-1)

/*
 * Decoded instruction plus the abstract state carried by its (unique)
 * accepted incoming edge.
 *
 * Marker stacks (OP_ARGS / OP_LOOP) are represented by the ordinal of the
 * innermost defining instruction: a marker's predecessor chain is fixed by
 * its definition site, so two marker stacks are equal exactly when their top
 * ordinals are equal. No per-edge allocation is needed.
 */
struct v_insn {
  size_t off;            /* absolute offset of the opcode byte */
  size_t next;           /* absolute offset of the following instruction */
  uint8_t op;
  uint8_t extra;         /* OP_EXPR sub-opcode */
  uint64_t a, b;         /* decoded varint operands */
  size_t ta, tb;         /* absolute jump / loop targets */
  size_t func_entry;     /* absolute PUSH_FUNC entry */
  int root;              /* root id this insn belongs to, -1 = unreachable */

  uint8_t slot;
  int32_t sp;            /* relative data stack height */
  int32_t args;          /* active OP_ARGS marker count */
  int32_t loops;         /* active OP_LOOP record count */
  int32_t scope;         /* relative scope depth */
  int32_t arg_top;       /* ordinal of innermost OP_ARGS, V_NO_MARKER */
  int32_t loop_top;      /* ordinal of innermost OP_LOOP, V_NO_MARKER */
};

struct v_ctx {
  const uint8_t *p;
  size_t len;
  size_t bad;

  size_t hdr_size;
  size_t fname_off;
  size_t fname_len;      /* including the terminating NUL */
  size_t code_off;
  size_t map_off;
  size_t map_data_off;
  size_t map_end;
  size_t total;

  struct v_insn *insn;
  size_t ninsn;
  uint8_t *is_entry;     /* function-root entry ordinals */
  int *worklist;
  size_t worklist_cnt;
};

static void v_fail(struct v_ctx *c, size_t off) {
  c->bad = off;
}

/*
 * Bounded varint decode: never reads past `end`, rejects unterminated and
 * overlong encodings. The caller reports the owning opcode on failure so
 * operand truncation is attributed correctly.
 */
static int v_varint(struct v_ctx *c, size_t pos, size_t end, uint64_t *out,
                    size_t *consumed) {
  size_t i = 0, shift = 0;
  uint64_t n = 0;
  if (pos >= end) return 0;
  do {
    if (pos + i >= end) return 0;
    /* at most 10 bytes; the 10th may only carry bit 63 (negative int64) */
    if (i == (8 * sizeof(uint64_t) / 7 + 1)) return 0;
    if (i == 9 && (c->p[pos + i] & 0x7f) > 1) return 0;
    n |= ((uint64_t)(c->p[pos + i] & 0x7f)) << shift;
    i++;
    shift += 7;
  } while (shift < sizeof(uint64_t) * 8 && (c->p[pos + i - 1] & 0x80));
  *out = n;
  *consumed = i;
  return 1;
}

static int v_add_check(size_t base, uint64_t delta, size_t limit,
                       size_t *out) {
  if (delta > (uint64_t) limit || base > limit - (size_t) delta) return 0;
  *out = base + (size_t) delta;
  return 1;
}

/*
 * Numeric text accepted by the production compiler: the tokenizer only opens
 * a number on a digit (signs and the dot are separate tokens), strtod() must
 * consume the whole text, and the result has to be finite.
 */
static int v_number_text(const char *s, size_t n) {
  char buf[64];
  char *end = NULL;
  double d;
  if (n == 0 || n >= sizeof(buf)) return 0;
  if (!mjs_is_digit((unsigned char) s[0])) return 0;
  memcpy(buf, s, n);
  buf[n] = '\0';
  d = strtod(buf, &end);
  if (end != buf + n) return 0;
  if (!(d == d) || d == (double) INFINITY || d == -(double) INFINITY) {
    return 0;
  }
  return 1;
}

static int v_check_header(struct v_ctx *c) {
  uint32_t hdr[MJS_HDR_ITEMS_CNT];
  size_t i;

  if (c->len == 0 || c->p[0] != OP_BCODE_HEADER) {
    v_fail(c, 0);
    return 0;
  }
  c->hdr_size = 1 + sizeof(hdr);
  if (c->len < c->hdr_size) {
    v_fail(c, 0);
    return 0;
  }
  memcpy(hdr, c->p + 1, sizeof(hdr));
  c->total = hdr[MJS_HDR_ITEM_TOTAL_SIZE];

  /*
   * Header items are offsets relative to the byte right after the header
   * opcode; the part itself is one byte longer than TOTAL_SIZE.
   */
  if (c->total == 0 || (uint64_t) c->total + 1 != c->len ||
      c->total > V_MAX_PART ||
      hdr[MJS_HDR_ITEM_BCODE_OFFSET] <= sizeof(hdr) ||
      hdr[MJS_HDR_ITEM_BCODE_OFFSET] >= c->total ||
      hdr[MJS_HDR_ITEM_MAP_OFFSET] < hdr[MJS_HDR_ITEM_BCODE_OFFSET] ||
      hdr[MJS_HDR_ITEM_MAP_OFFSET] >= c->total) {
    v_fail(c, 1);
    return 0;
  }

  c->fname_off = c->hdr_size;
  c->fname_len = hdr[MJS_HDR_ITEM_BCODE_OFFSET] - sizeof(hdr);
  if (c->fname_len == 0) {
    v_fail(c, c->fname_off);
    return 0;
  }
  for (i = 0; i < c->fname_len; i++) {
    if (c->p[c->fname_off + i] == '\0' && i != c->fname_len - 1) {
      v_fail(c, c->fname_off + i);
      return 0;
    }
  }
  if (c->p[c->fname_off + c->fname_len - 1] != '\0') {
    v_fail(c, c->fname_off + c->fname_len - 1);
    return 0;
  }

  c->code_off = 1 + (size_t) hdr[MJS_HDR_ITEM_BCODE_OFFSET];
  c->map_off = 1 + (size_t) hdr[MJS_HDR_ITEM_MAP_OFFSET];
  return 1;
}

static int v_check_map(struct v_ctx *c) {
  uint64_t map_len, pair_off, line;
  size_t pos, n;

  if (!v_varint(c, c->map_off, c->len, &map_len, &n)) {
    v_fail(c, c->map_off);
    return 0;
  }
  if (map_len > V_MAX_PART) {
    v_fail(c, c->map_off);
    return 0;
  }
  c->map_data_off = c->map_off + n;
  if (!v_add_check(c->map_data_off, (size_t) map_len, c->len, &c->map_end) ||
      c->map_end != c->len || c->map_data_off < c->code_off) {
    v_fail(c, c->map_off);
    return 0;
  }

  pos = c->map_data_off;
  while (pos < c->map_end) {
    size_t pair_start = pos;
    if (!v_varint(c, pos, c->map_end, &pair_off, &n)) {
      v_fail(c, pair_start);
      return 0;
    }
    pos += n;
    if (!v_varint(c, pos, c->map_end, &line, &n)) {
      v_fail(c, pair_start);
      return 0;
    }
    pos += n;
    /*
     * Record order is preserved exactly as the compiler emitted it: equal or
     * decreasing offsets are legal, but every offset must name a byte of the
     * code area and line numbers must be positive.
     */
    if (pair_off >= (uint64_t)(c->map_off - c->code_off) || line == 0) {
      v_fail(c, pair_start);
      return 0;
    }
  }
  return 1;
}

/* Allocates the instruction table and decodes the whole code area. */
static int v_decode_code(struct v_ctx *c) {
  size_t pos = c->code_off, cap = 64, cnt = 0;
  struct v_insn *tab = NULL;

  tab = (struct v_insn *) calloc(cap, sizeof(*tab));
  if (tab == NULL) {
    c->bad = SIZE_MAX;
    return 0;
  }

  while (pos < c->map_off) {
    struct v_insn in;
    size_t start = pos;
    size_t llen;

    memset(&in, 0, sizeof(in));
    in.off = start;
    in.root = -1;
    in.arg_top = V_NO_MARKER;
    in.loop_top = V_NO_MARKER;
    if (cnt >= V_MAX_INSNS) {
      v_fail(c, start);
      free(tab);
      return 0;
    }
    if (cnt == cap) {
      struct v_insn *nt;
      cap *= 2;
      nt = (struct v_insn *) realloc(tab, cap * sizeof(*tab));
      if (nt == NULL) {
        free(tab);
        c->bad = SIZE_MAX;
        return 0;
      }
      tab = nt;
    }

    in.op = c->p[pos++];
    switch (in.op) {
      case OP_NOP:
      case OP_DROP:
      case OP_DUP:
      case OP_SWAP:
      case OP_FIND_SCOPE:
      case OP_PUSH_SCOPE:
      case OP_PUSH_TRUE:
      case OP_PUSH_FALSE:
      case OP_PUSH_NULL:
      case OP_PUSH_UNDEF:
      case OP_PUSH_OBJ:
      case OP_PUSH_ARRAY:
      case OP_PUSH_THIS:
      case OP_GET:
      case OP_CREATE:
      case OP_APPEND:
      case OP_NEW_SCOPE:
      case OP_DEL_SCOPE:
      case OP_CALL:
      case OP_RETURN:
      case OP_BREAK:
      case OP_CONTINUE:
      case OP_SETRETVAL:
      case OP_EXIT:
      case OP_ARGS:
        break;

      case OP_JMP_TRUE:       /* enum exists, the executor never implements it */
      case OP_FOR_IN_NEXT:    /* native iterator pointer, no provenance proof */
        v_fail(c, start);
        free(tab);
        return 0;

      case OP_BCODE_HEADER:
        v_fail(c, start);
        free(tab);
        return 0;

      case OP_JMP:
      case OP_JMP_NEUTRAL_TRUE:
      case OP_JMP_NEUTRAL_FALSE:
      case OP_JMP_FALSE:
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        /* executor lands on start + 1 + llen + n */
        if (!v_add_check(start, (uint64_t) 1 + llen + in.a, c->map_off,
                         &in.ta)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        break;

      case OP_PUSH_STR:
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        if (in.a > (uint64_t)(c->map_off - pos)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += (size_t) in.a;
        break;

      case OP_PUSH_INT:
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        break;

      case OP_PUSH_DBL:
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        if (in.a > (uint64_t)(c->map_off - pos) ||
            !v_number_text((const char *) c->p + pos, (size_t) in.a)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += (size_t) in.a;
        break;

      case OP_PUSH_FUNC:
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        /*
         * The executor builds mjs_mk_function(i - n) and subtracts one more
         * for the fetch, so the real entry is i - n; the reference point is
         * never the PUSH_FUNC itself.
         */
        if (in.a > (uint64_t) start) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        in.func_entry = start - (size_t) in.a;
        if (in.func_entry < c->code_off) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        break;

      case OP_SET_ARG: {
        size_t l2;
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        if (!v_varint(c, pos, c->map_off, &in.b, &l2)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += l2;
        if (in.b > (uint64_t)(c->map_off - pos)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += (size_t) in.b;
        break;
      }

      case OP_EXPR:
        if (pos >= c->map_off) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        in.extra = c->p[pos++];
        switch (in.extra) {
          case TOK_DOT:
          case TOK_MINUS:
          case TOK_PLUS:
          case TOK_MUL:
          case TOK_DIV:
          case TOK_REM:
          case TOK_XOR:
          case TOK_AND:
          case TOK_OR:
          case TOK_LSHIFT:
          case TOK_RSHIFT:
          case TOK_URSHIFT:
          case TOK_UNARY_MINUS:
          case TOK_UNARY_PLUS:
          case TOK_NOT:
          case TOK_TILDA:
          case TOK_EQ:
          case TOK_NE:
          case TOK_EQ_EQ:
          case TOK_NE_NE:
          case TOK_LT:
          case TOK_GT:
          case TOK_LE:
          case TOK_GE:
          case TOK_ASSIGN:
          case TOK_POSTFIX_PLUS:
          case TOK_POSTFIX_MINUS:
          case TOK_MINUS_MINUS:
          case TOK_PLUS_PLUS:
          case TOK_KEYWORD_TYPEOF:
          case TOK_MINUS_ASSIGN:
          case TOK_PLUS_ASSIGN:
          case TOK_MUL_ASSIGN:
          case TOK_DIV_ASSIGN:
          case TOK_REM_ASSIGN:
          case TOK_XOR_ASSIGN:
          case TOK_AND_ASSIGN:
          case TOK_OR_ASSIGN:
          case TOK_LSHIFT_ASSIGN:
          case TOK_RSHIFT_ASSIGN:
          case TOK_URSHIFT_ASSIGN:
          case TOK_COMMA:
            break;
          default:
            v_fail(c, start);
            free(tab);
            return 0;
        }
        break;

      case OP_LOOP: {
        size_t l2;
        if (!v_varint(c, pos, c->map_off, &in.a, &llen)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += llen;
        if (!v_varint(c, pos, c->map_off, &in.b, &l2)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        pos += l2;
        /* break = i + 1 + l1 + a, continue = i + 1 + l1 + l2 + b */
        if (!v_add_check(start, (uint64_t) 1 + llen + in.a, c->map_off,
                         &in.ta) ||
            !v_add_check(start, (uint64_t) 1 + llen + l2 + in.b, c->map_off,
                         &in.tb)) {
          v_fail(c, start);
          free(tab);
          return 0;
        }
        break;
      }

      default:
        /* unknown opcode: reject, never interpret it as a NOP */
        v_fail(c, start);
        free(tab);
        return 0;
    }

    in.next = pos;
    tab[cnt++] = in;
  }

  if (pos != c->map_off || cnt == 0 || tab[cnt - 1].op != OP_EXIT) {
    v_fail(c, c->len ? c->len - 1 : 0);
    free(tab);
    return 0;
  }

  c->insn = tab;
  c->ninsn = cnt;
  return 1;
}

static int v_find_insn(struct v_ctx *c, size_t off) {
  size_t lo = 0, hi = c->ninsn;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (c->insn[mid].off < off) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo < c->ninsn && c->insn[lo].off == off) return (int) lo;
  return -1;
}

static int v_collect_roots(struct v_ctx *c, int *roots, size_t *nroots) {
  size_t i, k = 0;
  int idx;

  roots[k++] = 0;
  for (i = 0; i < c->ninsn; i++) {
    size_t j;
    int seen = 0;
    if (c->insn[i].op != OP_PUSH_FUNC) continue;
    idx = v_find_insn(c, c->insn[i].func_entry);
    if (idx <= 0) {
      v_fail(c, c->insn[i].off);
      return 0;
    }
    c->is_entry[idx] = 1;
    for (j = 0; j < k; j++) {
      if (roots[j] == idx) {
        seen = 1;
        break;
      }
    }
    if (!seen) roots[k++] = idx;
  }
  *nroots = k;
  return 1;
}

/*
 * Registers an outgoing edge. A second arrival with anything but the exact
 * same abstract state is a merge conflict. Function roots can only be
 * entered through OP_PUSH_FUNC/OP_CALL, never through an ordinary edge.
 */
static int v_push_edge(struct v_ctx *c, int src_idx, int idx,
                       const struct v_insn *s) {
  struct v_insn *t;

  if (idx < 0 || idx >= (int) c->ninsn) {
    v_fail(c, c->insn[src_idx].off);
    return 0;
  }
  if (c->is_entry[idx]) {
    v_fail(c, c->insn[src_idx].off);
    return 0;
  }
  t = &c->insn[idx];
  /*
   * Ownership is independent of the per-pass visitation mark: an instruction
   * already claimed by another root can never be reached from this root,
   * even though the slot was reset to UNVISITED between root passes.
   */
  if (t->root != -1 && t->root != s->root) {
    v_fail(c, c->insn[src_idx].off);
    return 0;
  }

  if (t->slot == V_SLOT_UNVISITED) {
    t->sp = s->sp;
    t->args = s->args;
    t->scope = s->scope;
    t->loops = s->loops;
    t->arg_top = s->arg_top;
    t->loop_top = s->loop_top;
    t->root = s->root;
    t->slot = V_SLOT_VISITED;
    c->worklist[c->worklist_cnt++] = idx;
    return 1;
  }

  if (t->sp != s->sp || t->args != s->args || t->scope != s->scope ||
      t->loops != s->loops || t->arg_top != s->arg_top ||
      t->loop_top != s->loop_top) {
    v_fail(c, t->off);
    return 0;
  }
  return 1;
}

/* Applies one instruction to the abstract state and emits its real edges. */
static int v_step(struct v_ctx *c, int idx, int is_main) {
  const struct v_insn *in = &c->insn[idx];
  struct v_insn o;
  int target;

  o = *in;

  switch (in->op) {
    case OP_DROP:
      if (in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp - 1;
      break;
    case OP_DUP:
      if (in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      if ((uint32_t) in->sp + 1 > V_MAX_STACK) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp + 1;
      break;
    case OP_SWAP:
      if (in->sp < 2) {
        v_fail(c, in->off);
        return 0;
      }
      break;
    case OP_FIND_SCOPE:
      if (in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      if ((uint32_t) in->sp + 1 > V_MAX_STACK) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp + 1;
      break;
    case OP_PUSH_SCOPE:
    case OP_PUSH_STR:
    case OP_PUSH_INT:
    case OP_PUSH_DBL:
    case OP_PUSH_FUNC:
    case OP_PUSH_TRUE:
    case OP_PUSH_FALSE:
    case OP_PUSH_NULL:
    case OP_PUSH_UNDEF:
    case OP_PUSH_OBJ:
    case OP_PUSH_ARRAY:
    case OP_PUSH_THIS:
      if ((uint32_t) in->sp + 1 > V_MAX_STACK) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp + 1;
      break;
    case OP_GET:
      if (in->sp < 2) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp - 1;
      break;
    case OP_CREATE:
    case OP_APPEND:
      if (in->sp < 2) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp - 2;
      break;

    case OP_EXPR:
      switch (in->extra) {
        case TOK_UNARY_MINUS:
        case TOK_UNARY_PLUS:
        case TOK_NOT:
        case TOK_TILDA:
        case TOK_KEYWORD_TYPEOF:
          /* pop one, push one */
          if (in->sp < 1) {
            v_fail(c, in->off);
            return 0;
          }
          break;
        case TOK_DOT:
        case TOK_COMMA:
          /* no stack movement */
          break;
        case TOK_ASSIGN:
        case TOK_MINUS_ASSIGN:
        case TOK_PLUS_ASSIGN:
        case TOK_MUL_ASSIGN:
        case TOK_DIV_ASSIGN:
        case TOK_REM_ASSIGN:
        case TOK_XOR_ASSIGN:
        case TOK_AND_ASSIGN:
        case TOK_OR_ASSIGN:
        case TOK_LSHIFT_ASSIGN:
        case TOK_RSHIFT_ASSIGN:
        case TOK_URSHIFT_ASSIGN:
          /* key, object and value popped, one value pushed: net -2 */
          if (in->sp < 3) {
            v_fail(c, in->off);
            return 0;
          }
          o.sp = in->sp - 2;
          break;
        default:
          /*
           * Ordinary binary ops (including postfix ++/--): two popped, one
           * pushed, net -1.
           */
          if (in->sp < 2) {
            v_fail(c, in->off);
            return 0;
          }
          o.sp = in->sp - 1;
          break;
      }
      break;

    case OP_NEW_SCOPE:
      if ((uint32_t) in->scope + 1 > V_MAX_SCOPES) {
        v_fail(c, in->off);
        return 0;
      }
      o.scope = in->scope + 1;
      break;
    case OP_DEL_SCOPE:
      /* never pop a scope inherited from a caller or the global base */
      if (in->scope <= 0) {
        v_fail(c, in->off);
        return 0;
      }
      o.scope = in->scope - 1;
      break;

    case OP_ARGS:
      if ((uint32_t) in->args >= V_MAX_NESTING) {
        v_fail(c, in->off);
        return 0;
      }
      o.args = in->args + 1;
      o.arg_top = idx;
      break;

    case OP_CALL: {
      const struct v_insn *marker;
      int32_t base;
      if (in->args <= 0 || in->arg_top == V_NO_MARKER) {
        v_fail(c, in->off);
        return 0;
      }
      marker = &c->insn[in->arg_top];
      base = marker->sp;
      /*
       * The function value sits at data-stack index `base` (ARGS saved the
       * height right before it was pushed); the executor overwrites that slot
       * with the result and drops every argument above it. The whole call
       * region therefore folds to height `base`, not a fixed net effect.
       */
      if (in->sp < base + 1) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = base;
      o.args = in->args - 1;
      o.arg_top = marker->arg_top;
      break;
    }

    case OP_SET_ARG:
      /* argument binding only exists inside function bodies */
      if (is_main) {
        v_fail(c, in->off);
        return 0;
      }
      break;

    case OP_LOOP:
      if ((uint32_t) in->loops >= V_MAX_NESTING) {
        v_fail(c, in->off);
        return 0;
      }
      o.loops = in->loops + 1;
      o.loop_top = idx;
      break;

    case OP_BREAK: {
      const struct v_insn *li;
      if (in->loops <= 0 || in->loop_top == V_NO_MARKER) {
        v_fail(c, in->off);
        return 0;
      }
      li = &c->insn[in->loop_top];
      /*
       * The executor pops one LOOP record and restores the saved scope, but
       * the data and argument stacks are left untouched; stack height at the
       * merge is enforced by exact-state comparison against the other edges.
       */
      o.loops = in->loops - 1;
      o.loop_top = li->loop_top;
      o.scope = li->scope;
      target = v_find_insn(c, li->ta);
      if (target < 0) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, target, &o);
    }

    case OP_CONTINUE: {
      const struct v_insn *li;
      if (in->loops <= 0 || in->loop_top == V_NO_MARKER) {
        v_fail(c, in->off);
        return 0;
      }
      li = &c->insn[in->loop_top];
      /*
       * CONTINUE keeps the LOOP record and restores the saved scope only;
       * the back edge must then merge with the condition's first-entry state,
       * which rejects any per-iteration stack/ARGS accumulation.
       */
      o.scope = li->scope;
      target = v_find_insn(c, li->tb);
      if (target < 0) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, target, &o);
    }

    case OP_SETRETVAL:
      if (is_main || in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      o.sp = in->sp - 1;
      break;

    case OP_RETURN:
      /* no return from the main entry, and ARGS must be balanced first */
      if (is_main || in->args != 0) {
        v_fail(c, in->off);
        return 0;
      }
      /* scope/loops need not be zero: the call frame restores them */
      return 1;

    case OP_EXIT:
      if (!is_main || in->sp != 1 || in->args != 0 || in->scope != 0 ||
          in->loops != 0) {
        v_fail(c, in->off);
        return 0;
      }
      return 1;

    case OP_NOP:
      break;

    default:
      break;
  }

  /* generic edges for everything not already handled above */
  switch (in->op) {
    case OP_JMP:
      target = v_find_insn(c, in->ta);
      if (target < 0) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, target, &o);

    case OP_JMP_FALSE: {
      struct v_insn taken = o;
      if (in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      target = v_find_insn(c, in->ta);
      if (target < 0) {
        v_fail(c, in->off);
        return 0;
      }
      /*
       * Executor: it pops the condition; when the jump is taken it pushes
       * undefined back, so the taken edge keeps the height, the fall-through
       * runs one lower.
       */
      taken.sp = in->sp;
      if (!v_push_edge(c, idx, target, &taken)) return 0;
      o.sp = in->sp - 1;
      if (idx + 1 >= (int) c->ninsn) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, idx + 1, &o);
    }

    case OP_JMP_NEUTRAL_TRUE:
    case OP_JMP_NEUTRAL_FALSE:
      if (in->sp < 1) {
        v_fail(c, in->off);
        return 0;
      }
      target = v_find_insn(c, in->ta);
      if (target < 0) {
        v_fail(c, in->off);
        return 0;
      }
      /* neutral jumps inspect TOS but never pop it */
      if (!v_push_edge(c, idx, target, &o)) return 0;
      if (idx + 1 >= (int) c->ninsn) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, idx + 1, &o);

    default:
      if (idx + 1 >= (int) c->ninsn) {
        v_fail(c, in->off);
        return 0;
      }
      return v_push_edge(c, idx, idx + 1, &o);
  }
}

static int v_analyze_root(struct v_ctx *c, int root_idx, int root_id,
                          int is_main) {
  struct v_insn *root = &c->insn[root_idx];
  size_t i;

  /* fresh visitation pass, but keep `root` ownership from earlier passes */
  for (i = 0; i < c->ninsn; i++) {
    c->insn[i].slot = V_SLOT_UNVISITED;
  }
  c->worklist_cnt = 0;

  root->slot = V_SLOT_VISITED;
  root->sp = 0;
  root->args = 0;
  root->scope = 0;
  root->loops = 0;
  root->arg_top = V_NO_MARKER;
  root->loop_top = V_NO_MARKER;
  root->root = root_id;
  c->worklist[c->worklist_cnt++] = root_idx;

  while (c->worklist_cnt > 0) {
    int idx = c->worklist[--c->worklist_cnt];
    if (!v_step(c, idx, is_main)) return 0;
  }

  /*
   * Termination is structural: every non-terminal instruction emits a
   * successor edge and falling off the last instruction is rejected in
   * v_step(). Function roots can only stop at OP_RETURN, the main root at
   * OP_EXIT, and both are checked at the instruction itself.
   */
  return 1;
}

mjs_err_t mjs_validate_bcode(const void *data, size_t len,
                             size_t *bad_offset) {
  struct v_ctx c;
  int *roots = NULL;
  size_t nroots = 0, i;
  mjs_err_t err = MJS_BAD_ARGS_ERROR;

  memset(&c, 0, sizeof(c));
  if (bad_offset != NULL) *bad_offset = 0;

  if (data == NULL || len == 0) {
    return MJS_BAD_ARGS_ERROR;
  }
  c.p = (const uint8_t *) data;
  c.len = len;
  if (len > V_MAX_PART) {
    return MJS_BAD_ARGS_ERROR;
  }

  /* Phase 1: strictly increasing structural decode of the whole part. */
  if (!v_check_header(&c) || !v_check_map(&c) || !v_decode_code(&c)) {
    goto out;
  }

  c.is_entry = (uint8_t *) calloc(c.ninsn, 1);
  c.worklist = (int *) calloc(c.ninsn, sizeof(int));
  roots = (int *) calloc(c.ninsn + 1, sizeof(int));
  if (c.is_entry == NULL || c.worklist == NULL || roots == NULL) {
    c.bad = SIZE_MAX;
    err = MJS_OUT_OF_MEMORY;
    goto out;
  }

  if (!v_collect_roots(&c, roots, &nroots)) {
    goto out;
  }

  /*
   * Phase 2: per-root control flow and stack discipline. Roots are analyzed
   * independently; CALL connects them through the ARGS/CALL summary only, so
   * recursion needs no static unrolling.
   */
  for (i = 0; i < nroots; i++) {
    if (!v_analyze_root(&c, roots[i], (int) i + 1, i == 0)) {
      goto out;
    }
  }

  /* Every function root has to be reachable through its own entry pass. */
  for (i = 1; i < nroots; i++) {
    if (c.insn[roots[i]].root == -1) {
      v_fail(&c, c.insn[roots[i]].off);
      goto out;
    }
  }

  err = MJS_OK;
  c.bad = SIZE_MAX;

out:
  if (bad_offset != NULL) {
    *bad_offset = (err == MJS_OK) ? SIZE_MAX : c.bad;
  }
  free(c.insn);
  free(c.is_entry);
  free(c.worklist);
  free(roots);
  return err;
}

/*
 * Copy-loading entry. Validation runs first against the caller's buffer
 * only; no VM-visible state changes happen before it succeeds.
 */
mjs_err_t mjs_exec_bcode(struct mjs *mjs, const void *data, size_t len,
                         mjs_val_t *res) {
  size_t bad = 0;
  mjs_err_t err;
  struct mjs_bcode_part bp;
  char *copy = NULL;

  if (res != NULL) *res = MJS_UNDEFINED;
  if (mjs == NULL || data == NULL || len == 0) {
    return MJS_BAD_ARGS_ERROR;
  }

  err = mjs_validate_bcode(data, len, &bad);
  if (err != MJS_OK) {
    if (err == MJS_OUT_OF_MEMORY) return err;
    mjs_set_errorf(mjs, MJS_BAD_ARGS_ERROR,
                   "invalid bcode part at offset %u", (unsigned) bad);
    return MJS_BAD_ARGS_ERROR;
  }

  /*
   * Owned copy with one NUL sentinel past the logical length so the existing
   * text/numeric readers always meet a terminator; the sentinel is not
   * counted in the header length.
   */
  copy = (char *) malloc(len + 1);
  if (copy == NULL) {
    return MJS_OUT_OF_MEMORY;
  }
  memcpy(copy, data, len);
  copy[len] = '\0';

  memset(&bp, 0, sizeof(bp));
  bp.start_idx = mjs->bcode_len;
  bp.data.p = copy;
  bp.data.len = len;
  bp.exec_res = MJS_ERRS_CNT;
  bp.in_rom = 0;

  mjs_bcode_part_add(mjs, &bp);
  mjs->bcode_len += len;

  err = mjs_execute(mjs, bp.start_idx, res);
  if (err != MJS_OK && res != NULL) {
    *res = MJS_UNDEFINED;
  }
  return err;
}

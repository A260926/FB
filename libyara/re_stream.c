/*
Copyright (c) 2024. The YARA Authors. All Rights Reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

//
// Streaming "contiguous" scan mode.
//
// Legacy scanning feeds each memory block independently to the
// Aho-Corasick automaton and verifies regexp matches within a window bounded
// by YR_RE_SCAN_LIMIT (4096 bytes), so a signature crossing a block boundary
// or spanning more than 4096 bytes is missed. This module compiles every
// supported ASCII literal / ordinary regular expression into a small Thompson
// NFA derived from the parser's RE_AST and runs a virtual machine that is fed
// exactly once per input byte. A fiber represents one (string, absolute
// start, program position, repeat state) candidate; fibers survive block
// boundaries, which is what makes cross-block and long-span matches possible.
//
// The input is never reassembled and already-consumed prefixes are not
// rescanned. Each fiber keeps at most YR_CONFIG_MAX_MATCH_DATA bytes of real
// matched prefix; the full match length is always retained numerically.
//

#include <assert.h>
#include <inttypes.h>
#include <string.h>

#include <yara/arena.h>
#include <yara/compiler.h>
#include <yara/error.h>
#include <yara/exec.h>
#include <yara/globals.h>
#include <yara/libyara.h>
#include <yara/limits.h>
#include <yara/mem.h>
#include <yara/notebook.h>
#include <yara/re.h>
#include <yara/rules.h>
#include <yara/scan.h>
#include <yara/scanner.h>
#include <yara/strutils.h>
#include <yara/types.h>

#include "re_stream.h"

#define RS_ANCHOR_START 1
#define RS_ANCHOR_END 2
// Maximum number of instructions a single bounded quantifier may expand to;
// unbounded quantifiers (* and +) always compile to a single split loop.
#define RS_MAX_UNROLL 8192

typedef enum RS_OP
{
  RS_OP_LITERAL = 1,
  RS_OP_ANY,
  RS_OP_CLASS,
  RS_OP_WORD,
  RS_OP_NON_WORD,
  RS_OP_SPACE,
  RS_OP_NON_SPACE,
  RS_OP_DIGIT,
  RS_OP_NON_DIGIT,
  RS_OP_MATCH,
  RS_OP_ANCHOR_START,
  RS_OP_ANCHOR_END,
  RS_OP_SPLIT,  // successors a (priority) and b
  RS_OP_JUMP,
} RS_OP;

typedef struct RS_INSTR
{
  uint8_t op;
  // For RS_OP_SPLIT: greedy keeps successor "a" on the current fiber.
  uint8_t greedy;
  uint8_t nocase;
  uint8_t dotall;
  uint32_t a;
  uint32_t b;
  uint8_t value;
  RE_CLASS* re_class;  // heap-owned, NULL except RS_OP_CLASS
} RS_INSTR;

struct RS_PROGRAM
{
  uint32_t num_instrs;
  uint8_t anchors;
  RS_INSTR* instrs;
};

typedef struct RS_FIBER
{
  const RS_PROGRAM* program;
  uint32_t pc;
  int64_t start;       // absolute address of the first matched byte
  int left_word;       // fullword verdict for the byte before "start"
  uint8_t* prefix;     // bounded real prefix
  int32_t prefix_cap;
  int32_t prefix_len;
  struct RS_FIBER* next;
} RS_FIBER;

// A candidate whose right word boundary / end anchor depends on a byte not
// yet seen. All pending entries of one string end at the most recent byte and
// are resolved together when the next byte arrives or when the run closes.
typedef struct RS_PENDING
{
  YR_MATCH* match;
  int left_word;
  struct RS_PENDING* next;
} RS_PENDING;

struct RS_STATE
{
  uint32_t max_states;
  uint32_t num_strings;
  uint32_t total_fibers;

  RS_FIBER** fibers;       // [num_strings]
  RS_PENDING** pending;    // [num_strings], head of a short list

  // Per-step record of split program positions already expanded, mirroring the
  // splits_executed guard in yr_re_exec's fiber sync. Grown on demand.
  uint8_t* split_seen;
  uint32_t split_seen_cap;

  int64_t next_addr;       // absolute address of the next expected byte
  int have_next;
  int64_t run_start;
  int in_run;
  uint8_t last_byte;       // most recently fed byte within the run
  int have_last;

  int active;       // a scan is running or suspended
  int finished;
  int hard_failed;
};

// ---------------------------------------------------------------------------
// Side registry binding freshly compiled rules to their stream programs. It
// deliberately lives outside the rules arena so saved/loaded rules keep their
// historical file format; loaded rules have no entry and cannot enable the
// mode.
// ---------------------------------------------------------------------------

typedef struct RS_RULES_SIDE
{
  YR_RULES* rules;
  RS_PROGRAM** programs;  // [num_strings], NULL for unsupported strings
  int blocked;            // rules use an unsupported condition feature
  struct RS_RULES_SIDE* next;
} RS_RULES_SIDE;

static RS_RULES_SIDE* rs_side_list = NULL;

static RS_RULES_SIDE* rs_side_get(YR_RULES* rules)
{
  for (RS_RULES_SIDE* side = rs_side_list; side != NULL; side = side->next)
    if (side->rules == rules)
      return side;
  return NULL;
}

// Takes ownership of the compiler-built program array. The array length must
// match rules->num_strings; unsupported strings hold NULL.
void yr_re_stream_attach_rules(
    YR_RULES* rules,
    RS_PROGRAM** programs,
    uint32_t num_programs,
    int blocked)
{
  if (rs_side_get(rules) != NULL || programs == NULL ||
      num_programs != rules->num_strings)
    return;

  RS_RULES_SIDE* side = (RS_RULES_SIDE*) yr_malloc(sizeof(RS_RULES_SIDE));
  if (side == NULL)
    return;
  side->rules = rules;
  side->blocked = blocked;
  side->programs = programs;
  side->next = rs_side_list;
  rs_side_list = side;
}

void yr_re_stream_forget_rules(YR_RULES* rules)
{
  RS_RULES_SIDE** link = &rs_side_list;
  while (*link != NULL)
  {
    RS_RULES_SIDE* side = *link;
    if (side->rules == rules)
    {
      *link = side->next;
      for (uint32_t i = 0; i < rules->num_strings; i++)
        yr_re_stream_program_destroy(side->programs[i]);
      yr_free(side->programs);
      yr_free(side);
      return;
    }
    link = &side->next;
  }
}

// ---------------------------------------------------------------------------
// NFA construction from the parser RE_AST.
// ---------------------------------------------------------------------------

typedef struct RS_BUILDER
{
  RS_INSTR* instrs;
  uint32_t count;
  uint32_t cap;
  uint8_t anchors;
} RS_BUILDER;

static int rs_builder_init(RS_BUILDER* b)
{
  b->cap = 32;
  b->count = 0;
  b->anchors = 0;
  b->instrs = (RS_INSTR*) yr_malloc(b->cap * sizeof(RS_INSTR));
  return b->instrs == NULL ? ERROR_INSUFFICIENT_MEMORY : ERROR_SUCCESS;
}

static int rs_builder_emit(RS_BUILDER* b, RS_INSTR in, uint32_t* idx)
{
  if (b->count == b->cap)
  {
    uint32_t cap = b->cap * 2;
    RS_INSTR* grown =
        (RS_INSTR*) yr_realloc(b->instrs, cap * sizeof(RS_INSTR));
    if (grown == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    b->instrs = grown;
    b->cap = cap;
  }
  uint32_t at = b->count++;
  b->instrs[at] = in;
  if (idx != NULL)
    *idx = at;
  return ERROR_SUCCESS;
}

static bool rs_is_word_byte(uint8_t c)
{
  return yr_isalnum(&c) || c == '_';
}

static bool rs_char_in_class(const RE_CLASS* cls, uint8_t c, int nocase)
{
  bool result = (cls->bitmap[c / 8] & (1 << (c % 8))) != 0;
  if (nocase)
  {
    uint8_t alt = yr_altercase[c];
    result = result || (cls->bitmap[alt / 8] & (1 << (alt % 8))) != 0;
  }
  if (cls->negated)
    result = !result;
  return result;
}

// True when the sub-tree can match the empty string. Patterns that can match
// empty are outside the supported streaming surface.
static bool rs_node_nullable(const RE_NODE* node)
{
  switch (node->type)
  {
  case RE_NODE_STAR:
  case RE_NODE_RANGE_ANY:
    return true;
  case RE_NODE_RANGE:
    return node->start == 0 || rs_node_nullable(node->children_head);
  case RE_NODE_ALT:
    return rs_node_nullable(node->children_head) ||
           rs_node_nullable(node->children_tail);
  case RE_NODE_CONCAT:
    for (RE_NODE* c = node->children_head; c != NULL; c = c->next_sibling)
      if (!rs_node_nullable(c))
        return false;
    return true;
  default:
    return false;
  }
}

static bool rs_node_supported(const RE_NODE* node)
{
  switch (node->type)
  {
  case RE_NODE_LITERAL:
  case RE_NODE_NOT_LITERAL:
  case RE_NODE_ANY:
  case RE_NODE_CLASS:
  case RE_NODE_WORD_CHAR:
  case RE_NODE_NON_WORD_CHAR:
  case RE_NODE_SPACE:
  case RE_NODE_NON_SPACE:
  case RE_NODE_DIGIT:
  case RE_NODE_NON_DIGIT:
  case RE_NODE_CONCAT:
  case RE_NODE_ALT:
  case RE_NODE_STAR:
  case RE_NODE_PLUS:
  case RE_NODE_RANGE:
  case RE_NODE_ANCHOR_START:
  case RE_NODE_ANCHOR_END:
    return true;
  // Masked literals and explicit \b/\B belong to hex strings and surfaces the
  // mode does not support; RANGE_ANY is generated only for hex strings.
  default:
    return false;
  }
}

static int rs_compile_node(
    RS_BUILDER* b,
    const RE_NODE* node,
    int nocase,
    int dotall);

static int rs_compile_children(
    RS_BUILDER* b,
    const RE_NODE* node,
    int nocase,
    int dotall)
{
  for (RE_NODE* child = node->children_head; child != NULL;
       child = child->next_sibling)
    FAIL_ON_ERROR(rs_compile_node(b, child, nocase, dotall));
  return ERROR_SUCCESS;
}

static int rs_compile_quantifier(
    RS_BUILDER* b,
    const RE_NODE* node,
    int nocase,
    int dotall,
    uint32_t min,
    uint32_t max,
    int unbounded)
{
  RS_INSTR in;

  for (uint32_t i = 0; i < min; i++)
    FAIL_ON_ERROR(rs_compile_node(b, node->children_head, nocase, dotall));

  if (unbounded)
  {
    // e*: split body, exit ; body: code(e) ; jmp split
    // e+: code(e) ; split body, exit ; body: code(e) ; jmp split
    // The jump returns to the split so the exit branch is re-offered after
    // every repetition, which is what makes greedy/non-greedy priority correct.
    memset(&in, 0, sizeof(in));
    in.op = RS_OP_SPLIT;
    in.greedy = node->greedy;
    uint32_t split;
    FAIL_ON_ERROR(rs_builder_emit(b, in, &split));

    uint32_t loop_head = b->count;
    FAIL_ON_ERROR(rs_compile_node(b, node->children_head, nocase, dotall));

    memset(&in, 0, sizeof(in));
    in.op = RS_OP_JUMP;
    in.a = split;
    FAIL_ON_ERROR(rs_builder_emit(b, in, NULL));

    uint32_t after = b->count;
    b->instrs[split].a = loop_head;
    b->instrs[split].b = after;
    return ERROR_SUCCESS;
  }

  // Bounded e{n,m}: one optional split per extra repetition.
  if (b->count + (max - min) > RS_MAX_UNROLL)
    return ERROR_REGULAR_EXPRESSION_TOO_LARGE;

  for (uint32_t i = min; i < max; i++)
  {
    memset(&in, 0, sizeof(in));
    in.op = RS_OP_SPLIT;
    in.greedy = node->greedy;
    uint32_t split;
    FAIL_ON_ERROR(rs_builder_emit(b, in, &split));
    uint32_t head = b->count;
    FAIL_ON_ERROR(rs_compile_node(b, node->children_head, nocase, dotall));
    uint32_t end = b->count;
    b->instrs[split].a = head;
    b->instrs[split].b = end;
  }
  return ERROR_SUCCESS;
}

static RE_CLASS* rs_class_copy(const RE_NODE* node)
{
  RE_CLASS* cls = (RE_CLASS*) yr_malloc(sizeof(RE_CLASS));
  if (cls == NULL)
    return NULL;
  memcpy(cls, node->re_class, sizeof(RE_CLASS));
  return cls;
}

static RE_CLASS* rs_not_literal_class(uint8_t value)
{
  RE_CLASS* cls = (RE_CLASS*) yr_malloc(sizeof(RE_CLASS));
  if (cls == NULL)
    return NULL;
  memset(cls, 0, sizeof(RE_CLASS));
  cls->negated = 1;
  cls->bitmap[value / 8] = (uint8_t) (1u << (value % 8));
  return cls;
}

static int rs_compile_node(
    RS_BUILDER* b,
    const RE_NODE* node,
    int nocase,
    int dotall)
{
  if (!rs_node_supported(node))
    return ERROR_INVALID_ARGUMENT;

  RS_INSTR in;
  memset(&in, 0, sizeof(in));
  in.nocase = nocase;
  in.dotall = dotall;

  switch (node->type)
  {
  case RE_NODE_LITERAL:
    in.op = RS_OP_LITERAL;
    in.value = (uint8_t) node->value;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_NOT_LITERAL:
    in.op = RS_OP_CLASS;
    in.re_class = rs_not_literal_class((uint8_t) node->value);
    if (in.re_class == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_ANY:
    in.op = RS_OP_ANY;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_CLASS:
    in.op = RS_OP_CLASS;
    in.re_class = rs_class_copy(node);
    if (in.re_class == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_WORD_CHAR:
    in.op = RS_OP_WORD;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_NON_WORD_CHAR:
    in.op = RS_OP_NON_WORD;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_SPACE:
    in.op = RS_OP_SPACE;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_NON_SPACE:
    in.op = RS_OP_NON_SPACE;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_DIGIT:
    in.op = RS_OP_DIGIT;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_NON_DIGIT:
    in.op = RS_OP_NON_DIGIT;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_ANCHOR_START:
    b->anchors |= RS_ANCHOR_START;
    in.op = RS_OP_ANCHOR_START;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_ANCHOR_END:
    b->anchors |= RS_ANCHOR_END;
    in.op = RS_OP_ANCHOR_END;
    return rs_builder_emit(b, in, NULL);

  case RE_NODE_CONCAT:
    return rs_compile_children(b, node, nocase, dotall);

  case RE_NODE_ALT:
  {
    in.op = RS_OP_SPLIT;
    in.greedy = 1;  // first alternative keeps priority, as in SPLIT_A
    uint32_t split;
    FAIL_ON_ERROR(rs_builder_emit(b, in, &split));

    uint32_t left = b->count;
    FAIL_ON_ERROR(rs_compile_node(b, node->children_head, nocase, dotall));

    RS_INSTR jmp;
    memset(&jmp, 0, sizeof(jmp));
    jmp.op = RS_OP_JUMP;
    uint32_t jmp_idx;
    FAIL_ON_ERROR(rs_builder_emit(b, jmp, &jmp_idx));

    uint32_t right = b->count;
    FAIL_ON_ERROR(rs_compile_node(b, node->children_tail, nocase, dotall));
    uint32_t end = b->count;

    b->instrs[split].a = left;
    b->instrs[split].b = right;
    b->instrs[jmp_idx].a = end;
    return ERROR_SUCCESS;
  }

  case RE_NODE_STAR:
    return rs_compile_quantifier(b, node, nocase, dotall, 0, 0, 1);

  case RE_NODE_PLUS:
    return rs_compile_quantifier(b, node, nocase, dotall, 1, 0, 1);

  case RE_NODE_RANGE:
    if (node->end == RE_MAX_RANGE)
      return rs_compile_quantifier(
          b, node, nocase, dotall, (uint32_t) node->start, 0, 1);
    if (node->end < node->start)
      return ERROR_INVALID_REGULAR_EXPRESSION;
    return rs_compile_quantifier(
        b,
        node,
        nocase,
        dotall,
        (uint32_t) node->start,
        (uint32_t) node->end,
        0);

  default:
    return ERROR_INVALID_ARGUMENT;
  }
}

static RS_PROGRAM* rs_program_new(RS_BUILDER* b)
{
  RS_PROGRAM* program = (RS_PROGRAM*) yr_malloc(sizeof(RS_PROGRAM));
  if (program == NULL)
    return NULL;
  program->num_instrs = b->count;
  program->anchors = b->anchors;
  program->instrs = b->instrs;  // take ownership of the builder buffer
  return program;
}

void yr_re_stream_program_destroy(RS_PROGRAM* program)
{
  if (program == NULL)
    return;
  for (uint32_t i = 0; i < program->num_instrs; i++)
  {
    if (program->instrs[i].op == RS_OP_CLASS &&
        program->instrs[i].re_class != NULL)
      yr_free(program->instrs[i].re_class);
  }
  yr_free(program->instrs);
  yr_free(program);
}

int yr_re_stream_program_build(
    RE_AST* re_ast,
    YR_STRING* string,
    RS_PROGRAM** out_program)
{
  *out_program = NULL;

  // Only non-chained ASCII strings are eligible; everything else leaves a NULL
  // program that makes enabling the mode fail explicitly.
  if (string->chained_to != NULL || !STRING_IS_ASCII(string) ||
      STRING_IS_HEX(string) || STRING_IS_WIDE(string) ||
      STRING_IS_XOR(string) || STRING_IS_BASE64(string) ||
      STRING_IS_BASE64_WIDE(string) || STRING_IS_FAST_REGEXP(string) ||
      STRING_IS_CHAIN_PART(string))
    return ERROR_SUCCESS;

  RS_BUILDER builder;
  FAIL_ON_ERROR(rs_builder_init(&builder));

  if (re_ast == NULL)
  {
    // Literal string: one LITERAL per byte then MATCH.
    for (int32_t i = 0; i < string->length; i++)
    {
      RS_INSTR in;
      memset(&in, 0, sizeof(in));
      in.op = RS_OP_LITERAL;
      in.value = string->string[i];
      in.nocase = STRING_IS_NO_CASE(string) ? 1 : 0;
      FAIL_ON_ERROR(rs_builder_emit(&builder, in, NULL));
    }
  }
  else
  {
    // Patterns that can match the empty string are outside the supported
    // surface; nullability of an interior sub-pattern (e.g. [bc]* in /A[bc]*Z/)
    // is fine, only a fully nullable pattern is rejected.
    if (rs_node_nullable(re_ast->root_node))
    {
      yr_free(builder.instrs);
      return ERROR_SUCCESS;  // leave *out_program NULL
    }

    int result = rs_compile_node(
        &builder,
        re_ast->root_node,
        STRING_IS_NO_CASE(string) ? 1 : 0,
        STRING_IS_DOT_ALL(string) ? 1 : 0);
    if (result == ERROR_INVALID_ARGUMENT ||
        result == ERROR_REGULAR_EXPRESSION_TOO_LARGE)
    {
      // Outside the supported streaming surface: keep normal compilation
      // working and simply omit the program; enabling the mode on these rules
      // will be rejected explicitly later.
      for (uint32_t i = 0; i < builder.count; i++)
      {
        if (builder.instrs[i].op == RS_OP_CLASS &&
            builder.instrs[i].re_class != NULL)
          yr_free(builder.instrs[i].re_class);
      }
      yr_free(builder.instrs);
      return ERROR_SUCCESS;
    }
    if (result != ERROR_SUCCESS)
    {
      yr_free(builder.instrs);
      return result;
    }
  }

  RS_INSTR match;
  memset(&match, 0, sizeof(match));
  match.op = RS_OP_MATCH;
  FAIL_ON_ERROR(rs_builder_emit(&builder, match, NULL));

  RS_PROGRAM* program = rs_program_new(&builder);
  if (program == NULL)
  {
    yr_free(builder.instrs);
    return ERROR_INSUFFICIENT_MEMORY;
  }
  *out_program = program;
  return ERROR_SUCCESS;
}

// ---------------------------------------------------------------------------
// Per-scanner state and mode switch.
// ---------------------------------------------------------------------------

int yr_re_stream_enabled(YR_SCANNER* scanner)
{
  return scanner->re_stream_state != NULL;
}

int yr_re_stream_validate_rules(YR_RULES* rules, int scan_flags)
{
  if (scan_flags & (SCAN_FLAGS_FAST_MODE | SCAN_FLAGS_PROCESS_MEMORY))
    return ERROR_INVALID_ARGUMENT;

  RS_RULES_SIDE* side = rs_side_get(rules);
  // No side data means the rules were loaded from a file (or otherwise not
  // compiled in this process with the streaming representation).
  if (side == NULL || side->blocked)
    return ERROR_INVALID_ARGUMENT;

  for (uint32_t i = 0; i < rules->num_strings; i++)
  {
    if (side->programs[i] == NULL)
      return ERROR_INVALID_ARGUMENT;
  }
  return ERROR_SUCCESS;
}

int yr_re_stream_set_mode(YR_SCANNER* scanner, uint32_t max_states)
{
  RS_STATE* state = scanner->re_stream_state;

  if (max_states == 0)
  {
    if (state != NULL && state->active)
      return ERROR_INVALID_ARGUMENT;
    yr_re_stream_state_destroy(state);
    scanner->re_stream_state = NULL;
    return ERROR_SUCCESS;
  }

  if (state != NULL && state->active)
    return ERROR_INVALID_ARGUMENT;

  FAIL_ON_ERROR(
      yr_re_stream_validate_rules(scanner->rules, scanner->flags));

  if (state == NULL)
  {
    state = (RS_STATE*) yr_calloc(1, sizeof(RS_STATE));
    if (state == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    state->num_strings = scanner->rules->num_strings;
    state->fibers = (RS_FIBER**) yr_calloc(
        state->num_strings, sizeof(RS_FIBER*));
    state->pending = (RS_PENDING**) yr_calloc(
        state->num_strings, sizeof(RS_PENDING*));
    if (state->fibers == NULL || state->pending == NULL)
    {
      yr_re_stream_state_destroy(state);
      return ERROR_INSUFFICIENT_MEMORY;
    }
    scanner->re_stream_state = state;
  }

  state->max_states = max_states;
  return ERROR_SUCCESS;
}

void yr_re_stream_discard_session(RS_STATE* state)
{
  if (state == NULL)
    return;

  for (uint32_t i = 0; i < state->num_strings; i++)
  {
    RS_FIBER* fiber = state->fibers[i];
    while (fiber != NULL)
    {
      RS_FIBER* next = fiber->next;
      yr_free(fiber->prefix);
      yr_free(fiber);
      fiber = next;
    }
    state->fibers[i] = NULL;

    RS_PENDING* p = state->pending[i];
    while (p != NULL)
    {
      RS_PENDING* pnext = p->next;
      yr_free(p);
      p = pnext;
    }
    state->pending[i] = NULL;
  }

  state->total_fibers = 0;
  state->have_next = 0;
  state->in_run = 0;
  state->have_last = 0;
  state->active = 0;
  state->finished = 0;
  state->hard_failed = 0;
}

void yr_re_stream_state_destroy(RS_STATE* state)
{
  if (state == NULL)
    return;
  yr_re_stream_discard_session(state);
  yr_free(state->fibers);
  yr_free(state->pending);
  yr_free(state->split_seen);
  yr_free(state);
}

// ---------------------------------------------------------------------------
// Thompson virtual machine.
// ---------------------------------------------------------------------------

static bool rs_is_space(uint8_t c)
{
  switch (c)
  {
  case ' ':
  case '\t':
  case '\r':
  case '\n':
  case '\v':
  case '\f':
    return true;
  default:
    return false;
  }
}

static bool rs_byte_matches(const RS_INSTR* in, uint8_t c)
{
  switch (in->op)
  {
  case RS_OP_LITERAL:
    return in->nocase ? yr_lowercase[c] == yr_lowercase[in->value]
                      : c == in->value;
  case RS_OP_ANY:
    return in->dotall || c != 0x0A;
  case RS_OP_CLASS:
    return rs_char_in_class(in->re_class, c, in->nocase);
  case RS_OP_WORD:
    return rs_is_word_byte(c);
  case RS_OP_NON_WORD:
    return !rs_is_word_byte(c);
  case RS_OP_SPACE:
    return rs_is_space(c);
  case RS_OP_NON_SPACE:
    return !rs_is_space(c);
  case RS_OP_DIGIT:
    return c >= '0' && c <= '9';
  case RS_OP_NON_DIGIT:
    return !(c >= '0' && c <= '9');
  default:
    return false;
  }
}

static bool rs_is_zero_width(uint8_t op)
{
  return op == RS_OP_SPLIT || op == RS_OP_JUMP ||
         op == RS_OP_ANCHOR_START || op == RS_OP_ANCHOR_END;
}

static int rs_fiber_create(
    RS_STATE* state,
    const RS_PROGRAM* program,
    uint32_t pc,
    int64_t start,
    int left_word,
    int32_t prefix_cap,
    RS_FIBER** out)
{
  if (state->total_fibers >= state->max_states)
    return ERROR_TOO_MANY_RE_FIBERS;

  RS_FIBER* fiber = (RS_FIBER*) yr_malloc(sizeof(RS_FIBER));
  if (fiber == NULL)
    return ERROR_INSUFFICIENT_MEMORY;

  fiber->program = program;
  fiber->pc = pc;
  fiber->start = start;
  fiber->left_word = left_word;
  fiber->prefix_len = 0;
  fiber->prefix_cap = prefix_cap;
  fiber->next = NULL;
  fiber->prefix = prefix_cap > 0
                      ? (uint8_t*) yr_malloc((size_t) prefix_cap)
                      : NULL;
  if (prefix_cap > 0 && fiber->prefix == NULL)
  {
    yr_free(fiber);
    return ERROR_INSUFFICIENT_MEMORY;
  }

  state->total_fibers++;
  *out = fiber;
  return ERROR_SUCCESS;
}

static void rs_fiber_free(RS_STATE* state, RS_FIBER* fiber)
{
  yr_free(fiber->prefix);
  yr_free(fiber);
  state->total_fibers--;
}

static void rs_prefix_push(RS_FIBER* fiber, uint8_t c)
{
  if (fiber->prefix_len < fiber->prefix_cap)
    fiber->prefix[fiber->prefix_len++] = c;
}

static void rs_list_append(RS_FIBER** head, RS_FIBER* fiber)
{
  fiber->next = NULL;
  if (*head == NULL)
  {
    *head = fiber;
    return;
  }
  RS_FIBER* tail = *head;
  while (tail->next != NULL)
    tail = tail->next;
  tail->next = fiber;
}

static bool rs_same_state(const RS_FIBER* a, const RS_FIBER* b)
{
  // Equivalent fibers share a program position and absolute start; the prefix
  // follows deterministically from those, so it is not part of the identity.
  return a->pc == b->pc && a->start == b->start;
}

// Clone the control state of "src" into a new fiber positioned at "pc".
static int rs_fiber_clone(
    RS_STATE* state,
    const RS_FIBER* src,
    uint32_t pc,
    RS_FIBER** out)
{
  RS_FIBER* clone;
  int result = rs_fiber_create(
      state,
      src->program,
      pc,
      src->start,
      src->left_word,
      src->prefix_cap,
      &clone);
  if (result != ERROR_SUCCESS)
    return result;
  clone->prefix_len = src->prefix_len;
  if (src->prefix_len > 0)
    memcpy(clone->prefix, src->prefix, src->prefix_len);
  *out = clone;
  return ERROR_SUCCESS;
}

// Build a held YR_MATCH in the notebook from a fiber that reached MATCH.
static int rs_held_match(
    YR_SCANNER* scanner,
    YR_STRING* string,
    const RS_FIBER* fiber,
    int64_t length,
    YR_MATCH** out)
{
  YR_MATCH* held = (YR_MATCH*) yr_notebook_alloc(
      scanner->matches_notebook, sizeof(YR_MATCH));
  if (held == NULL)
    return ERROR_INSUFFICIENT_MEMORY;

  uint32_t max_match_data;
  FAIL_ON_ERROR(
      yr_get_configuration_uint32(YR_CONFIG_MAX_MATCH_DATA, &max_match_data));

  int32_t data_length =
      (int32_t) yr_min((uint64_t) length, (uint64_t) max_match_data);
  if (data_length > fiber->prefix_len)
    data_length = fiber->prefix_len;

  held->base = fiber->start;
  held->offset = 0;  // absolute start carried in base
  held->match_length = (int32_t) length;
  held->data_length = data_length;
  held->prev = NULL;
  held->next = NULL;
  held->chain_length = 0;
  held->is_private = STRING_IS_PRIVATE(string);
  held->xor_key = 0;

  if (data_length > 0)
  {
    held->data = (const uint8_t*) yr_notebook_alloc(
        scanner->matches_notebook, data_length);
    if (held->data == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    memcpy((void*) held->data, fiber->prefix, data_length);
  }
  else
  {
    held->data = NULL;
  }

  *out = held;
  return ERROR_SUCCESS;
}

static int rs_publish(
    YR_SCANNER* scanner,
    YR_STRING* string,
    YR_MATCH* match)
{
  if (scanner->matches[string->idx].count >= YR_MAX_STRING_MATCHES)
    return ERROR_TOO_MANY_MATCHES;

  // Several derived states can finish at the same absolute start with
  // different lengths. Greedy regexps keep the longest one; every other string
  // keeps the first (shortest) one. Deciding here keeps the result independent
  // of fiber processing order.
  int greedy = STRING_IS_GREEDY_REGEXP(string);
  int64_t start = match->base + match->offset;
  for (YR_MATCH* existing = scanner->matches[string->idx].head;
       existing != NULL;
       existing = existing->next)
  {
    if (existing->base + existing->offset == start)
    {
      if (greedy && match->match_length > existing->match_length)
        break;  // fall through and replace
      return ERROR_SUCCESS;  // keep the stored match
    }
  }

  yr_bitmask_set(scanner->required_eval, string->rule_idx);
  return _yr_scan_add_match_to_list(
      match,
      &scanner->matches[string->idx],
      greedy);
}

static bool rs_list_contains_state(RS_FIBER* head, const RS_FIBER* target)
{
  for (RS_FIBER* f = head; f != NULL; f = f->next)
    if (rs_same_state(f, target))
      return true;
  return false;
}

// Removes duplicate equivalent states from a list, freeing the extras. Two
// fibers with the same program position and absolute start are
// interchangeable, mirroring the per-round fiber de-duplication in yr_re_exec.
static void rs_list_dedup(RS_STATE* state, RS_FIBER** head)
{
  RS_FIBER* unique = NULL;
  RS_FIBER* f = *head;
  while (f != NULL)
  {
    RS_FIBER* fnext = f->next;
    if (rs_list_contains_state(unique, f))
    {
      rs_fiber_free(state, f);
    }
    else
    {
      rs_list_append(&unique, f);
    }
    f = fnext;
  }
  *head = unique;
}

// Finalizes a fiber parked on MATCH: publishes the match immediately, or, for
// fullword / end-anchored strings, holds it until the following byte decides
// the right boundary. The fiber itself is always consumed by this call.
static int rs_finalize_at_match(
    YR_SCANNER* scanner,
    RS_STATE* state,
    YR_STRING* string,
    const RS_PROGRAM* program,
    RS_FIBER* fiber,
    int64_t addr)
{
  int64_t length = addr - fiber->start + 1;
  if (length > INT32_MAX)
    return ERROR_INVALID_ARGUMENT;

  int needs_hold = STRING_IS_FULL_WORD(string) ||
                   (program->anchors & RS_ANCHOR_END);
  YR_MATCH* match;
  FAIL_ON_ERROR(rs_held_match(scanner, string, fiber, length, &match));

  if (!needs_hold)
  {
    FAIL_ON_ERROR(rs_publish(scanner, string, match));
  }
  else
  {
    RS_PENDING* held = (RS_PENDING*) yr_malloc(sizeof(RS_PENDING));
    if (held == NULL)
      return ERROR_INSUFFICIENT_MEMORY;
    held->match = match;
    held->left_word = fiber->left_word;
    held->next = state->pending[string->idx];
    state->pending[string->idx] = held;
  }
  return ERROR_SUCCESS;
}

static int rs_split_seen_ensure(RS_STATE* state, uint32_t pc)
{
  if (pc < state->split_seen_cap)
    return ERROR_SUCCESS;
  uint32_t new_cap = pc + 16;
  uint8_t* grown = (uint8_t*) yr_realloc(state->split_seen, new_cap);
  if (grown == NULL)
    return ERROR_INSUFFICIENT_MEMORY;
  memset(
      grown + state->split_seen_cap, 0,
      new_cap - state->split_seen_cap);
  state->split_seen = grown;
  state->split_seen_cap = new_cap;
  return ERROR_SUCCESS;
}

// Runs one Thompson sync starting from "fiber": after the current byte has
// been consumed and the program advanced by one instruction, every reachable
// zero-width instruction is chased. Splits spawn a priority branch on the
// current fiber and a second branch enqueued on a worklist; a split expands at
// most once per sync (the local guard mirrors splits_executed in
// _yr_re_fiber_sync), which keeps nested quantifiers like (a*)* finite.
//
// The sync always terminates with every derived fiber either finalized at
// MATCH (published or held for a pending boundary), dead, or parked at a
// byte-consuming instruction in *extra. A star back-edge reaches its split in
// a later sync (the next input byte) where the guard is fresh, so ordinary
// loops keep working. The input fiber and everything derived from it are owned
// by this call.
static int rs_step_fiber(
    YR_SCANNER* scanner,
    RS_STATE* state,
    YR_STRING* string,
    const RS_PROGRAM* program,
    RS_FIBER* fiber,
    uint8_t byte,
    int64_t addr,
    RS_FIBER** extra,
    int* alive)
{
  (void) alive;
  rs_prefix_push(fiber, byte);
  fiber->pc++;

  // Detach from whatever list the caller was walking: the worklist below must
  // contain only this fiber and branches derived during this sync, never the
  // caller's remaining in-flight fibers.
  fiber->next = NULL;

  // Fresh guard for this sync, exactly like the local array in yr_re_exec.
  if (state->split_seen_cap > 0)
    memset(state->split_seen, 0, state->split_seen_cap);

  RS_FIBER* work = fiber;

  while (work != NULL)
  {
    RS_FIBER* cur_fiber = work;
    work = work->next;
    cur_fiber->next = NULL;

    for (;;)
    {
      if (cur_fiber->pc >= program->num_instrs)
      {
        rs_fiber_free(state, cur_fiber);
        break;
      }

      const RS_INSTR* cur = &program->instrs[cur_fiber->pc];
      uint8_t op = cur->op;

      if (op == RS_OP_MATCH)
      {
        int rc = rs_finalize_at_match(
            scanner, state, string, program, cur_fiber, addr);
        rs_fiber_free(state, cur_fiber);
        if (rc != ERROR_SUCCESS)
          return rc;
        break;
      }

      if (!rs_is_zero_width(op))
      {
        // Parked at the next byte-consuming instruction; survives.
        rs_list_append(extra, cur_fiber);
        break;
      }

      if (op == RS_OP_ANCHOR_START)
      {
        // Reached after consuming bytes: can never hold.
        rs_fiber_free(state, cur_fiber);
        break;
      }
      if (op == RS_OP_ANCHOR_END)
      {
        cur_fiber->pc++;
        continue;
      }
      if (op == RS_OP_JUMP)
      {
        cur_fiber->pc = cur->a;
        continue;
      }

      // RS_OP_SPLIT
      FAIL_ON_ERROR(rs_split_seen_ensure(state, cur_fiber->pc));
      if (state->split_seen[cur_fiber->pc])
      {
        // Same split re-entered within this sync: kills this path, as in
        // yr_re_exec, instead of looping forever.
        rs_fiber_free(state, cur_fiber);
        break;
      }
      state->split_seen[cur_fiber->pc] = 1;

      uint32_t keep = cur->greedy ? cur->a : cur->b;
      uint32_t other = cur->greedy ? cur->b : cur->a;
      RS_FIBER* branch;
      int rc = rs_fiber_clone(state, cur_fiber, other, &branch);
      if (rc != ERROR_SUCCESS)
        return rc;
      cur_fiber->pc = keep;
      branch->next = work;
      work = branch;
    }
  }

  return ERROR_SUCCESS;
}

// Feed one absolute byte to every fiber of one string and spawn the fresh
// attempt starting at this byte. Pending candidates from the previous byte are
// resolved first because their right-hand byte is now known.
static int rs_feed_string(
    YR_SCANNER* scanner,
    RS_STATE* state,
    YR_STRING* string,
    const RS_PROGRAM* program,
    int64_t addr,
    uint8_t byte,
    int at_run_start,
    int32_t prefix_cap)
{
  uint32_t idx = string->idx;
  int rc;

  // Resolve pending candidates: another byte follows, so $ cannot hold and the
  // fullword right boundary is the negated word-ness of this byte.
  RS_PENDING* pending = state->pending[idx];
  state->pending[idx] = NULL;
  while (pending != NULL)
  {
    RS_PENDING* pnext = pending->next;
    int right_word_ok = !rs_is_word_byte(byte);
    int fullword = STRING_IS_FULL_WORD(string);

    if (!(program->anchors & RS_ANCHOR_END) &&
        (!fullword || (pending->left_word && right_word_ok)))
    {
      FAIL_ON_ERROR(rs_publish(scanner, string, pending->match));
    }
    yr_free(pending);
    pending = pnext;
  }

  RS_FIBER* new_list = NULL;

  // Advance every fiber already in flight.
  RS_FIBER* fiber = state->fibers[idx];
  while (fiber != NULL)
  {
    RS_FIBER* current_next = fiber->next;

    if (rs_byte_matches(&program->instrs[fiber->pc], byte))
    {
      // step_fiber fully owns the fiber: it either appends a surviving form to
      // new_list or frees it (including every split branch it derives).
      int alive_unused;
      rc = rs_step_fiber(
          scanner, state, string, program, fiber, byte, addr,
          &new_list, &alive_unused);
      if (rc != ERROR_SUCCESS)
        goto _error;
    }
    else
    {
      rs_fiber_free(state, fiber);
    }

    fiber = current_next;
  }

  // Spawn a fresh attempt beginning at this byte. Anchor-start programs only
  // start at the first byte of a run.
  if (!(program->anchors & RS_ANCHOR_START) || at_run_start)
  {
    int left_word = at_run_start || !state->have_last
                         ? 1
                         : !rs_is_word_byte(state->last_byte);
    RS_FIBER* root;
    rc = rs_fiber_create(
        state, program, 0, addr, left_word, prefix_cap, &root);
    if (rc != ERROR_SUCCESS)
      goto _error;

    // Chase the zero-width prologue (start anchor / leading splits) until
    // every entry is parked at a byte-consuming instruction.
    RS_FIBER* entries = root;
    int rejected = 0;
    RS_FIBER* ep = entries;
    while (ep != NULL)
    {
      const RS_INSTR* cur = &program->instrs[ep->pc];
      if (!rs_is_zero_width(cur->op))
      {
        ep = ep->next;
        continue;
      }

      if (cur->op == RS_OP_ANCHOR_START)
      {
        if (!at_run_start)
        {
          rejected = 1;
          break;
        }
        ep->pc++;
      }
      else if (cur->op == RS_OP_JUMP)
      {
        ep->pc = cur->a;
      }
      else if (cur->op == RS_OP_ANCHOR_END)
      {
        ep->pc++;
      }
      else  // RS_OP_SPLIT
      {
        uint32_t keep = cur->greedy ? cur->a : cur->b;
        uint32_t other = cur->greedy ? cur->b : cur->a;
        RS_FIBER* branch;
        rc = rs_fiber_clone(state, ep, other, &branch);
        if (rc != ERROR_SUCCESS)
          goto _error;
        ep->pc = keep;
        rs_list_append(&entries, branch);
      }
    }

    if (rejected)
    {
      RS_FIBER* e = entries;
      while (e != NULL)
      {
        RS_FIBER* enext = e->next;
        rs_fiber_free(state, e);
        e = enext;
      }
    }
    else
    {
      // Every prologue entry now sits at a byte-consuming instruction and must
      // consume this, its first, byte. Dedup keeps equivalent states merged.
      RS_FIBER* e = entries;
      while (e != NULL)
      {
        RS_FIBER* enext = e->next;
        if (rs_byte_matches(&program->instrs[e->pc], byte) &&
            !rs_list_contains_state(new_list, e))
        {
          // step_fiber owns e from here on (it appends survivors or frees e).
          int alive_unused;
          rc = rs_step_fiber(
              scanner, state, string, program, e, byte, addr,
              &new_list, &alive_unused);
          if (rc != ERROR_SUCCESS)
            goto _error;
        }
        else
        {
          rs_fiber_free(state, e);
        }
        e = enext;
      }
    }
  }

  // Merge equivalent states so repeated quantifier splits cannot inflate the
  // fiber count; distinct absolute starts are always preserved.
  rs_list_dedup(state, &new_list);
  state->fibers[idx] = new_list;
  return ERROR_SUCCESS;

_error:
  // On failure the new per-string list was never published, so release every
  // fiber accumulated locally. The driver discards the whole session next,
  // which frees any old-list fibers still reachable through state->fibers.
  while (new_list != NULL)
  {
    RS_FIBER* nnext = new_list->next;
    rs_fiber_free(state, new_list);
    new_list = nnext;
  }
  return rc;
}

// Close a contiguous run at a real EOF or positive address gap. Pending $ /
// fullword candidates succeed because nothing (non-word) follows, and live
// fibers are discarded.
static int rs_close_run(YR_SCANNER* scanner, RS_STATE* state)
{
  if (!state->in_run)
    return ERROR_SUCCESS;

  for (uint32_t i = 0; i < state->num_strings; i++)
  {
    YR_STRING* string = &scanner->rules->strings_table[i];

    RS_PENDING* pending = state->pending[i];
    state->pending[i] = NULL;
    while (pending != NULL)
    {
      RS_PENDING* pnext = pending->next;
      int fullword = STRING_IS_FULL_WORD(string);
      if (!fullword || pending->left_word)
      {
        FAIL_ON_ERROR(rs_publish(scanner, string, pending->match));
      }
      yr_free(pending);
      pending = pnext;
    }

    RS_FIBER* fiber = state->fibers[i];
    while (fiber != NULL)
    {
      RS_FIBER* fnext = fiber->next;
      rs_fiber_free(state, fiber);
      fiber = fnext;
    }
    state->fibers[i] = NULL;
  }

  state->total_fibers = 0;
  state->in_run = 0;
  state->have_last = 0;
  return ERROR_SUCCESS;
}

// ---------------------------------------------------------------------------
// Block iteration and scan driver.
// ---------------------------------------------------------------------------

static int rs_feed_block(
    YR_SCANNER* scanner,
    RS_STATE* state,
    YR_MEMORY_BLOCK* block,
    const uint8_t* data,
    int32_t prefix_cap)
{
  uint64_t block_end = block->base + block->size;
  if (block->size > 0 &&
      (block_end > (uint64_t) INT64_MAX || block->base > INT64_MAX))
    return ERROR_INVALID_ARGUMENT;

  RS_RULES_SIDE* side = rs_side_get(scanner->rules);

  for (size_t i = 0; i < block->size; i++)
  {
    int64_t addr = (int64_t) (block->base + i);
    uint8_t byte = data[i];

    if (state->have_next && addr < state->next_addr)
      return ERROR_INVALID_ARGUMENT;  // backwards or overlapping address

    if (state->have_next && addr > state->next_addr)
      FAIL_ON_ERROR(rs_close_run(scanner, state));  // positive gap

    int at_run_start = 0;
    if (!state->in_run)
    {
      state->in_run = 1;
      state->run_start = addr;
      at_run_start = 1;
    }

    for (uint32_t s = 0; s < state->num_strings; s++)
    {
      YR_STRING* string = &scanner->rules->strings_table[s];
      if (STRING_IS_DISABLED(string))
        continue;
      FAIL_ON_ERROR(rs_feed_string(
          scanner,
          state,
          string,
          side->programs[s],
          addr,
          byte,
          at_run_start,
          prefix_cap));
    }

    state->last_byte = byte;
    state->have_last = 1;
    state->next_addr = addr + 1;
    state->have_next = 1;
  }

  return ERROR_SUCCESS;
}

int yr_re_stream_scan_blocks(
    YR_SCANNER* scanner,
    YR_MEMORY_BLOCK_ITERATOR* iterator)
{
  RS_STATE* state = scanner->re_stream_state;
  if (state == NULL)
    return ERROR_INVALID_ARGUMENT;

  int result = ERROR_SUCCESS;
  YR_MEMORY_BLOCK* block;
  uint32_t max_match_data;
  FAIL_ON_ERROR(
      yr_get_configuration_uint32(YR_CONFIG_MAX_MATCH_DATA, &max_match_data));

  // A retry after ERROR_BLOCK_NOT_READY keeps the notebook, fibers and pending
  // candidates; the iterator hands us the next block through next().
  int resume = (iterator->last_error == ERROR_BLOCK_NOT_READY &&
                state->active && !state->finished);

  if (!resume)
  {
    if (state->active)
      yr_re_stream_discard_session(state);

    result = yr_notebook_create(
        1024 * (sizeof(YR_MATCH) + max_match_data),
        &scanner->matches_notebook);
    if (result != ERROR_SUCCESS)
      return result;

    memcpy(
        scanner->required_eval,
        scanner->rules->no_required_strings,
        sizeof(YR_BITMASK) *
            YR_BITMASK_SIZE(scanner->rules->num_rules));

    yr_stopwatch_start(&scanner->stopwatch);
    state->active = 1;
    state->finished = 0;
    state->hard_failed = 0;
    state->have_next = 0;
    state->in_run = 0;
    state->have_last = 0;

    result = yr_re_stream_validate_rules(scanner->rules, scanner->flags);
    if (result != ERROR_SUCCESS)
      goto _permanent_error;

    block = iterator->first(iterator);
    if (block == NULL &&
        iterator->last_error == ERROR_BLOCK_NOT_READY)
    {
      result = ERROR_BLOCK_NOT_READY;
      goto _suspend;
    }
    result = iterator->last_error;
    if (result != ERROR_SUCCESS)
      goto _permanent_error;
  }
  else
  {
    block = iterator->next(iterator);
    if (block == NULL &&
        iterator->last_error == ERROR_BLOCK_NOT_READY)
    {
      result = ERROR_BLOCK_NOT_READY;
      goto _suspend;
    }
    result = iterator->last_error;
    if (result != ERROR_SUCCESS)
      goto _permanent_error;
  }

  while (block != NULL)
  {
    YR_MEMORY_BLOCK* next_block;

    if (block->size == 0)
    {
      // Empty blocks don't cut a run.
      next_block = iterator->next(iterator);
      if (next_block == NULL &&
          iterator->last_error == ERROR_BLOCK_NOT_READY)
      {
        result = ERROR_BLOCK_NOT_READY;
        goto _suspend;
      }
      block = next_block;
      continue;
    }

    const uint8_t* data = yr_fetch_block_data(block);
    if (data == NULL)
    {
      // fetch_data returning NULL ends the current run but not the scan.
      FAIL_ON_ERROR(rs_close_run(scanner, state));
      state->have_next = 0;
      next_block = iterator->next(iterator);
      if (next_block == NULL &&
          iterator->last_error == ERROR_BLOCK_NOT_READY)
      {
        result = ERROR_BLOCK_NOT_READY;
        goto _suspend;
      }
      block = next_block;
      continue;
    }

    result = rs_feed_block(
        scanner, state, block, data, (int32_t) max_match_data);
    if (result != ERROR_SUCCESS)
      goto _permanent_error;

    next_block = iterator->next(iterator);
    if (next_block == NULL &&
        iterator->last_error == ERROR_BLOCK_NOT_READY)
    {
      result = ERROR_BLOCK_NOT_READY;
      goto _suspend;
    }
    block = next_block;
  }

  // Real EOF: close the final run (resolving trailing $ and fullword), then
  // run the unchanged condition VM and publish rule callbacks exactly like the
  // legacy scan entry point.
  result = rs_close_run(scanner, state);
  if (result != ERROR_SUCCESS)
    goto _permanent_error;

  if (iterator->file_size != NULL)
    scanner->file_size = iterator->file_size(iterator);
  else
    scanner->file_size = YR_UNDEFINED;

  result = yr_execute_code(scanner);
  if (result != ERROR_SUCCESS)
    goto _permanent_error;

  for (uint32_t i = 0; i < scanner->rules->num_rules; i++)
  {
    YR_RULE* rule = &scanner->rules->rules_table[i];
    int message = 0;

    if (yr_bitmask_is_set(scanner->rule_matches_flags, i) &&
        yr_bitmask_is_not_set(
            scanner->ns_unsatisfied_flags, rule->ns->idx))
    {
      if (scanner->flags & SCAN_FLAGS_REPORT_RULES_MATCHING)
        message = CALLBACK_MSG_RULE_MATCHING;
    }
    else if (scanner->flags & SCAN_FLAGS_REPORT_RULES_NOT_MATCHING)
    {
      message = CALLBACK_MSG_RULE_NOT_MATCHING;
    }

    if (message != 0 && !RULE_IS_PRIVATE(rule))
    {
      switch (scanner->callback(
          scanner, message, rule, scanner->user_data))
      {
      case CALLBACK_ABORT:
        result = ERROR_SUCCESS;
        goto _finished;
      case CALLBACK_ERROR:
        result = ERROR_CALLBACK_ERROR;
        goto _permanent_error;
      }
    }
  }

  scanner->callback(
      scanner, CALLBACK_MSG_SCAN_FINISHED, NULL, scanner->user_data);

_finished:
  state->finished = 1;
  state->active = 0;
  _yr_scanner_clean_matches(scanner);
  yr_notebook_destroy(scanner->matches_notebook);
  scanner->matches_notebook = NULL;
  return ERROR_SUCCESS;

_suspend:
  // Not an ending: keep every fiber, pending candidate and the notebook; run
  // neither the condition VM nor any rule callback.
  state->active = 1;
  return result;

_permanent_error:
  state->hard_failed = 1;
  yr_re_stream_discard_session(state);
  if (scanner->matches_notebook != NULL)
  {
    _yr_scanner_clean_matches(scanner);
    yr_notebook_destroy(scanner->matches_notebook);
    scanner->matches_notebook = NULL;
  }
  return result;
}

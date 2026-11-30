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
// Contract tests for the streaming "contiguous" block mode. All inputs are
// synthetic in-memory buffers delivered through small, reusable scratch
// blocks; no process memory or on-disk samples are used. Expected offsets,
// lengths and counts are computed by hand, and small cases are cross-checked
// against the legacy single-block scan as well.
//

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <yara.h>

#include "../task_support/check.h"


// ---------------------------------------------------------------------------
// Synthetic block iterator: walks a list of address segments, each split into
// fixed-size chunks, copying each chunk into a reusable scratch buffer so the
// previous block's memory is overwritten exactly when the next one is fetched.
// ---------------------------------------------------------------------------

struct tseg
{
  const uint8_t* data;
  size_t len;
  uint64_t base;
};

struct titer
{
  struct tseg segs[8];
  int nseg;
  size_t chunk;

  int seg_i;
  size_t seg_pos;
  int delivered;
  int not_ready_after;  // 0 disables; otherwise a BLOCK_NOT_READY is injected
                        // once after this many delivered blocks
  int not_ready_fired;

  uint8_t scratch[512];
  YR_MEMORY_BLOCK block;
  YR_MEMORY_BLOCK_ITERATOR it;
};

static const uint8_t* t_fetch(YR_MEMORY_BLOCK* b)
{
  struct titer* t = (struct titer*) b->context;
  return t->scratch;
}

static YR_MEMORY_BLOCK* t_next(YR_MEMORY_BLOCK_ITERATOR* it)
{
  struct titer* t = (struct titer*) it->context;

  it->last_error = ERROR_SUCCESS;

  if (t->not_ready_after > 0 && !t->not_ready_fired &&
      t->delivered == t->not_ready_after)
  {
    t->not_ready_fired = 1;
    it->last_error = ERROR_BLOCK_NOT_READY;
    return NULL;
  }

  while (t->seg_i < t->nseg &&
         t->seg_pos >= t->segs[t->seg_i].len)
  {
    t->seg_i++;
    t->seg_pos = 0;
  }

  if (t->seg_i >= t->nseg)
    return NULL;

  struct tseg* seg = &t->segs[t->seg_i];
  size_t n = seg->len - t->seg_pos;
  if (n > t->chunk)
    n = t->chunk;

  // Overwrite the whole scratch so stale bytes from the previous block cannot
  // be read through an old pointer.
  memset(t->scratch, 0xd5, sizeof(t->scratch));
  memcpy(t->scratch, seg->data + t->seg_pos, n);

  t->block.base = seg->base + t->seg_pos;
  t->block.size = n;
  t->seg_pos += n;
  t->delivered++;
  return &t->block;
}

static YR_MEMORY_BLOCK* t_first(YR_MEMORY_BLOCK_ITERATOR* it)
{
  struct titer* t = (struct titer*) it->context;
  t->seg_i = 0;
  t->seg_pos = 0;
  t->delivered = 0;
  t->not_ready_fired = 0;
  return t_next(it);
}

static uint64_t t_file_size(YR_MEMORY_BLOCK_ITERATOR* it)
{
  struct titer* t = (struct titer*) it->context;
  uint64_t max_end = 0;
  for (int i = 0; i < t->nseg; i++)
  {
    uint64_t end = t->segs[i].base + t->segs[i].len;
    if (end > max_end)
      max_end = end;
  }
  return max_end;
}

static void t_init(struct titer* t, size_t chunk)
{
  memset(t, 0, sizeof(*t));
  t->chunk = chunk;
  t->block.context = t;
  t->block.fetch_data = t_fetch;
  t->it.context = t;
  t->it.first = t_first;
  t->it.next = t_next;
  t->it.file_size = t_file_size;
  t->it.last_error = ERROR_SUCCESS;
}

// One-segment convenience setup.
static void t_set_single(
    struct titer* t,
    const uint8_t* data,
    size_t len,
    uint64_t base,
    size_t chunk)
{
  t_init(t, chunk);
  t->nseg = 1;
  t->segs[0].data = data;
  t->segs[0].len = len;
  t->segs[0].base = base;
}

// ---------------------------------------------------------------------------
// Match collection.
// ---------------------------------------------------------------------------

struct om
{
  char id[24];
  int64_t start;
  int32_t len;
  int32_t dl;
  // Sized to hold the largest bounded match prefix (YR_CONFIG_MAX_MATCH_DATA
  // defaults to 512).
  uint8_t data[512];
};

struct collector
{
  struct om items[256];
  int count;
  int rule_callbacks;
  int finished_callbacks;
};

static int t_callback(
    YR_SCAN_CONTEXT* ctx,
    int msg,
    void* msg_data,
    void* user)
{
  struct collector* c = (struct collector*) user;

  if (msg == CALLBACK_MSG_SCAN_FINISHED)
    c->finished_callbacks++;

  if (msg != CALLBACK_MSG_RULE_MATCHING)
    return CALLBACK_CONTINUE;

  c->rule_callbacks++;
  YR_RULE* rule = (YR_RULE*) msg_data;
  YR_STRING* s;
  YR_MATCH* m;

  yr_rule_strings_foreach(rule, s)
  {
    yr_string_matches_foreach(ctx, s, m)
    {
      if (c->count >= (int) (sizeof(c->items) / sizeof(c->items[0])))
        return CALLBACK_ERROR;
      struct om* o = &c->items[c->count++];
      memset(o, 0, sizeof(*o));
      strlcpy(o->id, s->identifier, sizeof(o->id));
      o->start = m->base + m->offset;
      o->len = m->match_length;
      o->dl = m->data_length;
      if (m->data_length > 0 &&
          m->data_length <= (int32_t) sizeof(o->data))
        memcpy(o->data, m->data, m->data_length);
    }
  }
  return CALLBACK_CONTINUE;
}

static int t_compile(const char* source, YR_RULES** out)
{
  YR_COMPILER* compiler = NULL;
  if (yr_compiler_create(&compiler) != ERROR_SUCCESS)
    return ERROR_INSUFFICIENT_MEMORY;
  int rc = yr_compiler_add_string(compiler, source, NULL);
  if (rc != 0)
  {
    yr_compiler_destroy(compiler);
    return rc;
  }
  rc = yr_compiler_get_rules(compiler, out);
  yr_compiler_destroy(compiler);
  return rc;
}

// Runs one contiguous-mode scan, retrying across BLOCK_NOT_READY until the
// scan completes.
static int t_run(
    YR_RULES* rules,
    uint32_t max_states,
    struct titer* t,
    struct collector* c)
{
  YR_SCANNER* scanner = NULL;
  if (yr_scanner_create(rules, &scanner) != ERROR_SUCCESS)
    return ERROR_INSUFFICIENT_MEMORY;

  int rc = yr_scanner_set_contiguous_mode(scanner, max_states);
  if (rc != ERROR_SUCCESS)
  {
    yr_scanner_destroy(scanner);
    return rc;
  }

  memset(c, 0, sizeof(*c));
  yr_scanner_set_callback(scanner, t_callback, c);

  do
  {
    rc = yr_scanner_scan_mem_blocks(scanner, &t->it);
  } while (rc == ERROR_BLOCK_NOT_READY);

  yr_scanner_destroy(scanner);
  return rc;
}

static const struct om* t_find(struct collector* c, const char* id, int k)
{
  int seen = 0;
  for (int i = 0; i < c->count; i++)
  {
    if (strcmp(c->items[i].id, id) == 0)
    {
      if (seen == k)
        return &c->items[i];
      seen++;
    }
  }
  return NULL;
}

static int t_count(struct collector* c, const char* id)
{
  int n = 0;
  for (int i = 0; i < c->count; i++)
    if (strcmp(c->items[i].id, id) == 0)
      n++;
  return n;
}

// ===========================================================================
// Priority group
// ===========================================================================

static int run_greedy_vs_ungreedy(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule pri { strings: $g = /a.*d/ $u = /a.*?d/ "
                 "condition: #g >= 0 and #u >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "axdyd";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  // Greedy keeps the longest span (to the last d), ungreedy the shortest.
  const struct om* g = t_find(&c, "$g", 0);
  const struct om* u = t_find(&c, "$u", 0);
  TASK_CHECK(g != NULL && g->start == 0 && g->len == 5);
  TASK_CHECK(u != NULL && u->start == 0 && u->len == 3);
  TASK_CHECK(t_count(&c, "$g") == 1 && t_count(&c, "$u") == 1);

  yr_rules_destroy(rules);
  return 0;
}

static int run_alternative_priority(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule alt { strings: $a = /ab|abc/ condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abc";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 1024, &t, &c) == ERROR_SUCCESS);

  // The first alternative has priority, so the two-byte match is reported.
  const struct om* a = t_find(&c, "$a", 0);
  TASK_CHECK(a != NULL && a->start == 0 && a->len == 2);

  yr_rules_destroy(rules);
  return 0;
}

static int run_overlapping_starts(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule ov { strings: $a = \"ab\" "
                 "condition: #a == 2 and @a[1] == 10 and @a[2] == 12 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abab";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 10, 1);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  // Two distinct starts survive independently and the VM count/offset checks
  // make the rule match.
  TASK_CHECK(c.rule_callbacks == 1);
  TASK_CHECK(t_count(&c, "$a") == 2);
  const struct om* a1 = t_find(&c, "$a", 0);
  const struct om* a2 = t_find(&c, "$a", 1);
  TASK_CHECK(a1->start == 10 && a1->len == 2);
  TASK_CHECK(a2->start == 12 && a2->len == 2);

  yr_rules_destroy(rules);
  return 0;
}

static int run_greedy_same_start_replaces(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule rep { strings: $r = /a[bc]+/ condition: #r >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abcb";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  // One start, greedy keeps the single longest match rather than one per
  // derived split state.
  TASK_CHECK(t_count(&c, "$r") == 1);
  const struct om* r = t_find(&c, "$r", 0);
  TASK_CHECK(r != NULL && r->start == 0 && r->len == 4);

  yr_rules_destroy(rules);
  return 0;
}

// ===========================================================================
// Boundaries group
// ===========================================================================

static int run_cross_block_literal_and_regex(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule cb { strings: $lit = \"SYNTHETIC\" $rx = /A[bc]*Z/ "
                 "condition: #lit >= 0 and #rx >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "_SYNTHETIC_AbbbZ_";
  struct titer t;
  struct collector c;
  // Chunks of three bytes force both signatures to straddle block edges.
  t_set_single(&t, input, sizeof(input) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  const struct om* lit = t_find(&c, "$lit", 0);
  const struct om* rx = t_find(&c, "$rx", 0);
  TASK_CHECK(lit != NULL && lit->start == 1 && lit->len == 9);
  TASK_CHECK(rx != NULL && rx->start == 11 && rx->len == 5);
  TASK_CHECK(memcmp(rx->data, "AbbbZ", 5) == 0);

  yr_rules_destroy(rules);
  return 0;
}

static int run_long_span_beyond_4096(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule long { strings: $rx = /A[bc]*Z/ "
                 "condition: #rx == 1 and !rx[1] == 5002 }",
                 &rules) == ERROR_SUCCESS);

  size_t n = 5002;
  uint8_t* input = (uint8_t*) malloc(n);
  TASK_CHECK(input != NULL);
  input[0] = 'A';
  memset(input + 1, 'b', 5000);
  input[5001] = 'Z';

  struct titer t;
  struct collector c;
  t_set_single(&t, input, n, 0, 137);
  TASK_CHECK(t_run(rules, 8192, &t, &c) == ERROR_SUCCESS);

  const struct om* rx = t_find(&c, "$rx", 0);
  TASK_CHECK(rx != NULL && rx->start == 0 && rx->len == 5002);
  // Only a bounded real prefix (max YR_CONFIG_MAX_MATCH_DATA) is retained;
  // the full length is still preserved numerically.
  TASK_CHECK(rx->dl > 0 && rx->dl <= 512 && rx->dl < rx->len);
  TASK_CHECK(rx->data[0] == 'A' && rx->data[1] == 'b');
  TASK_CHECK(c.rule_callbacks == 1);

  free(input);
  yr_rules_destroy(rules);
  return 0;
}

static int run_fullword_true_and_false(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule fw { strings: $cat = \"cat\" fullword "
                 "condition: #cat >= 0 }",
                 &rules) == ERROR_SUCCESS);

  // Separated word: must match even though "cat" crosses a block boundary.
  const uint8_t yes[] = "xx cat yy";
  struct titer t;
  struct collector c;
  t_set_single(&t, yes, sizeof(yes) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);
  const struct om* m = t_find(&c, "$cat", 0);
  TASK_CHECK(m != NULL && m->start == 3 && m->len == 3);

  // Embedded word: right boundary is a word character, must not match.
  const uint8_t no[] = "concatenate";
  struct titer t2;
  struct collector c2;
  t_set_single(&t2, no, sizeof(no) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 4096, &t2, &c2) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c2, "$cat") == 0);

  // At genuine EOF the trailing boundary is satisfied.
  const uint8_t eof[] = "xx cat";
  struct titer t3;
  struct collector c3;
  t_set_single(&t3, eof, sizeof(eof) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 4096, &t3, &c3) == ERROR_SUCCESS);
  const struct om* m3 = t_find(&c3, "$cat", 0);
  TASK_CHECK(m3 != NULL && m3->start == 3 && m3->len == 3);

  yr_rules_destroy(rules);
  return 0;
}

static int run_fullword_block_end_waits(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule fwb { strings: $z = \"Z\" fullword "
                 "condition: #z >= 0 }",
                 &rules) == ERROR_SUCCESS);

  // A word character immediately follows Z in the next block: no match.
  const uint8_t bad[] = "Zx";
  struct titer t;
  struct collector c;
  t_set_single(&t, bad, sizeof(bad) - 1, 0, 1);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c, "$z") == 0);

  // A separator follows in the next block: the held candidate is confirmed.
  const uint8_t good[] = "Z ";
  struct titer t2;
  struct collector c2;
  t_set_single(&t2, good, sizeof(good) - 1, 0, 1);
  TASK_CHECK(t_run(rules, 4096, &t2, &c2) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c2, "$z") == 1);

  yr_rules_destroy(rules);
  return 0;
}

static int run_anchors_and_runs(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule anc { strings: $s = /^abc/ $e = /xyz$/ "
                 "condition: #s >= 0 and #e >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abcxyz";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  // ^ only matches at run start, $ only at the run's real end.
  TASK_CHECK(t_count(&c, "$s") == 1);
  TASK_CHECK(t_count(&c, "$e") == 1);
  TASK_CHECK(t_find(&c, "$s", 0)->start == 0);
  TASK_CHECK(t_find(&c, "$e", 0)->start == 3);

  // After an address gap a new run starts. ^abc matches only the run that
  // begins with abc, xyz$ only the run that ends with xyz; the gap keeps the
  // patterns from straddling.
  struct titer tg;
  struct collector cg;
  t_init(&tg, 2);
  tg.nseg = 2;
  tg.segs[0] = (struct tseg){input, 3, 100};       // "abc" @100
  tg.segs[1] = (struct tseg){input + 3, 3, 200};   // "xyz" @200 (gap)
  TASK_CHECK(t_run(rules, 4096, &tg, &cg) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&cg, "$s") == 1);  // run 1 starts with abc
  TASK_CHECK(t_count(&cg, "$e") == 1);  // run 2 ends with xyz
  TASK_CHECK(t_find(&cg, "$s", 0)->start == 100);
  TASK_CHECK(t_find(&cg, "$e", 0)->start == 200);

  // Two separated runs that both begin with abc each satisfy ^.
  struct titer ta;
  struct collector ca;
  t_init(&ta, 2);
  ta.nseg = 2;
  ta.segs[0] = (struct tseg){input, 3, 0};     // "abc" @0
  ta.segs[1] = (struct tseg){input, 3, 50};    // "abc" @50 (gap)
  TASK_CHECK(t_run(rules, 4096, &ta, &ca) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&ca, "$s") == 2);

  yr_rules_destroy(rules);
  return 0;
}

static int run_address_gap_breaks_match(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule gap { strings: $a = \"abcd\" condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t p1[] = "ab";
  const uint8_t p2[] = "cd";
  struct titer t;
  struct collector c;
  t_init(&t, 2);
  t.nseg = 2;
  t.segs[0] = (struct tseg){p1, 2, 0};
  t.segs[1] = (struct tseg){p2, 2, 10};  // positive address gap
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  // The candidate spanning the gap must not be confirmed.
  TASK_CHECK(t_count(&c, "$a") == 0);

  yr_rules_destroy(rules);
  return 0;
}

static int run_nocase_classes_dotall(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule feat { strings: $nc = \"abc\" nocase "
                 "$cls = /[0-9]+/ $dot = /a.c/s $ndot = /a.c/ "
                 "condition: #nc >= 0 and #cls >= 0 and #dot >= 0 and "
                 "#ndot >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "AbC 42 a\nc";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 4);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  TASK_CHECK(t_find(&c, "$nc", 0)->start == 0);       // nocase
  TASK_CHECK(t_find(&c, "$cls", 0)->len == 2);        // digits "42"
  TASK_CHECK(t_count(&c, "$dot") == 1);               // dotall crosses \n
  TASK_CHECK(t_count(&c, "$ndot") == 0);              // plain dot rejects \n

  yr_rules_destroy(rules);
  return 0;
}

static int run_bounded_repeats(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule rep { strings: $two = /ab{2}c/ $range = /ab{1,3}c/ "
                 "condition: #two >= 0 and #range >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abbc abbbc";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  const struct om* two = t_find(&c, "$two", 0);
  TASK_CHECK(two != NULL && two->len == 4 && two->start == 0);
  // ab{1,3}c matches both "abbc" (start 0, greedy 2 b's) and "abbbc".
  TASK_CHECK(t_count(&c, "$range") == 2);
  const struct om* range = t_find(&c, "$range", 1);
  TASK_CHECK(range != NULL && range->start == 5 && range->len == 5);
  TASK_CHECK(t_find(&c, "$range", 0)->start == 0);

  yr_rules_destroy(rules);
  return 0;
}

static int run_invalid_block_ordering(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule ord { strings: $a = \"abc\" condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t d1[] = "abc";
  const uint8_t d2[] = "xyz";
  struct titer t;
  struct collector c;
  t_init(&t, 4);
  t.nseg = 2;
  t.segs[0] = (struct tseg){d1, 3, 10};
  t.segs[1] = (struct tseg){d2, 3, 10};  // overlapping base, not strictly after
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_INVALID_ARGUMENT);

  yr_rules_destroy(rules);
  return 0;
}

// ===========================================================================
// Lifecycle group
// ===========================================================================

static int run_block_not_ready_suspends(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule nr { strings: $rx = /A[bc]*Z/ "
                 "condition: #rx == 1 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "AAbbbZ";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  t.not_ready_after = 1;  // suspend after the very first block

  YR_SCANNER* scanner = NULL;
  TASK_CHECK(yr_scanner_create(rules, &scanner) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) == ERROR_SUCCESS);
  memset(&c, 0, sizeof(c));
  yr_scanner_set_callback(scanner, t_callback, &c);

  int rc = yr_scanner_scan_mem_blocks(scanner, &t.it);
  TASK_CHECK(rc == ERROR_BLOCK_NOT_READY);
  // Nothing may be published before the scan reaches a real end.
  TASK_CHECK(c.rule_callbacks == 0 && c.finished_callbacks == 0);

  do
  {
    rc = yr_scanner_scan_mem_blocks(scanner, &t.it);
  } while (rc == ERROR_BLOCK_NOT_READY);
  TASK_CHECK(rc == ERROR_SUCCESS);

  TASK_CHECK(c.rule_callbacks == 1 && c.finished_callbacks == 1);
  const struct om* rx = t_find(&c, "$rx", 0);
  TASK_CHECK(rx != NULL && rx->start == 1 && rx->len == 5);

  yr_scanner_destroy(scanner);
  yr_rules_destroy(rules);
  return 0;
}

static int run_mode_locked_while_suspended(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule lock { strings: $a = \"abc\" condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "abcabc";
  struct titer t;
  t_set_single(&t, input, sizeof(input) - 1, 0, 2);
  t.not_ready_after = 1;

  YR_SCANNER* scanner = NULL;
  TASK_CHECK(yr_scanner_create(rules, &scanner) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) == ERROR_SUCCESS);
  struct collector c;
  memset(&c, 0, sizeof(c));
  yr_scanner_set_callback(scanner, t_callback, &c);

  TASK_CHECK(yr_scanner_scan_mem_blocks(scanner, &t.it) ==
             ERROR_BLOCK_NOT_READY);
  // Both toggling and disabling are refused while the session is suspended.
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 128) ==
             ERROR_INVALID_ARGUMENT);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 0) ==
             ERROR_INVALID_ARGUMENT);

  int rc;
  do
  {
    rc = yr_scanner_scan_mem_blocks(scanner, &t.it);
  } while (rc == ERROR_BLOCK_NOT_READY);
  TASK_CHECK(rc == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c, "$a") == 2);

  yr_scanner_destroy(scanner);
  yr_rules_destroy(rules);
  return 0;
}

static int run_state_limit_exhausted_and_recovery(void)
{
  YR_RULES* rules = NULL;
  // Many overlapping starts keep several fibers alive at once.
  TASK_CHECK(t_compile(
                 "rule lim { strings: $a = /a+b/ condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "aaaaaaaaaab";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 1, &t, &c) == ERROR_TOO_MANY_RE_FIBERS);

  // A subsequent normal scan with an adequate budget succeeds on the same
  // rules object after the permanent error cleaned the transient state.
  struct titer t2;
  struct collector c2;
  t_set_single(&t2, input, sizeof(input) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 4096, &t2, &c2) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c2, "$a") >= 1);

  // Disabling the mode restores the legacy block behavior.
  YR_SCANNER* scanner = NULL;
  TASK_CHECK(yr_scanner_create(rules, &scanner) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 0) == ERROR_SUCCESS);
  // With the mode disabled the next scan takes the legacy path.
  const uint8_t legacy_in[] = "aaaaaaaaaab";
  struct titer t3;
  struct collector c3;
  t_set_single(&t3, legacy_in, sizeof(legacy_in) - 1, 0, 3);
  yr_scanner_set_callback(scanner, t_callback, &c3);
  TASK_CHECK(yr_scanner_scan_mem_blocks(scanner, &t3.it) == ERROR_SUCCESS);
  yr_scanner_destroy(scanner);

  yr_rules_destroy(rules);
  return 0;
}

static int run_interleaved_scanners(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule inter { strings: $rx = /A[bc]*Z/ "
                 "condition: #rx >= 0 }",
                 &rules) == ERROR_SUCCESS);

  YR_SCANNER* s1 = NULL;
  YR_SCANNER* s2 = NULL;
  TASK_CHECK(yr_scanner_create(rules, &s1) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_create(rules, &s2) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(s1, 4096) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(s2, 4096) == ERROR_SUCCESS);

  const uint8_t in1[] = "AbbbZ";
  const uint8_t in2[] = "xAcZq";
  struct titer t1;
  struct titer t2;
  t_set_single(&t1, in1, sizeof(in1) - 1, 0, 2);
  t_set_single(&t2, in2, sizeof(in2) - 1, 1000, 2);

  struct collector c1;
  struct collector c2;
  memset(&c1, 0, sizeof(c1));
  memset(&c2, 0, sizeof(c2));
  yr_scanner_set_callback(s1, t_callback, &c1);
  yr_scanner_set_callback(s2, t_callback, &c2);

  // Alternate the two scanners; their state must not bleed together.
  TASK_CHECK(yr_scanner_scan_mem_blocks(s1, &t1.it) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_scan_mem_blocks(s2, &t2.it) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_scan_mem_blocks(s1, &t1.it) == ERROR_SUCCESS);

  TASK_CHECK(t_count(&c1, "$rx") == 2);
  TASK_CHECK(t_find(&c1, "$rx", 0)->start == 0);
  TASK_CHECK(t_count(&c2, "$rx") == 1);
  TASK_CHECK(t_find(&c2, "$rx", 0)->start == 1001);

  yr_scanner_destroy(s1);
  yr_scanner_destroy(s2);
  yr_rules_destroy(rules);
  return 0;
}

static int run_unsupported_features_rejected(void)
{
  const char* bad_sources[] = {
      "rule hex { strings: $h = { AA BB CC } condition: #h >= 0 }",
      "rule xr { strings: $x = \"abc\" xor condition: #x >= 0 }",
      "rule b64 { strings: $b = \"abc\" base64 condition: #b >= 0 }",
      "import \"console\" rule imp { condition: true }",
      "rule mem { condition: uint8(0) == 0 }",
  };

  for (int i = 0; i < (int) (sizeof(bad_sources) / sizeof(bad_sources[0]));
       i++)
  {
    YR_RULES* rules = NULL;
    TASK_CHECK(t_compile(bad_sources[i], &rules) == ERROR_SUCCESS);
    YR_SCANNER* scanner = NULL;
    TASK_CHECK(yr_scanner_create(rules, &scanner) == ERROR_SUCCESS);
    TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) ==
               ERROR_INVALID_ARGUMENT);
    yr_scanner_destroy(scanner);
    yr_rules_destroy(rules);
  }

  // Rules loaded back from a file lack the streaming representation and must
  // be rejected as well, while legacy save/load keeps working.
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule ok { strings: $a = \"abc\" condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);
  const char* path = ".task-build/rs_rules.yarc";
  TASK_CHECK(yr_rules_save(rules, path) == ERROR_SUCCESS);
  YR_RULES* loaded = NULL;
  TASK_CHECK(yr_rules_load(path, &loaded) == ERROR_SUCCESS);
  YR_SCANNER* scanner = NULL;
  TASK_CHECK(yr_scanner_create(loaded, &scanner) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) ==
             ERROR_INVALID_ARGUMENT);
  yr_scanner_destroy(scanner);
  yr_rules_destroy(loaded);
  yr_rules_destroy(rules);
  return 0;
}

static int run_nullable_pattern_rejected(void)
{
  // Patterns that can match the empty string are outside the supported
  // surface: they still compile and work in legacy mode, but enabling the
  // streaming mode on them is rejected explicitly.
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule nul { strings: $a = /a*/ condition: #a >= 0 }",
                 &rules) == ERROR_SUCCESS);
  YR_SCANNER* scanner = NULL;
  TASK_CHECK(yr_scanner_create(rules, &scanner) == ERROR_SUCCESS);
  TASK_CHECK(yr_scanner_set_contiguous_mode(scanner, 4096) ==
             ERROR_INVALID_ARGUMENT);
  yr_scanner_destroy(scanner);
  yr_rules_destroy(rules);
  return 0;
}

static int run_same_start_not_double_counted(void)
{
  // A literal cannot produce duplicate states; one start yields exactly one
  // match even with a one-byte chunk that maximizes state transitions.
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule one { strings: $a = \"aaa\" condition: #a == 1 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "aaa";
  struct titer t;
  struct collector c;
  t_set_single(&t, input, sizeof(input) - 1, 7, 1);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);
  TASK_CHECK(t_count(&c, "$a") == 1);
  TASK_CHECK(c.rule_callbacks == 1);

  yr_rules_destroy(rules);
  return 0;
}

static int run_scratch_reuse_keeps_snippets(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule reuse { strings: $lit = \"SYNTHETIC\" "
                 "condition: #lit == 1 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "SYNTHETIC";
  struct titer t;
  struct collector c;
  // Every block lands in the same scratch buffer that is overwritten on fetch.
  t_set_single(&t, input, sizeof(input) - 1, 0, 3);
  TASK_CHECK(t_run(rules, 4096, &t, &c) == ERROR_SUCCESS);

  const struct om* m = t_find(&c, "$lit", 0);
  TASK_CHECK(m != NULL && m->len == 9 && m->dl == 9);
  // The snippet is a private copy, so it survives the scratch being clobbered.
  TASK_CHECK(memcmp(m->data, "SYNTHETIC", 9) == 0);

  yr_rules_destroy(rules);
  return 0;
}

static int run_single_block_matches_legacy(void)
{
  YR_RULES* rules = NULL;
  TASK_CHECK(t_compile(
                 "rule par { strings: $lit = \"abc\" $rx = /a.c/ "
                 "condition: #lit >= 0 and #rx >= 0 }",
                 &rules) == ERROR_SUCCESS);

  const uint8_t input[] = "zabcaac";
  struct collector legacy;
  struct collector stream;
  struct titer tl;
  struct titer ts;
  t_set_single(&tl, input, sizeof(input) - 1, 0, sizeof(input) - 1);
  t_set_single(&ts, input, sizeof(input) - 1, 0, 2);

  // Legacy single-block scan (mode stays disabled).
  YR_SCANNER* sl = NULL;
  TASK_CHECK(yr_scanner_create(rules, &sl) == ERROR_SUCCESS);
  memset(&legacy, 0, sizeof(legacy));
  yr_scanner_set_callback(sl, t_callback, &legacy);
  TASK_CHECK(yr_scanner_scan_mem_blocks(sl, &tl.it) == ERROR_SUCCESS);
  yr_scanner_destroy(sl);

  // Streaming scan over small chunks.
  TASK_CHECK(t_run(rules, 4096, &ts, &stream) == ERROR_SUCCESS);

  TASK_CHECK(legacy.count == stream.count);
  for (int i = 0; i < stream.count; i++)
  {
    TASK_CHECK(strcmp(legacy.items[i].id, stream.items[i].id) == 0);
    TASK_CHECK(legacy.items[i].start == stream.items[i].start);
    TASK_CHECK(legacy.items[i].len == stream.items[i].len);
  }

  yr_rules_destroy(rules);
  return 0;
}

// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"Priority", "greedy_vs_ungreedy", run_greedy_vs_ungreedy},
    {"Priority", "alternative_priority", run_alternative_priority},
    {"Priority", "overlapping_starts", run_overlapping_starts},
    {"Priority", "greedy_same_start_replaces",
     run_greedy_same_start_replaces},
    {"Priority", "same_start_not_double_counted",
     run_same_start_not_double_counted},

    {"Boundaries", "cross_block_literal_and_regex",
     run_cross_block_literal_and_regex},
    {"Boundaries", "long_span_beyond_4096", run_long_span_beyond_4096},
    {"Boundaries", "fullword_true_and_false", run_fullword_true_and_false},
    {"Boundaries", "fullword_block_end_waits", run_fullword_block_end_waits},
    {"Boundaries", "anchors_and_runs", run_anchors_and_runs},
    {"Boundaries", "address_gap_breaks_match", run_address_gap_breaks_match},
    {"Boundaries", "nocase_classes_dotall", run_nocase_classes_dotall},
    {"Boundaries", "bounded_repeats", run_bounded_repeats},
    {"Boundaries", "invalid_block_ordering", run_invalid_block_ordering},

    {"Lifecycle", "block_not_ready_suspends", run_block_not_ready_suspends},
    {"Lifecycle", "mode_locked_while_suspended",
     run_mode_locked_while_suspended},
    {"Lifecycle", "state_limit_exhausted_and_recovery",
     run_state_limit_exhausted_and_recovery},
    {"Lifecycle", "interleaved_scanners", run_interleaved_scanners},
    {"Lifecycle", "unsupported_features_rejected",
     run_unsupported_features_rejected},
    {"Lifecycle", "nullable_pattern_rejected",
     run_nullable_pattern_rejected},
    {"Lifecycle", "scratch_reuse_keeps_snippets",
     run_scratch_reuse_keeps_snippets},
    {"Lifecycle", "single_block_matches_legacy",
     run_single_block_matches_legacy},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
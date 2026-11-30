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
// Example for the streaming "contiguous" scan mode.
//
// It builds the same long string used in the contract (one 'A', five thousand
// 'b' bytes and one 'Z') and scans it through 137-byte blocks delivered from a
// single reusable scratch buffer. In legacy mode the /A[bc]*Z/ signature is
// longer than the 4096-byte verification window and straddles many blocks, so
// it is missed; in contiguous mode the streaming engine tracks it across every
// block boundary and reports the full 5002-byte match.
//
// All data is synthetic memory: no processes or on-disk samples are read.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <yara.h>

#define CHUNK_SIZE 137
#define LONG_MATCH_LEN 5002

struct example_ctx
{
  const uint8_t* data;
  size_t size;
  size_t pos;
  uint8_t scratch[256];  // every block is copied into this reusable buffer
  YR_MEMORY_BLOCK block;
  YR_MEMORY_BLOCK_ITERATOR iterator;
};

static const uint8_t* example_fetch(YR_MEMORY_BLOCK* block)
{
  return ((struct example_ctx*) block->context)->scratch;
}

static YR_MEMORY_BLOCK* example_next(YR_MEMORY_BLOCK_ITERATOR* it)
{
  struct example_ctx* ctx = (struct example_ctx*) it->context;
  if (ctx->pos >= ctx->size)
    return NULL;

  size_t n = ctx->size - ctx->pos;
  if (n > CHUNK_SIZE)
    n = CHUNK_SIZE;

  // Overwrite the whole scratch so bytes from the previous block cannot be
  // reached through a stale pointer.
  memset(ctx->scratch, 0, sizeof(ctx->scratch));
  memcpy(ctx->scratch, ctx->data + ctx->pos, n);

  ctx->block.base = ctx->pos;
  ctx->block.size = n;
  ctx->block.context = ctx;
  ctx->block.fetch_data = example_fetch;
  ctx->pos += n;
  return &ctx->block;
}

static YR_MEMORY_BLOCK* example_first(YR_MEMORY_BLOCK_ITERATOR* it)
{
  ((struct example_ctx*) it->context)->pos = 0;
  return example_next(it);
}

static uint64_t example_file_size(YR_MEMORY_BLOCK_ITERATOR* it)
{
  return ((struct example_ctx*) it->context)->size;
}

static int example_callback(
    YR_SCAN_CONTEXT* context,
    int message,
    void* message_data,
    void* user_data)
{
  (void) user_data;
  if (message != CALLBACK_MSG_RULE_MATCHING)
    return CALLBACK_CONTINUE;

  YR_RULE* rule = (YR_RULE*) message_data;
  YR_STRING* string;
  YR_MATCH* match;

  yr_rule_strings_foreach(rule, string)
  {
    yr_string_matches_foreach(context, string, match)
    {
      printf(
          "  %s: start=%lld length=%d retained_prefix=%d\n",
          string->identifier,
          (long long) (match->base + match->offset),
          match->match_length,
          match->data_length);
    }
  }
  return CALLBACK_CONTINUE;
}

int main(void)
{
  int rc = yr_initialize();
  if (rc != ERROR_SUCCESS)
  {
    fprintf(stderr, "yr_initialize failed: %d\n", rc);
    return 1;
  }

  YR_COMPILER* compiler = NULL;
  if (yr_compiler_create(&compiler) != ERROR_SUCCESS)
  {
    yr_finalize();
    return 1;
  }

  const char* rule_source =
      "rule long_span { strings: $rx = /A[bc]*Z/ condition: #rx == 1 }";
  if (yr_compiler_add_string(compiler, rule_source, NULL) != 0)
  {
    fprintf(stderr, "failed to compile rule\n");
    yr_compiler_destroy(compiler);
    yr_finalize();
    return 1;
  }

  YR_RULES* rules = NULL;
  if (yr_compiler_get_rules(compiler, &rules) != ERROR_SUCCESS)
  {
    yr_compiler_destroy(compiler);
    yr_finalize();
    return 1;
  }
  yr_compiler_destroy(compiler);

  uint8_t* data = (uint8_t*) malloc(LONG_MATCH_LEN);
  if (data == NULL)
  {
    yr_rules_destroy(rules);
    yr_finalize();
    return 1;
  }
  data[0] = 'A';
  memset(data + 1, 'b', LONG_MATCH_LEN - 2);
  data[LONG_MATCH_LEN - 1] = 'Z';

  struct example_ctx ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.data = data;
  ctx.size = LONG_MATCH_LEN;
  ctx.iterator.context = &ctx;
  ctx.iterator.first = example_first;
  ctx.iterator.next = example_next;
  ctx.iterator.file_size = example_file_size;
  ctx.iterator.last_error = ERROR_SUCCESS;

  YR_SCANNER* scanner = NULL;
  if (yr_scanner_create(rules, &scanner) != ERROR_SUCCESS)
  {
    free(data);
    yr_rules_destroy(rules);
    yr_finalize();
    return 1;
  }

  // A generous state budget; exhausting it would instead fail the scan with
  // ERROR_TOO_MANY_RE_FIBERS rather than silently dropping a candidate.
  rc = yr_scanner_set_contiguous_mode(scanner, 8192);
  if (rc != ERROR_SUCCESS)
  {
    fprintf(stderr, "yr_scanner_set_contiguous_mode failed: %d\n", rc);
    yr_scanner_destroy(scanner);
    free(data);
    yr_rules_destroy(rules);
    yr_finalize();
    return 1;
  }
  yr_scanner_set_callback(scanner, example_callback, NULL);

  printf(
      "Scanning %d synthetic bytes in %d-byte reusable blocks\n",
      LONG_MATCH_LEN,
      CHUNK_SIZE);

  rc = yr_scanner_scan_mem_blocks(scanner, &ctx.iterator);
  if (rc != ERROR_SUCCESS)
  {
    fprintf(stderr, "scan failed: %d\n", rc);
    yr_scanner_destroy(scanner);
    free(data);
    yr_rules_destroy(rules);
    yr_finalize();
    return 1;
  }

  yr_scanner_destroy(scanner);
  free(data);
  yr_rules_destroy(rules);
  yr_finalize();

  // The exact line the verifier and documentation point at.
  printf("CONTIGUOUS_DEMO length=%d\n", LONG_MATCH_LEN);
  return 0;
}

/*
 * auth_fuzz_main.c - command line front end for the structured auth trace
 * tool.
 *
 *   auth-fuzz replay <file>                  one line of JSON
 *   auth-fuzz campaign <seed> <iters> <dir>  deterministic structured run
 *
 * Exit status: 0 clean, 1 write-policy or content deviation, 2 tool error
 * (malformed input, tracker capacity, I/O failure).
 */

#include "auth_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#define memcpy __auth_hidden_memcpy
#define memmove __auth_hidden_memmove
#define memset __auth_hidden_memset
#include <string.h>
#undef memcpy
#undef memmove
#undef memset

/* Keep the tracker's bulk entry points in the link even when this
 * translation unit is built with -fno-builtin: the instrumented production
 * objects call memcpy/memmove/memset (and their fortified Darwin variants),
 * which are otherwise only weakly referenced. */
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
void auth_trace_keep_bulk(void)
{
  (void) memcpy;
  (void) memmove;
  (void) memset;
}

static int read_line_file(const char *path, char *buf, size_t cap)
{
  FILE *f = fopen(path, "rb");
  size_t n;
  int extra;

  if (!f) return -1;
  n = fread(buf, 1, cap - 1, f);
  extra = fgetc(f) != EOF;
  fclose(f);
  if (extra) return -1;
  buf[n] = 0;
  return 0;
}

static int cmd_replay(const char *path)
{
  char text[2 * AUTH_MAX_MSG + 2 * AUTH_MAX_AAD + 256];
  char err[128];
  char json[1024];
  struct auth_sample sample;
  struct auth_replay_report report;
  int status;

  if (read_line_file(path, text, sizeof text)) {
    fprintf(stderr, "auth-fuzz: cannot read %s\n", path);
    return 2;
  }
  if (auth_sample_parse(text, strlen(text), &sample, err, sizeof err)) {
    fprintf(stderr, "auth-fuzz: bad sample: %s\n", err);
    return 2;
  }
  status = auth_replay_sample(&sample, &auth_production_ops, NULL, &report);
  if (auth_replay_json(&report, json, sizeof json)) {
    fprintf(stderr, "auth-fuzz: report too large\n");
    return 2;
  }
  fputs(json, stdout);
  return status == AUTH_STATUS_CLEAN ? 0
       : status == AUTH_STATUS_VIOLATION ? 1 : 2;
}

static int cmd_campaign(const char *seed_text, const char *iters_text,
                        const char *dir)
{
  uint64_t seed;
  unsigned iterations;
  char *end;
  char json[1024];
  struct auth_campaign_report report;
  int status;

  seed = (uint64_t) strtoull(seed_text, &end, 10);
  if (end == seed_text || *end) {
    fprintf(stderr, "auth-fuzz: bad seed\n");
    return 2;
  }
  iterations = (unsigned) strtoul(iters_text, &end, 10);
  if (end == iters_text || *end) {
    fprintf(stderr, "auth-fuzz: bad iteration count\n");
    return 2;
  }

  status = auth_campaign_run(seed, iterations, dir, &report);
  if (auth_campaign_json(&report, json, sizeof json)) {
    fprintf(stderr, "auth-fuzz: report too large\n");
    return 2;
  }
  fputs(json, stdout);
  return status == AUTH_STATUS_CLEAN ? 0
       : status == AUTH_STATUS_VIOLATION ? 1 : 2;
}

int main(int argc, char **argv)
{
  auth_trace_keep_bulk();
  if (argc == 3 && strcmp(argv[1], "replay") == 0)
    return cmd_replay(argv[2]);
  if (argc == 5 && strcmp(argv[1], "campaign") == 0)
    return cmd_campaign(argv[2], argv[3], argv[4]);
  fprintf(stderr, "usage: %s replay <file>\n"
                  "       %s campaign <seed> <iterations> <directory>\n",
          argv[0], argv[0]);
  return 2;
}

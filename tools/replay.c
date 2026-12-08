/* Replays a generated multipart/form-data upload through the parser,
 * whole and re-chunked, and compares the callback streams.
 *
 *   ./tools/replay            default run
 *   ./tools/replay -t 500     more re-chunk trials
 *   ./tools/replay -s 7       replay a single trial seed verbosely
 */
#include "../multipart_parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BOUNDARY_PARAM "----WebKitFormBoundaryq8ZbX1sLk2vN0aTe"

typedef struct {
  char *p;
  size_t n, cap;
  int last;
} sbuf;

static void sb_put(sbuf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    size_t c = b->cap ? b->cap : 1024;
    while (c < b->n + n + 1) c *= 2;
    b->p = realloc(b->p, c);
    b->cap = c;
  }
  memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void sb_str(sbuf *b, const char *s) { sb_put(b, s, strlen(s)); }

/* event log: data callbacks of the same kind are merged */
static void ev_data(sbuf *b, int kind, const char *at, size_t len) {
  if (b->last != kind) {
    char h[3] = {'\n', (char)kind, ':'};
    sb_put(b, h, 3);
    b->last = kind;
  }
  sb_put(b, at, len);
}
static void ev_note(sbuf *b, int kind) {
  char h[2] = {'\n', (char)kind};
  sb_put(b, h, 2);
  b->last = kind;
}

static int on_hf(multipart_parser *p, const char *at, size_t n) { ev_data(multipart_parser_get_data(p), 'F', at, n); return 0; }
static int on_hv(multipart_parser *p, const char *at, size_t n) { ev_data(multipart_parser_get_data(p), 'V', at, n); return 0; }
static int on_pd(multipart_parser *p, const char *at, size_t n) { ev_data(multipart_parser_get_data(p), 'D', at, n); return 0; }
static int on_begin(multipart_parser *p) { ev_note(multipart_parser_get_data(p), 'B'); return 0; }
static int on_hc(multipart_parser *p) { ev_note(multipart_parser_get_data(p), 'H'); return 0; }
static int on_end(multipart_parser *p) { ev_note(multipart_parser_get_data(p), 'E'); return 0; }
static int on_body_end(multipart_parser *p) { ev_note(multipart_parser_get_data(p), 'Z'); return 0; }

static int on_pd_count(multipart_parser *p, const char *at, size_t n) {
  size_t *t = multipart_parser_get_data(p);
  (void)at;
  *t += n;
  return 0;
}

static multipart_parser_settings settings;
static multipart_parser_settings count_settings;

static unsigned long long rng_state;
static unsigned rnd(void) {
  rng_state = rng_state * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rng_state >> 33);
}

static void field(sbuf *body, const char *name, const char *value) {
  sb_str(body, "--" BOUNDARY_PARAM "\r\n");
  sb_str(body, "Content-Disposition: form-data; name=\"");
  sb_str(body, name);
  sb_str(body, "\"\r\n\r\n");
  sb_str(body, value);
  sb_str(body, "\r\n");
}

static void file_head(sbuf *body, const char *name, const char *fname, const char *ctype) {
  sb_str(body, "--" BOUNDARY_PARAM "\r\n");
  sb_str(body, "Content-Disposition: form-data; name=\"");
  sb_str(body, name);
  sb_str(body, "\"; filename=\"");
  sb_str(body, fname);
  sb_str(body, "\"\r\nContent-Type: ");
  sb_str(body, ctype);
  sb_str(body, "\r\n\r\n");
}

static void make_body(sbuf *body) {
  size_t k;
  char tmp[64];
  rng_state = 20121214ULL;
  field(body, "title", "nightly export");
  field(body, "notes", "line one\r\nline two\r\n--not a delimiter\r\n");
  file_head(body, "attachment", "export.bin", "application/octet-stream");
  for (k = 0; k < 600 * 1024; k++) {
    tmp[0] = (char)(rnd() & 0xff);
    sb_put(body, tmp, 1);
  }
  sb_str(body, "\r\n");
  file_head(body, "log", "run.log", "text/plain");
  for (k = 0; k < 3000; k++) {
    sprintf(tmp, "%06lu ok\r\n", (unsigned long)k);
    sb_str(body, tmp);
    if (k % 97 == 0) sb_str(body, "\r\n------WebKitFormBoundaryq8Zb\r\n");
  }
  sb_str(body, "\r\n");
  field(body, "sha", "9f2c7e1d");
  sb_str(body, "--" BOUNDARY_PARAM "--\r\n");
}

static int feed(multipart_parser *mp, const char *buf, size_t len) {
  return multipart_parser_execute(mp, buf, len) == len ? 0 : -1;
}

static int run_whole(const sbuf *body, sbuf *out) {
  multipart_parser *mp = multipart_parser_init("--" BOUNDARY_PARAM, &settings);
  int rc;
  multipart_parser_set_data(mp, out);
  rc = feed(mp, body->p, body->n);
  multipart_parser_free(mp);
  return rc;
}

/* cut points: a few random cuts plus cuts near delimiters */
static int run_trial(const sbuf *body, unsigned seed, sbuf *out, int verbose) {
  size_t cuts[16];
  size_t ncut = 0, k, j, prev;
  int rc = 0;
  multipart_parser *mp;
  const char *needle = "\r\n--" BOUNDARY_PARAM;
  size_t nlen = strlen(needle);
  size_t delims[16], nd = 0;
  const char *s = body->p;

  for (k = 0; k + nlen <= body->n && nd < 16; k++) {
    if (s[k] == '\r' && memcmp(s + k, needle, nlen) == 0) delims[nd++] = k;
  }
  rng_state = 0x9e3779b97f4a7c15ULL ^ seed;
  ncut = 1 + rnd() % 3;
  for (k = 0; k < ncut; k++) {
    if (rnd() % 2) {
      size_t d = delims[rnd() % nd];
      cuts[k] = d + rnd() % (nlen + 4);
    } else {
      cuts[k] = 1 + rnd() % (body->n - 1);
    }
  }
  for (k = 0; k < ncut; k++)
    for (j = k + 1; j < ncut; j++)
      if (cuts[j] < cuts[k]) { size_t t = cuts[k]; cuts[k] = cuts[j]; cuts[j] = t; }

  mp = multipart_parser_init("--" BOUNDARY_PARAM, &settings);
  multipart_parser_set_data(mp, out);
  prev = 0;
  if (verbose) printf("trial %u cuts:", seed);
  for (k = 0; k <= ncut; k++) {
    size_t end = k < ncut ? cuts[k] : body->n;
    if (verbose && k < ncut) printf(" %lu", (unsigned long)end);
    if (end <= prev) continue;
    if (feed(mp, body->p + prev, end - prev) != 0) rc = -1;
    prev = end;
  }
  if (verbose) printf("\n");
  multipart_parser_free(mp);
  return rc;
}

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static double bench(const sbuf *body, size_t chunk) {
  multipart_parser *mp;
  size_t total = 0, off;
  double t0, t1;
  mp = multipart_parser_init("--" BOUNDARY_PARAM, &count_settings);
  multipart_parser_set_data(mp, &total);
  t0 = now();
  for (off = 0; off < body->n; off += chunk) {
    size_t n = body->n - off < chunk ? body->n - off : chunk;
    multipart_parser_execute(mp, body->p + off, n);
  }
  t1 = now();
  multipart_parser_free(mp);
  return (body->n / 1e6) / (t1 - t0);
}

int main(int argc, char **argv) {
  sbuf body = {0}, ref = {0};
  unsigned trials = 300, single = 0, t, bad = 0, first_bad = 0;
  int have_single = 0, a;

  for (a = 1; a + 1 < argc; a += 2) {
    if (!strcmp(argv[a], "-t")) trials = (unsigned)atoi(argv[a + 1]);
    else if (!strcmp(argv[a], "-s")) { single = (unsigned)atoi(argv[a + 1]); have_single = 1; }
  }

  settings.on_header_field = on_hf;
  settings.on_header_value = on_hv;
  settings.on_part_data = on_pd;
  settings.on_part_data_begin = on_begin;
  settings.on_headers_complete = on_hc;
  settings.on_part_data_end = on_end;
  settings.on_body_end = on_body_end;
  count_settings.on_part_data = on_pd_count;

  make_body(&body);
  if (run_whole(&body, &ref) != 0) {
    printf("whole-buffer parse stopped early\n");
    return 1;
  }

  if (have_single) {
    sbuf out = {0};
    run_trial(&body, single, &out, 1);
    printf("%s (events %lu bytes vs %lu)\n",
           out.n == ref.n && !memcmp(out.p, ref.p, ref.n) ? "identical" : "DIFFERENT",
           (unsigned long)out.n, (unsigned long)ref.n);
    return 0;
  }

  for (t = 1; t <= trials; t++) {
    sbuf out = {0};
    int rc = run_trial(&body, t, &out, 0);
    if (rc != 0 || out.n != ref.n || memcmp(out.p, ref.p, ref.n) != 0) {
      if (!bad) first_bad = t;
      bad++;
    }
    free(out.p);
  }
  printf("body %lu bytes, %u re-chunked replays: %u identical, %u different",
         (unsigned long)body.n, trials, trials - bad, bad);
  if (bad) printf(" (first: -s %u)", first_bad);
  printf("\n");

  printf("throughput  whole: %8.1f MB/s\n", bench(&body, body.n));
  printf("throughput  64KiB: %8.1f MB/s\n", bench(&body, 65536));
  printf("throughput  1460B: %8.1f MB/s\n", bench(&body, 1460));
  printf("throughput   256B: %8.1f MB/s\n", bench(&body, 256));
  free(body.p);
  free(ref.p);
  return 0;
}

/* Aggressive correctness fuzzer + benchmark for multipart_parser.
 * Not part of the library: the library itself stays one .c + one .h.
 *
 *   ./tools/fuzz            exhaustive cuts + random chunking fuzz
 *   ./tools/fuzz -b          2 MiB throughput benchmark
 */
#include "../multipart_parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
  char *p;
  size_t n, cap;
  int last;
  /* unmerged event stream: each event prefixed with kind byte + 8-byte len */
  char *ev;
  size_t evn, evcap;
} rec;

static void *xmalloc(size_t n) {
  void *q = malloc(n ? n : 1);
  if (!q) { fprintf(stderr, "oom\n"); exit(2); }
  return q;
}
static void *xrealloc(void *q, size_t n) {
  void *r = realloc(q, n);
  if (!r) { fprintf(stderr, "oom\n"); exit(2); }
  return r;
}

static void put(char **p, size_t *n, size_t *cap, const char *s, size_t k) {
  if (*n + k > *cap) {
    size_t c = *cap ? *cap : 256;
    while (c < *n + k) c *= 2;
    *p = xrealloc(*p, c);
    *cap = c;
  }
  memcpy(*p + *n, s, k);
  *n += k;
}
static void str(rec *b, const char *s) { put(&b->p, &b->n, &b->cap, s, strlen(s)); }
static void byte(rec *b, char c) { put(&b->p, &b->n, &b->cap, &c, 1); }

static void ev(rec *r, int kind, const char *at, size_t len) {
  unsigned char hdr[9];
  hdr[0] = (unsigned char)kind;
  memcpy(hdr + 1, &len, 8);
  put(&r->ev, &r->evn, &r->evcap, (char *)hdr, 9);
  put(&r->ev, &r->evn, &r->evcap, at, len);
  r->last = kind;
}
static void note(rec *r, int kind) {
  unsigned char h = (unsigned char)kind;
  put(&r->ev, &r->evn, &r->evcap, (char *)&h, 1);
  r->last = kind;
}

static int cb_f(multipart_parser *p, const char *a, size_t n) { ev(multipart_parser_get_data(p), 'F', a, n); return 0; }
static int cb_v(multipart_parser *p, const char *a, size_t n) { ev(multipart_parser_get_data(p), 'V', a, n); return 0; }
static int cb_d(multipart_parser *p, const char *a, size_t n) { ev(multipart_parser_get_data(p), 'D', a, n); return 0; }
static int cb_b(multipart_parser *p) { note(multipart_parser_get_data(p), 'B'); return 0; }
static int cb_h(multipart_parser *p) { note(multipart_parser_get_data(p), 'H'); return 0; }
static int cb_e(multipart_parser *p) { note(multipart_parser_get_data(p), 'E'); return 0; }
static int cb_z(multipart_parser *p) { note(multipart_parser_get_data(p), 'Z'); return 0; }

static multipart_parser_settings settings;

static unsigned long long rng_state;
static unsigned rnd(void) {
  rng_state = rng_state * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rng_state >> 33);
}

static rec parse_whole(const char *boundary, const rec *body) {
  rec out;
  multipart_parser *mp = multipart_parser_init(boundary, &settings);
  memset(&out, 0, sizeof(out));
  multipart_parser_set_data(mp, &out);
  if (multipart_parser_execute(mp, body->p, body->n) != body->n) {
    fprintf(stderr, "whole parse stopped early\n");
    exit(2);
  }
  multipart_parser_free(mp);
  return out;
}

/* feed with an explicit list of chunk sizes; returns 0 on full consumption */
static int parse_chunks(const char *boundary, const rec *body,
                        const size_t *cuts, size_t ncut, rec *out) {
  multipart_parser *mp;
  size_t k, prev = 0;
  int rc = 0;
  memset(out, 0, sizeof(*out));
  mp = multipart_parser_init(boundary, &settings);
  multipart_parser_set_data(mp, out);
  for (k = 0; k <= ncut; k++) {
    size_t end = k < ncut ? cuts[k] : body->n;
    size_t r;
    if (end <= prev) continue;
    r = multipart_parser_execute(mp, body->p + prev, end - prev);
    if (r != end - prev) rc = -1;
    prev = end;
  }
  multipart_parser_free(mp);
  return rc;
}

/*
 * Normalize the raw event log into the replay-tool stream format: a data run
 * is emitted as '\n' kind ':' bytes (adjacent data callbacks of the same
 * kind are merged, since data callback segmentation is allowed to differ),
 * a notify event as '\n' kind. Ordering and notify boundaries are preserved.
 */
static char *grow(char *q, size_t *cap, size_t need) {
  size_t c = *cap ? *cap : 64;
  while (c < need) c *= 2;
  *cap = c;
  return xrealloc(q, c);
}

static char *normalize(const rec *r, size_t *out_len) {
  char *q = NULL;
  size_t n = 0, cap = 0, pos = 0;
  int last = 0;
  while (pos < r->evn) {
    int kind = (unsigned char)r->ev[pos];
    if (kind == 'F' || kind == 'V' || kind == 'D') {
      size_t ln;
      memcpy(&ln, r->ev + pos + 1, 8);
      if (last != kind) {
        if (n + 3 > cap) q = grow(q, &cap, n + 3);
        q[n++] = '\n'; q[n++] = (char)kind; q[n++] = ':';
        last = kind;
      }
      if (n + ln > cap) q = grow(q, &cap, n + ln);
      memcpy(q + n, r->ev + pos + 9, ln);
      n += ln;
      pos += 9 + ln;
    } else {
      if (n + 2 > cap) q = grow(q, &cap, n + 2);
      q[n++] = '\n'; q[n++] = (char)kind;
      last = kind;
      pos += 1;
    }
  }
  *out_len = n;
  return q;
}

static int same_stream(const rec *a, const rec *b) {
  size_t na, nb;
  char *qa = normalize(a, &na);
  char *qb = normalize(b, &nb);
  int eq = na == nb && (na == 0 || memcmp(qa, qb, na) == 0);
  free(qa);
  free(qb);
  return eq;
}

static unsigned failures = 0;

static void check(const char *tag, const char *boundary, const rec *body,
                  const size_t *cuts, size_t ncut) {
  rec ref = parse_whole(boundary, body);
  rec got;
  int rc = parse_chunks(boundary, body, cuts, ncut, &got);
  if (rc != 0 || !same_stream(&ref, &got)) {
    failures++;
    if (failures <= 10)
      printf("FAIL %s: rc=%d ref_ev=%lu got_ev=%lu\n", tag, rc,
             (unsigned long)ref.evn, (unsigned long)got.evn);
  }
  free(ref.ev); free(got.ev); free(got.p);
}

/* every possible single cut point, then every pair of cuts for small bodies */
static void exhaustive(const char *tag, const char *boundary, const rec *body) {
  size_t c1, c2;
  size_t cuts[2];
  for (c1 = 1; c1 < body->n; c1++) {
    cuts[0] = c1;
    check(tag, boundary, body, cuts, 1);
  }
  if (body->n <= 400) {
    for (c1 = 1; c1 < body->n; c1++)
      for (c2 = c1 + 1; c2 < body->n; c2++) {
        cuts[0] = c1; cuts[1] = c2;
        check(tag, boundary, body, cuts, 2);
      }
  }
}

static void random_chunks(const char *tag, const char *boundary, const rec *body,
                          unsigned rounds, unsigned max_chunk) {
  size_t *cuts = xmalloc(sizeof(size_t) * (body->n + 2));
  unsigned t;
  for (t = 0; t < rounds; t++) {
    size_t ncut = 0, pos = 0;
    while (pos < body->n) {
      size_t step = 1 + (max_chunk > 1 ? rnd() % max_chunk : 0);
      pos += step;
      if (pos < body->n) cuts[ncut++] = pos;
    }
    check(tag, boundary, body, cuts, ncut);
  }
  free(cuts);
}

/* one body per boundary length / shape */
static void make_body(rec *b, const char *boundary, int adversarial) {
  size_t k;
  memset(b, 0, sizeof(*b));
  str(b, boundary); str(b, "\r\n");
  str(b, "Content-Disposition: form-data; name=\"a\"\r\n\r\n");
  /* empty part */
  str(b, "\r\n");

  str(b, boundary); str(b, "\r\n");
  str(b, "Content-Disposition: form-data; name=\"b\"\r\n");
  str(b, "X-Trim:   value with spaces  \r\n\r\n");
  str(b, "plain text value\r\n");

  str(b, boundary); str(b, "\r\n");
  str(b, "Content-Disposition: form-data; name=\"f\"; filename=\"x.bin\"\r\n");
  str(b, "Content-Type: application/octet-stream\r\n\r\n");
  for (k = 0; k < 5000; k++) {
    if (adversarial && k % 50 == 0) {
      /* partial delimiter prefixes and boundary look-alikes at all offsets */
      size_t j;
      str(b, "\r\n--");
      for (j = 0; j < strlen(boundary) + 3 && j < 40; j++) byte(b, boundary[j % strlen(boundary)]);
      byte(b, 'Z');
    }
    if (adversarial && k % 37 == 0) str(b, "\r\n\r\n--");
    byte(b, (char)(rnd() & 0xff));
  }
  /* data ending right before its CRLF delimiter, plus CR-heavy tail */
  str(b, "\r\r\r\n");

  str(b, boundary); str(b, "\r\n\r\n");
  str(b, "last");
  str(b, "\r\n"); str(b, boundary); str(b, "--\r\n");
}

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static size_t bench_bytes;
static int bench_cb(multipart_parser *p, const char *at, size_t n) {
  size_t *t = multipart_parser_get_data(p);
  (void)at;
  *t += n;
  return 0;
}

static void bench_run(const char *boundary, const rec *body, size_t chunk) {
  multipart_parser_settings cs;
  multipart_parser *mp;
  size_t off, total = 0;
  double t0, t1;
  memset(&cs, 0, sizeof(cs));
  cs.on_part_data = bench_cb;
  mp = multipart_parser_init(boundary, &cs);
  multipart_parser_set_data(mp, &total);
  t0 = now();
  for (off = 0; off < body->n; off += chunk) {
    size_t n = body->n - off < chunk ? body->n - off : chunk;
    multipart_parser_execute(mp, body->p + off, n);
  }
  t1 = now();
  multipart_parser_free(mp);
  if (total != bench_bytes) {
    printf("bench chunk %lu: byte count mismatch %lu vs %lu\n",
           (unsigned long)chunk, (unsigned long)total,
           (unsigned long)bench_bytes);
    failures++;
  }
  printf("throughput %7luB: %8.1f MB/s\n", (unsigned long)chunk,
         (body->n / 1e6) / (t1 - t0));
}

int main(int argc, char **argv) {
  static const char *base[] = {
    "x",
    "ab",
    "-",
    "--WebKitFormBoundaryq8ZbX1sLk2vN0aTe",
    "0123456789abcdef0123456789abcdef0123456789abcdef"
  };
  const char *boundaries[5];
  char full[5][80];
  size_t bi;
  for (bi = 0; bi < 5; bi++) {
    full[bi][0] = '-'; full[bi][1] = '-';
    strcpy(full[bi] + 2, base[bi]);
    boundaries[bi] = full[bi];
  }
  int do_bench = argc > 1 && !strcmp(argv[1], "-b");

  memset(&settings, 0, sizeof(settings));
  settings.on_header_field = cb_f;
  settings.on_header_value = cb_v;
  settings.on_part_data = cb_d;
  settings.on_part_data_begin = cb_b;
  settings.on_headers_complete = cb_h;
  settings.on_part_data_end = cb_e;
  settings.on_body_end = cb_z;

  rng_state = 123456789ULL;

  if (do_bench) {
    rec body;
    char bnd[] = "----WebKitFormBoundaryq8ZbX1sLk2vN0aTe"; (void)0;
    size_t k;
    memset(&body, 0, sizeof(body));
    str(&body, bnd); str(&body, "\r\n");
    str(&body, "Content-Disposition: form-data; name=\"f\"; filename=\"big.bin\"\r\n");
    str(&body, "Content-Type: application/octet-stream\r\n\r\n");
    {
      char *q = xmalloc(2 * 1024 * 1024 + 64);
      for (k = 0; k < 2 * 1024 * 1024; k++) q[k] = (char)(rnd() & 0xff);
      put(&body.p, &body.n, &body.cap, q, 2 * 1024 * 1024);
      free(q);
    }
    str(&body, "\r\n"); str(&body, bnd); str(&body, "--\r\n");
    bench_bytes = 2 * 1024 * 1024;
    bench_run(bnd, &body, body.n);
    bench_run(bnd, &body, 16 * 1024);
    bench_run(bnd, &body, 1460);
    bench_run(bnd, &body, 256);
    free(body.p);
    return failures ? 1 : 0;
  }

  for (bi = 0; bi < sizeof(boundaries) / sizeof(boundaries[0]); bi++) {
    rec body;
    char tag[64];
    snprintf(tag, sizeof(tag), "bnd=%zu", strlen(boundaries[bi]));
    make_body(&body, boundaries[bi], 1);
    exhaustive(tag, boundaries[bi], &body);
    random_chunks(tag, boundaries[bi], &body, 2000, 1);     /* all 1-byte feeds */
    random_chunks(tag, boundaries[bi], &body, 2000, 3);
    random_chunks(tag, boundaries[bi], &body, 2000, 64);
    random_chunks(tag, boundaries[bi], &body, 500, 4096);
    free(body.p);

    make_body(&body, boundaries[bi], 0);
    exhaustive(tag, boundaries[bi], &body);
    random_chunks(tag, boundaries[bi], &body, 1000, 7);
    free(body.p);
  }

  if (failures == 0)
    printf("all fuzz checks passed (exhaustive cuts + random chunkings, "
           "unmerged callback streams)\n");
  else
    printf("%u FAILURES\n", failures);
  return failures ? 1 : 0;
}

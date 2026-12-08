/*
 * feedstat: feed a JSON text (or a stream of them) to yajl in fixed size
 * blocks, the way a socket reader would, and report what the parser cost.
 *
 *   feedstat [-b blocksize] file
 */
#include <yajl/yajl_parse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

typedef struct { unsigned long calls; long live; } stats;

static void * st_malloc(void * ctx, size_t sz) {
    size_t * p = malloc(sz + sizeof(size_t) * 2);
    ((stats *) ctx)->calls++; ((stats *) ctx)->live += sz;
    p[0] = sz; return p + 2;
}
static void st_free(void * ctx, void * ptr) {
    size_t * p = (size_t *) ptr - 2;
    ((stats *) ctx)->live -= p[0]; free(p);
}
static void * st_realloc(void * ctx, void * ptr, size_t sz) {
    size_t * p;
    if (ptr == NULL) return st_malloc(ctx, sz);
    p = (size_t *) ptr - 2;
    ((stats *) ctx)->calls++; ((stats *) ctx)->live += (long) sz - (long) p[0];
    p = realloc(p, sz + sizeof(size_t) * 2); p[0] = sz; return p + 2;
}

static unsigned long values;
static int cb_null(void * c) { values++; return 1; }
static int cb_bool(void * c, int b) { values++; return 1; }
static int cb_int(void * c, long long i) { values++; return 1; }
static int cb_dbl(void * c, double d) { values++; return 1; }
static int cb_str(void * c, const unsigned char * s, size_t l) { values++; return 1; }
static int cb_key(void * c, const unsigned char * s, size_t l) { return 1; }
static int cb_nop(void * c) { return 1; }
static yajl_callbacks cbs = { cb_null, cb_bool, cb_int, cb_dbl, NULL, cb_str,
                              cb_nop, cb_key, cb_nop, cb_nop, cb_nop };

int main(int argc, char ** argv)
{
    size_t block = 4096, len, off;
    unsigned char * data;
    stats st = { 0, 0 };
    yajl_alloc_funcs af = { st_malloc, st_realloc, st_free, &st };
    yajl_handle h;
    yajl_status s = yajl_status_ok;
    struct timeval t0, t1;
    unsigned long calls0;
    FILE * f;
    int i = 1;

    if (argc > 2 && !strcmp(argv[1], "-b")) { block = (size_t) atol(argv[2]); i = 3; }
    if (i >= argc || block == 0) { fprintf(stderr, "usage: %s [-b blocksize] file\n", argv[0]); return 2; }
    f = fopen(argv[i], "rb");
    if (!f) { perror(argv[i]); return 2; }
    fseek(f, 0, SEEK_END); len = (size_t) ftell(f); fseek(f, 0, SEEK_SET);
    data = malloc(len ? len : 1);
    if (fread(data, 1, len, f) != len) { perror("read"); return 2; }
    fclose(f);

    h = yajl_alloc(&cbs, &af, NULL);
    yajl_config(h, yajl_allow_multiple_values, 1);
    calls0 = st.calls;
    gettimeofday(&t0, NULL);
    for (off = 0; off < len && s == yajl_status_ok; off += block) {
        size_t n = len - off < block ? len - off : block;
        s = yajl_parse(h, data + off, n);
    }
    if (s == yajl_status_ok) s = yajl_complete_parse(h);
    gettimeofday(&t1, NULL);

    if (s != yajl_status_ok) {
        unsigned char * e = yajl_get_error(h, 0, NULL, 0);
        fprintf(stderr, "%s", (char *) e);
        yajl_free_error(h, e);
    }
    printf("%-28s block=%-5zu bytes=%-8zu values=%-7lu allocs=%-7lu allocs/KiB=%-8.2f held=%-8ld ms=%.2f\n",
           argv[i], block, len, values, st.calls - calls0,
           len ? (st.calls - calls0) * 1024.0 / len : 0.0, st.live,
           (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_usec - t0.tv_usec) / 1e3);
    yajl_free(h);
    free(data);
    return s == yajl_status_ok ? 0 : 1;
}

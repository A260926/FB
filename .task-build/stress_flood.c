// White-box randomized stress for the flood guard. Build artifact only
// (not part of the delivered tests/ suite). Includes hashmap.c directly so
// it can inspect the Robin Hood dib invariant and internal representation.

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "../hashmap.h"
#include "../hashmap.c"

struct kv {
    int key;
    int val;
};

static int cmp_kv(const void *a, const void *b, void *u) {
    (void)u;
    const struct kv *x = (const struct kv *)a;
    const struct kv *y = (const struct kv *)b;
    return (x->key > y->key) - (x->key < y->key);
}

static uint64_t h_const0(const void *a, uint64_t s0, uint64_t s1) {
    (void)a; (void)s0; (void)s1;
    return 0;
}
static uint64_t h_mix(const void *a, uint64_t s0, uint64_t s1) {
    (void)s0; (void)s1;
    uint32_t k = (uint32_t)((const struct kv *)a)->key;
    return (uint64_t)(k * 2654435761u + 0x9e3779b9u);
}
static uint64_t h_mod5(const void *a, uint64_t s0, uint64_t s1) {
    (void)s0; (void)s1;
    return (uint64_t)(((const struct kv *)a)->key % 5 + 1);
}
static uint64_t h_mod3(const void *a, uint64_t s0, uint64_t s1) {
    (void)s0; (void)s1;
    return (uint64_t)(((const struct kv *)a)->key % 3);
}

struct model_entry { int key; int val; };
static struct model_entry model[512];
static size_t nmodel;

static int model_find(int key) {
    for (size_t i = 0; i < nmodel; i++)
        if (model[i].key == key) return (int)i;
    return -1;
}
static void model_set(int key, int val) {
    int i = model_find(key);
    if (i >= 0) model[i].val = val;
    else model[nmodel++] = (struct model_entry){key, val};
}
static int model_delete(int key) {
    int i = model_find(key);
    if (i < 0) return 0;
    int v = model[i].val;
    model[i] = model[--nmodel];
    return v;
}

static int seen_keys[512];
static size_t nseen;
static bool collect_cb(const void *item, void *udata) {
    (void)udata;
    if (nseen < 512) seen_keys[nseen++] = ((const struct kv *)item)->key;
    return true;
}

static int cmp_int(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

static int check_multiset(const int *got, size_t ngot) {
    int a[512], b[512];
    if (ngot != nmodel || nmodel > 512) return 1;
    memcpy(a, got, ngot * sizeof(int));
    for (size_t i = 0; i < nmodel; i++) b[i] = model[i].key;
    qsort(a, ngot, sizeof(int), cmp_int);
    qsort(b, nmodel, sizeof(int), cmp_int);
    for (size_t i = 0; i < nmodel; i++)
        if (a[i] != b[i]) return 1;
    return 0;
}

static size_t log2u_stress(size_t n) {
    size_t l = 0;
    while (n > 1) { n >>= 1; l++; }
    return l;
}

/* rh_max_dib and bucket_at come from the included hashmap.c. */

static int verify(struct hashmap *m, const char *tag, unsigned seed) {
    if (hashmap_count(m) != nmodel) {
        printf("FAIL count=%zu model=%zu %s seed=%u\n",
               hashmap_count(m), nmodel, tag, seed);
        return 1;
    }
    for (size_t i = 0; i < nmodel; i++) {
        struct kv k = {model[i].key, 0};
        const struct kv *p = hashmap_get(m, &k);
        if (!p || p->val != model[i].val) {
            printf("FAIL get key=%d %s seed=%u\n", model[i].key, tag, seed);
            return 1;
        }
    }
    nseen = 0;
    if (!hashmap_scan(m, collect_cb, NULL) || check_multiset(seen_keys, nseen)) {
        printf("FAIL scan multiset %s seed=%u nseen=%zu\n", tag, seed, nseen);
        return 1;
    }
    size_t cursor = 0, niter = 0;
    void *item;
    int itkeys[512];
    while (hashmap_iter(m, &cursor, &item)) {
        if (niter < 512) itkeys[niter] = ((const struct kv *)item)->key;
        niter++;
    }
    if (check_multiset(itkeys, niter)) {
        printf("FAIL iter multiset %s seed=%u niter=%zu\n", tag, seed, niter);
        return 1;
    }
    if (m->flood) {
        if (hashmap_nbuckets(m) != 0 || hashmap_probe(m, 0) != NULL ||
            hashmap_bucket_item(m, 0) != NULL) {
            printf("FAIL flood accessors %s seed=%u\n", tag, seed);
            return 1;
        }
        if (flood_height(m->flood) > 2 * (log2u_stress(nmodel) + 2) + 2) {
            printf("FAIL tree unbalanced height=%zu n=%zu\n",
                   flood_height(m->flood), nmodel);
            return 1;
        }
    } else if (m->flood_limit != 0) {
        size_t mx = rh_max_dib(m);
        if (mx > m->flood_limit) {
            printf("FAIL RH dib max=%zu > limit=%zu %s seed=%u\n",
                   mx, m->flood_limit, tag, seed);
            return 1;
        }
    }
    return 0;
}

struct mode_def { const char *name; uint64_t (*hash)(const void *, uint64_t, uint64_t); };

int main(void) {
    struct mode_def modes[] = {
        {"const0", h_const0}, {"mix", h_mix},
        {"mod5", h_mod5}, {"mod3", h_mod3},
    };
    for (int trial = 0; trial < 120; trial++) {
        int mi = trial % 4;
        unsigned seed = 7000u + (unsigned)trial * 131u;
        srand(seed);
        nmodel = 0;
        bool protect = (rand() % 100) < 85;
        size_t lim = 1 + (size_t)(rand() % 8);
        int keyrange = 12 + rand() % 40;

        struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                        modes[mi].hash, cmp_kv, NULL, NULL);
        if (!m) { printf("FAIL new\n"); return 1; }
        if (protect && !hashmap_set_flood_limit(m, lim)) {
            printf("FAIL set limit\n"); return 1;
        }

        for (int op = 0; op < 900; op++) {
            int r = rand() % 100;
            int key = rand() % keyrange;
            if (r < 45) {
                int val = rand() % 100000;
                struct kv v = {key, val};
                const void *old = hashmap_set(m, &v);
                int idx = model_find(key);
                if (idx >= 0) {
                    const struct kv *o = (const struct kv *)old;
                    if (!old || o->key != key || o->val != model[idx].val) {
                        printf("FAIL replace old key=%d %s seed=%u op=%d\n",
                               key, modes[mi].name, seed, op);
                        return 1;
                    }
                } else if (old) {
                    printf("FAIL new returned old %s seed=%u\n",
                           modes[mi].name, seed);
                    return 1;
                }
                model_set(key, val);
            } else if (r < 70) {
                struct kv k = {key, 0};
                const struct kv *p = hashmap_get(m, &k);
                int idx = model_find(key);
                if (idx < 0) {
                    if (p) { printf("FAIL get absent %s seed=%u\n", modes[mi].name, seed); return 1; }
                } else if (!p || p->val != model[idx].val) {
                    printf("FAIL get value %s seed=%u key=%d\n", modes[mi].name, seed, key);
                    return 1;
                }
            } else if (r < 88) {
                struct kv k = {key, 0};
                const void *d = hashmap_delete(m, &k);
                int idx = model_find(key);
                if (idx < 0) {
                    if (d) { printf("FAIL delete absent %s seed=%u\n", modes[mi].name, seed); return 1; }
                } else {
                    const struct kv *o = (const struct kv *)d;
                    if (!d || o->key != key || o->val != model[idx].val) {
                        printf("FAIL delete old %s seed=%u key=%d\n", modes[mi].name, seed, key);
                        return 1;
                    }
                    model_delete(key);
                }
            } else {
                hashmap_clear(m, (rand() & 1) != 0);
                nmodel = 0;
                if (hashmap_flooded(m)) { printf("FAIL flooded after clear\n"); return 1; }
                if (protect && m->flood_limit != lim) {
                    printf("FAIL limit lost after clear\n"); return 1;
                }
            }
            if (!m->flood && m->flood_limit != 0) {
                size_t mx = rh_max_dib(m);
                if (mx > m->flood_limit) {
                    printf("FAIL live dib %zu > %zu %s seed=%u op=%d\n",
                           mx, m->flood_limit, modes[mi].name, seed, op);
                    return 1;
                }
            }
            if (op % 150 == 0 && verify(m, modes[mi].name, seed)) return 1;
        }
        if (verify(m, modes[mi].name, seed)) return 1;
        hashmap_free(m);
    }
    printf("STRESS_OK trials=120 ops=900\n");
    return 0;
}

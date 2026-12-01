// Regression suite for the optional HashDoS flood guard.
//
// This file is linked with task_support/driver.c (which provides main and
// the TASK_CHECK reporter). It registers the three required groups:
//   collisions  - constant-hash collision complexity witnessed with
//                 comparison counts (logarithmic after transition vs the
//                 linear Robin Hood scan), plus enumeration/accessor rules
//   transition  - migration work/structure counts, balanced height,
//                 clear/update_cap behaviour, configuration retention and
//                 both hash entry points
//   ownership   - per-allocation-point migration failure retry, later
//                 insertion OOM retry, spare lifetime and elfree counts
//
// All inputs are constructed locally; no timing thresholds are used.

#include "task_support/check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "hashmap.h"

/*---------------------------------------------------------------------------*/
/* Shared fixtures                                                           */
/*---------------------------------------------------------------------------*/

struct kv {
    int key;
    int value;
};

struct cmp_counter {
    size_t calls;
};

static int compare_kv(const void *a, const void *b, void *udata) {
    struct cmp_counter *c = (struct cmp_counter *)udata;
    if (c) c->calls++;
    int ka = ((const struct kv *)a)->key;
    int kb = ((const struct kv *)b)->key;
    return (ka > kb) - (ka < kb);
}

static uint64_t hash_constant_zero(const void *item, uint64_t seed0,
                                  uint64_t seed1) {
    (void)item;
    (void)seed0;
    (void)seed1;
    return 0;  // every key has ideal bucket 0: a synthetic collision storm
}

struct key_collector {
    int *keys;
    size_t count;
    size_t cap;
    bool ascending;
};

static bool collect_keys(const void *item, void *udata) {
    struct key_collector *c = (struct key_collector *)udata;
    int k = ((const struct kv *)item)->key;
    if (c->count < c->cap) {
        c->keys[c->count] = k;
    }
    if (c->count >= 1 && c->count < c->cap && k < c->keys[c->count - 1]) {
        c->ascending = false;
    }
    c->count++;
    return true;
}

static size_t enumerate_via_iter(struct hashmap *m, int *out, size_t cap) {
    size_t cursor = 0;
    size_t n = 0;
    void *item;
    while (hashmap_iter(m, &cursor, &item)) {
        if (n < cap) out[n] = ((const struct kv *)item)->key;
        n++;
    }
    return n;
}

static bool is_ascending(const int *keys, size_t n) {
    for (size_t i = 1; i < n; i++) {
        if (keys[i - 1] > keys[i]) return false;
    }
    return true;
}

static size_t log2u(size_t n) {
    size_t l = 0;
    while (n > 1) {
        n >>= 1;
        l++;
    }
    return l;
}

/*---------------------------------------------------------------------------*/
/* Tracked allocator with per-point failure injection                        */
/*---------------------------------------------------------------------------*/

static size_t g_alloc_seq;
static size_t g_fail_at_seq;   // fail the g_alloc_seq-th allocation (1-based)
static int g_fail_next_once;   // fail the very next allocation once
static size_t g_live_allocs;

static void *track_malloc(size_t n) {
    g_alloc_seq++;
    if (g_fail_at_seq != 0 && g_alloc_seq == g_fail_at_seq) return NULL;
    if (g_fail_next_once) {
        g_fail_next_once = 0;
        return NULL;
    }
    void *p = malloc(sizeof(size_t) + n);
    if (!p) return NULL;
    *(size_t *)p = n;
    g_live_allocs++;
    return (char *)p + sizeof(size_t);
}

static void *track_realloc(void *p, size_t n) {
    if (!p) return track_malloc(n);
    void *np = realloc((char *)p - sizeof(size_t), sizeof(size_t) + n);
    if (!np) return NULL;
    *(size_t *)np = n;
    return (char *)np + sizeof(size_t);
}

static void track_free(void *p) {
    if (!p) return;
    free((char *)p - sizeof(size_t));
    g_live_allocs--;
}

/*---------------------------------------------------------------------------*/
/* Group: collisions                                                         */
/*---------------------------------------------------------------------------*/

static int case_collisions_log_complexity(void) {
    struct cmp_counter cmpstat = {0};
    const size_t N = 300;
    int scan_keys[512];
    int iter_keys[512];

    struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL,
                                    &cmpstat);
    TASK_CHECK(m != NULL);
    TASK_CHECK(hashmap_set_flood_limit(m, 8));
    TASK_CHECK(!hashmap_flooded(m));

    for (size_t i = 0; i < N; i++) {
        struct kv v = {(int)i, (int)(i * 10 + 1)};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_oom(m));
        if (i < 8) {
            TASK_CHECK(!hashmap_flooded(m));  // dibs 1..8 stay within limit
        } else if (i == 8) {
            TASK_CHECK(hashmap_flooded(m));   // 9th would reach dib 9
        }
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == N);

    // Bucket-facing API contract in the ordered representation.
    TASK_CHECK(hashmap_nbuckets(m) == 0);
    TASK_CHECK(hashmap_probe(m, 0) == NULL);
    TASK_CHECK(hashmap_probe(m, UINT64_MAX) == NULL);
    TASK_CHECK(hashmap_bucket_item(m, 0) == NULL);
    TASK_CHECK(hashmap_bucket_item(m, 12345) == NULL);

    // Every key/value is intact after migration and later tree inserts.
    for (size_t i = 0; i < N; i++) {
        struct kv k = {(int)i, 0};
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL);
        TASK_CHECK(p->value == (int)(i * 10 + 1));
    }

    // Comparison counts for lookups must be logarithmic, not cluster-length.
    size_t max_present = 0, max_miss = 0;
    for (size_t i = 0; i < N; i++) {
        struct kv k = {(int)(i * 7u % N), 0};  // coprime stride: all keys
        cmpstat.calls = 0;
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL);
        if (cmpstat.calls > max_present) max_present = cmpstat.calls;
    }
    for (size_t i = 0; i < 64; i++) {
        struct kv k = {(int)(N + i * 3 + 1), 0};
        cmpstat.calls = 0;
        TASK_CHECK(hashmap_get(m, &k) == NULL);
        if (cmpstat.calls > max_miss) max_miss = cmpstat.calls;
    }
    // AVL height for 300 records is at most 11; the bound below is generous
    // but an order of magnitude below the linear witness.
    TASK_CHECK(max_present <= 24);
    TASK_CHECK(max_miss <= 24);
    TASK_CHECK(max_miss < N / 4);
    printf("COLLISIONS protected N=%zu max_present_compares=%zu "
           "max_miss_compares=%zu height=%zu work=%zu\n",
           N, max_present, max_miss, hashmap_flood_height(m),
           hashmap_flood_work(m));

    // Contrast: an unprotected map with the same constant hash scans the
    // entire collision cluster for both misses and the last key.
    struct cmp_counter c2 = {0};
    struct hashmap *u = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL, &c2);
    TASK_CHECK(u != NULL);
    for (size_t i = 0; i < N; i++) {
        struct kv v = {(int)i, (int)i};
        TASK_CHECK(hashmap_set(u, &v) == NULL);
        TASK_CHECK(!hashmap_oom(u));
    }
    TASK_CHECK(!hashmap_flooded(u));
    {
        struct kv miss = {99999, 0};
        c2.calls = 0;
        TASK_CHECK(hashmap_get(u, &miss) == NULL);
        TASK_CHECK(c2.calls == N);  // every colliding key compared
    }
    {
        struct kv last = {(int)(N - 1), 0};
        c2.calls = 0;
        const struct kv *p = hashmap_get(u, &last);
        TASK_CHECK(p != NULL && p->key == (int)(N - 1));
        TASK_CHECK(c2.calls == N);
    }
    printf("COLLISIONS unprotected linear witness miss_compares=%zu N=%zu\n",
           (size_t)N, N);
    hashmap_free(u);

    // scan enumerates every key exactly once, in ascending key order.
    {
        struct key_collector col = {scan_keys, 0,
                                    sizeof(scan_keys) / sizeof(scan_keys[0]),
                                    true};
        TASK_CHECK(hashmap_scan(m, collect_keys, &col));
        TASK_CHECK(col.count == N);
        TASK_CHECK(col.ascending);
        TASK_CHECK(is_ascending(scan_keys, N));
        for (size_t i = 0; i < N; i++) TASK_CHECK(scan_keys[i] == (int)i);
    }

    // hashmap_iter does the same via the cursor API.
    {
        size_t n = enumerate_via_iter(m, iter_keys,
                                      sizeof(iter_keys) / sizeof(iter_keys[0]));
        TASK_CHECK(n == N);
        TASK_CHECK(is_ascending(iter_keys, n));
        for (size_t i = 0; i < N; i++) TASK_CHECK(iter_keys[i] == (int)i);
    }

    // Both _with_hash entries are served by the ordered tree and keep the
    // count/value contract.
    {
        struct kv missing = {12345, 0};
        TASK_CHECK(hashmap_get_with_hash(m, &missing, 0) == NULL);
        struct kv add = {12345, 777};
        TASK_CHECK(hashmap_set_with_hash(m, &add, 0) == NULL);
        TASK_CHECK(hashmap_count(m) == N + 1);
        struct kv gk = {12345, 0};
        const struct kv *gp = hashmap_get_with_hash(m, &gk, 0);
        TASK_CHECK(gp != NULL && gp->value == 777);
        const struct kv *dl = hashmap_delete_with_hash(m, &gk, 0);
        TASK_CHECK(dl != NULL && dl->key == 12345 && dl->value == 777);
        TASK_CHECK(hashmap_count(m) == N);
        TASK_CHECK(hashmap_get_with_hash(m, &gk, 0) == NULL);
    }

    // Replacement through the ordinary entry returns the old spare value.
    {
        struct kv rep = {5, 555};
        const void *old = hashmap_set(m, &rep);
        TASK_CHECK(old != NULL);
        TASK_CHECK(((const struct kv *)old)->key == 5);
        TASK_CHECK(((const struct kv *)old)->value == 5 * 10 + 1);
        struct kv k = {5, 0};
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL && p->value == 555);
    }

    hashmap_free(m);
    return 0;
}

// Deleting every key while the ordered representation is active leaves an
// empty tree; the representation stays "flooded" until clear, iteration of
// the empty tree yields nothing, and fresh inserts re-root the tree.
static int case_collisions_flood_empty_tree_reuse(void) {
    struct cmp_counter cmpstat = {0};
    int keys[32];

    struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL,
                                    &cmpstat);
    TASK_CHECK(m != NULL);
    TASK_CHECK(hashmap_set_flood_limit(m, 2));

    for (int i = 0; i < 8; i++) {
        struct kv v = {i, i * 7};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 8);

    // Delete all keys (ascending); each delete returns the old record.
    for (int i = 0; i < 8; i++) {
        struct kv k = {i, 0};
        const void *old = hashmap_delete(m, &k);
        TASK_CHECK(old != NULL);
        TASK_CHECK(((const struct kv *)old)->key == i);
        TASK_CHECK(((const struct kv *)old)->value == i * 7);
    }
    TASK_CHECK(hashmap_count(m) == 0);
    TASK_CHECK(hashmap_flooded(m));  // only clear() exits the representation
    for (int i = 0; i < 8; i++) {
        struct kv k = {i, 0};
        TASK_CHECK(hashmap_get(m, &k) == NULL);
    }
    {
        struct key_collector col = {keys, 0, sizeof(keys) / sizeof(keys[0]),
                                     true};
        TASK_CHECK(hashmap_scan(m, collect_keys, &col));
        TASK_CHECK(col.count == 0);
        size_t cursor = 0;
        void *item;
        TASK_CHECK(hashmap_iter(m, &cursor, &item) == false);
    }

    // Reuse the empty ordered tree with a fresh key range.
    for (int i = 100; i < 106; i++) {
        struct kv v = {i, i};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(hashmap_count(m) == 6);
    TASK_CHECK(hashmap_flooded(m));
    for (int i = 100; i < 106; i++) {
        struct kv k = {i, 0};
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL && p->value == i);
    }
    {
        size_t n = enumerate_via_iter(m, keys, sizeof(keys) / sizeof(keys[0]));
        TASK_CHECK(n == 6);
        TASK_CHECK(is_ascending(keys, n));
    }

    // clear() exits to Robin Hood and retains limit 2: three new constant
    // hash keys must migrate on the third insertion (dib 3 > 2).
    hashmap_clear(m, true);
    TASK_CHECK(!hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 0);
    for (int i = 0; i < 2; i++) {
        struct kv v = {200 + i, 0};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_flooded(m));
    }
    {
        struct kv t = {202, 0};
        TASK_CHECK(hashmap_set(m, &t) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 3);

    hashmap_free(m);
    printf("COLLISIONS empty flood tree reuse + re-arm after clear ok\n");
    return 0;
}

/*---------------------------------------------------------------------------*/
/* Group: transition                                                         */
/*---------------------------------------------------------------------------*/

// Deterministic LCG permutation so migration inserts records in a shuffled
// order (exercising AVL rotations during the O(n log n) build).
static unsigned int lcg_state = 123456789u;
static int lcg_next(void) {
    lcg_state = lcg_state * 1103515245u + 12345u;
    return (int)((lcg_state >> 16) & 0x7fff);
}

static int case_transition_work_and_balance(void) {
    struct cmp_counter cmpstat = {0};
    const size_t L = 64;          // limit: migration happens on key L
    const size_t M = 200;         // total keys after later tree inserts
    int order[256];
    int scan_keys[256];

    struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL,
                                    &cmpstat);
    TASK_CHECK(m != NULL);
    TASK_CHECK(hashmap_set_flood_limit(m, L));

    for (size_t i = 0; i < M; i++) order[i] = (int)i;
    for (size_t i = M - 1; i > 0; i--) {
        size_t j = (size_t)(lcg_next() % (int)(i + 1));
        int tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }

    bool migrated = false;
    for (size_t i = 0; i < M; i++) {
        struct kv v = {order[i], order[i] * 3 + 2};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_oom(m));
        if (i == L) {
            TASK_CHECK(hashmap_flooded(m));
            migrated = true;
            break;  // measure the migration build right after transition
        }
        TASK_CHECK(!hashmap_flooded(m));
    }
    TASK_CHECK(migrated);
    TASK_CHECK(hashmap_count(m) == L + 1);  // keys 0..L in shuffled order

    // Structural work of the whole migration build is O(n log n): every one
    // of the n=L+1 records traverses at most the tree height per insert.
    size_t mig_work = hashmap_flood_work(m);
    size_t n0 = L + 1;
    size_t bound = 8 * n0 * (log2u(n0) + 1);
    TASK_CHECK(mig_work >= n0);
    TASK_CHECK(mig_work <= bound);
    size_t h0 = hashmap_flood_height(m);
    TASK_CHECK(h0 <= 2 * (log2u(n0) + 1) + 2);
    TASK_CHECK(hashmap_flood_rotations(m) > 0);  // shuffled build rebalanced
    printf("TRANSITION migration n=%zu work=%zu bound=%zu height=%zu "
           "rotations=%zu\n", n0, mig_work, bound, h0,
           hashmap_flood_rotations(m));

    // Insert the remaining keys through the ordered representation.
    for (size_t i = L + 1; i < M; i++) {
        struct kv v = {order[i], order[i] * 3 + 2};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_oom(m));
    }
    TASK_CHECK(hashmap_count(m) == M);
    size_t hM = hashmap_flood_height(m);
    TASK_CHECK(hM <= 2 * (log2u(M) + 1) + 2);

    // All values correct regardless of insertion order.
    for (size_t i = 0; i < M; i++) {
        struct kv k = {(int)i, 0};
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL && p->value == (int)(i * 3 + 2));
    }

    // A batch of replacement sets performs one root-to-leaf search each;
    // cumulative structural work must stay within O(batch * height).
    size_t w0 = hashmap_flood_work(m);
    const size_t batch = 100;
    for (size_t i = 0; i < batch; i++) {
        struct kv rep = {(int)(i % M), -1};
        const void *old = hashmap_set(m, &rep);
        TASK_CHECK(old != NULL);  // all these keys exist
    }
    size_t delta = hashmap_flood_work(m) - w0;
    TASK_CHECK(delta <= batch * (hM + 2));
    printf("TRANSITION replacement batch=%zu work_delta=%zu "
           "per_op_upper=%zu height=%zu\n", batch, delta, hM + 2, hM);

    // Scan order is ascending by key even though insertion was shuffled.
    {
        struct key_collector col = {scan_keys, 0,
                                    sizeof(scan_keys) / sizeof(scan_keys[0]),
                                    true};
        TASK_CHECK(hashmap_scan(m, collect_keys, &col));
        TASK_CHECK(col.count == M);
        TASK_CHECK(col.ascending);
        for (size_t i = 0; i < M; i++) TASK_CHECK(scan_keys[i] == (int)i);
    }

    hashmap_free(m);
    return 0;
}

static int case_transition_clear_config(void) {
    struct cmp_counter cmpstat = {0};
    struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL,
                                    &cmpstat);
    TASK_CHECK(m != NULL);

    // Setter acceptance rules and configuration preservation on rejection.
    TASK_CHECK(hashmap_set_flood_limit(NULL, 8) == false);
    TASK_CHECK(hashmap_set_flood_limit(m, 0) == false);
    TASK_CHECK(hashmap_set_flood_limit(m, 32768) == false);
    TASK_CHECK(hashmap_set_flood_limit(m, 100000) == false);
    TASK_CHECK(hashmap_set_flood_limit(m, 4) == true);
    TASK_CHECK(hashmap_flooded(m) == false);
    TASK_CHECK(hashmap_set_flood_limit(m, 0) == false);   // keeps 4
    TASK_CHECK(hashmap_set_flood_limit(m, 50000) == false);

    for (int i = 0; i < 4; i++) {
        struct kv v = {i, i * 2};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(!hashmap_flooded(m));
    // Non-empty table: rejected, and the old limit must survive.
    TASK_CHECK(hashmap_set_flood_limit(m, 100) == false);
    {
        struct kv v4 = {4, 8};
        TASK_CHECK(hashmap_set(m, &v4) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m));  // limit 4 triggers on the 5th key
    TASK_CHECK(hashmap_count(m) == 5);

    // clear(update_cap=true): limit retained, flood representation exits.
    hashmap_clear(m, true);
    TASK_CHECK(hashmap_count(m) == 0);
    TASK_CHECK(!hashmap_flooded(m));
    TASK_CHECK(hashmap_nbuckets(m) > 0);
    for (int i = 0; i < 4; i++) {
        struct kv v = {100 + i, i};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(!hashmap_flooded(m));

    // scan and iter each enumerate the short Robin Hood cluster exactly
    // once, in bucket order (here ascending by construction).
    {
        int rh_keys[16];
        struct key_collector col = {rh_keys, 0, sizeof(rh_keys) /
                                    sizeof(rh_keys[0]), true};
        TASK_CHECK(hashmap_scan(m, collect_keys, &col));
        TASK_CHECK(col.count == 4);
        for (int i = 0; i < 4; i++) TASK_CHECK(rh_keys[i] == 100 + i);

        size_t cursor = 0;
        size_t niter = 0;
        void *item;
        int it_keys[16];
        while (hashmap_iter(m, &cursor, &item)) {
            if (niter < sizeof(it_keys) / sizeof(it_keys[0])) {
                it_keys[niter] = ((const struct kv *)item)->key;
            }
            niter++;
        }
        TASK_CHECK(niter == 4);
        for (int i = 0; i < 4; i++) TASK_CHECK(it_keys[i] == 100 + i);
    }

    {
        struct kv t = {104, 0};
        TASK_CHECK(hashmap_set(m, &t) == NULL);  // 5th colliding key
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 5);

    // clear(update_cap=false) behaves the same for the guard configuration.
    hashmap_clear(m, false);
    TASK_CHECK(hashmap_count(m) == 0);
    TASK_CHECK(!hashmap_flooded(m));

    // An empty cleared map accepts a new limit; threshold follows it.
    TASK_CHECK(hashmap_set_flood_limit(m, 8) == true);
    for (int i = 0; i < 8; i++) {
        struct kv v = {200 + i, i};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_flooded(m));
    }
    {
        struct kv t = {208, 0};
        TASK_CHECK(hashmap_set(m, &t) == NULL);  // 9th reaches dib 9 > 8
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 9);

    hashmap_clear(m, true);
    TASK_CHECK(!hashmap_flooded(m));
    hashmap_clear(m, false);
    TASK_CHECK(!hashmap_flooded(m));
    hashmap_free(m);

    // compare == NULL makes the guard impossible even with a valid limit.
    struct hashmap *n = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, NULL, NULL, NULL);
    TASK_CHECK(n != NULL);
    TASK_CHECK(hashmap_set_flood_limit(n, 4) == false);
    {
        struct kv z = {1, 1};
        TASK_CHECK(hashmap_set(n, &z) == NULL);
        TASK_CHECK(hashmap_get(n, &z) != NULL);
    }
    TASK_CHECK(!hashmap_flooded(n));
    hashmap_free(n);
    printf("TRANSITION clear/config retention checks complete\n");
    return 0;
}

static int case_transition_with_hash_routes(void) {
    struct cmp_counter cmpstat = {0};
    struct hashmap *m = hashmap_new(sizeof(struct kv), 16, 0, 0,
                                    hash_constant_zero, compare_kv, NULL,
                                    &cmpstat);
    TASK_CHECK(m != NULL);
    TASK_CHECK(hashmap_set_flood_limit(m, 3));

    for (int i = 0; i < 3; i++) {
        struct kv v = {i, i};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(!hashmap_flooded(m));

    // The triggering insertion arrives through the precomputed-hash entry.
    {
        struct kv v3 = {3, 33};
        TASK_CHECK(hashmap_set_with_hash(m, &v3, 0) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 4);

    for (int i = 0; i < 4; i++) {
        struct kv k = {i, 0};
        const struct kv *p = hashmap_get_with_hash(m, &k, 0);
        int expected = (i == 3) ? 33 : i;  // key 3 was inserted as {3,33}
        TASK_CHECK(p != NULL && p->value == expected);
    }
    {
        struct kv k2 = {2, 0};
        const struct kv *p = hashmap_get(m, &k2);  // ordinary entry too
        TASK_CHECK(p != NULL && p->key == 2);
    }
    {
        struct kv repl = {1, 111};
        const void *old = hashmap_set_with_hash(m, &repl, 0);
        TASK_CHECK(old != NULL);
        TASK_CHECK(((const struct kv *)old)->key == 1);
        TASK_CHECK(((const struct kv *)old)->value == 1);
    }
    {
        struct kv dk = {3, 0};
        const void *d = hashmap_delete_with_hash(m, &dk, 0);
        TASK_CHECK(d != NULL);
        TASK_CHECK(((const struct kv *)d)->key == 3);
        TASK_CHECK(((const struct kv *)d)->value == 33);
        TASK_CHECK(hashmap_count(m) == 3);
        TASK_CHECK(hashmap_get_with_hash(m, &dk, 0) == NULL);
    }
    hashmap_free(m);
    printf("TRANSITION both entry points handled\n");
    return 0;
}

/*---------------------------------------------------------------------------*/
/* Group: ownership                                                          */
/*---------------------------------------------------------------------------*/

// Sweep every allocation point of the migration build. At each point the
// injected failure must leave the Robin Hood table, its count and all values
// usable; retrying the same triggering insertion with failures disabled
// must then complete the transition.
static int case_ownership_migration_alloc_sweep(void) {
    const size_t pre = 4;   // existing colliding keys
    const size_t limit = 4; // guard limit: the 5th insertion (key `pre`)
                            // would reach dib 5 and triggers migration
    // Migration allocations: one flood_index + (pre + 1) nodes = 6.
    const size_t points = pre + 2;

    for (size_t k = 1; k <= points; k++) {
        struct cmp_counter st = {0};
        g_alloc_seq = 0;
        g_fail_at_seq = 0;
        g_fail_next_once = 0;
        g_live_allocs = 0;

        struct hashmap *m = hashmap_new_with_allocator(
            track_malloc, track_realloc, track_free, sizeof(struct kv), 16,
            0, 0, hash_constant_zero, compare_kv, NULL, &st);
        TASK_CHECK(m != NULL);
        TASK_CHECK(hashmap_set_flood_limit(m, limit));

        for (size_t i = 0; i < pre; i++) {
            struct kv v = {(int)i, (int)(i * 10)};
            TASK_CHECK(hashmap_set(m, &v) == NULL);
            TASK_CHECK(!hashmap_oom(m));
        }
        TASK_CHECK(!hashmap_flooded(m));
        TASK_CHECK(g_live_allocs == 2);  // map handle + bucket array

        // Inject failure at the k-th allocation of the migration attempt.
        g_alloc_seq = 0;
        g_fail_at_seq = k;
        struct kv trigger = {(int)pre, (int)(pre * 100)};
        const void *r = hashmap_set(m, &trigger);
        TASK_CHECK(r == NULL);
        TASK_CHECK(hashmap_oom(m));
        TASK_CHECK(!hashmap_flooded(m));
        TASK_CHECK(hashmap_count(m) == pre);

        // All old keys/values and enumeration survive the failed migration.
        for (size_t i = 0; i < pre; i++) {
            struct kv k = {(int)i, 0};
            const struct kv *p = hashmap_get(m, &k);
            TASK_CHECK(p != NULL && p->value == (int)(i * 10));
        }
        {
            struct kv gone = {(int)pre, 0};
            TASK_CHECK(hashmap_get(m, &gone) == NULL);
            int keys[16];
            struct key_collector col = {keys, 0, 16, true};
            TASK_CHECK(hashmap_scan(m, collect_keys, &col));
            TASK_CHECK(col.count == pre);
        }
        // The partially built tree (if any) was released: no leaked live
        // allocations beyond the two map-owned ones.
        TASK_CHECK(g_live_allocs == 2);

        // Retry the identical insertion with allocation failures off.
        g_fail_at_seq = 0;
        r = hashmap_set(m, &trigger);
        TASK_CHECK(r == NULL);
        TASK_CHECK(!hashmap_oom(m));
        TASK_CHECK(hashmap_flooded(m));
        TASK_CHECK(hashmap_count(m) == pre + 1);
        for (size_t i = 0; i <= pre; i++) {
            struct kv k = {(int)i, 0};
            const struct kv *p = hashmap_get(m, &k);
            TASK_CHECK(p != NULL);
            TASK_CHECK(p->value == (int)(i == pre ? pre * 100 : i * 10));
        }

        hashmap_free(m);
        TASK_CHECK(g_live_allocs == 0);
        printf("OWNERSHIP migration failure point %zu/%zu rolled back and "
               "retried ok\n", k, points);
    }
    return 0;
}

static int case_ownership_post_insert_oom_retry(void) {
    struct cmp_counter st = {0};
    g_alloc_seq = 0;
    g_fail_at_seq = 0;
    g_fail_next_once = 0;
    g_live_allocs = 0;

    struct hashmap *m = hashmap_new_with_allocator(
        track_malloc, track_realloc, track_free, sizeof(struct kv), 16, 0, 0,
        hash_constant_zero, compare_kv, NULL, &st);
    TASK_CHECK(m != NULL);
    TASK_CHECK(hashmap_set_flood_limit(m, 2));

    for (int i = 0; i < 2; i++) {
        struct kv v = {i, i};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    {
        struct kv trig = {2, 22};  // 3rd key crosses limit 2 -> migrate
        TASK_CHECK(hashmap_set(m, &trig) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 3);

    // The next tree node allocation fails: the ordered representation and
    // all existing records must remain usable.
    g_fail_next_once = 1;
    {
        struct kv add = {3, 33};
        TASK_CHECK(hashmap_set(m, &add) == NULL);
    }
    TASK_CHECK(hashmap_oom(m));
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 3);
    for (int i = 0; i < 3; i++) {
        struct kv k = {i, 0};
        const struct kv *p = hashmap_get(m, &k);
        TASK_CHECK(p != NULL && p->key == i);
    }
    {
        struct kv k3 = {3, 0};
        TASK_CHECK(hashmap_get(m, &k3) == NULL);
    }

    // Retry succeeds once allocations work again.
    {
        struct kv add = {3, 33};
        TASK_CHECK(hashmap_set(m, &add) == NULL);
    }
    TASK_CHECK(!hashmap_oom(m));
    TASK_CHECK(hashmap_flooded(m));
    TASK_CHECK(hashmap_count(m) == 4);
    {
        struct kv k3 = {3, 0};
        const struct kv *p = hashmap_get(m, &k3);
        TASK_CHECK(p != NULL && p->value == 33);
    }

    hashmap_free(m);
    TASK_CHECK(g_live_allocs == 0);
    printf("OWNERSHIP post-migration insert OOM retry ok\n");
    return 0;
}

/*---------------------------------------------------------------------------*/
/* elfree accounting + spare lifetime, protected vs Robin Hood              */
/*---------------------------------------------------------------------------*/

struct rec {
    int key;
    int tag;
    char *buf;
};

static size_t g_elfree_calls;

static int compare_rec(const void *a, const void *b, void *udata) {
    (void)udata;
    int ka = ((const struct rec *)a)->key;
    int kb = ((const struct rec *)b)->key;
    return (ka > kb) - (ka < kb);
}

static void rec_elfree(void *item) {
    struct rec *r = (struct rec *)item;
    if (r->buf) {
        track_free(r->buf);
        r->buf = NULL;
    }
    g_elfree_calls++;
}

static char *make_payload(int seed) {
    char *p = (char *)track_malloc(32);
    if (p) memset(p, seed & 0xff, 32);
    return p;
}

struct lifecycle_result {
    size_t elfree_after_clear_true;
    size_t elfree_after_clear_false;
    size_t elfree_after_free;
};

// Runs the same update/delete/clear/free lifecycle on either a protected
// (flood) map or a plain Robin Hood map, so elfree call counts can be
// compared representation-to-representation.
static int run_elfree_lifecycle(bool protect, size_t limit,
                               struct lifecycle_result *r) {
    struct cmp_counter st = {0};
    g_elfree_calls = 0;
    g_live_allocs = 0;
    g_alloc_seq = 0;
    g_fail_at_seq = 0;
    g_fail_next_once = 0;

    struct hashmap *m = hashmap_new_with_allocator(
        track_malloc, track_realloc, track_free, sizeof(struct rec), 16, 0,
        0, hash_constant_zero, compare_rec, rec_elfree, &st);
    TASK_CHECK(m != NULL);
    if (protect) TASK_CHECK(hashmap_set_flood_limit(m, limit));

    // Batch 1: four colliding records, each owning a heap payload.
    for (int i = 0; i < 4; i++) {
        struct rec v = {i, 100 + i, make_payload(16 + i)};
        TASK_CHECK(v.buf != NULL);
        TASK_CHECK(hashmap_set(m, &v) == NULL);
        TASK_CHECK(!hashmap_oom(m));
    }
    TASK_CHECK(hashmap_flooded(m) == protect);

    // Replacement returns the old record through the spare buffer; the
    // caller takes ownership of its payload exactly as in the RH path.
    {
        struct rec nw = {0, 999, make_payload(0xAA)};
        TASK_CHECK(nw.buf != NULL);
        const void *oldp = hashmap_set(m, &nw);
        TASK_CHECK(oldp != NULL);
        struct rec old;
        memcpy(&old, oldp, sizeof(old));
        TASK_CHECK(old.key == 0 && old.tag == 100 && old.buf != NULL);
        // A read-only get must not reuse/clobber the spare lifetime.
        struct rec k0 = {0, 0, NULL};
        const struct rec *cur = hashmap_get(m, &k0);
        TASK_CHECK(cur != NULL && cur->tag == 999);
        track_free(old.buf);  // caller-owned old value released by the test
    }

    // Delete returns the removed record through the same spare convention.
    {
        struct rec dk = {1, 0, NULL};
        const void *dp = hashmap_delete(m, &dk);
        TASK_CHECK(dp != NULL);
        struct rec dold;
        memcpy(&dold, dp, sizeof(dold));
        TASK_CHECK(dold.key == 1 && dold.tag == 101 && dold.buf != NULL);
        track_free(dold.buf);
    }
    TASK_CHECK(hashmap_count(m) == 3);

    // clear(update_cap=true): the three remaining records get elfree once.
    hashmap_clear(m, true);
    TASK_CHECK(hashmap_count(m) == 0);
    TASK_CHECK(!hashmap_flooded(m));
    r->elfree_after_clear_true = g_elfree_calls;
    TASK_CHECK(r->elfree_after_clear_true == 3);
    TASK_CHECK(g_live_allocs == 2);  // map handle + bucket array only

    // Batch 2 then clear(update_cap=false): four more elfree calls.
    for (int i = 0; i < 4; i++) {
        struct rec v = {10 + i, 200 + i, make_payload(32 + i)};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m) == protect);
    hashmap_clear(m, false);
    TASK_CHECK(!hashmap_flooded(m));
    r->elfree_after_clear_false = g_elfree_calls;
    TASK_CHECK(r->elfree_after_clear_false == 7);
    TASK_CHECK(g_live_allocs == 2);

    // Batch 3 then free: four final elfree calls and every allocation gone.
    for (int i = 0; i < 4; i++) {
        struct rec v = {20 + i, 300 + i, make_payload(48 + i)};
        TASK_CHECK(hashmap_set(m, &v) == NULL);
    }
    TASK_CHECK(hashmap_flooded(m) == protect);
    hashmap_free(m);
    r->elfree_after_free = g_elfree_calls;
    TASK_CHECK(r->elfree_after_free == 11);
    TASK_CHECK(g_live_allocs == 0);
    return 0;
}

static int case_ownership_elfree_spare_lifecycle(void) {
    struct lifecycle_result protected_res;
    struct lifecycle_result rh_res;
    TASK_CHECK(run_elfree_lifecycle(true, 3, &protected_res) == 0);
    TASK_CHECK(run_elfree_lifecycle(false, 0, &rh_res) == 0);
    TASK_CHECK(protected_res.elfree_after_clear_true ==
               rh_res.elfree_after_clear_true);
    TASK_CHECK(protected_res.elfree_after_clear_false ==
               rh_res.elfree_after_clear_false);
    TASK_CHECK(protected_res.elfree_after_free ==
               rh_res.elfree_after_free);
    printf("OWNERSHIP elfree counts protected=(%zu,%zu,%zu) "
           "robinhood=(%zu,%zu,%zu) spare-lifecycle=ok\n",
           protected_res.elfree_after_clear_true,
           protected_res.elfree_after_clear_false,
           protected_res.elfree_after_free,
           rh_res.elfree_after_clear_true,
           rh_res.elfree_after_clear_false,
           rh_res.elfree_after_free);
    return 0;
}

/*---------------------------------------------------------------------------*/
/* Registration                                                              */
/*---------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
    {"collisions", "constant_hash_log_complexity",
     case_collisions_log_complexity},
    {"collisions", "flood_empty_tree_reuse",
     case_collisions_flood_empty_tree_reuse},
    {"transition", "migration_work_and_balance",
     case_transition_work_and_balance},
    {"transition", "clear_config_retention",
     case_transition_clear_config},
    {"transition", "with_hash_entry_routes",
     case_transition_with_hash_routes},
    {"ownership", "migration_alloc_point_retry",
     case_ownership_migration_alloc_sweep},
    {"ownership", "post_insert_oom_retry",
     case_ownership_post_insert_oom_retry},
    {"ownership", "elfree_and_spare_lifecycle",
     case_ownership_elfree_spare_lifecycle},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

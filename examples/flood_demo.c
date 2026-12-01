// flood_demo.c - real API consumer for the optional HashDoS flood guard.
//
// Build/run via: bash task_support/run.sh target
//
// The hash callback is a locally synthesized constant hash: every key has
// the same ideal bucket, so an unprotected Robin Hood map would scan an
// ever-growing collision cluster on every lookup. Enabling the flood limit
// switches the map to the key-ordered balanced backing index once a probe
// distance would exceed the limit; the demo inserts 40 distinct colliding
// keys and checks the transition and count. All inputs are local.

#include "hashmap.h"

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

struct entry {
    int key;
    int value;
};

static size_t demo_comparisons;

static uint64_t constant_collision_hash(const void *item, uint64_t seed0,
                                       uint64_t seed1) {
    (void)item;
    (void)seed0;
    (void)seed1;
    return 0;  // synthetic constant hash: identical ideal bucket for all keys
}

static int entry_compare(const void *a, const void *b, void *udata) {
    (void)udata;
    demo_comparisons++;
    int ka = ((const struct entry *)a)->key;
    int kb = ((const struct entry *)b)->key;
    return (ka > kb) - (ka < kb);
}

static bool print_entry(const void *item, void *udata) {
    const struct entry *e = (const struct entry *)item;
    size_t *shown = (size_t *)udata;
    if (*shown < 5) {
        printf("  ordered[%zu] key=%d value=%d\n", *shown, e->key, e->value);
    }
    (*shown)++;
    return true;
}

int main(void) {
    enum { N = 40, LIMIT = 8 };

    struct hashmap *map = hashmap_new(sizeof(struct entry), 16, 0, 0,
                                      constant_collision_hash, entry_compare,
                                      NULL, NULL);
    if (!map) {
        fprintf(stderr, "flood_demo: hashmap_new failed\n");
        return 1;
    }

    if (!hashmap_set_flood_limit(map, LIMIT)) {
        fprintf(stderr, "flood_demo: hashmap_set_flood_limit rejected\n");
        hashmap_free(map);
        return 2;
    }

    for (int i = 0; i < N; i++) {
        struct entry e = {i, i * 100 + 1};
        if (hashmap_set(map, &e) != NULL || hashmap_oom(map)) {
            fprintf(stderr, "flood_demo: insert %d failed\n", i);
            hashmap_free(map);
            return 3;
        }
    }

    bool protected_now = hashmap_flooded(map);
    size_t count = hashmap_count(map);

    // Spot-check every key through the ordered representation.
    for (int i = 0; i < N; i++) {
        struct entry k = {i, 0};
        const struct entry *got = hashmap_get(map, &k);
        if (!got || got->value != i * 100 + 1) {
            fprintf(stderr, "flood_demo: key %d mismatch\n", i);
            hashmap_free(map);
            return 4;
        }
    }

    // A miss costs only O(log n) comparisons in the tree (vs O(n) for
    // the raw collision cluster).
    struct entry missing = {N + 7, 0};
    demo_comparisons = 0;
    if (hashmap_get(map, &missing) != NULL) {
        fprintf(stderr, "flood_demo: unexpected hit\n");
        hashmap_free(map);
        return 5;
    }
    printf("flood_demo: n=%d limit=%d tree_height=%zu "
           "miss_comparisons=%zu (linear witness would be %d)\n",
           N, LIMIT, hashmap_flood_height(map), demo_comparisons, N);

    size_t shown = 0;
    if (!hashmap_scan(map, print_entry, &shown) || shown != (size_t)N) {
        fprintf(stderr, "flood_demo: scan enumerated %zu of %d\n", shown, N);
        hashmap_free(map);
        return 6;
    }

    // Exact marker line consumed by task_support/run.sh.
    printf("protected=%d count=%zu\n", protected_now ? 1 : 0, count);

    if (!protected_now || count != (size_t)N) {
        hashmap_free(map);
        return 7;
    }

    hashmap_free(map);
    return 0;
}

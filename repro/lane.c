#include "rtree.h"
#include <stdint.h>
#include <stdio.h>
#include <time.h>

static bool found(const double *lo, const double *hi, const void *tag, void *arg)
{
    (void)lo; (void)hi; (void)tag;
    ++*(size_t *)arg;
    return true;
}

int main(void)
{
    struct rtree *tree = rtree_new();
    unsigned state = 49273;
    for (int i = 0; i < 4300; ++i) {
        state = state * 1664525 + 1013904223;
        double lo[] = {(state >> 9) / 1024., 2.};
        double hi[] = {lo[0] + 0.125, 2.};
        if (!rtree_insert(tree, lo, hi, (const void *)(uintptr_t)(i + 1))) return 1;
    }

    size_t hits = 0;
    clock_t start = clock();
    for (int i = 0; i < 1500; ++i) {
        double lo[] = {(i * 271) % 8123, 2.};
        double hi[] = {lo[0] + 12, 2.};
        rtree_search(tree, lo, hi, found, &hits);
    }
    printf("short railway windows: %zu hits, CPU %.6f s\n", hits, (clock()-start)/(double)CLOCKS_PER_SEC);

    hits = 0;
    start = clock();
    for (int i = 0; i < 400; ++i) {
        double lo[] = {i % 17, -1.};
        double hi[] = {7500. - i % 33, 3.};
        hits += rtree_search_count(tree, lo, hi);
    }
    printf("map overview windows: %zu hits, CPU %.6f s\n", hits, (clock()-start)/(double)CLOCKS_PER_SEC);
    rtree_free(tree);
    return 0;
}

/* Peak heap sampler: a background thread periodically reads each malloc
   zone's internal size_in_use (via malloc_get_all_zones, which reports real
   allocator state regardless of which allocation path was used) and keeps
   the maximum. No function interposition, so it works with the nano zone's
   direct fast paths. Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc/malloc.h>
#include <mach/mach.h>
#include <pthread.h>
#include <time.h>

static unsigned long long peak_bytes = 0;
static unsigned long long peak_blocks = 0;

static void *sampler(void *arg) {
    (void)arg;
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 20 * 1000 * 1000;  /* 20 ms */
    for (;;) {
        unsigned int nz = 0;
        malloc_zone_t **zones = NULL;
        if (malloc_get_all_zones(0, NULL, (vm_address_t **)&zones, &nz) == 0) {
            unsigned long long live = 0, blocks = 0;
            for (unsigned int k = 0; k < nz; k++) {
                malloc_statistics_t st;
                malloc_zone_statistics(zones[k], &st);
                live   += (unsigned long long)st.size_in_use;
                blocks += (unsigned long long)st.blocks_in_use;
            }
            if (live > peak_bytes) peak_bytes = live;
            if (blocks > peak_blocks) peak_blocks = blocks;
        }
        nanosleep(&ts, NULL);
    }
    return NULL;
}

__attribute__((constructor))
static void start(void) {
    pthread_t th;
    pthread_create(&th, NULL, sampler, NULL);
}

__attribute__((destructor))
static void report(void) {
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "w") : stderr;
    if (f) {
        fprintf(f, "sampled_peak_live_bytes=%llu sampled_peak_blocks=%llu\n",
                peak_bytes, peak_blocks);
        if (p) fclose(f);
    }
}

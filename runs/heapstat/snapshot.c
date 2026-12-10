/* Reads live malloc-zone state from an atexit hook registered in a constructor
   (atexit hooks run before image destructors and while all allocations are
   still live). No interposition or threads needed.
   Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc/malloc.h>
#include <mach/mach.h>

static void snapshot(const char *tag) {
    unsigned int nz = 0;
    malloc_zone_t **zones = NULL;
    if (malloc_get_all_zones(0, NULL, (vm_address_t **)&zones, &nz) != 0) return;
    unsigned long long live = 0, blocks = 0;
    for (unsigned int k = 0; k < nz; k++) {
        malloc_statistics_t st;
        malloc_zone_statistics(zones[k], &st);
        live   += (unsigned long long)st.size_in_use;
        blocks += (unsigned long long)st.blocks_in_use;
    }
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "a") : stderr;
    if (f) {
        fprintf(f, "%s live_bytes=%llu blocks=%llu zones=%u\n", tag, live, blocks, nz);
        if (p) fclose(f);
    }
}

static void at_exit_hook(void) { snapshot("atexit"); }

__attribute__((constructor))
static void init(void) { atexit(at_exit_hook); }

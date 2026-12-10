/* Reports the process physical footprint (mach_task_self / TASK_VM_INFO)
   from an atexit hook, while all allocations are still live. Covers every
   allocation path (zones and direct mmap) without interposition or threads.
   Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <mach/mach.h>
#include <mach/task.h>

static void at_exit_hook(void) {
    struct task_vm_info info;
    mach_msg_type_number_t cnt = sizeof(info) / sizeof(integer_t);
    unsigned long long footprint = 0, resident = 0, virtual = 0;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &cnt) == KERN_SUCCESS) {
        footprint = (unsigned long long)info.phys_footprint;
        resident  = (unsigned long long)info.resident_size;
        virtual   = (unsigned long long)info.virtual_size;
    }
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "w") : stderr;
    if (f) {
        fprintf(f, "phys_footprint_bytes=%llu resident_bytes=%llu virtual_bytes=%llu\n",
                footprint, resident, virtual);
        if (p) fclose(f);
    }
}

__attribute__((constructor))
static void init(void) { atexit(at_exit_hook); }

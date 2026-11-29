#ifndef TASK_HOST_H
#define TASK_HOST_H
#include <stdint.h>
typedef struct { uint64_t alloc_attempts, fail_at, timeout_polls; int stop; } TaskHost;
#endif

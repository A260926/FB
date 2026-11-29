#ifndef TASK_ARCH_CC_H
#define TASK_ARCH_CC_H
#define LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS
#include <stdio.h>
#include <stdlib.h>
#define LWIP_PLATFORM_DIAG(x) do { printf x; } while (0)
#define LWIP_PLATFORM_ASSERT(x) do { fprintf(stderr,"lwIP assertion: %s\n", x); abort(); } while (0)
#endif

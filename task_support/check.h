#ifndef TASK_CHECK_H
#define TASK_CHECK_H
#include <stddef.h>
void task_check(int ok,const char *expr,const char *file,int line);
#define TASK_CHECK(x) task_check(!!(x),#x,__FILE__,__LINE__)
typedef struct { const char *name; void (*run)(void); } task_case;
extern const task_case task_cases[];
extern const size_t task_case_count;
#endif

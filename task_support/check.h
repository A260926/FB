#ifndef TASK_CHECK_H
#define TASK_CHECK_H
#include <stdio.h>
#include <stdlib.h>
extern unsigned task_checks;
void task_check(int value,const char *expr,const char *file,int line);
#define Check(expr) task_check(!!(expr),#expr,__FILE__,__LINE__)
void test_scope(void);
void test_mutations(void);
void test_lifecycle(void);
#endif

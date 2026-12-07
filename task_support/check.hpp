#pragma once
#include <cstdio>
#include <cstdlib>
extern unsigned task_checks;
inline void task_check(bool value,const char *expr,const char *file,int line) {
  ++task_checks;
  if(!value){std::fprintf(stderr,"FAIL %s:%d %s\n",file,line,expr);std::exit(1);}
}
#define Check(expr) task_check(bool(expr),#expr,__FILE__,__LINE__)
// Each test is void test_name(); it must execute at least three Check calls.
void test_schedule();
void test_ownership();
void test_http();

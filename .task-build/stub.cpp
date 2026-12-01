#include <cstdio>
int task_check(int value, const char* expr, const char* file, int line){
    if(!value) std::fprintf(stderr,"  TASK_FAIL %s:%d %s\n",file,line,expr);
    return value;
}

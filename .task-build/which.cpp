#include "../task_support/check.h"
#include <cstdio>
extern const task_case task_cases[];
extern const size_t task_case_count;
int main(){
    for(size_t i=0;i<task_case_count;++i){
        std::printf("RUN %s/%s ... ",task_cases[i].group,task_cases[i].name);
        std::fflush(stdout);
        int r=task_cases[i].run();
        std::printf("-> %d\n",r);
    }
}

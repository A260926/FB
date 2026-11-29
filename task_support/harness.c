#include "check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned assertions;
void task_check(int ok,const char*expr,const char*file,int line){++assertions;if(!ok){fprintf(stderr,"FAIL %s:%d %s\n",file,line,expr);exit(1);}}
int main(void){const char*names[]={"mapping","filtering","feedback","lifetime"}; if(task_case_count!=4)return 2;
for(size_t i=0;i<4;++i){const task_case *c=NULL;for(size_t j=0;j<task_case_count;++j)if(!strcmp(names[i],task_cases[j].name)){if(c)return 3;c=&task_cases[j];}
if(!c||!c->run)return 4; assertions=0;c->run();if(!assertions){fprintf(stderr,"empty case %s\n",names[i]);return 5;}printf("TASK_CASE_PASS %s assertions=%u\n",names[i],assertions);}
puts("TASK_TOTAL 4");return 0;}

#include "check.h"
unsigned task_checks=0;
void task_check(int value,const char *expr,const char *file,int line){++task_checks;if(!value){fprintf(stderr,"FAIL %s:%d %s\n",file,line,expr);exit(1);}}
int main(void){
 struct Test{const char *name;void(*run)(void);};
 const struct Test tests[]={{"test_scope",test_scope},{"test_mutations",test_mutations},{"test_lifecycle",test_lifecycle}};unsigned i;
 for(i=0;i<3;++i){task_checks=0;tests[i].run();if(task_checks<3)return 3;printf("GROUP %s COMPLETE checks=%u\n",tests[i].name,task_checks);}
 puts("TARGET_COMPLETE groups=3");return 0;
}

#include <stdio.h>
#include <string.h>
int task_check(int v,const char*e,const char*f,int l){ if(!v) printf("CHECKFAIL %s:%d %s\n",f,l,e); return v; }
#include "tests/partition_cases.c"
int main(int argc,char**argv){
  fprintf(stderr,"START %s\n", argv[1]);
  int r=0;
  if(!strcmp(argv[1],"chain")) r=case_reference_chain();
  else if(!strcmp(argv[1],"two")) r=case_reference_two_instances();
  else if(!strcmp(argv[1],"legacy")) r=case_reference_legacy_baseline();
  else { fprintf(stderr,"unknown\n"); return 3; }
  fprintf(stderr,"DONE %s rc=%d\n", argv[1], r);
  return r;
}

#include <stdio.h>
int task_check(int v,const char*e,const char*f,int l){ if(!v) printf("CHECKFAIL %s:%d %s\n",f,l,e); return v; }
#include "tests/partition_cases.c"
int main(void){ fprintf(stderr,"LEG START\n"); int r=case_reference_legacy_baseline(); fprintf(stderr,"LEG RC=%d\n",r); return r; }

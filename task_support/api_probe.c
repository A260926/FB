#include "roi.h"
#include <stdio.h>
#define CHECK(c) do{if(!(c))return 1;}while(0)
int main(void){const char*p=".task-build/probe.roi";FILE*f=fopen(p,"w");CHECK(f);CHECK(fputs("THOR_ROI_V1 32 16 1\n14 37\n",f)>=0);CHECK(!fclose(f));thor_roi_t*r=NULL;CHECK(thor_roi_load(p,32,16,1,&r)==0&&r);CHECK(thor_roi_qp(r,0,0,0)==14);CHECK(thor_roi_qp(r,0,1,0)==37);CHECK(thor_roi_qp(r,0,2,0)==-1);thor_roi_free(r);puts("ROI_API_PROBE cells=2");return 0;}

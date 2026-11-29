#include "cplusplus/demangle.h"
#include "cplusplus/v3/render.h"
#include "deep_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void){
 const CpDemOptions opts=DEM_OPT_ANSI|DEM_OPT_PARAMS;
 char *out=NULL;size_t len=0;CpRenderStats stats;CpRenderStatus status;
 status=cp_demangle_v3_bounded("_Z1fi",opts,6,4096,&out,&len,&stats);
 if(status!=CP_RENDER_OK||!out||len!=6||stats.output_bytes!=6||strcmp(out,"f(int)"))return 1;
 free(out);out=NULL;
 status=cp_demangle_v3_bounded("_Z1fi",opts,5,4096,&out,&len,&stats);
 if(status!=CP_RENDER_LIMIT||out||len||stats.output_bytes)return 2;
 char symbol[1024],expected[1024];
 if(!deep_fixture(symbol,sizeof symbol,expected,sizeof expected,128))return 3;
 status=cp_demangle_v3_bounded(symbol,opts,390,65536,&out,&len,&stats);
 if(status!=CP_RENDER_OK||!out||len!=390||strcmp(out,expected))return 4;
 free(out);out=NULL;
 DemContext ctx={0};DemContext_init(&ctx);
 const char type_token[]="i";
 DemNode *leaf=make_primitive_type(&ctx,type_token,type_token+1,"int",3);
 if(!leaf)return 5;
 status=cp_v3_render_bounded(leaf,opts,3,4096,&out,&len,&stats);
 if(status!=CP_RENDER_OK||!out||len!=3||strcmp(out,"int"))return 6;
 free(out);DemContext_deinit(&ctx);puts("BOUNDED_RENDER_API_CONSUMER_OK");return 0;
}

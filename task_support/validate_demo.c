#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "witness_contract.h"
static int fail(const char*what){fprintf(stderr,"DEMO_CONTENT_MISMATCH %s\n",what);return 1;}
int main(int argc,char**argv){
 if(argc!=3)return fail("usage: validate_demo output_prefix a|b");
 const struct witness_spec*w=NULL;for(unsigned j=0;j<2;j++)if(!strcmp(argv[2],witness_specs[j].name))w=&witness_specs[j];if(!w)return fail("unknown_witness");
 char path[4096],line[512];if(snprintf(path,sizeof path,"%s.csv",argv[1])>=(int)sizeof path)return fail("path");
 FILE*f=fopen(path,"r");if(!f)return fail("missing_csv");
 if(!fgets(line,sizeof line,f)||strcmp(line,"first_field,field_count,start27,end27,width,height\n")){fclose(f);return fail("csv_header");}
 for(unsigned frame=0;frame<2;frame++){
  unsigned long long a,n,s,e;unsigned width,height;int used=-1;
  if(!fgets(line,sizeof line,f)||sscanf(line,"%llu,%llu,%llu,%llu,%u,%u%n",&a,&n,&s,&e,&width,&height,&used)!=6||used<0||strcmp(line+used,"\n")){fclose(f);return fail("csv_row_syntax");}
  if(a!=2*frame||n!=2||s!=a*450450||e!=(a+n)*450450||width!=w->width||height!=w->height){fclose(f);return fail("selected_segment_or_time");}
 }
 if(fgetc(f)!=EOF||ferror(f)){fclose(f);return fail("extra_csv_rows");}fclose(f);
 if(snprintf(path,sizeof path,"%s.yuv",argv[1])>=(int)sizeof path)return fail("path");f=fopen(path,"rb");if(!f)return fail("missing_yuv");
 for(unsigned frame=0;frame<2;frame++)for(unsigned p=0;p<3;p++){
  unsigned count=p?w->width*w->height/4:w->width*w->height;
  for(unsigned j=0;j<count;j++){int value=fgetc(f);if(value!=w->color[p]){fprintf(stderr,"DEMO_PIXEL frame=%u plane=%u offset=%u expected=%u actual=%d\n",frame,p,j,w->color[p],value);fclose(f);return fail("pixel_or_short_yuv");}}
 }
 if(fgetc(f)!=EOF||ferror(f)){fclose(f);return fail("extra_yuv");}fclose(f);
 printf("DEMO_CONTENT_OK case=%s segments=2+2 frames=2 fields=4 size=%ux%u pixels=PASS\n",w->name,w->width,w->height);return 0;
}

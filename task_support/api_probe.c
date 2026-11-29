#include "fixture.h"
#include "tta_recover.h"
int main(void){
 FILE *in=tmpfile(),*out=tmpfile();if(!in||!out)return 1;
 uint8_t *raw=0;uint32_t bytes=0;if(fixture_write(in,8000,16855,2,16,&raw,&bytes))return 2;
 struct tta_recover_limits limits={65536,100000000};struct tta_recover_report report;
 if(tta_recover(in,out,&limits,&report)!=TTA_RECOVER_OK)return 3;
 if(report.lost_frames!=0||report.samples_written!=16855)return 4;
 fflush(out);if(ftell(out)!=(long)bytes)return 5;rewind(out);
 uint8_t *got=malloc(bytes);if(!got)return 6;
 if(fread(got,1,bytes,out)!=bytes||memcmp(raw,got,bytes))return 7;
 free(raw);free(got);fclose(in);fclose(out);puts("TTA_RECOVER_API_OK lost=0 samples=16855 exact=1");return 0;
}

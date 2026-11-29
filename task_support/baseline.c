#include "fixture.h"
static int check(unsigned nch,unsigned bps){
 FILE *f=tmpfile();if(!f)return 1;uint8_t *raw=0;uint32_t bytes=0;unsigned n=16855;
 if(fixture_write(f,8000,n,nch,bps,&raw,&bytes))return 2;
 fseek(f,0,SEEK_END);long compressed=ftell(f);rewind(f);
 struct file_io io;fixture_io(&io,f);TTA_info got;tta_decoder_new(&io.cb);
 if(tta_decoder_init_get_info(&got)||got.samples!=n||got.nch!=nch||got.bps!=bps||got.sps!=8000)return 3;
 uint8_t *out=calloc(bytes+16,1);if(!out)return 4;
 int count=tta_decoder_process_stream(out,bytes,0);tta_decoder_done();
 int ok=count==(int)n&&!memcmp(out,raw,bytes);free(out);free(raw);fclose(f);
 if(!ok){fprintf(stderr,"TTA content mismatch frames=%d nch=%u bps=%u\n",count,nch,bps);return 5;}
 printf("TTA_ROUNDTRIP nch=%u bps=%u samples=%u frames=3 compressed=%ld exact=1\n",nch,bps,n,compressed);return 0;
}
int main(void){if(check(1,16)||check(2,16)||check(2,24))return 1;puts("TTA_BASELINE_OK cases=3 samples_each=16855 exact=1");return 0;}

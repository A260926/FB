#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "config.h"
#include "mpeg2.h"
#include "mpeg2_internal.h"

int main(int argc,char**argv){
    FILE*f=fopen(argv[1],"rb");if(!f)return 2;
    fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
    uint8_t*all=malloc((size_t)n);fread(all,1,(size_t)n,f);fclose(f);
    mpeg2dec_t*d=mpeg2_init();mpeg2_accel(0);
    size_t off=0;
    for(int it=0;it<60;it++){
        mpeg2_state_t s=mpeg2_parse(d);
        printf("iter=%d ret=%d code=0x%02x dstate=%d action=%p bufrem=%td\n",
            it,(int)s,d->code,(int)d->state,(void*)d->action,
            (ptrdiff_t)(d->buf_end-d->buf_start));
        if(s==STATE_BUFFER){ size_t k=n-off; if(k>4096)k=4096; if(!k){printf("EOF\n");break;}
            mpeg2_buffer(d,all+off,all+off+k);off+=k; continue; }
        if(s==STATE_INVALID||s==STATE_INVALID_END||s==STATE_END) break;
    }
    mpeg2_close(d);return 0;
}

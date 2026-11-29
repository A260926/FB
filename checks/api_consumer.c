#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "yma_timeline.h"
int main(void){
 uint8_t b=0x77;int16_t out=0;size_t n=0;yma_seek_stats st;
 yma_clip *a=yma_clip_new(&b,1,0,2);if(!a)return 1;
 yma_clip *c=yma_clip_repeat(a,2);if(!c)return 2;yma_clip_release(a);
 if(yma_clip_length(c)!=4)return 3;yma_cursor *cur=yma_cursor_new(c);yma_clip_release(c);if(!cur)return 4;
 if(yma_cursor_seek(cur,3)||yma_cursor_read(cur,&out,1,&n)||n!=1||out!=10480||yma_cursor_tell(cur)!=4)return 5;
 yma_cursor_stats(cur,&st);if(st.scalar_steps>513||st.map_entries>1048576)return 6;
 yma_cursor_free(cur);puts("TIMELINE_CONSUMER_OK");return 0;
}

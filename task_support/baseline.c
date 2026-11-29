#include "replay.h"
#include <assert.h>
#include <stdio.h>
static unsigned delivered;
static void raw(void *p,uint8_t *b,int n,bool sent){(void)p;if(!sent){assert(n==6&&b[0]==0x68);delivered++;}}
int main(void){
    static const uint8_t frame[]={0x68,4,0x83,0,0,0};
    replay_reset(100);Socket s=replay_socket();replay_use(s);
    CS104_Connection c=CS104_Connection_create("memory",2404);assert(c);
    CS104_Connection_setRawMessageHandler(c,raw,NULL);
    assert(CS104_Connection_startThreadless(c));
    replay_feed(s,frame,sizeof frame,100);
    assert(CS104_Connection_run(c,0));assert(delivered==1);
    replay_feed(s,frame,2,101);replay_time(101);
    assert(CS104_Connection_run(c,0));
    replay_time(1101);assert(CS104_Connection_run(c,0));
    replay_feed(s,frame+2,4,1101);assert(CS104_Connection_run(c,0));assert(delivered==2);
    CS104_Connection_stopThreadless(c);assert(replay_closed(s)==1);
    CS104_Connection_destroy(c);replay_free(s);
    puts("BASELINE normal_frames=1 late_completed_frames=1 elapsed_ms=1000 closed=1");return 0;
}

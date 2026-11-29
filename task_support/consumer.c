#include "replay.h"
#include <assert.h>
#include <stdio.h>
/* Fixed consumer: new public symbols plus actual receive, wait and close effects. */
static unsigned delivered;
static void raw(void *p,uint8_t *b,int n,bool sent){(void)p;(void)b;assert(n>0);if(!sent)delivered++;}
int main(void){
    const uint8_t frame[]={0x68,4,0x83,0,0,0};
    replay_reset(100);Socket s=replay_socket();replay_use(s);
    CS104_Connection c=CS104_Connection_create("memory",2404);assert(c);
    CS104_Connection_setFrameAssemblyTimeout(c,20);
    CS104_Connection_setRawMessageHandler(c,raw,NULL);
    assert(CS104_Connection_startThreadless(c));
    replay_feed(s,frame,2,100);assert(CS104_Connection_run(c,0));
    assert(!CS104_Connection_run(c,500));assert(replay_now()==120);
    assert(delivered==0&&replay_closed(s)==1);
    CS104_Connection_destroy(c);replay_free(s);
    CS104_Slave slave=CS104_Slave_create(4,4);assert(slave);
    CS104_Slave_setFrameAssemblyTimeout(slave,20);
    CS104_Slave_startThreadless(slave);
    s=replay_socket();replay_accept(s);CS104_Slave_tick(slave);
    replay_feed(s,frame,2,120);CS104_Slave_tick(slave);
    replay_time(140);CS104_Slave_tick(slave);CS104_Slave_tick(slave);
    assert(replay_closed(s)==1);
    CS104_Slave_stopThreadless(slave);CS104_Slave_destroy(slave);replay_free(s);
    puts("CONSUMER master_expired=1 slave_expired=1 delivered=0");
    return 0;
}

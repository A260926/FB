#include "RtpQueue.h"
#include "ScreamTx.h"
#include "ScreamRx.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
int main(){
 RtpQueue q;ScreamV2Tx tx(0.8f,0.9f,0.06f,2400);ScreamRx rx(999,1,1);
 tx.registerNewStream(&q,42,1.0f,64000,128000,512000);
 uint32_t now=10*65536,ssrc=0;
 // Prime the production startup refresh interval before queueing a media frame.
 if(tx.isOkToTransmit(now,ssrc)!=-1.0f)return 9;
 now+=65536;
 void* input=std::malloc(1000);if(!input)return 2;std::memset(input,0x5a,1000);
 if(!q.push(input,1000,42,100,true,now/65536.0f,90000))return 3;
 tx.newMediaFrame(now,42,1000,true);
 if(tx.isOkToTransmit(now,ssrc)!=0.0f||ssrc!=42)return 4;
 void* packet=nullptr;int size=0;unsigned short seq=0;bool mark=false;uint32_t stamp=0;
 if(!q.pop(&packet,size,ssrc,seq,mark,stamp)||size!=1000||seq!=100||stamp!=90000)return 5;
 tx.addTransmitted(now,ssrc,size,seq,mark,0.0f,stamp);
 rx.receive(now+1000,packet,ssrc,size,seq,0,mark,stamp);
 unsigned char feedback[2048]{};int length=0;
 if(!rx.createStandardizedFeedback(now+2000,true,feedback,length)||length<=0)return 6;
 tx.incomingStandardizedFeedback(now+3000,feedback,length);
 if(!std::isfinite(tx.getSRtt())||tx.getCwnd()<=0||q.sizeOfQueue()!=0)return 7;
 if(tx.getTargetBitrate(now+3000,42)<=0)return 8;
 std::printf("BASELINE queued=1 sent=1 feedback_bytes=%d queue_remaining=0\n",length);
 std::puts("PRODUCTION ScreamRx::createStandardizedFeedback -> ScreamV2Tx::incomingStandardizedFeedback");
 std::free(packet);return 0;
}

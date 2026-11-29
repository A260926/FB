#include "RtpQueue.h"
#include "ScreamTx.h"
#include "PathEpoch.h"
int main(){
 RtpQueue q;ScreamV2Tx tx(0.8f,0.9f,0.06f,2400);
 tx.registerNewStream(&q,42,1.0f,64000,128000,512000);
 const uint32_t now=10*65536;
 if(tx.beginPathEpoch(now,0,1000))return 10;
 if(!tx.beginPathEpoch(now,1,1000))return 11;
 auto a=tx.getPathEpochStats();if(a.epoch!=1||a.activeBytesInFlight||a.drainingBytesInFlight)return 12;
 tx.addTransmitted(now+1,42,160,100,true,0,90000);
 a=tx.getPathEpochStats();if(a.activeBytesInFlight!=160)return 13;
 if(!tx.beginPathEpoch(now+2,2,1000))return 14;
 a=tx.getPathEpochStats();if(a.epoch!=2||a.activeBytesInFlight||a.drainingBytesInFlight!=160)return 15;
 tx.incomingStandardizedFeedback(now+100,0,now+50,100,0,true);
 a=tx.getPathEpochStats();if(a.drainingBytesInFlight||a.activeBytesInFlight||a.drainingAckedBytes!=160)return 16;
 if(tx.beginPathEpoch(now+100,1,1000))return 17;
 return 0;
}

#include "BasicUsageEnvironment.hh"
#include "SimpleRTPSink.hh"
#include "RTCP.hh"
#include "RTCPBitrateController.hh"
#include <cstdint>
#include <cstring>
static uint64_t now(void*){return 0;}
static void limit(void*,uint64_t){}
static Boolean sent(void*,unsigned char const*,unsigned){return True;}
int main(){
 auto* s=BasicTaskScheduler::createNew();auto* e=BasicUsageEnvironment::createNew(*s);
 sockaddr_storage a{};reinterpret_cast<sockaddr_in*>(&a)->sin_family=AF_INET;
 Groupsock g(*e,a,Port(0),1);
 auto* sink=SimpleRTPSink::createNew(*e,&g,96,90000,"video","probe");
 auto* r=RTCPInstance::createNew(*e,&g,64,(unsigned char const*)"probe",sink,nullptr);
 if(!r->enableTMMBR(1000,0,0,limit,nullptr,now,nullptr,sent,nullptr))return 11;
 if(r->currentTMMBRLimit()!=UINT64_MAX)return 12;
 unsigned char p[]={0x80,201,0,1,0,0,0,7,0x83,205,0,4,0,0,0,7,0,0,0,0,0,0,0,0,0,0,0,0};
 uint32_t ss=htonl(sink->SSRC()),w=htonl(8000u<<9);memcpy(p+20,&ss,4);memcpy(p+24,&w,4);
 r->injectReport(p,sizeof p,a);r->tickTMMBR();
 if(r->currentTMMBRLimit()!=8000)return 13;
 r->setTMMBRPacketRate(1);r->disableTMMBR();
 if(r->currentTMMBRLimit()!=UINT64_MAX)return 14;
 Medium::close(r);Medium::close(sink);e->reclaim();delete s;
}

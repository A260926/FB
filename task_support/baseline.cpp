#include "BasicUsageEnvironment.hh"
#include "SimpleRTPSink.hh"
#include "RTCP.hh"
#include <sys/socket.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
static void rr(void* p){++*static_cast<int*>(p);}
static void app(void* p,u_int8_t,u_int32_t name,u_int8_t* bytes,unsigned n){
 if(name!=0x54455354 || n!=4 || bytes[0]!=7) std::abort();
 ++*static_cast<int*>(p);
}
int main(int argc,char** argv){
 TaskScheduler* scheduler=BasicTaskScheduler::createNew();
 UsageEnvironment* env=BasicUsageEnvironment::createNew(*scheduler);
 sockaddr_storage addr{}; auto* a=reinterpret_cast<sockaddr_in*>(&addr); a->sin_family=AF_INET; a->sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 Groupsock rtp(*env,addr,Port(0),1), rtcp(*env,addr,Port(0),1);
 auto* sink=SimpleRTPSink::createNew(*env,&rtp,96,90000,"video","test",1,False);
 auto* instance=RTCPInstance::createNew(*env,&rtcp,64,reinterpret_cast<unsigned char const*>("baseline"),sink,nullptr);
 int fd[2]; if(socketpair(AF_UNIX,SOCK_STREAM,0,fd))return 2;
 instance->setStreamSocket(fd[0],1,nullptr);
 int reports=0,apps=0;instance->setRRHandler(rr,&reports);instance->setAppHandler(app,&apps);
 unsigned char data[]={0x80,201,0,1,0,0,0,9, 0x80,204,0,3,0,0,0,9,'T','E','S','T',7,0,0,0,
  0x83,205,0,4,0,0,0,9,0,0,0,0,0,0,0,0,0,0,0,0};
 uint32_t ssrc=htonl(sink->SSRC());memcpy(data+36,&ssrc,4);
 uint32_t word=htonl(8000u<<9);memcpy(data+40,&word,4);
 instance->injectReport(data,sizeof data,addr);
 unsigned char output[2048];int got=recv(fd[1],output,sizeof output,MSG_DONTWAIT);
 if(reports!=1||apps!=1)return 3;
 bool compatibility=argc>1&&!strcmp(argv[1],"target");
 if(!compatibility&&got>0)return 4;
 std::printf("BASELINE rr=%d app=%d production=RTCPInstance::injectReport\n",reports,apps);
 if(!compatibility)std::puts("STARTPOINT TMMBR notification_bytes=0 RTPFB_unhandled");
 Medium::close(instance);Medium::close(sink);close(fd[0]);close(fd[1]);env->reclaim();delete scheduler;
 return 0;
}

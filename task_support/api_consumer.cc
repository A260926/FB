#include "src/audit/pmp.h"
#include <cstdio>
#define CK(x) do {if(!(x)) return __LINE__;} while(0)
int main() {
 using namespace rv8audit;
 State s; s.x[5]=0x403; s.x[6]=0x1f;
 const std::vector<uint8_t> code={0x73,0x90,0x02,0x3b,0x73,0x10,0x03,0x3a};
 auto r=Analyze(code,s,{{0x1000,0x1020}});
 CK(r.complete && r.events.size()==2 && r.final.addr[0]==0x403 && r.final.cfg[0]==0x1f);
 CK(r.events[0].offset==0 && r.events[0].after==0x403);
 CK(r.events[1].spans.size()==1);
 const auto &p=r.events[1].spans[0];
 CK(p.lo==0x1000 && p.hi==0x1020 && p.permissions==7 && p.winner==0);
 auto d=Check(r.final,{0x1004,4,Priv::S,Access::Write});
 CK(d.allowed && d.winner==0 && d.effective==Priv::S);
 CK(!Check(r.final,{0x101e,4,Priv::M,Access::Execute}).allowed);
 CK(s.addr[0]==0 && s.cfg[0]==0);
 std::puts("API_CONSUMER events=2 span=[4096,4128) permissions=7 winner=0");
 return 0;
}

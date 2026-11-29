#include "libudis86/rtm.h"
#include <stdio.h>
#include <string.h>
#define CK(x) do { if (!(x)) return __LINE__; } while(0)
static int check_boundaries(void) {
 const uint8_t normal[]={0x48,0x8b,0x05,0xfa,0x0f,0,0,0xc3};
 const uint8_t fs[]={0x64,0x48,0x8b,0x05,0xf9,0x0f,0,0,0xc3};
 const uint8_t gs[]={0x65,0x48,0x8b,0x05,0xf9,0x0f,0,0,0xc3};
 const uint8_t mixed[]={0x74,0x01,0xc3,0x0f,0x0b};
 const uint8_t *codes[]={normal,fs,gs,mixed};
 const size_t sizes[]={sizeof normal,sizeof fs,sizeof gs,sizeof mixed};
 struct ud_rtm_cell cell={0x2001,3}; struct ud_rtm_input in;
 struct ud_rtm_report *r; unsigned i;
 memset(&in,0,sizeof in); in.base=0x1000; in.cells=&cell; in.cell_count=1;
 in.max_states=64; in.max_depth=4;
 for(i=0;i<4;i++) {
  in.code=codes[i]; in.size=sizes[i]; r=NULL;
  CK(ud_rtm_analyze(&in,&r)==0 && r);
  if(i==0) {
   CK(r->complete && r->diagnostic_count==0 && r->terminal_count==1);
   CK(r->terminals[0].pc==7 && r->terminals[0].gpr[0]==3);
  } else {
   CK(!r->complete && r->diagnostic_count==1);
   CK(r->diagnostics[0].reason==UD_RTM_UNSUPPORTED);
   CK(r->diagnostics[0].pc==(i==3?3:0));
   CK(r->terminal_count==(i==3?1:0));
   if(i==3) CK(r->terminals[0].pc==2);
  }
  ud_rtm_free(r);
 }
 puts("API_BOUNDARIES normal=3 fs=unsupported gs=unsupported mixed=partial");
 return 0;
}
int main(void) {
 /* xbegin +14; mov qword [rip+0xff0],7; xabort 42; mov rbx,rax; ret */
 const uint8_t code[]={0xc7,0xf8,14,0,0,0, 0x48,0xc7,0x05,0xf0,0x0f,0,0,7,0,0,0, 0xc6,0xf8,42, 0x48,0x89,0xc3,0xc3};
 uint8_t b[sizeof code]; struct ud_rtm_input in; struct ud_rtm_report *r=NULL;
 struct ud_rtm_cell cell={0x2001,3}; size_t i; int zero=0,explicit_abort=0;
 memcpy(b,code,sizeof b);
 memset(&in,0,sizeof in); in.code=b; in.size=sizeof b; in.base=0x1000;
 in.cells=&cell; in.cell_count=1; in.max_states=128; in.max_depth=4; in.gpr[0]=99;
 CK(ud_rtm_analyze(&in,&r)==0 && r && r->complete && r->terminal_count==2);
 for(i=0;i<r->terminal_count;i++) {
  CK(r->terminals[i].pc==23 && r->terminals[i].memory[0]==3);
  if(r->terminals[i].gpr[3]==0) zero=1;
  if(r->terminals[i].gpr[3]==0x2a000001u) explicit_abort=1;
  CK(r->terminals[i].trace_count>0);
 }
 CK(zero && explicit_abort && r->event_count>0 && cell.value==3);
 ud_rtm_free(r); ud_rtm_free(NULL);
 CK(check_boundaries()==0);
 puts("API_CONSUMER terminals=2 memory=3 rollback_status=704643073");
 return 0;
}

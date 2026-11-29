#include <Zydis/SecretFlow.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
 const unsigned char code[]={0x90,0xc3};
 ZydisSecretBlock block={0,2,0,0};
 ZydisSecretRequest req; ZydisSecretReport report;
 memset(&req,0,sizeof(req)); memset(&report,0,sizeof(report));
 req.code=code; req.length=2; req.blocks=&block; req.block_count=1;
 assert(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req,&report)));
 assert(report.state_count==2 && report.event_count==0);
 assert(report.states[0].offset==0 && report.states[1].offset==1);
 assert(report.states[0].control==0 && report.states[1].control==0);
 ZydisSecretFlowFree(&report);
 assert(report.states==0 && report.events==0 && report.state_count==0 && report.event_count==0);
 puts("API_SMOKE_OK states=2 events=0"); return 0;
}

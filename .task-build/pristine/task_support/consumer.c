/* Fixed consumer: no liveness analysis or relocation implementation. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
#include "arm64_liveness.h"
#include "checked_example.h"
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"CONTRACT_FAIL line=%d %s\n",__LINE__,#x); return 1; } } while (0)
static int nop_result(const insn_t *code, const insn_t *out, size_t n) {
    uintptr_t dest; memcpy(&dest,out+LITERAL_POOL_OFFSET,sizeof dest);
    return n==4 && out[0]==0xd503201fU && out[1]==0xd503201fU &&
        (out[2]&0xff00001fU)==0x58000009U && out[3]==0xd61f0120U &&
        dest==(uintptr_t)(code+2);
}
int main(void) {
    insn_t code[2]={0xd503201fU,0xd503201fU}, saved[2], out[TRAMPOLINE_SIZE];
    size_t n=999; ip_displacement_t disp; funchook_t *f=funchook_create();
    REQUIRE(f); memcpy(saved,code,sizeof code); memset(out,0xa5,sizeof out);
    REQUIRE(funchook_make_trampoline_checked(f,&disp,code,sizeof code,0,out,&n)==0);
    REQUIRE(nop_result(code,out,n)); REQUIRE(!memcmp(saved,code,sizeof code));
    n=999; memset(out,0xa5,sizeof out);
    REQUIRE(funchook_make_trampoline_checked(f,&disp,code,sizeof code,0xfe00U,out,&n)==FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS);
    REQUIRE(n==0); REQUIRE(!memcmp(saved,code,sizeof code));
    n=999; memset(out,0xa5,sizeof out);
    REQUIRE(liveness_checked_example(f,code,out,&n)==0);
    REQUIRE(nop_result(code,out,n)); REQUIRE(!memcmp(saved,code,sizeof code));
    REQUIRE(funchook_destroy(f)==0);
    puts("CHECKED_CONSUMER_COMPLETE nop=4 reject_all_live=1 example=1"); return 0;
}

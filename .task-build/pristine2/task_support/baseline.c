#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
int main(void) {
    uint32_t code[64], saved[64], out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t size;
    for (size_t i=0;i<64;i++) code[i]=0xd503201fU;
    memcpy(saved,code,sizeof code);
    funchook_t *f=funchook_create();
    assert(f);
    assert(funchook_make_trampoline(f,&disp,code,out,&size)==0);
    assert(size==4 && out[0]==code[0] && out[1]==code[1]);
    assert((out[2]&31)==9 && out[3]==0xd61f0120U);
    assert(*(uintptr_t *)(out+LITERAL_POOL_OFFSET)==(uintptr_t)(code+2));
    assert(!memcmp(code,saved,sizeof code));
    printf("ARM64_BASELINE nop_words=%zu scratch=%u continuation_words=2\n",size,out[2]&31);
    code[0]=0x10000040U; /* ADR X0, PC+8 */
    assert(funchook_make_trampoline(f,&disp,code,out,&size)==0);
    assert(size==4 && (out[0]&0xff00001fU)==0x58000000U);
    assert(*(uintptr_t *)(out+LITERAL_POOL_OFFSET)==(uintptr_t)(code+2));
    printf("ARM64_BASELINE adr_words=%zu destination=%u target_delta=8\n",size,out[0]&31);
    code[0]=0x58000080U; /* LDR X0, PC+16 */
    assert(funchook_make_trampoline(f,&disp,code,out,&size)==0);
    assert(size==5 && (out[0]&31)==9 && out[1]==0xf9400120U);
    assert(*(uintptr_t *)(out+LITERAL_POOL_OFFSET)==(uintptr_t)(code+4));
    assert(*(uintptr_t *)(out+LITERAL_POOL_OFFSET+2)==(uintptr_t)(code+2));
    printf("ARM64_BASELINE literal_words=%zu load_register=%u target_delta=16\n",size,out[0]&31);
    assert(funchook_destroy(f)==0);
    return 0;
}

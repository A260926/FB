#ifndef DECODE_API_CHECKS_H
#define DECODE_API_CHECKS_H
#include <assert.h>
#include <string.h>
static void decode_api_checks(void) {
    const uint8_t compressed[] = {0x01,0x00}; /* C.NOP -> ADDI x0,x0,0 */
    const uint8_t addi[] = {0x13,0x05,0x30,0x00}; /* ADDI a0,x0,3 */
    rv_decode out;
    size_t length = 99;
    memset(&out,0xa5,sizeof(out));
    assert(rv_decode64_bounded(compressed,sizeof(compressed),0x1018,&out,&length)==0);
    assert(length==2 && out.pc==0x1018 && out.inst==1);
    assert(out.op==rv_op_addi && out.rd==0 && out.rs1==0 && out.imm==0);
    assert(rv_decode64_bounded(addi,sizeof(addi),0x1020,&out,&length)==0);
    assert(length==4 && out.pc==0x1020 && out.inst==0x00300513);
    assert(out.op==rv_op_addi && out.rd==10 && out.rs1==0 && out.imm==3);
    const uint8_t short16[] = {0x01};
    const uint8_t short32[] = {0x13,0x05,0x30};
    const uint8_t *shorts[] = {short16,short32};
    const size_t sizes[] = {sizeof(short16),sizeof(short32)};
    for (size_t i=0;i<2;++i) {
        unsigned char before[sizeof(out)];
        memset(&out,0xa5,sizeof(out));
        memcpy(before,&out,sizeof(out));
        length=99;
        assert(rv_decode64_bounded(shorts[i],sizes[i],0x1040,&out,&length)==-2);
        assert(length==99 && memcmp(before,&out,sizeof(out))==0);
    }
}
#endif

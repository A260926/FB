#include <assert.h>
#include <stdio.h>
#include <string.h>
#define CHIPS_IMPL
#include "../chips/m6502.h"
#define CHIPS_UTIL_IMPL
#include "../util/m6502dasm.h"
static uint8_t mem[65536];
static uint16_t pos;
static char text[80];
static unsigned out;
static uint8_t in(void *u) { (void)u; return mem[pos++]; }
static void put(char c, void *u) { (void)u; assert(out+1<sizeof text); text[out++]=c; }
int main(void) {
    /* LDA #$2A; ADC #$03; STA $0200; JMP $8007 */
    const uint8_t code[]={0xA9,0x2A,0x69,0x03,0x8D,0x00,0x02,0x4C,0x07,0x80};
    memcpy(mem+0x8000,code,sizeof code); mem[0xFFFC]=0; mem[0xFFFD]=0x80;
    pos=0x8000; assert(m6502dasm_op(pos,in,put,NULL)==0x8002);
    assert(strcmp(text,"LDA #$2A")==0);
    m6502_t cpu; m6502_desc_t desc={0}; desc.bcd_disabled=true;
    uint64_t pins=m6502_init(&cpu,&desc);
    for(unsigned t=0;t<80;t++) {
        pins=m6502_tick(&cpu,pins);
        uint16_t a=M6502_GET_ADDR(pins);
        if(pins&M6502_RW) { M6502_SET_DATA(pins,mem[a]); }
        else mem[a]=M6502_GET_DATA(pins);
    }
    assert(mem[0x0200]==0x2D); assert(m6502_a(&cpu)==0x2D);
    FILE *f=fopen("build/demo-fixed.bin","wb"); assert(f);
    uint8_t rom[0x4000]={0}; const uint8_t demo[]={0xA9,0x2A,0x8D,0,2,0}; memcpy(rom,demo,sizeof demo);
    assert(fwrite(rom,1,sizeof rom,f)==sizeof rom); assert(fclose(f)==0);
    f=fopen("build/demo-bank0.bin","wb"); assert(f); memset(rom,0,sizeof rom);
    assert(fwrite(rom,1,sizeof rom,f)==sizeof rom); assert(fclose(f)==0);
    printf("BASELINE_6502_OK disasm=%s stored=%u\n",text,mem[0x0200]);
}

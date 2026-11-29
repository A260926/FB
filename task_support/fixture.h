#ifndef QVM_FIXTURE_H
#define QVM_FIXTURE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
/* Ordinary QVM bytes: ENTER 8; [POP]; CONST 42; LEAVE 8. */
static void qput32(unsigned char *p, uint32_t n) { unsigned i; for(i=0;i<4;i++) p[i]=(unsigned char)(n>>(8*i)); }
static size_t qfixture(unsigned char out[64],int underflow) {
 unsigned char code[16]={3,8,0,0,0,8,42,0,0,0,4,8,0,0,0};
 size_t n=15;
 if(underflow){memmove(code+6,code+5,10);code[5]=7;n++;}
 memset(out,0,64);qput32(out,0x12721444);qput32(out+4,3+!!underflow);
 qput32(out+8,32);qput32(out+12,(uint32_t)n);qput32(out+16,(uint32_t)(32+n));
 qput32(out+20,4);qput32(out+28,65536);memcpy(out+32,code,n);return 32+n+4;
}
#endif

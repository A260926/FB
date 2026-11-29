#ifndef MOD_FIXTURE_H
#define MOD_FIXTURE_H
#include <string.h>
static void make_mod(unsigned char data[2140]) {
 int i;memset(data,0,2140);memcpy(data,"PCM control",11);
 data[42]=0;data[43]=16;data[45]=64;data[49]=16;
 data[950]=1;memcpy(data+1080,"M.K.",4);
 data[1084]=1;data[1085]=172;data[1086]=16;
 for(i=0;i<32;i++)data[2108+i]=(unsigned char)(i<16 ? i*8-64:184-i*8);
}
#endif

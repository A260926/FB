#ifndef DEEP_FIXTURE_H
#define DEEP_FIXTURE_H
#include <stddef.h>
#include <string.h>
/* Ordinary Itanium encoding: void-free function f with one A<...int...> argument. */
static int deep_fixture(char *symbol,size_t symbol_cap,char *display,size_t display_cap,unsigned depth){
 size_t i,pos=0;if(symbol_cap<(size_t)depth*4+6||display_cap<(size_t)depth*3+7)return 0;
 memcpy(symbol,"_Z1f",4);pos=4;
 for(i=0;i<depth;i++){memcpy(symbol+pos,"1AI",3);pos+=3;}
 symbol[pos++]='i';for(i=0;i<depth;i++)symbol[pos++]='E';symbol[pos]=0;
 memcpy(display,"f(",2);pos=2;
 for(i=0;i<depth;i++){memcpy(display+pos,"A<",2);pos+=2;}
 memcpy(display+pos,"int",3);pos+=3;
 for(i=0;i<depth;i++)display[pos++]='>';
 display[pos++]=')';display[pos]=0;return 1;
}
#endif

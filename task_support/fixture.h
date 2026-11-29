#ifndef TASK_FIXTURE_H
#define TASK_FIXTURE_H
#include <string.h>
#define TASK_MOD_BYTES (1084+1024+64)
static void task_be16(unsigned char*p,unsigned v){p[0]=(v>>8)&255;p[1]=v&255;}
static void task_note(unsigned char*m,int row,int ch,int period,int sample,int effect,int value){unsigned char*p=m+1084+(row*4+ch)*4;p[0]=(sample&0xf0)|((period>>8)&15);p[1]=period&255;p[2]=((sample&15)<<4)|effect;p[3]=value;}
static void task_fixture(unsigned char*m,int musical){
 memset(m,0,TASK_MOD_BYTES);memcpy(m,"synthetic PCM fixture",20);task_be16(m+20+22,32);m[20+25]=32;task_be16(m+20+28,32);m[950]=1;memcpy(m+1080,"M.K.",4);
 for(int i=0;i<64;i++)m[2108+i]=musical?(unsigned char)((i*37)%127-63):64;
 task_note(m,0,0,428,1,0,0);
 if(musical){task_note(m,0,1,339,1,0,0);task_note(m,1,0,0,0,4,0x47);task_note(m,2,1,0,0,0xE,0xFF);task_note(m,3,0,0,0,0xA,0x02);task_note(m,4,0,0,0,0xE,0xC3);task_note(m,5,0,285,1,0,0);}
}
#endif

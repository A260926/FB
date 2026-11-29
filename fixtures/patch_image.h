#ifndef PATCH_IMAGE_H
#define PATCH_IMAGE_H
#include <stdint.h>
#include <stddef.h>
static void fixture_word(uint8_t *out,uint32_t value){for(size_t i=0;i<4;++i)out[i]=(uint8_t)(value>>(8*i));}
static void fixture_patch_image(uint8_t out[32],int synchronized){
 const uint32_t words[8]={0x00000297u,0x90020337u,0x00130313u,0x0062ac23u,
                         synchronized?0x0000100fu:0x0ff0000fu,0x0040006fu,0x00000013u,0x00100073u};
 for(size_t i=0;i<8;++i)fixture_word(out+4*i,words[i]);
}
#endif

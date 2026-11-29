#include "aes.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){
 const uint8_t key[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
 const uint8_t plain[16]={0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
 const uint8_t expected[16]={0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
 struct AES_ctx ctx;uint8_t block[16],iv[16]={0};memcpy(block,plain,16);AES_init_ctx(&ctx,key);AES_ECB_encrypt(&ctx,block);assert(!memcmp(block,expected,16));AES_ECB_decrypt(&ctx,block);assert(!memcmp(block,plain,16));
 memcpy(iv,plain,16);memset(block,0,16);AES_init_ctx_iv(&ctx,key,iv);AES_CTR_xcrypt_buffer(&ctx,block,16);assert(!memcmp(block,expected,16));assert(ctx.Iv[15]==0);assert(ctx.Iv[14]==0xef);
 puts("AES_BASELINE_OK ecb=69c4e0d86a7b0430d8cdb78070b4c55a decrypt=original ctr=reference counter_carry=1");
 puts("GAP full_secret_state_and_sbox_indices_no_masked_core");return 0;
}

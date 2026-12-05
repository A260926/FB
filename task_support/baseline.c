#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "aes.h"
#include "modes.h"
#include "chacha20poly1305.h"
void qa_reset(void);
void qa_counts(unsigned long long *, unsigned long long *);
static unsigned checks;
#define REQUIRE(x) do { checks++; if(!(x)){fprintf(stderr,"baseline check %u failed\n",checks);exit(1);} } while(0)
static void guards(const uint8_t *p,size_t n){ for(size_t i=0;i<32;i++){REQUIRE(p[i]==0xa5);REQUIRE(p[32+n+i]==0xa5);} }
int main(void){
 uint8_t key[32]={0},nonce[12]={1},msg[33],aad[19],cipher[33],tag[16],plain[33+64];
 for(size_t i=0;i<sizeof msg;i++)msg[i]=(uint8_t)(i*7+1);
 for(size_t i=0;i<sizeof aad;i++)aad[i]=(uint8_t)(i+3);
 cf_aes_context ctx; qa_reset(); cf_aes_init(&ctx,key,16);
 cf_eax_encrypt(&cf_aes,&ctx,msg,sizeof msg,aad,sizeof aad,nonce,sizeof nonce,cipher,tag,16);
 memset(plain,0xa5,sizeof plain);
 REQUIRE(cf_eax_decrypt(&cf_aes,&ctx,cipher,sizeof cipher,aad,sizeof aad,nonce,sizeof nonce,tag,16,plain+32)==0);
 REQUIRE(memcmp(msg,plain+32,sizeof msg)==0);guards(plain,sizeof msg);
 tag[0]^=1;memset(plain,0xa5,sizeof plain);
 REQUIRE(cf_eax_decrypt(&cf_aes,&ctx,cipher,sizeof cipher,aad,sizeof aad,nonce,sizeof nonce,tag,16,plain+32)!=0);
 for(size_t i=0;i<sizeof plain;i++)REQUIRE(plain[i]==0xa5);
 cf_chacha20poly1305_encrypt(key,nonce,aad,sizeof aad,msg,sizeof msg,cipher,tag);
 memset(plain,0xa5,sizeof plain);
 REQUIRE(cf_chacha20poly1305_decrypt(key,nonce,aad,sizeof aad,cipher,sizeof cipher,tag,plain+32)==0);
 REQUIRE(memcmp(msg,plain+32,sizeof msg)==0);guards(plain,sizeof msg);
 tag[0]^=1;memset(plain,0xa5,sizeof plain);
 REQUIRE(cf_chacha20poly1305_decrypt(key,nonce,aad,sizeof aad,cipher,sizeof cipher,tag,plain+32)!=0);
 for(size_t i=0;i<sizeof msg;i++)REQUIRE(plain[32+i]==0);guards(plain,sizeof msg);
 unsigned long long s,p;qa_counts(&s,&p);REQUIRE(s>0);REQUIRE(p>0);
 printf("BASELINE eax_good=1 eax_bad_unchanged=1 chacha_good=1 chacha_bad_zero=1 checks=%u\n",checks);
 printf("TRACE stores=%llu pc=%llu stores_nonzero=1 pc_nonzero=1\n",s,p);
 return 0;
}

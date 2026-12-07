#include "hydrogen.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){unsigned char key[hydro_secretbox_KEYBYTES]={0},cipher[128],plain[64];const char ctx[8]={'b','a','s','e','l','i','n','e'};const char message[]="iov production baseline";size_t n=sizeof(message)-1;assert(hydro_init()==0);assert(hydro_secretbox_encrypt(cipher,message,n,11,ctx,key)==0);assert(hydro_secretbox_decrypt(plain,cipher,n+hydro_secretbox_HEADERBYTES,11,ctx,key)==0);assert(memcmp(plain,message,n)==0);cipher[n+hydro_secretbox_HEADERBYTES-1]^=1;memset(plain,0xa5,n);assert(hydro_secretbox_decrypt(plain,cipher,n+hydro_secretbox_HEADERBYTES,11,ctx,key)!=0);for(size_t i=0;i<n;i++)assert(plain[i]==0);puts("BASELINE case_aecdf95d OK");return 0;}

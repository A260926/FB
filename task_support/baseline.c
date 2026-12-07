#include "srtp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static srtp_t session(void){srtp_policy_t p=NULL;srtp_t s=NULL;uint8_t key[16]={0},salt[14]={0};srtp_ssrc_t ssrc={ssrc_specific,0x01020304};assert(srtp_policy_create(&p)==srtp_err_status_ok);assert(srtp_policy_set_ssrc(p,ssrc)==srtp_err_status_ok);assert(srtp_policy_set_profile(p,srtp_profile_aes128_cm_sha1_80)==srtp_err_status_ok);assert(srtp_policy_add_key(p,key,sizeof key,salt,sizeof salt,NULL,0)==srtp_err_status_ok);assert(srtp_create(&s,p)==srtp_err_status_ok);srtp_policy_destroy(p);return s;}
static void packet(uint8_t *p,unsigned seq){const uint8_t b[15]={0x80,0x60,0,0,0,0,0,0,1,2,3,4,'a','b','c'};memcpy(p,b,15);p[2]=(uint8_t)(seq>>8);p[3]=(uint8_t)seq;}
int main(void){assert(srtp_init()==srtp_err_status_ok);srtp_t tx=session(),rx=session();uint8_t p[15],c[64],o[64];packet(p,77);size_t n=sizeof c,z=sizeof o;assert(srtp_protect(tx,p,sizeof p,c,&n,0)==srtp_err_status_ok);assert(n>sizeof p);assert(srtp_unprotect(rx,c,n,o,&z)==srtp_err_status_ok);assert(z==sizeof p&&memcmp(o,p,sizeof p)==0);z=sizeof o;assert(srtp_unprotect(rx,c,n,o,&z)==srtp_err_status_replay_fail);srtp_dealloc(tx);srtp_dealloc(rx);assert(srtp_shutdown()==srtp_err_status_ok);puts("BASELINE case_6ac80fbd OK");return 0;}

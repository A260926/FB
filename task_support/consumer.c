#include "wire.h"
#include "api-contract.h"
int main(void){
 assert(yr_initialize()==ERROR_SUCCESS);YR_RULES*r=wire_rules();YR_SCANNER*s=NULL;assert(yr_scanner_create(r,&s)==ERROR_SUCCESS);
 assert(yr_scanner_set_contiguous_mode(s,2048)==ERROR_SUCCESS);
 const unsigned char text[]="_SYNTHETIC_AbbbZ_";
 struct observed a=wire_scan(s,text,sizeof(text)-1,3,4096);
 assert(a.callbacks==1&&a.lit==1&&a.lit_at==4097&&a.rx==1&&a.rx_at==4107&&a.rx_len==5);
 unsigned char*p=malloc(5002);assert(p);p[0]='A';memset(p+1,'b',5000);p[5001]='Z';
 struct observed b=wire_scan(s,p,5002,137,0);assert(b.rx==1&&b.rx_at==0&&b.rx_len==5002);
 assert(yr_scanner_set_contiguous_mode(s,0)==ERROR_SUCCESS);
 struct observed c=wire_scan(s,text,sizeof(text)-1,3,0);assert(c.lit==0&&c.rx==0);
 printf("STREAM_PRODUCTION literal_at=%lld regex_length=%lld legacy_split=%d\n",(long long)a.lit_at,(long long)b.rx_len,c.lit);
 free(p);yr_scanner_destroy(s);yr_rules_destroy(r);assert(yr_finalize()==ERROR_SUCCESS);return 0;
}

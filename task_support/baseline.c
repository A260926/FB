#include "wire.h"
int main(void){
 assert(yr_initialize()==ERROR_SUCCESS);YR_RULES*r=wire_rules();YR_SCANNER*s=NULL;assert(yr_scanner_create(r,&s)==ERROR_SUCCESS);
 const unsigned char short_text[]="_SYNTHETIC_AbbbZ_";
 struct observed a=wire_scan(s,short_text,sizeof(short_text)-1,64,0);
 assert(a.callbacks==1&&a.lit==1&&a.lit_at==1&&a.rx==1&&a.rx_at==11&&a.rx_len==5);
 printf("NORMAL literal_count=%d literal_at=%lld regex_count=%d regex_len=%lld\n",a.lit,(long long)a.lit_at,a.rx,(long long)a.rx_len);
 struct observed b=wire_scan(s,short_text,sizeof(short_text)-1,3,0);
 assert(b.callbacks==1&&b.lit==0&&b.rx==0);
 printf("OLD_BLOCK_GAP literal=%d regex=%d\n",b.lit,b.rx);
 unsigned char*long_text=malloc(5002);assert(long_text);long_text[0]='A';memset(long_text+1,'b',5000);long_text[5001]='Z';
 struct observed c={0};yr_scanner_set_callback(s,wire_callback,&c);
 assert(yr_scanner_scan_mem(s,long_text,5002)==ERROR_SUCCESS);assert(c.rx==0);
 printf("OLD_SPAN_GAP length=5002 matches=%d\n",c.rx);
 free(long_text);yr_scanner_destroy(s);yr_rules_destroy(r);assert(yr_finalize()==ERROR_SUCCESS);return 0;
}

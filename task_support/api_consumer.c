#include "fixture.h"
#include "h261_rtp.h"
static unsigned count;static int bad;
static void emit(const uint8_t*p,size_t n,void*opaque){
 (void)opaque;count++;if(n<17||p[0]!=0x80||p[1]!=(0x80|31)||p[2]!=0x12||p[3]!=0x34||p[8]!=1||p[9]!=2||p[10]!=3||p[11]!=4)bad=1;
}
int main(void){
 h261_context_t*c=make_context(H261_SOURCE_FORMAT_QCIF);if(!c)return 1;prepare_picture(c,0);
 h261_rtp_picture_t*p=NULL;if(h261_rtp_capture_picture(c,&p)||!p)return 2;
 free_context(c);uint16_t seq=0x1234;
 if(h261_rtp_packetize(p,65535,0x01020304,9000,&seq,emit,NULL)||count!=1||bad||seq!=0x1235)return 3;
 h261_rtp_picture_free(p);puts("H261_RTP_API_OK packets=1 sequence=4661");return 0;
}

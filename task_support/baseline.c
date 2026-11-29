/* Normal-path support, CC0-1.0. */
#include "rist-private.h"
#include "udp-private.h"
#include "proto/protocol_rtp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned sent[3];
static uint16_t sequences[8];
static unsigned count;
static ssize_t capture(void *opaque,int fd,const void *data,size_t len,int flags,const struct sockaddr *a,socklen_t alen) {
 (void)opaque;(void)flags;(void)a;(void)alen;
 const unsigned char *p=data;
 if(fd<1 || fd>2 || len!=32 || p[0]!=0x80 || p[1]!=33 || p[12]!=0x47 || p[31]!=0x5a) return -1;
 sent[fd]++; sequences[count++]=(uint16_t)((p[2]<<8)|p[3]);
 return (ssize_t)len;
}
int main(void) {
 struct rist_sender *s=calloc(1,sizeof(*s));
 struct rist_peer *p=calloc(2,sizeof(*p));
 if(!s||!p)return 2;
 s->common.profile=RIST_PROFILE_SIMPLE;s->common.seq=400;
 s->common.transport_active=true;s->common.transport.sendto=capture;
 s->common.PEERS=p;s->total_weight=2;s->weight_counter=2;
 for(int i=0;i<2;i++){
  p[i].sender_ctx=s;p[i].is_data=true;p[i].authenticated=true;p[i].sd=i+1;
  p[i].address_family=AF_INET;p[i].address_len=sizeof(struct sockaddr_in);
  p[i].config.weight=1;p[i].w_count=1;p[i].adv_flow_id=42;p[i].adv_peer_id=i+1;
 }
 p[0].next=&p[1];
 unsigned char data[RIST_MAX_PAYLOAD_OFFSET+20];memset(data,0,sizeof(data));
 data[RIST_MAX_PAYLOAD_OFFSET]=0x47;data[sizeof(data)-1]=0x5a;
 struct rist_buffer b={0};b.data=data;b.size=20;b.type=RIST_PAYLOAD_TYPE_DATA_RAW;
 for(unsigned i=0;i<4;i++){b.seq_rtp=100+i;rist_sender_send_data_balanced(s,&b);}
 if(count!=4||sent[1]!=2||sent[2]!=2||s->common.seq!=404)return 3;
 for(unsigned i=0;i<4;i++)if(sequences[i]!=100+i)return 4;
 if(p[0].stats_sender_instant.sent!=2||p[1].stats_sender_instant.sent!=2)return 5;
 printf("BASELINE weighted_paths=%u,%u datagrams=%u wire_bytes=32 rtp_seq=100..103 payload=47..5a stats=2,2\n",sent[1],sent[2],count);
 free(p);free(s);return 0;
}

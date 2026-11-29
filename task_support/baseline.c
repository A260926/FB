#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lwip/init.h"
#include "lwip/ip4.h"
#include "lwip/inet_chksum.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/stats.h"
#include "lwip/prot/ip4.h"
static struct netif nif;
static ip4_addr_t local, remote, mask, gw;
static struct tcp_pcb *child;
static unsigned tx, accepted, bytes, fins;
static u32_t server_isn;
static err_t output(struct netif *n, struct pbuf *p, const ip4_addr_t *dst) {
  unsigned char b[100]; (void)n; (void)dst;
  unsigned len=pbuf_copy_partial(p,b,sizeof b,0);
  assert(len>=40); struct tcp_hdr h; memcpy(&h,b+20,sizeof h);
  if ((TCPH_FLAGS(&h)&(TCP_SYN|TCP_ACK))==(TCP_SYN|TCP_ACK)) server_isn=lwip_ntohl(h.seqno);
  tx++; return ERR_OK;
}
static err_t setup(struct netif *n) { n->name[0]='m';n->name[1]='0';n->mtu=1500;n->output=output;return ERR_OK; }
static err_t recv_cb(void *arg, struct tcp_pcb *p, struct pbuf *b, err_t e) {
  (void)arg; assert(e==ERR_OK);
  if (!b) { fins++; return ERR_OK; }
  char data[4]; assert(b->tot_len==4); assert(pbuf_copy_partial(b,data,4,0)==4); assert(memcmp(data,"PING",4)==0);
  bytes+=b->tot_len; tcp_recved(p,b->tot_len); pbuf_free(b); return ERR_OK;
}
static err_t accept_cb(void *arg, struct tcp_pcb *p, err_t e) {
  (void)arg;assert(e==ERR_OK);accepted++;child=p;tcp_recv(p,recv_cb);return ERR_OK;
}
static void send_packet(u32_t seq, u32_t ack, unsigned flags, const char *data, u16_t len) {
  struct pbuf *p=pbuf_alloc(PBUF_RAW,40+len,PBUF_RAM);assert(p);
  memset(p->payload,0,p->len);
  struct ip_hdr *ip=p->payload;
  IPH_VHL_SET(ip,4,5);IPH_TTL_SET(ip,64);IPH_PROTO_SET(ip,IP_PROTO_TCP);IPH_LEN_SET(ip,lwip_htons(40+len));
  ip->src.addr=remote.addr;ip->dest.addr=local.addr;IPH_CHKSUM_SET(ip,inet_chksum(ip,20));
  struct tcp_hdr *t=(struct tcp_hdr *)((char *)p->payload+20);
  t->src=lwip_htons(40000);t->dest=lwip_htons(8080);t->seqno=lwip_htonl(seq);t->ackno=lwip_htonl(ack);
  TCPH_HDRLEN_FLAGS_SET(t,5,flags);t->wnd=lwip_htons(4096);
  if(len)memcpy(t+1,data,len);
  assert(pbuf_remove_header(p,20)==0);t->chksum=inet_chksum_pseudo(p,IP_PROTO_TCP,p->tot_len,&remote,&local);
  assert(pbuf_add_header(p,20)==0);assert(ip4_input(p,&nif)==ERR_OK);
}
int main(void) {
  lwip_init();IP4_ADDR(&local,192,0,2,1);IP4_ADDR(&remote,192,0,2,2);IP4_ADDR(&mask,255,255,255,0);ip4_addr_set_zero(&gw);
  assert(netif_add(&nif,&local,&mask,&gw,NULL,setup,ip4_input));netif_set_default(&nif);netif_set_up(&nif);netif_set_link_up(&nif);
  struct tcp_pcb *p=tcp_new();assert(p);assert(tcp_bind(p,IP_ADDR_ANY,8080)==ERR_OK);
  struct tcp_pcb *listener=tcp_listen_with_backlog(p,4);assert(listener);tcp_accept(listener,accept_cb);
  send_packet(1000,0,TCP_SYN,NULL,0);
  assert(tcp_active_pcbs && tcp_active_pcbs->state==SYN_RCVD);assert(accepted==0);
  assert(lwip_stats.memp[MEMP_TCP_PCB]->used==1);assert(lwip_stats.memp[MEMP_TCP_SEG]->used==1);
  send_packet(1001,server_isn+1,TCP_ACK,NULL,0);assert(accepted==1&&child&&child->state==ESTABLISHED);
  send_packet(1001,server_isn+1,TCP_ACK|TCP_PSH,"PING",4);assert(bytes==4);
  assert(tcp_write(child,"PONG",4,TCP_WRITE_FLAG_COPY)==ERR_OK);assert(tcp_output(child)==ERR_OK);
  send_packet(1005,server_isn+5,TCP_ACK|TCP_FIN,NULL,0);assert(fins==1&&child->state==CLOSE_WAIT);
  tcp_abort(child);assert(tcp_close(listener)==ERR_OK);
  assert(lwip_stats.memp[MEMP_TCP_PCB]->used==0);assert(lwip_stats.memp[MEMP_TCP_SEG]->used==0);
  assert(lwip_stats.memp[MEMP_TCP_PCB_LISTEN]->used==0);assert(lwip_stats.memp[MEMP_PBUF_POOL]->used==0);
  printf("LWIP_BASELINE syn_rcvd=1 accepted=%u received=%u fin=%u tx=%u pcb_used=0 segments_used=0\n",accepted,bytes,fins,tx);
  return 0;
}

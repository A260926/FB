#include "intel-pt.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){uint8_t bytes[128];struct pt_config c;pt_config_init(&c);c.begin=bytes;c.end=bytes+sizeof bytes;
 struct pt_encoder*e=pt_alloc_encoder(&c);assert(e);struct pt_packet p;memset(&p,0,sizeof p);p.type=ppt_psb;assert(pt_enc_next(e,&p)>0);
 p.type=ppt_fup;p.payload.ip.ipc=pt_ipc_sext_48;p.payload.ip.ip=0x1000;assert(pt_enc_next(e,&p)>0);
 memset(&p,0,sizeof p);p.type=ppt_mode;p.payload.mode.leaf=pt_mol_exec;p.payload.mode.bits.exec=pt_set_exec_mode(ptem_64bit);assert(pt_enc_next(e,&p)>0);
 memset(&p,0,sizeof p);p.type=ppt_tsc;p.payload.tsc.tsc=1000;assert(pt_enc_next(e,&p)>0);
 p.type=ppt_psbend;assert(pt_enc_next(e,&p)>0);memset(&p,0,sizeof p);p.type=ppt_tip;p.payload.ip.ipc=pt_ipc_update_16;p.payload.ip.ip=0x1010;assert(pt_enc_next(e,&p)>0);
 uint64_t n=0;assert(pt_enc_get_offset(e,&n)==0);pt_free_encoder(e);c.end=bytes+n;
 struct pt_event_decoder*d=pt_evt_alloc_decoder(&c);assert(d);assert(pt_evt_sync_forward(d)>=0);struct pt_event ev;int st,enabled=0,tip=0,mode=0,count=0;
 while((st=pt_evt_next(d,&ev,sizeof ev))>=0){count++;if(ev.type==ptev_enabled){assert(ev.variant.enabled.ip==0x1000 && ev.status_update);enabled=1;}
 if(ev.type==ptev_exec_mode){assert(ev.variant.exec_mode.mode==ptem_64bit);mode=1;}
 if(ev.type==ptev_tip){assert(ev.variant.tip.ip==0x1010);tip=1;}assert(ev.has_tsc && ev.tsc==1000);}
 assert(st==-pte_eos && enabled && tip && mode);printf("BASELINE events=%d enabled_ip=1000 tip_ip=1010 tsc=1000\n",count);
 pt_evt_free_decoder(d);printf("BASELINE encoded_bytes=%llu\n",(unsigned long long)n);return 0;}

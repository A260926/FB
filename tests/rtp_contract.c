/*
 * Contract tests for the RFC 2032 picture capture and packet output path.
 *
 * Everything is checked against an independent H.261 elementary stream
 * parser (VLC level) written here in the test; the production side's
 * recorded boundary information is never used as a parsing reference.
 */

#include "task_support/check.h"
#include "task_support/fixture.h"
#include "h261_rtp.h"
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

/* ================= frame content generation ================= */

static uint8_t anchorY[352*288], anchorCb[176*144], anchorCr[176*144];
static uint8_t curY[352*288], curCb[176*144], curCr[176*144];

static unsigned g_rng;
static unsigned rng_next(void){ g_rng=g_rng*1103515245u+12345u; return (g_rng>>16)&0x7fff; }

static void gen_texture(uint8_t *Y,uint8_t *Cb,uint8_t *Cr,int w,int h,unsigned seed){
	int x,y;
	g_rng=seed|1;
	for(y=0;y<h;y++)for(x=0;x<w;x++){
		int amp=8<<((x/44+y/36)&3);
		Y[y*w+x]=(uint8_t)(128-amp+(int)(rng_next()%(unsigned)(2*amp)));
	}
	for(y=0;y<h/2;y++)for(x=0;x<w/2;x++){
		Cb[y*(w/2)+x]=(uint8_t)(96+(int)(rng_next()%64));
		Cr[y*(w/2)+x]=(uint8_t)(96+(int)(rng_next()%64));
	}
}
static void gen_flat(uint8_t *Y,uint8_t *Cb,uint8_t *Cr,int w,int h){
	memset(Y,100,(size_t)w*h);
	memset(Cb,100,(size_t)w*h/4);
	memset(Cr,100,(size_t)w*h/4);
}
static int clipi(int v,int hi){ return v<0?0:(v>hi?hi:v); }
static void gen_shift(uint8_t *Y,uint8_t *Cb,uint8_t *Cr,int w,int h,int dx,int dy){
	int x,y;
	for(y=0;y<h;y++)for(x=0;x<w;x++)
		Y[y*w+x]=anchorY[clipi(y-dy,h-1)*w+clipi(x-dx,w-1)];
	for(y=0;y<h/2;y++)for(x=0;x<w/2;x++){
		Cb[y*(w/2)+x]=anchorCb[clipi(y-dy/2,h/2-1)*(w/2)+clipi(x-dx/2,w/2-1)];
		Cr[y*(w/2)+x]=anchorCr[clipi(y-dy/2,h/2-1)*(w/2)+clipi(x-dx/2,w/2-1)];
	}
}
static void load_frame(h261_context_t *c,const uint8_t *Y,const uint8_t *Cb,const uint8_t *Cr){
	int w=c->s_current_frame.i_width,h=c->s_current_frame.i_height;
	memcpy(c->s_current_frame.pui8_Y,Y,(size_t)w*h);
	memcpy(c->s_current_frame.pui8_Cb,Cb,(size_t)w*h/4);
	memcpy(c->s_current_frame.pui8_Cr,Cr,(size_t)w*h/4);
}
static void start_picture(h261_context_t *c,int num,int type){
	h261_picture_parameters_t p;
	memset(&p,0,sizeof(p));
	p.i_frame_num=num;
	p.i_source_format=c->i_source_format;
	p.i_frame_type=type;
	h261_ratectrl_init_picture(c,&p);
	h261_init_picture(c,&p);
}
static void finish_picture(h261_context_t *c){
	int w=c->s_current_frame.i_width,h=c->s_current_frame.i_height;
	memcpy(c->s_reference_frame.pui8_Y,c->s_reconstructed_frame.pui8_Y,(size_t)w*h);
	memcpy(c->s_reference_frame.pui8_Cb,c->s_reconstructed_frame.pui8_Cb,(size_t)w*h/4);
	memcpy(c->s_reference_frame.pui8_Cr,c->s_reconstructed_frame.pui8_Cr,(size_t)w*h/4);
	h261_bitstream_advance(&c->s_bitstream);
}

/* ================= raw elementary stream extraction ================= */

static uint8_t rawA[1<<20], rawB[1<<20];
static long rawA0, rawA1, rawB0, rawB1;

static void raw_mark(long *b0,h261_context_t *c){ *b0=h261_bitstream_bits(&c->s_bitstream); }
static void raw_grab(uint8_t *dst,long *b1,h261_context_t *c){
	long nb;
	int fill;
	*b1=h261_bitstream_bits(&c->s_bitstream);
	nb=*b1>>3;
	fill=*b1&7;
	memcpy(dst,c->s_bitstream.pui8_bitstream,(size_t)nb);
	if(fill) dst[nb]=(uint8_t)(c->s_bitstream.ui_codeword>>24);
}
static int bit_at(const uint8_t *d,long i){ return (d[i>>3]>>(7-(i&7)))&1; }

/* ================= independent bit stream parser ================= */

typedef struct { const uint8_t *d; long total; long pos; int err; } brd_t;

static int br_bit(brd_t *b){
	if(b->pos>=b->total){ b->err=1; return 0; }
	return bit_at(b->d,b->pos++);
}
static uint32_t br_read(brd_t *b,int n){
	uint32_t v=0;
	while(n-->0) v=(v<<1)|(uint32_t)br_bit(b);
	return v;
}
static long br_peek(brd_t *b,int n){
	long s=b->pos,v;
	int e=b->err;
	if(b->pos+n>b->total) return -1;
	v=(long)br_read(b,n);
	b->pos=s; b->err=e;
	return v;
}
static int br_vlc(brd_t *b,const h261_vlc_t *tab,int lo,int hi){
	uint32_t code=0;
	int len,i;
	for(len=1;len<=16;len++){
		code=(code<<1)|(uint32_t)br_bit(b);
		if(b->err) return -1;
		for(i=lo;i<hi;i++)
			if(tab[i].i_length==len && tab[i].i_code==code) return i;
	}
	b->err=1;
	return -1;
}

static int mvd_rev[32];
static void build_mvd_rev(void){
	int v;
	for(v=-16;v<=15;v++) mvd_rev[rgi_mvd_translation_table[v+32]]=v;
}

/* one run/level symbol; returns 1 on EOB */
static int br_runlevel(brd_t *b){
	uint32_t code=0;
	int len,i;
	for(len=1;len<=13;len++){
		code=(code<<1)|(uint32_t)br_bit(b);
		if(b->err) return 1;
		if(len==2 && code==2) return 1; /* EOB */
		if(len==6 && code==1){ br_read(b,6); br_read(b,8); return 0; } /* escape */
		for(i=0;i<63;i++)
			if(h261_coeff_run_level_table[i].s_vlc.i_length==len &&
			   h261_coeff_run_level_table[i].s_vlc.i_code==code){
				br_bit(b); /* sign */
				return 0;
			}
	}
	b->err=1;
	return 1;
}
static void br_tcoeff_intra(brd_t *b){
	br_read(b,8); /* intra DC */
	while(!br_runlevel(b) && !b->err){}
}
static void br_tcoeff_inter(brd_t *b){
	long save=b->pos;
	if(br_bit(b)==1){
		br_bit(b); /* first coeff is +/-1: '1' + sign */
	}else{
		b->pos=save;
		if(br_runlevel(b)) b->err=1; /* a coded block cannot start with EOB */
	}
	while(!br_runlevel(b) && !b->err){}
}

typedef struct { long start,end; int gobn,mba,quant,mc,mvx,mvy,mtype; } pmb_t;
typedef struct { long start,end; int gobn,gquant,mb_first,mb_count; } pgob_t;
typedef struct { long ph1,total; int ngobs,nmbs; pgob_t gobs[16]; pmb_t mbs[512]; } ppic_t;

typedef struct { int gobn,gquant,quant,mba_abs,pred_valid,pred_x,pred_y; } mbst_t;

static void parse_mb(brd_t *b,mbst_t *st,pmb_t *m){
	long start=b->pos;
	int idx,mt,abs_,has_mquant,is_mc,is_intra,has_coeff,mvx=0,mvy=0,i;
	if(b->err) return;
	do { idx=br_vlc(b,h261_mba_table,1,35); } while(idx==34 && !b->err);
	if(b->err || idx<1){ b->err=1; return; }
	abs_=st->mba_abs+idx;
	if(idx>1) st->pred_valid=0; /* skipped blocks reset the MV predictor */
	if(abs_==1||abs_==12||abs_==23) st->pred_valid=0; /* row starts */
	st->mba_abs=abs_;
	mt=br_vlc(b,h261_mtype_table,0,10);
	if(b->err || mt<0){ b->err=1; return; }
	has_mquant=(mt==1||mt==3||mt==6||mt==9);
	is_mc=(mt>=4);
	is_intra=(mt==0||mt==1);
	/* only MC-without-COEFF types (4 and 7) carry no coefficient data */
	has_coeff=(is_intra||(mt!=4&&mt!=7));
	if(has_mquant) st->quant=(int)br_read(b,5);
	if(is_mc){
		int ix=br_vlc(b,h261_mvd_table,0,32);
		int iy=br_vlc(b,h261_mvd_table,0,32);
		int px,py;
		if(b->err || ix<0 || iy<0){ b->err=1; return; }
		px=st->pred_valid?st->pred_x:0;
		py=st->pred_valid?st->pred_y:0;
		mvx=px+mvd_rev[ix];
		mvy=py+mvd_rev[iy];
		if(mvx>15)mvx-=32; if(mvx<-15)mvx+=32;
		if(mvy>15)mvy-=32; if(mvy<-15)mvy+=32;
	}
	if(has_coeff){
		if(is_intra){
			for(i=0;i<6;i++) br_tcoeff_intra(b);
		}else{
			int cbp=br_vlc(b,h261_cbp_table,0,64);
			if(b->err || cbp<1){ b->err=1; return; }
			for(i=0;i<6;i++) if(cbp&(32>>i)) br_tcoeff_inter(b);
		}
	}
	if(b->err) return;
	if(is_mc){ st->pred_valid=1; st->pred_x=mvx; st->pred_y=mvy; }
	else st->pred_valid=0;
	m->start=start; m->end=b->pos;
	m->gobn=st->gobn; m->mba=st->mba_abs; m->quant=st->quant;
	m->mc=is_mc; m->mvx=mvx; m->mvy=mvy; m->mtype=mt;
}

static void parse_gob_header(brd_t *b,mbst_t *st){
	br_read(b,16); /* GBSC */
	st->gobn=(int)br_read(b,4);
	st->gquant=(int)br_read(b,5);
	st->quant=st->gquant;
	while(br_bit(b)==1) br_read(b,8); /* extra information */
	st->mba_abs=0;
	st->pred_valid=0;
}

/* parse one picture out of the elementary stream [a0,a1) */
static int parse_picture(const uint8_t *d,long a0,long a1,ppic_t *pp){
	brd_t b;
	mbst_t st;
	b.d=d; b.total=a1; b.pos=a0; b.err=0;
	memset(&st,0,sizeof(st));
	pp->nmbs=0; pp->ngobs=0;
	if(br_read(&b,20)!=16) return -1; /* PSC */
	br_read(&b,5); /* TR */
	br_read(&b,6); /* PTYPE */
	while(br_bit(&b)==1) br_read(&b,8);
	pp->ph1=b.pos-a0;
	while(b.pos<b.total && br_peek(&b,16)==1){
		pgob_t *g;
		if(pp->ngobs>=16) return -1;
		g=&pp->gobs[pp->ngobs];
		g->start=b.pos-a0;
		parse_gob_header(&b,&st);
		g->end=b.pos-a0;
		g->gobn=st.gobn; g->gquant=st.gquant;
		g->mb_first=pp->nmbs; g->mb_count=0;
		while(b.pos<b.total && br_peek(&b,16)!=1){
			pmb_t *m;
			if(pp->nmbs>=512) return -1;
			m=&pp->mbs[pp->nmbs];
			parse_mb(&b,&st,m);
			if(b.err) return -1;
			m->start-=a0; m->end-=a0;
			pp->nmbs++; g->mb_count++;
		}
		pp->ngobs++;
	}
	pp->total=a1-a0;
	if(b.err || b.pos!=a1) return -1;
	return 0;
}

/* ================= packet helpers ================= */

#define MAX_PKTS 600
static uint8_t pkt_store[1<<21];
static size_t pkt_off[MAX_PKTS+1];
static size_t pkt_len[MAX_PKTS];
static int pkt_n, pkt_overflow;

static void emit_collect(const uint8_t *p,size_t n,void *o){
	(void)o;
	if(pkt_n>=MAX_PKTS || pkt_off[pkt_n]+n>sizeof(pkt_store)){ pkt_overflow=1; return; }
	memcpy(pkt_store+pkt_off[pkt_n],p,n);
	pkt_len[pkt_n]=n;
	pkt_n++;
	pkt_off[pkt_n]=pkt_off[pkt_n-1]+n;
}
static void pkt_reset(void){ pkt_n=0; pkt_off[0]=0; pkt_overflow=0; }
static const uint8_t *pkt(int k){ return pkt_store+pkt_off[k]; }

typedef struct {
	unsigned sbit,ebit,i_f,v_f,gobn,mbap,quant,hmvd,vmvd,marker,pt,seq;
	uint32_t ts,ssrc;
	long nbits;
} pktinfo_t;

static void pkt_header(const uint8_t *p,size_t len,pktinfo_t *pi){
	pi->pt=p[1]&0x7f;
	pi->marker=p[1]>>7;
	pi->seq=((unsigned)p[2]<<8)|p[3];
	pi->ts=((uint32_t)p[4]<<24)|((uint32_t)p[5]<<16)|((uint32_t)p[6]<<8)|p[7];
	pi->ssrc=((uint32_t)p[8]<<24)|((uint32_t)p[9]<<16)|((uint32_t)p[10]<<8)|p[11];
	pi->sbit=p[12]>>5;
	pi->ebit=(p[12]>>2)&7;
	pi->i_f=(p[12]>>1)&1;
	pi->v_f=p[12]&1;
	pi->gobn=p[13]>>4;
	pi->mbap=((unsigned)(p[13]&15)<<1)|(p[14]>>7);
	pi->quant=(p[14]>>2)&31;
	pi->hmvd=((unsigned)(p[14]&3)<<3)|(p[15]>>5);
	pi->vmvd=p[15]&31;
	pi->nbits=(long)(len-16)*8-(long)pi->ebit-(long)pi->sbit;
}
static int s5(unsigned v){ return v&16?(int)v-32:(int)v; }

/* parse one packet standalone (as if every previous packet was lost);
 * fills out with the coded macroblocks found in the payload */
static int parse_packet(const uint8_t *p,size_t len,pmb_t *out,int maxout){
	pktinfo_t pi;
	brd_t b;
	mbst_t st;
	int n=0;
	pkt_header(p,len,&pi);
	b.d=p+16;
	b.total=(long)(len-16)*8-(long)pi.ebit;
	b.pos=(long)pi.sbit;
	b.err=0;
	memset(&st,0,sizeof(st));
	if(pi.gobn==0){
		/* header start: picture header and/or GOB header(s) */
		if(br_peek(&b,20)==0x10){
			br_read(&b,20); br_read(&b,5); br_read(&b,6);
			while(br_bit(&b)==1) br_read(&b,8);
		}
	}else{
		st.gobn=(int)pi.gobn;
		st.quant=(int)pi.quant;
		st.mba_abs=(int)pi.mbap+1;
		st.pred_valid=1;
		st.pred_x=s5(pi.hmvd);
		st.pred_y=s5(pi.vmvd);
	}
	while(b.pos<b.total && !b.err){
		if(br_peek(&b,16)==1){
			parse_gob_header(&b,&st);
			continue;
		}
		if(n>=maxout) return -1;
		parse_mb(&b,&st,&out[n]);
		if(b.err) return -1;
		n++;
	}
	if(b.err || b.pos!=b.total) return -1;
	return n;
}

/* ================= independent packetization model ================= */

typedef struct { long s,e; } atom_t;

static int build_atoms(const ppic_t *pp,atom_t *at,int maxn){
	int n=0,g,i;
	long open=0; /* the picture header glues to the first atom */
	for(g=0;g<pp->ngobs;g++){
		const pgob_t *gb=&pp->gobs[g];
		if(gb->mb_count){
			const pmb_t *m0=&pp->mbs[gb->mb_first];
			if(n>=maxn) return -1;
			at[n].s=open>=0?open:gb->start;
			at[n].e=m0->end;
			n++; open=-1;
			for(i=1;i<gb->mb_count;i++){
				if(n>=maxn) return -1;
				at[n].s=pp->mbs[gb->mb_first+i].start;
				at[n].e=pp->mbs[gb->mb_first+i].end;
				n++;
			}
		}else{
			if(n>=maxn) return -1;
			at[n].s=open>=0?open:gb->start;
			at[n].e=gb->end;
			n++; open=-1;
		}
	}
	return n;
}
static size_t sim_payload(long r0,long r1,int s0){
	long a0=s0+r0,a1=s0+r1;
	return (size_t)(((a1-1)>>3)-(a0>>3)+1);
}
static int sim_packets(const atom_t *at,int n,size_t mtu,int s0,long *r0,long *r1,int maxp){
	int i=0,np=0;
	while(i<n){
		int j=i;
		if(np>=maxp) return -1;
		r0[np]=at[i].s;
		r1[np]=at[i].e;
		while(j+1<n && (size_t)16+sim_payload(r0[np],at[j+1].e,s0)<=mtu){
			j++;
			r1[np]=at[j].e;
		}
		np++;
		i=j+1;
	}
	return np;
}
static int actual_ranges(long *r0,long *r1,int maxp){
	long r=0;
	int k;
	if(pkt_n>maxp) return -1;
	for(k=0;k<pkt_n;k++){
		pktinfo_t pi;
		pkt_header(pkt(k),pkt_len[k],&pi);
		r0[k]=r;
		r1[k]=r+pi.nbits;
		r+=pi.nbits;
	}
	return pkt_n;
}
static int reassembly_ok(const uint8_t *raw,long abs0){
	long r=0;
	int k;
	for(k=0;k<pkt_n;k++){
		pktinfo_t pi;
		const uint8_t *p;
		long j;
		pkt_header(pkt(k),pkt_len[k],&pi);
		p=pkt(k)+16;
		for(j=0;j<pi.nbits;j++){
			if(bit_at(p,(long)pi.sbit+j)!=bit_at(raw,abs0+r)) return 0;
			r++;
		}
	}
	return 1;
}

/* ================= bits group ================= */

static int case_stream_identity(void){
	h261_context_t *a,*b;
	int f;
	a=make_context(H261_SOURCE_FORMAT_QCIF);
	b=make_context(H261_SOURCE_FORMAT_QCIF);
	TASK_CHECK(a&&b);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,7);
	for(f=0;f<4;f++){
		h261_rtp_picture_t *pic=NULL;
		gen_shift(curY,curCb,curCr,176,144,2*f,-f);
		load_frame(a,curY,curCb,curCr);
		load_frame(b,curY,curCb,curCr);
		start_picture(a,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		start_picture(b,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,a);
		h261_write_picture_header(a);
		h261_encode_gobs(a);
		raw_grab(rawA,&rawA1,a);
		raw_mark(&rawB0,b);
		TASK_CHECK(h261_rtp_capture_picture(b,&pic)==0 && pic);
		raw_grab(rawB,&rawB1,b);
		h261_rtp_picture_free(pic);
		TASK_CHECK(rawA0==rawB0 && rawA1==rawB1);
		TASK_CHECK(memcmp(rawA,rawB,(size_t)(rawA1+7)/8)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Y,b->s_reconstructed_frame.pui8_Y,176*144)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Cb,b->s_reconstructed_frame.pui8_Cb,176*144/4)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Cr,b->s_reconstructed_frame.pui8_Cr,176*144/4)==0);
		finish_picture(a);
		finish_picture(b);
	}
	free_context(a);
	free_context(b);
	/* CIF with VBR rate control */
	a=make_context(H261_SOURCE_FORMAT_CIF);
	b=make_context(H261_SOURCE_FORMAT_CIF);
	TASK_CHECK(a&&b);
	h261_init_ratectrl(a,20,120000,120000,H261_RATECTRL_MODE_VBR);
	h261_init_ratectrl(b,20,120000,120000,H261_RATECTRL_MODE_VBR);
	gen_texture(anchorY,anchorCb,anchorCr,352,288,11);
	for(f=0;f<3;f++){
		h261_rtp_picture_t *pic=NULL;
		uint8_t *tmp;
		uint32_t len;
		gen_shift(curY,curCb,curCr,352,288,3*f,2*f);
		load_frame(a,curY,curCb,curCr);
		load_frame(b,curY,curCb,curCr);
		start_picture(a,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		start_picture(b,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,a);
		h261_write_picture_header(a);
		h261_encode_gobs(a);
		raw_grab(rawA,&rawA1,a);
		raw_mark(&rawB0,b);
		TASK_CHECK(h261_rtp_capture_picture(b,&pic)==0 && pic);
		raw_grab(rawB,&rawB1,b);
		h261_rtp_picture_free(pic);
		TASK_CHECK(rawA0==rawB0 && rawA1==rawB1);
		TASK_CHECK(memcmp(rawA,rawB,(size_t)(rawA1+7)/8)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Y,b->s_reconstructed_frame.pui8_Y,352*288)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Cb,b->s_reconstructed_frame.pui8_Cb,352*288/4)==0);
		TASK_CHECK(memcmp(a->s_reconstructed_frame.pui8_Cr,b->s_reconstructed_frame.pui8_Cr,352*288/4)==0);
		h261_bitstream_get(&a->s_bitstream,&tmp,&len);
		h261_ratectrl_update_picture(a,(Int32)len);
		h261_bitstream_get(&b->s_bitstream,&tmp,&len);
		h261_ratectrl_update_picture(b,(Int32)len);
		finish_picture(a);
		finish_picture(b);
	}
	free_context(a);
	free_context(b);
	return 0;
}

static int case_reassembly_phase(void){
	h261_context_t *c=make_context(H261_SOURCE_FORMAT_QCIF);
	uint16_t seq=40000;
	int f,saw_phase=0;
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,23);
	for(f=0;f<5;f++){
		h261_rtp_picture_t *pic=NULL;
		uint16_t expect,start_seq;
		long r;
		int k;
		gen_shift(curY,curCb,curCr,176,144,2*f,-f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		pkt_reset();
		start_seq=seq;
		TASK_CHECK(h261_rtp_packetize(pic,240,0x1234567,(uint32_t)(1000+f*3003),&seq,emit_collect,NULL)==0);
		TASK_CHECK(!pkt_overflow && pkt_n>=1);
		expect=start_seq;
		r=0;
		for(k=0;k<pkt_n;k++){
			pktinfo_t pi;
			pkt_header(pkt(k),pkt_len[k],&pi);
			TASK_CHECK(pkt(k)[0]==0x80);
			TASK_CHECK(pi.pt==31 && pi.i_f==0 && pi.v_f==1);
			TASK_CHECK(pi.ssrc==0x1234567 && pi.ts==(uint32_t)(1000+f*3003));
			TASK_CHECK(pi.seq==expect);
			expect=(uint16_t)(expect+1);
			TASK_CHECK(pi.marker==(k==pkt_n-1));
			TASK_CHECK(pi.sbit<8 && pi.ebit<8);
			if(k==0) TASK_CHECK(pi.sbit==(unsigned)(rawA0&7));
			r+=pi.nbits;
		}
		TASK_CHECK(seq==expect);
		TASK_CHECK(r==rawA1-rawA0);
		TASK_CHECK(reassembly_ok(rawA,rawA0));
		if(rawA0&7) saw_phase=1;
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	TASK_CHECK(saw_phase); /* cross-frame leftover bits actually occurred */
	free_context(c);
	return 0;
}

static int case_packing_boundaries(void){
	h261_context_t *c=make_context(H261_SOURCE_FORMAT_CIF);
	int f;
	build_mvd_rev();
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,352,288,31);
	for(f=0;f<2;f++){
		h261_rtp_picture_t *pic=NULL;
		ppic_t pp;
		atom_t atoms[520];
		long sr0[MAX_PKTS],sr1[MAX_PKTS],ar0[MAX_PKTS],ar1[MAX_PKTS];
		int natoms,sn,an,k,g;
		gen_shift(curY,curCb,curCr,352,288,3*f,2*f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		TASK_CHECK(parse_picture(rawA,rawA0,rawA1,&pp)==0);
		TASK_CHECK(pp.ngobs==12);
		natoms=build_atoms(&pp,atoms,520);
		TASK_CHECK(natoms>0);
		sn=sim_packets(atoms,natoms,300,(int)(rawA0&7),sr0,sr1,MAX_PKTS);
		TASK_CHECK(sn>0);
		pkt_reset();
		TASK_CHECK(h261_rtp_packetize(pic,300,0x55,777,&(uint16_t){0},emit_collect,NULL)==0);
		TASK_CHECK(!pkt_overflow);
		an=actual_ranges(ar0,ar1,MAX_PKTS);
		TASK_CHECK(an==sn);
		for(k=0;k<an && k<sn;k++){
			TASK_CHECK(ar0[k]==sr0[k]);
			TASK_CHECK(ar1[k]==sr1[k]);
		}
		TASK_CHECK(sn>0 && sr1[sn-1]==pp.total);
		/* a non-empty GOB header shares its packet with the first coded MB */
		for(g=0;g<pp.ngobs;g++){
			const pgob_t *gb=&pp.gobs[g];
			if(!gb->mb_count) continue;
			for(k=0;k<an;k++)
				if(ar0[k]<=gb->start && gb->start<ar1[k]) break;
			TASK_CHECK(k<an);
			if(k<an) TASK_CHECK(pp.mbs[gb->mb_first].end<=ar1[k]);
		}
		TASK_CHECK(reassembly_ok(rawA,rawA0));
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	free_context(c);
	return 0;
}

/* ================= predictors group ================= */

static int check_header_fields(h261_rtp_picture_t *pic,const uint8_t *raw,long a0,long a1,
                               size_t mtu,uint32_t ts,int *saw_mid,int *saw_mv,int *saw_mquant,int *max_gobn){
	ppic_t pp;
	long r;
	int k,i,j;
	if(parse_picture(raw,a0,a1,&pp)!=0) return 1;
	pkt_reset();
	if(h261_rtp_packetize(pic,mtu,0xF00D,ts,&(uint16_t){77},emit_collect,NULL)) return 1;
	if(pkt_overflow) return 1;
	r=0;
	for(k=0;k<pkt_n;k++){
		pktinfo_t pi;
		pkt_header(pkt(k),pkt_len[k],&pi);
		if(pi.gobn==0){
			if(pi.mbap||pi.quant||pi.hmvd||pi.vmvd) return 1;
		}else{
			const pmb_t *prev=NULL;
			const pgob_t *g=NULL;
			for(i=0;i<pp.nmbs;i++)
				if(pp.mbs[i].end==r){ prev=&pp.mbs[i]; break; }
			if(!prev) return 1;
			if((int)pi.gobn!=prev->gobn) return 1;
			if((int)pi.mbap!=prev->mba-1) return 1;
			if((int)pi.quant!=prev->quant) return 1;
			if(prev->mc){
				if(s5(pi.hmvd)!=prev->mvx || s5(pi.vmvd)!=prev->mvy) return 1;
			}else{
				if(pi.hmvd||pi.vmvd) return 1;
			}
			*saw_mid=1;
			if(pi.hmvd||pi.vmvd) *saw_mv=1;
			for(j=0;j<pp.ngobs;j++)
				if(pp.gobs[j].gobn==(int)pi.gobn){ g=&pp.gobs[j]; break; }
			if(g && (int)pi.quant!=g->gquant) *saw_mquant=1;
			if((int)pi.gobn>*max_gobn) *max_gobn=(int)pi.gobn;
		}
		r+=pi.nbits;
	}
	if(r!=pp.total) return 1;
	return 0;
}

static int case_header_fields(void){
	h261_context_t *c;
	h261_rtp_picture_t *pic;
	int saw_mid=0,saw_mv=0,saw_mquant=0,max_gobn=0,f;
	build_mvd_rev();
	c=make_context(H261_SOURCE_FORMAT_QCIF);
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,41);
	for(f=0;f<3;f++){
		gen_shift(curY,curCb,curCr,176,144,2*f,-f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		pic=NULL;
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		TASK_CHECK(check_header_fields(pic,rawA,rawA0,rawA1,200,(uint32_t)(5000+f),&saw_mid,&saw_mv,&saw_mquant,&max_gobn)==0);
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	free_context(c);
	c=make_context(H261_SOURCE_FORMAT_CIF);
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,352,288,43);
	for(f=0;f<2;f++){
		gen_shift(curY,curCb,curCr,352,288,3*f,2*f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		pic=NULL;
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		TASK_CHECK(check_header_fields(pic,rawA,rawA0,rawA1,300,(uint32_t)(9000+f),&saw_mid,&saw_mv,&saw_mquant,&max_gobn)==0);
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	free_context(c);
	TASK_CHECK(saw_mid);
	TASK_CHECK(saw_mv);
	TASK_CHECK(saw_mquant);
	TASK_CHECK(max_gobn==12);
	return 0;
}

static int check_loss_standalone(h261_rtp_picture_t *pic,const uint8_t *raw,long a0,long a1,size_t mtu){
	ppic_t pp;
	static pmb_t out[512];
	long r;
	int k,i,n;
	if(parse_picture(raw,a0,a1,&pp)!=0) return 1;
	pkt_reset();
	if(h261_rtp_packetize(pic,mtu,0xABC,55,&(uint16_t){9},emit_collect,NULL)) return 1;
	if(pkt_overflow) return 1;
	r=0;
	for(k=0;k<pkt_n;k++){
		pktinfo_t pi;
		int idx[512],ni=0;
		pkt_header(pkt(k),pkt_len[k],&pi);
		n=parse_packet(pkt(k),pkt_len[k],out,512);
		if(n<0) return 1;
		for(i=0;i<pp.nmbs;i++)
			if(pp.mbs[i].start>=r && pp.mbs[i].start<r+pi.nbits) idx[ni++]=i;
		if(ni!=n) return 1;
		for(i=0;i<n;i++){
			const pmb_t *full=&pp.mbs[idx[i]];
			if(out[i].gobn!=full->gobn) return 1;
			if(out[i].mba!=full->mba) return 1;
			if(out[i].quant!=full->quant) return 1;
			if(out[i].mc!=full->mc) return 1;
			if(out[i].mvx!=full->mvx || out[i].mvy!=full->mvy) return 1;
		}
		r+=pi.nbits;
	}
	if(r!=pp.total) return 1;
	return 0;
}

static int case_loss_standalone(void){
	h261_context_t *c;
	h261_rtp_picture_t *pic;
	int f;
	build_mvd_rev();
	c=make_context(H261_SOURCE_FORMAT_QCIF);
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,53);
	for(f=0;f<3;f++){
		gen_shift(curY,curCb,curCr,176,144,2*f,-f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		pic=NULL;
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		/* every packet must stand alone: dropping all previous packets still
		 * recovers identical macroblock addresses, quantizers and vectors */
		TASK_CHECK(check_loss_standalone(pic,rawA,rawA0,rawA1,200)==0);
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	free_context(c);
	c=make_context(H261_SOURCE_FORMAT_CIF);
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,352,288,59);
	for(f=0;f<2;f++){
		gen_shift(curY,curCb,curCr,352,288,3*f,2*f);
		load_frame(c,curY,curCb,curCr);
		start_picture(c,f,f?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA);
		raw_mark(&rawA0,c);
		pic=NULL;
		TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
		raw_grab(rawA,&rawA1,c);
		TASK_CHECK(check_loss_standalone(pic,rawA,rawA0,rawA1,400)==0);
		h261_rtp_picture_free(pic);
		finish_picture(c);
	}
	free_context(c);
	return 0;
}

static int sim_compare_packets(h261_rtp_picture_t *pic,const uint8_t *raw,long a0,const ppic_t *pp,size_t mtu){
	atom_t atoms[520];
	long sr0[MAX_PKTS],sr1[MAX_PKTS],ar0[MAX_PKTS],ar1[MAX_PKTS];
	int natoms,sn,an,k;
	natoms=build_atoms(pp,atoms,520);
	if(natoms<=0) return 1;
	sn=sim_packets(atoms,natoms,mtu,(int)(a0&7),sr0,sr1,MAX_PKTS);
	if(sn<=0) return 1;
	pkt_reset();
	if(h261_rtp_packetize(pic,mtu,7,70,&(uint16_t){3},emit_collect,NULL)) return 1;
	if(pkt_overflow) return 1;
	an=actual_ranges(ar0,ar1,MAX_PKTS);
	if(an!=sn) return 1;
	for(k=0;k<an;k++)
		if(ar0[k]!=sr0[k]||ar1[k]!=sr1[k]) return 1;
	if(!reassembly_ok(raw,a0)) return 1;
	return 0;
}

static int case_empty_gob(void){
	h261_context_t *c=make_context(H261_SOURCE_FORMAT_QCIF);
	h261_rtp_picture_t *pic0=NULL,*pic1=NULL,*pic2=NULL,*pic3=NULL;
	ppic_t pp;
	atom_t atoms[16];
	long sr0[16],sr1[16],ar0[MAX_PKTS],ar1[MAX_PKTS];
	int natoms,sn,an,k,x,y;
	size_t mtu=0;
	build_mvd_rev();
	TASK_CHECK(c);
	gen_flat(anchorY,anchorCb,anchorCr,176,144);
	load_frame(c,anchorY,anchorCb,anchorCr);
	start_picture(c,0,H261_FRAME_TYPE_INTRA);
	raw_mark(&rawA0,c);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic0)==0 && pic0);
	raw_grab(rawA,&rawA1,c);
	finish_picture(c);
	/* second frame is byte-identical to the first reconstruction: every
	 * macroblock is skipped, leaving bare GOB headers */
	load_frame(c,c->s_reconstructed_frame.pui8_Y,c->s_reconstructed_frame.pui8_Cb,c->s_reconstructed_frame.pui8_Cr);
	start_picture(c,1,H261_FRAME_TYPE_INTER);
	raw_mark(&rawB0,c);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic1)==0 && pic1);
	raw_grab(rawB,&rawB1,c);
	TASK_CHECK(parse_picture(rawB,rawB0,rawB1,&pp)==0);
	TASK_CHECK(pp.ngobs==3);
	TASK_CHECK(pp.nmbs==0);
	natoms=build_atoms(&pp,atoms,16);
	TASK_CHECK(natoms==3);
	for(k=0;k<natoms;k++){
		size_t need=16+sim_payload(atoms[k].s,atoms[k].e,(int)(rawB0&7));
		if(need>mtu) mtu=need;
	}
	sn=sim_packets(atoms,natoms,mtu,(int)(rawB0&7),sr0,sr1,16);
	TASK_CHECK(sn>0);
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(pic1,mtu,9,9000,&(uint16_t){0},emit_collect,NULL)==0);
	TASK_CHECK(!pkt_overflow);
	an=actual_ranges(ar0,ar1,MAX_PKTS);
	TASK_CHECK(an==sn);
	for(k=0;k<an && k<sn;k++){
		TASK_CHECK(ar0[k]==sr0[k] && ar1[k]==sr1[k]);
		pktinfo_t pi;
		pkt_header(pkt(k),pkt_len[k],&pi);
		TASK_CHECK(pi.gobn==0 && pi.mbap==0 && pi.quant==0 && pi.hmvd==0 && pi.vmvd==0);
	}
	TASK_CHECK(reassembly_ok(rawB,rawB0));
	/* the flat intra frame packetizes and reassembles as well */
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(pic0,140,9,0,&(uint16_t){0},emit_collect,NULL)==0);
	TASK_CHECK(reassembly_ok(rawA,rawA0));
	h261_rtp_picture_free(pic0);
	h261_rtp_picture_free(pic1);
	finish_picture(c);
	/* only the bottom band changes: GOBs 1 and 3 stay empty, GOB 5 coded */
	load_frame(c,c->s_reconstructed_frame.pui8_Y,c->s_reconstructed_frame.pui8_Cb,c->s_reconstructed_frame.pui8_Cr);
	for(y=96;y<144;y++)for(x=0;x<176;x++)
		c->s_current_frame.pui8_Y[y*176+x]=(uint8_t)(30+((x*7+y*13)&63));
	start_picture(c,2,H261_FRAME_TYPE_INTER);
	raw_mark(&rawB0,c);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic2)==0 && pic2);
	raw_grab(rawB,&rawB1,c);
	TASK_CHECK(parse_picture(rawB,rawB0,rawB1,&pp)==0);
	TASK_CHECK(pp.ngobs==3);
	TASK_CHECK(pp.gobs[0].mb_count==0 && pp.gobs[1].mb_count==0 && pp.gobs[2].mb_count>0);
	TASK_CHECK(sim_compare_packets(pic2,rawB,rawB0,&pp,120)==0);
	h261_rtp_picture_free(pic2);
	finish_picture(c);
	/* only the top band changes: trailing GOBs stay empty */
	load_frame(c,c->s_reconstructed_frame.pui8_Y,c->s_reconstructed_frame.pui8_Cb,c->s_reconstructed_frame.pui8_Cr);
	for(y=0;y<48;y++)for(x=0;x<176;x++)
		c->s_current_frame.pui8_Y[y*176+x]=(uint8_t)(40+((x*5+y*11)&63));
	start_picture(c,3,H261_FRAME_TYPE_INTER);
	raw_mark(&rawB0,c);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic3)==0 && pic3);
	raw_grab(rawB,&rawB1,c);
	TASK_CHECK(parse_picture(rawB,rawB0,rawB1,&pp)==0);
	TASK_CHECK(pp.ngobs==3);
	TASK_CHECK(pp.gobs[0].mb_count>0 && pp.gobs[1].mb_count==0 && pp.gobs[2].mb_count==0);
	TASK_CHECK(sim_compare_packets(pic3,rawB,rawB0,&pp,120)==0);
	h261_rtp_picture_free(pic3);
	free_context(c);
	return 0;
}

/* ================= limits group ================= */

static int case_arguments(void){
	h261_context_t *c=make_context(H261_SOURCE_FORMAT_QCIF);
	h261_rtp_picture_t *pic=NULL;
	uint16_t seq;
	TASK_CHECK(c);
	TASK_CHECK(h261_rtp_capture_picture(NULL,&pic)!=0);
	TASK_CHECK(pic==NULL);
	TASK_CHECK(h261_rtp_capture_picture(c,NULL)!=0);
	gen_texture(curY,curCb,curCr,176,144,3);
	load_frame(c,curY,curCb,curCr);
	start_picture(c,0,H261_FRAME_TYPE_INTRA);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
	seq=5;
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(NULL,100,0,0,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,100,0,0,NULL,emit_collect,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,100,0,0,&seq,NULL,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,0,0,0,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,16,0,0,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,65536,0,0,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(h261_rtp_packetize(pic,(size_t)-1,0,0,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(seq==5);
	TASK_CHECK(pkt_n==0);
	h261_rtp_picture_free(NULL);
	TASK_CHECK(h261_rtp_packetize(pic,65535,0x01020304,9000,&seq,emit_collect,NULL)==0);
	TASK_CHECK(pkt_n==1);
	TASK_CHECK(seq==6);
	h261_rtp_picture_free(pic);
	free_context(c);
	return 0;
}

static int case_mtu_retry(void){
	h261_context_t *c=make_context(H261_SOURCE_FORMAT_QCIF);
	h261_rtp_picture_t *pic=NULL;
	ppic_t pp;
	atom_t atoms[520];
	long sr0[MAX_PKTS],sr1[MAX_PKTS],ar0[MAX_PKTS],ar1[MAX_PKTS];
	int natoms,sn,an,k;
	size_t largest=0;
	uint16_t seq;
	build_mvd_rev();
	TASK_CHECK(c);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,67);
	gen_shift(curY,curCb,curCr,176,144,0,0);
	load_frame(c,curY,curCb,curCr);
	start_picture(c,0,H261_FRAME_TYPE_INTRA);
	raw_mark(&rawA0,c);
	TASK_CHECK(h261_rtp_capture_picture(c,&pic)==0 && pic);
	raw_grab(rawA,&rawA1,c);
	TASK_CHECK(parse_picture(rawA,rawA0,rawA1,&pp)==0);
	natoms=build_atoms(&pp,atoms,520);
	TASK_CHECK(natoms>0);
	for(k=0;k<natoms;k++){
		size_t need=16+sim_payload(atoms[k].s,atoms[k].e,(int)(rawA0&7));
		if(need>largest) largest=need;
	}
	/* an indivisible unit that does not fit fails before any callback */
	seq=777;
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(pic,largest-1,1,1,&seq,emit_collect,NULL)!=0);
	TASK_CHECK(pkt_n==0);
	TASK_CHECK(seq==777);
	/* retrying with a fitting MTU succeeds on the same sealed picture */
	TASK_CHECK(h261_rtp_packetize(pic,largest,1,1,&seq,emit_collect,NULL)==0);
	TASK_CHECK(pkt_n>0);
	TASK_CHECK(seq==(uint16_t)(777+pkt_n));
	sn=sim_packets(atoms,natoms,largest,(int)(rawA0&7),sr0,sr1,MAX_PKTS);
	an=actual_ranges(ar0,ar1,MAX_PKTS);
	TASK_CHECK(an==sn);
	for(k=0;k<an && k<sn;k++)
		TASK_CHECK(ar0[k]==sr0[k] && ar1[k]==sr1[k]);
	TASK_CHECK(reassembly_ok(rawA,rawA0));
	h261_rtp_picture_free(pic);
	free_context(c);
	return 0;
}

static int case_wrap_reuse_isolation(void){
	h261_context_t *a=make_context(H261_SOURCE_FORMAT_QCIF);
	h261_context_t *b=make_context(H261_SOURCE_FORMAT_QCIF);
	h261_rtp_picture_t *picA=NULL,*picB=NULL;
	ppic_t pp;
	atom_t atoms[520];
	long sr0[MAX_PKTS],sr1[MAX_PKTS],ar0[MAX_PKTS],ar1[MAX_PKTS];
	uint16_t seq;
	int k,natoms,sn,an,countA;
	build_mvd_rev();
	TASK_CHECK(a&&b);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,71);
	gen_shift(curY,curCb,curCr,176,144,0,0);
	load_frame(a,curY,curCb,curCr);
	start_picture(a,0,H261_FRAME_TYPE_INTRA);
	raw_mark(&rawA0,a);
	TASK_CHECK(h261_rtp_capture_picture(a,&picA)==0 && picA);
	raw_grab(rawA,&rawA1,a);
	gen_texture(anchorY,anchorCb,anchorCr,176,144,971);
	gen_shift(curY,curCb,curCr,176,144,0,0);
	load_frame(b,curY,curCb,curCr);
	start_picture(b,0,H261_FRAME_TYPE_INTRA);
	raw_mark(&rawB0,b);
	TASK_CHECK(h261_rtp_capture_picture(b,&picB)==0 && picB);
	raw_grab(rawB,&rawB1,b);
	/* sequence numbers wrap at 16 bits across this picture's packets */
	seq=0xFFFC;
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(picA,200,0xAAAA,1000,&seq,emit_collect,NULL)==0);
	countA=pkt_n;
	TASK_CHECK(countA>=4);
	for(k=0;k<pkt_n;k++){
		pktinfo_t pi;
		pkt_header(pkt(k),pkt_len[k],&pi);
		TASK_CHECK(pi.seq==(uint16_t)(0xFFFC+k));
	}
	TASK_CHECK(seq==(uint16_t)(0xFFFC+countA));
	TASK_CHECK(reassembly_ok(rawA,rawA0));
	/* the second context's sealed picture is independent of the first */
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(picB,200,0xBBBB,2000,&seq,emit_collect,NULL)==0);
	TASK_CHECK(reassembly_ok(rawB,rawB0));
	/* sealed pictures outlive their contexts and re-packetize at other MTUs */
	free_context(a);
	free_context(b);
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(picA,65535,1,1,&seq,emit_collect,NULL)==0);
	TASK_CHECK(pkt_n==1);
	TASK_CHECK(reassembly_ok(rawA,rawA0));
	TASK_CHECK(parse_picture(rawA,rawA0,rawA1,&pp)==0);
	natoms=build_atoms(&pp,atoms,520);
	TASK_CHECK(natoms>0);
	sn=sim_packets(atoms,natoms,150,(int)(rawA0&7),sr0,sr1,MAX_PKTS);
	pkt_reset();
	TASK_CHECK(h261_rtp_packetize(picA,150,1,1,&seq,emit_collect,NULL)==0);
	an=actual_ranges(ar0,ar1,MAX_PKTS);
	TASK_CHECK(an==sn);
	for(k=0;k<an && k<sn;k++)
		TASK_CHECK(ar0[k]==sr0[k] && ar1[k]==sr1[k]);
	h261_rtp_picture_free(picA);
	h261_rtp_picture_free(picB);
	return 0;
}

/* ================= case table ================= */

const struct task_case task_cases[]={
	{"bits","stream_identity",case_stream_identity},
	{"bits","reassembly_phase",case_reassembly_phase},
	{"bits","packing_boundaries",case_packing_boundaries},
	{"predictors","header_fields",case_header_fields},
	{"predictors","loss_standalone",case_loss_standalone},
	{"predictors","empty_gob",case_empty_gob},
	{"limits","arguments",case_arguments},
	{"limits","mtu_retry",case_mtu_retry},
	{"limits","wrap_reuse_isolation",case_wrap_reuse_isolation},
};
const size_t task_case_count=sizeof(task_cases)/sizeof(task_cases[0]);

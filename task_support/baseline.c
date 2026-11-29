/* Normal production encode/decode fixture. No crop or coefficient editing. */
#include "oapv.h"
#include "oapv_app_util.h"
#include <stdint.h>

#define NEED(e) do { if (!(e)) { fprintf(stderr,"BASELINE_FAIL line=%d: %s\n",__LINE__,#e); return 1; } } while (0)
static unsigned be32(const unsigned char *p) {
    return (unsigned)p[0]*16777216u+(unsigned)p[1]*65536u+(unsigned)p[2]*256u+p[3];
}
static int same_image(const oapv_imgb_t *a,const oapv_imgb_t *b) {
    for(int c=0;c<3;c++) for(int y=0;y<a->h[c];y++)
        if(memcmp((char*)a->a[c]+y*a->s[c],(char*)b->a[c]+y*b->s[c],2*a->w[c])) return 0;
    return 1;
}
int main(int argc,char **argv) {
    enum { W=96,H=64,CAP=1048576 };
    unsigned char *buf=malloc(CAP);
    int err=0;
    oapve_cdesc_t ec={0};
    ec.max_bs_buf_size=CAP;ec.max_num_frms=1;ec.threads=1;
    NEED(oapve_param_default(&ec.param[0])==OAPV_OK);
    oapve_param_t *p=&ec.param[0];
    p->w=W;p->h=H;p->fps_num=25;p->fps_den=1;
    p->profile_idc=OAPV_PROFILE_422_10_UNCONST;
    p->tile_w=32;p->tile_h=32;p->qp=12;p->preset=OAPV_PRESET_FAST;
    oapve_t enc=oapve_create(&ec,&err);
    NEED(enc!=NULL && err==OAPV_OK && buf!=NULL);
    int cs=OAPV_CS_SET(OAPV_CF_YCBCR422,10,0);
    oapv_imgb_t *input=imgb_create(W,H,cs),*rec=imgb_create(W,H,cs),*decimg=imgb_create(W,H,cs);
    NEED(input && rec && decimg);
    for(int c=0;c<3;c++) for(int y=0;y<input->h[c];y++) {
        uint16_t *row=(uint16_t*)((char*)input->a[c]+y*input->s[c]);
        for(int x=0;x<input->w[c];x++)
            row[x]=(c==0 && x<16 && y<16)?512:(uint16_t)(96+((x*13+y*19+c*137+(x*y)%61)%800));
    }
    oapv_frms_t frames={0},recon={0};
    frames.num_frms=recon.num_frms=1;
    frames.frm[0].imgb=input;frames.frm[0].group_id=7;frames.frm[0].pbu_type=OAPV_PBU_TYPE_PRIMARY_FRAME;
    recon.frm[0].imgb=rec;
    oapv_bitb_t out={0};out.addr=buf;out.bsize=CAP;
    oapve_stat_t es={0};
    NEED(oapve_encode(enc,&frames,NULL,&out,&es,&recon)==OAPV_OK);
    NEED(es.write>8 && es.write<CAP && be32(buf)==(unsigned)es.write-4 && !memcmp(buf+4,"aPv1",4));
    unsigned char *pbu=NULL;int pbu_size=0;
    for(int pos=8;pos<es.write;) {
        NEED(pos+4<=es.write);unsigned len=be32(buf+pos);pos+=4;
        NEED(len>=4 && len<=(unsigned)(es.write-pos));
        if(buf[pos]==OAPV_PBU_TYPE_PRIMARY_FRAME) { NEED(pbu==NULL);pbu=buf+pos;pbu_size=(int)len; }
        pos+=(int)len;
    }
    NEED(pbu && pbu_size>0);
    oapv_frm_info_t info={0};oapv_tile_pos_t tiles[8];int n=8;
    NEED(oapvd_info_frame(pbu,pbu_size,&info)==OAPV_OK);
    NEED(info.w==W && info.h==H && info.bit_depth==10 && info.group_id==7 && info.chroma_format_idc==2);
    NEED(oapvd_info_tile(pbu,pbu_size,tiles,&n)==OAPV_OK && n==6);
    for(int i=0;i<n;i++) NEED(tiles[i].size>0 && tiles[i].offset>=0 && tiles[i].offset+tiles[i].size<=pbu_size);
    oapvd_cdesc_t dc={0};dc.threads=2;
    oapvd_t decoder=oapvd_create(&dc,&err);NEED(decoder && err==OAPV_OK);
    oapv_bitb_t in={0};in.addr=pbu;in.ssize=in.bsize=pbu_size;
    oapvd_stat_t ds={0};
    NEED(oapvd_decode_frame(decoder,&in,decimg,&ds)==OAPV_OK);
    NEED(ds.read==pbu_size && same_image(rec,decimg));
    for(int y=0;y<16;y++) for(int x=0;x<16;x++)
        NEED(((uint16_t*)((char*)decimg->a[0]+y*decimg->s[0]))[x]==512);
    unsigned lo=1023,hi=0;unsigned long samples=0;
    for(int c=0;c<3;c++) for(int y=0;y<decimg->h[c];y++) for(int x=0;x<decimg->w[c];x++) {
        unsigned v=((uint16_t*)((char*)decimg->a[c]+y*decimg->s[c]))[x];
        NEED(v<=1023);if(v<lo)lo=v;if(v>hi)hi=v;++samples;
    }
    NEED(samples==W*H*2 && hi-lo>500);
    if(argc==2) { FILE *f=fopen(argv[1],"wb");NEED(f);NEED(fwrite(pbu,1,pbu_size,f)==(size_t)pbu_size);NEED(fclose(f)==0); }
    printf("APV_BASELINE_OK size=%d tiles=%d samples=%lu min=%u max=%u dc_patch=512 reconstruction=exact\n",pbu_size,n,samples,lo,hi);
    oapvd_delete(decoder);oapve_delete(enc);input->release(input);rec->release(rec);decimg->release(decimg);free(buf);
    return 0;
}

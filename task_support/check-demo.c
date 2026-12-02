/* Check the example's real PBU with the existing decoder and a crop oracle. */
#include "oapv.h"
#include "oapv_app_util.h"
#include <stdint.h>
#define NEED(e) do { if (!(e)) { fprintf(stderr,"DEMO_FAIL line=%d: %s\n",__LINE__,#e); return 1; } } while (0)
static void *load(const char *path,int *size) {
    FILE *f=fopen(path,"rb");if(!f)return NULL;
    if(fseek(f,0,SEEK_END)) { fclose(f);return NULL; }
    long n=ftell(f);if(n<=0 || n>1048576 || fseek(f,0,SEEK_SET)) {fclose(f);return NULL;}
    void *b=malloc(n);if(!b || fread(b,1,n,f)!=(size_t)n){free(b);fclose(f);return NULL;}
    fclose(f);*size=(int)n;return b;
}
int main(void) {
    int ns=0,nd=0,err=0;
    void *src=load("task_support/normal.pbu",&ns),*dst=load(".task-build/crop.pbu",&nd);
    NEED(src && dst);
    oapv_frm_info_t a={0},b={0};
    NEED(oapvd_info_frame(src,ns,&a)==0 && oapvd_info_frame(dst,nd,&b)==0);
    NEED(a.w==96 && a.h==64 && b.w==64 && b.h==32 && b.group_id==7 && b.bit_depth==10 && b.chroma_format_idc==2);
    oapv_imgb_t *ia=imgb_create(a.w,a.h,a.cs),*ib=imgb_create(b.w,b.h,b.cs);NEED(ia && ib);
    oapvd_cdesc_t cd={0};cd.threads=1;oapvd_t d=oapvd_create(&cd,&err);NEED(d && !err);
    oapv_bitb_t ba={0},bb={0};ba.addr=src;ba.ssize=ba.bsize=ns;bb.addr=dst;bb.ssize=bb.bsize=nd;
    oapvd_stat_t stat={0};NEED(oapvd_decode_frame(d,&ba,ia,&stat)==0);NEED(oapvd_decode_frame(d,&bb,ib,&stat)==0);
    for(int c=0;c<3;c++) for(int y=0;y<ib->h[c];y++) {
        int x0=c?8:16;
        NEED(!memcmp((char*)ia->a[c]+(y+16)*ia->s[c]+x0*2,(char*)ib->a[c]+y*ib->s[c],ib->w[c]*2));
    }
    int nt=8;oapv_tile_pos_t tiles[8];NEED(oapvd_info_tile(dst,nd,tiles,&nt)==0 && nt==4);
    /* oapv_tile_pos_t.offset points at the 4-byte tile_size field and
       .size is the tile syntax following it (the FH table value), so each
       tile unit spans offset .. offset+4+size. */
    int end=0;for(int i=0;i<nt;i++) {NEED(tiles[i].size>0);NEED(i==0 || tiles[i].offset==end);end=tiles[i].offset+4+tiles[i].size;}
    NEED(end==nd);
    puts("CROP_DEMO_OK pixels=4096 tiles=4 exact=1");
    oapvd_delete(d);ia->release(ia);ib->release(ib);free(src);free(dst);return 0;
}

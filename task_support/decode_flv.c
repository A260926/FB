/* Small fixture reader for the supplied independent C decoder. No stitching or rewriting. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "h264bsd_decoder.h"
static unsigned be(const unsigned char *p, unsigned n) { unsigned v=0;while(n--)v=(v<<8)|*p++;return v; }
static unsigned char es[16*1024*1024];
static size_t used;
static void nal(const unsigned char *p,unsigned n) {
    assert(n && used+4+n<sizeof es);
    es[used++]=0;es[used++]=0;es[used++]=0;es[used++]=1;
    memcpy(es+used,p,n);used+=n;
}
static unsigned load(const char *name) {
    FILE *f=fopen(name,"rb");unsigned char head[13],tag[11],body[1024*1024],prev[4];
    unsigned width=0,headers=0,n,k,pos,count,i,kind;
    assert(f && fread(head,1,13,f)==13 && !memcmp(head,"FLV",3));
    while(fread(tag,1,11,f)==11) {
      n=be(tag+1,3);assert(n<=sizeof body);
      assert(fread(body,1,n,f)==n && fread(prev,1,4,f)==4 && be(prev,4)==n+11);
      if(tag[0]!=9)continue;
      assert(n>=5 && (body[0]&15)==7);
      kind=body[1];
      if(kind==0) {
        assert(n>=12 && body[5]==1);width=(body[9]&3)+1;headers++;pos=11;
        count=body[10]&31;
        for(i=0;i<count;i++){assert(pos+2<=n);k=be(body+pos,2);pos+=2;assert(pos+k<=n);nal(body+pos,k);pos+=k;}
        assert(pos<n);count=body[pos++];
        for(i=0;i<count;i++){assert(pos+2<=n);k=be(body+pos,2);pos+=2;assert(pos+k<=n);nal(body+pos,k);pos+=k;}
      } else if(kind==1) {
        assert(width);pos=5;
        while(pos<n){assert(pos+width<=n);k=be(body+pos,width);pos+=width;assert(pos+k<=n);nal(body+pos,k);pos+=k;}
      } else assert(kind==2);
    }
    assert(feof(f));fclose(f);return headers;
}
static unsigned frames;
static int expected[3]={-1,-1,-1};
static uint64_t total_hash=1469598103934665603ULL;
static void collect(storage_t *d) {
    unsigned char *p;
    u32 id,is_idr,errors,w,h,i,n;
    uint64_t hash;
    while((p=h264bsdNextOutputPicture(d,&id,&is_idr,&errors))!=NULL){
      assert(errors==0);w=h264bsdPicWidth(d)*16;h=h264bsdPicHeight(d)*16;n=w*h;
      assert(w>0 && h>0 && w<=4096 && h<=4096);hash=1469598103934665603ULL;
      for(i=0;i<n*3/2;i++) {
        if(expected[0]>=0)assert(p[i]==expected[i<n?0:(i<n+n/4?1:2)]);
        hash=(hash^p[i])*1099511628211ULL;
        total_hash=(total_hash^p[i])*1099511628211ULL;
      }
      printf("FRAME %u %ux%u errors=%u hash=%016llx\n",frames++,w,h,errors,(unsigned long long)hash);
    }
}
int main(int argc,char **argv) {
    storage_t d;u32 read,status;
    unsigned headers,stalls=0;
    size_t pos=0;
    assert(argc==2 || argc==4 || argc==5);
    if(argc==5){expected[0]=atoi(argv[2]);expected[1]=atoi(argv[3]);expected[2]=atoi(argv[4]);}
    headers=load(argv[1]);assert(h264bsdInit(&d,0)==0);
    while(pos<used){
      read=0;status=h264bsdDecode(&d,es+pos,(u32)(used-pos),0,&read);
      assert(status<=H264BSD_HDRS_RDY);assert(read<=used-pos);
      pos+=read;collect(&d);
      stalls=read?0:stalls+1;assert(stalls<4);
    }
    h264bsdFlushBuffer(&d);collect(&d);h264bsdShutdown(&d);assert(frames>0);
    if(argc==4){assert(frames==(unsigned)atoi(argv[2]));assert(total_hash==strtoull(argv[3],NULL,16));}
    printf("DECODE_COMPLETE frames=%u headers=%u pixels_hash=%016llx\n",frames,headers,(unsigned long long)total_hash);
    return 0;
}

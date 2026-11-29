#include "fixture.h"
static TTAint32 rd(TTA_io_callback *cb,TTAuint8 *p,TTAuint32 n){
 struct file_io *io=(struct file_io*)cb;memset(p,0,n);return (TTAint32)fread(p,1,n,io->f);
}
static TTAint32 wr(TTA_io_callback *cb,TTAuint8 *p,TTAuint32 n){return (TTAint32)fwrite(p,1,n,((struct file_io*)cb)->f);}
static TTAint64 sk(TTA_io_callback *cb,TTAint64 p){FILE *f=((struct file_io*)cb)->f;if(fseek(f,(long)p,SEEK_SET))return -1;return (TTAint64)ftell(f);}
void fixture_io(struct file_io *io,FILE *f){memset(io,0,sizeof(*io));io->cb.read=rd;io->cb.write=wr;io->cb.seek=sk;io->f=f;}
int fixture_write(FILE *f,unsigned rate,unsigned frames,unsigned nch,unsigned bps,uint8_t **raw,uint32_t *bytes){
 unsigned depth=bps/8;uint32_t n=frames*nch*depth;uint8_t *pcm=calloc(n+16,1);if(!pcm)return 1;
 for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<nch;++c){
  int32_t x=(int32_t)((i*(71+c*36))%6000)-3000;if(depth==3)x=x*257+(i%17);
  for(unsigned b=0;b<depth;++b)pcm[(i*nch+c)*depth+b]=(uint8_t)((uint32_t)x>>(8*b));
 }
 struct file_io io;fixture_io(&io,f);TTA_info inf={};inf.format=TTA_FORMAT_SIMPLE;inf.nch=nch;inf.bps=bps;inf.sps=rate;inf.samples=frames;
 tta_encoder_new(&io.cb);int ret=tta_encoder_init_set_info(&inf,0);
 if(!ret)ret=tta_encoder_process_stream(pcm,n,0);if(!ret)ret=tta_encoder_finalize();tta_encoder_done();
 if(ret){free(pcm);return 2;}fflush(f);rewind(f);*raw=pcm;*bytes=n;return 0;
}

#ifndef AT9_FIXTURE_H
#define AT9_FIXTURE_H
#include <stddef.h>
#include <string.h>
/* Synthetic valid ATRAC9 raw frames: high-rate mode, independent mono blocks,
   absolute scale factors, no band extension. Not an encoder or loss handler. */
typedef struct { unsigned char *p; unsigned n; } fixture_bits;
static void fb_put(fixture_bits *w,unsigned v,unsigned n){
 for(unsigned i=0;i<n;i++,w->n++) if((v>>(n-1-i))&1u)w->p[w->n/8]|=(unsigned char)(1u<<(7-w->n%8));
}
static void fixture_config(unsigned char c[4],unsigned channels,unsigned sfpower){
 memset(c,0,4);fixture_bits w={c,0};fb_put(&w,0xfe,8);fb_put(&w,8,4);
 fb_put(&w,channels==1?0:1,3);fb_put(&w,0,1);fb_put(&w,127,11);fb_put(&w,sfpower,2);fb_put(&w,0,3);
}
static size_t fixture_frame(unsigned char out[1024],unsigned channels,int first,unsigned serial){
 memset(out,0,1024);fixture_bits w={out,0};
 for(unsigned c=0;c<channels;c++){
  fb_put(&w,!first,1);fb_put(&w,0,1); /* block flags */
  fb_put(&w,0,4);fb_put(&w,0,1); /* one band, no BEX */
  fb_put(&w,0,2);fb_put(&w,0,6);fb_put(&w,0,6); /* gradient mode/start/end-1 */
  fb_put(&w,20,5);fb_put(&w,20,5);fb_put(&w,0,4); /* gradient values/boundary */
  fb_put(&w,0,1); /* no extension data */
  fb_put(&w,1,2);fb_put(&w,3,2); /* CLC, 5-bit scales */
  for(unsigned j=0;j<4;j++)fb_put(&w,30,5);
  for(unsigned j=0;j<8;j++){
   int v=(int)((j*11+serial*7+c*17)%97)-48;
   fb_put(&w,(unsigned)v&2047u,11);
  }
  while(w.n%8)fb_put(&w,0,1);
 }
 return w.n/8;
}
/* Non-first frame with both band reuse and previous-frame scale factors.
   Its quantized spectra equal fixture_frame(..., first=0, serial). */
static size_t fixture_predictive_frame(unsigned char out[1024],unsigned channels,unsigned serial){
 memset(out,0,1024);fixture_bits w={out,0};
 for(unsigned c=0;c<channels;c++){
  fb_put(&w,1,1);fb_put(&w,1,1);
  fb_put(&w,0,2);fb_put(&w,0,6);fb_put(&w,0,6);
  fb_put(&w,20,5);fb_put(&w,20,5);fb_put(&w,0,4);fb_put(&w,0,1);
  fb_put(&w,2,2);fb_put(&w,0,2);
  for(unsigned j=0;j<4;j++)fb_put(&w,0,1); /* B2 Huffman signed zero */
  for(unsigned j=0;j<8;j++)fb_put(&w,(unsigned)((int)((j*11+serial*7+c*17)%97)-48)&2047u,11);
  while(w.n%8)fb_put(&w,0,1);
 }
 return w.n/8;
}
#endif

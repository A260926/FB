#include "aac_fixture.h"
#include <string.h>
struct writer { unsigned char *p; unsigned n; };
static void put(struct writer *w, unsigned v, unsigned n) {
  while(n--) { unsigned k=w->n++; w->p[k/8]|=((v>>n)&1)<<(7-k%8); }
}
/* AAC-LC long-window SCE, first spectral band, codebook 1 vector (1,0,0,0).
 * hcb_1.h's canonical five-bit word 10000, scalefactor delta zero word 0.
 * Ordinary production input only: this file contains no coupling decoder. */
static void ics(struct writer *w, unsigned gain) {
  put(w,gain,8); put(w,0,1); put(w,0,2); put(w,0,1);
  put(w,1,6); put(w,0,1);
  put(w,1,4); put(w,1,5); put(w,0,1);
  put(w,0,1); put(w,0,1); put(w,0,1); put(w,16,5);
}
size_t fixture_mono(unsigned char *out, unsigned gain) {
  struct writer w={out,0}; memset(out,0,128);
  put(&w,0,3); put(&w,0,4); ics(&w,gain); put(&w,7,3);
  return (w.n+7)/8;
}
size_t fixture_cce(unsigned char *out) {
  struct writer w={out,0}; memset(out,0,128);
  put(&w,2,3); put(&w,0,4); put(&w,1,1); put(&w,0,3);
  put(&w,0,1); put(&w,0,4); put(&w,1,1); put(&w,0,1); put(&w,0,2);
  ics(&w,132); put(&w,0,3); put(&w,0,4); ics(&w,140); put(&w,7,3);
  return (w.n+7)/8;
}

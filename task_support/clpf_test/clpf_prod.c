/* Bit-depth dispatcher for the production CLPF adapter. */
#include <stdlib.h>
#include "clpf_prod.h"
#include "clpf_prod_internal.h"

/* Public opaque handle: remember the working depth and the depth variant. */
struct prod_clpf_ctx {
  int bitdepth;
  void *depth;
};

prod_clpf_ctx_t *prod_clpf_open(const prod_clpf_input_t *in){
  prod_clpf_ctx_t *c = calloc(1, sizeof(*c));
  c->bitdepth = in->bitdepth;
  c->depth = (in->bitdepth == 8) ? prod_clpf_open_lbd(in) : prod_clpf_open_hbd(in);
  return c;
}
void prod_clpf_run(prod_clpf_ctx_t *c){
  if (c->bitdepth == 8) prod_clpf_run_lbd(c->depth);
  else                  prod_clpf_run_hbd(c->depth);
}
void prod_clpf_publish_reference(prod_clpf_ctx_t *c){
  if (c->bitdepth == 8) prod_clpf_publish_reference_lbd(c->depth);
  else                  prod_clpf_publish_reference_hbd(c->depth);
}
int prod_clpf_predict_zero_mv(prod_clpf_ctx_t *c, int plane, int x, int y,
                              int size, int h, int *out){
  return (c->bitdepth == 8)
      ? prod_clpf_predict_zero_mv_lbd(c->depth, plane, x, y, size, h, out)
      : prod_clpf_predict_zero_mv_hbd(c->depth, plane, x, y, size, h, out);
}
void prod_clpf_get_plane(prod_clpf_ctx_t *c, int plane, int *out){
  if (c->bitdepth == 8) prod_clpf_get_plane_lbd(c->depth, plane, out);
  else                  prod_clpf_get_plane_hbd(c->depth, plane, out);
}
int prod_clpf_stride(prod_clpf_ctx_t *c, int plane){
  return (c->bitdepth == 8) ? prod_clpf_stride_lbd(c->depth, plane)
                            : prod_clpf_stride_hbd(c->depth, plane);
}
void prod_clpf_close(prod_clpf_ctx_t *c){
  if (!c) return;
  if (c->bitdepth == 8) prod_clpf_close_lbd(c->depth);
  else                  prod_clpf_close_hbd(c->depth);
  free(c);
}

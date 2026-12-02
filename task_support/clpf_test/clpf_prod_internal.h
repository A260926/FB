/*
 * Internal per-depth entry points for the production CLPF adapter.
 * The public dispatcher in clpf_prod.c forwards to the _lbd / _hbd variants.
 */
#ifndef CLPF_PROD_INTERNAL_H
#define CLPF_PROD_INTERNAL_H

#include "clpf_prod.h"

void *prod_clpf_open_lbd(const prod_clpf_input_t *in);
void  prod_clpf_run_lbd(void *handle);
void  prod_clpf_publish_reference_lbd(void *handle);
int   prod_clpf_predict_zero_mv_lbd(void *handle, int plane, int x, int y,
                                    int w, int h, int *out);
void  prod_clpf_get_plane_lbd(void *handle, int plane, int *out);
int   prod_clpf_stride_lbd(void *handle, int plane);
void  prod_clpf_close_lbd(void *handle);

void *prod_clpf_open_hbd(const prod_clpf_input_t *in);
void  prod_clpf_run_hbd(void *handle);
void  prod_clpf_publish_reference_hbd(void *handle);
int   prod_clpf_predict_zero_mv_hbd(void *handle, int plane, int x, int y,
                                    int w, int h, int *out);
void  prod_clpf_get_plane_hbd(void *handle, int plane, int *out);
int   prod_clpf_stride_hbd(void *handle, int plane);
void  prod_clpf_close_hbd(void *handle);

#endif

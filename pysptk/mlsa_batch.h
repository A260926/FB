#ifndef PYSPTK_MLSA_BATCH_H
#define PYSPTK_MLSA_BATCH_H

#ifdef __cplusplus
extern "C" {
#endif

/* Fused batch MLSA synthesis kernel (see mlsa_batch.c for semantics).
 * All scalar parameters are plain C types so the header is usable both
 * from the kernel translation unit and from the Cython-generated C. */
int mlsa_synth_batch(const void *src, int src_is_float,
                     const double *b, int n_frames, int order,
                     int hop, double alpha, int pd,
                     double *delay, int transpose,
                     void *out, int out_is_float,
                     int n_src);

int mlsa_batch_delay_length(int order, int pd);

#ifdef __cplusplus
}
#endif

#endif /* PYSPTK_MLSA_BATCH_H */

#ifndef SRAD_DEFINE_H
#define SRAD_DEFINE_H

// timer.c
long long get_time(void);

// pgm.c: PGM pixels are always 8-bit (maxval <= 255), stored column major,
// i.e. element (row i, col j) is data[j*rows + i].
int read_pgm(const char* filename, unsigned char* data,
             int* rows, int* cols, int* maxval);
int write_pgm(const char* filename, const unsigned char* data,
              int rows, int cols, int data_range);

// resize.c
// Byte-to-byte resize (tile/crop, same wrapping rules as the original tool).
void resize_u8(const unsigned char* input, int input_rows, int input_cols,
               unsigned char* output, int output_rows, int output_cols);
// Byte-to-float resize fused with the SRAD extract step, J = exp(I/255).
void resize_u8_extract(const unsigned char* input, int input_rows, int input_cols,
                       float* output, int output_rows, int output_cols);

// srad.c
// niter SRAD iterations on a column-major float image; all arithmetic is
// carried out in double precision. Reproducible across thread counts.
void srad_iterate(float* image, long Nr, long Nc, int niter, double lambda,
                  int r1, int r2, int c1, int c2, int nthreads);
// Log-compress back to 8-bit gray levels, rounded to nearest and clamped.
void srad_compress(const float* image, unsigned char* output, long Ne);

#endif

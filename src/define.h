#ifndef SRAD_DEFINE_H
#define SRAD_DEFINE_H

#define fp float

// timer.c
long long get_time(void);

// resize.c
void resize(fp* input, int input_rows, int input_cols,
            fp* output, int output_rows, int output_cols, int major);

// pgm.c
int read_graphics_header(const char* filename, int* rows, int* cols);
int read_graphics(const char* filename, fp* input, int data_rows, int data_cols, int major);
int write_graphics(const char* filename, fp* input, int data_rows, int data_cols, int major, int data_range);

// srad.c
void srad_extract(fp* image, long Ne);
void srad_compress(fp* image, long Ne);
void srad_iterate(fp* image, long Nr, long Nc, int niter, fp lambda,
                  int r1, int r2, int c1, int c2);

#endif

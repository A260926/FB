#define MODULE_API_EXPORTS
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "libdither.h"
#include "color_floatpalette.h"
#include "color_models.h"
#include "random.h"
#include "dither_errordiff_data.h"

/* ***** BUILT-IN DIFFUSION MATRICES ***** */

MODULE_API ErrorDiffusionMatrix* get_xot_matrix(void) { return ErrorDiffusionMatrix_new(14, 10, 355, matrix_xot); }
MODULE_API ErrorDiffusionMatrix* get_diagonal_matrix(void) { return ErrorDiffusionMatrix_new(3, 2, 16, matrix_diagonal); }
MODULE_API ErrorDiffusionMatrix* get_floyd_steinberg_matrix(void) { return ErrorDiffusionMatrix_new(3, 2, 16, matrix_floyd_steinberg); }
MODULE_API ErrorDiffusionMatrix* get_shiaufan3_matrix(void) { return ErrorDiffusionMatrix_new(4, 2, 8, matrix_shiaufan_3); }
MODULE_API ErrorDiffusionMatrix* get_shiaufan2_matrix(void) { return ErrorDiffusionMatrix_new(4, 2, 16, matrix_shiaufan_2); }
MODULE_API ErrorDiffusionMatrix* get_shiaufan1_matrix(void) { return ErrorDiffusionMatrix_new(5, 2, 16, matrix_shiaufan_1); }
MODULE_API ErrorDiffusionMatrix* get_stucki_matrix(void) { return ErrorDiffusionMatrix_new(5, 3, 42, matrix_stucki); }
MODULE_API ErrorDiffusionMatrix* get_diffusion_1d_matrix(void) { return ErrorDiffusionMatrix_new(2, 1, 1, matrix_diffusion_1d); }
MODULE_API ErrorDiffusionMatrix* get_diffusion_2d_matrix(void) { return ErrorDiffusionMatrix_new(2, 2, 2, matrix_diffusion_2d); }
MODULE_API ErrorDiffusionMatrix* get_fake_floyd_steinberg_matrix(void) { return ErrorDiffusionMatrix_new(2, 2, 8, matrix_fake_floyd_steinberg); }
MODULE_API ErrorDiffusionMatrix* get_jarvis_judice_ninke_matrix(void) { return ErrorDiffusionMatrix_new(5, 3, 48, matrix_jarvis_judice_ninke); }
MODULE_API ErrorDiffusionMatrix* get_atkinson_matrix(void) { return ErrorDiffusionMatrix_new(4, 3, 8, matrix_atkinson); }
MODULE_API ErrorDiffusionMatrix* get_burkes_matrix(void) { return ErrorDiffusionMatrix_new(5, 2, 32, matrix_burkes); }
MODULE_API ErrorDiffusionMatrix* get_sierra_3_matrix(void) { return ErrorDiffusionMatrix_new(5, 3, 32, matrix_sierra_3); }
MODULE_API ErrorDiffusionMatrix* get_sierra_2row_matrix(void) { return ErrorDiffusionMatrix_new(5, 2, 16, matrix_sierra_2row); }
MODULE_API ErrorDiffusionMatrix* get_sierra_lite_matrix(void) { return ErrorDiffusionMatrix_new(3, 2, 4, matrix_sierra_lite); }
MODULE_API ErrorDiffusionMatrix* get_steve_pigeon_matrix(void) { return ErrorDiffusionMatrix_new(5, 3, 14, matrix_steve_pigeon); }
MODULE_API ErrorDiffusionMatrix* get_robert_kist_matrix(void) { return ErrorDiffusionMatrix_new(5, 3, 220, matrix_robert_kist); }
MODULE_API ErrorDiffusionMatrix* get_stevenson_arce_matrix(void) { return ErrorDiffusionMatrix_new(7, 4, 200, matrix_stevenson_arce); }

/* ***** ERROR DIFFUSION MATRIX OBJECT STRUCT ***** */

MODULE_API ErrorDiffusionMatrix* ErrorDiffusionMatrix_new(int width, int height, double divisor, const int* matrix) {
    ErrorDiffusionMatrix* self = calloc(1, sizeof(ErrorDiffusionMatrix));
    size_t size = (size_t)(width * height);
    self->buffer = (int*)calloc(size, sizeof(int));
    memcpy(self->buffer, matrix, size * sizeof(int));
    self->width = width;
    self->height = height;
    self->divisor = divisor;
    return self;
}

MODULE_API void ErrorDiffusionMatrix_free(ErrorDiffusionMatrix* self) {
    if(self) {
        free(self->buffer);
        free(self);
        self = NULL;
    }
}

/* ***** DIFFUSION KERNEL (PARSED MATRIX) ***** */

typedef struct {
    double* weights;  /* 2 x length: forward and horizontally mirrored weights */
    int* offset_x;    /* 2 x length: forward and mirrored x offsets */
    int* offset_y;    /* length: y offsets (always >= 0) */
    int length;       /* number of diffusion targets */
    int rows;         /* number of image rows the kernel touches (max offset_y + 1) */
    double sum_weights; /* sum of all weights (may differ from the matrix divisor) */
} DiffusionKernel;

static void DiffusionKernel_init(DiffusionKernel* k, const ErrorDiffusionMatrix* m) {
    /* parses an ErrorDiffusionMatrix into weight/offset arrays; the entry marked -1 is the
     * current pixel, all positive entries after it are diffusion targets */
    int i = 0;
    int j = 0;
    k->length = 0;
    k->rows = 1;
    k->sum_weights = 0.0;
    k->weights = NULL;
    k->offset_x = NULL;
    k->offset_y = NULL;
    for(int y = 0; y < m->height; y++) {
        for(int x = 0; x < m->width; x++) {
            int value = m->buffer[y * m->width + x];
            if(value == -1) {
                k->length = (m->width * m->height - i - 1);
                k->weights = calloc((size_t)k->length * 2, sizeof(double));
                k->offset_x = calloc((size_t)k->length * 2, sizeof(int));
                k->offset_y = calloc((size_t)k->length, sizeof(int));
            } else if(value > 0) {
                k->weights[j] = (double)value;
                k->weights[j + k->length] = (double)value;
                k->offset_x[j] = (x - i);
                k->offset_x[j + k->length] = -(x - i);
                k->offset_y[j] = y;
                k->sum_weights += (double)value;
                if(y + 1 > k->rows)
                    k->rows = y + 1;
                j++;
            }
            if(k->length == 0) {
                i++;
            }
        }
    }
}

static void DiffusionKernel_free(DiffusionKernel* k) {
    free(k->weights);
    free(k->offset_x);
    free(k->offset_y);
}

/* ***** sRGB <-> LINEAR LOOKUP TABLES ***** */

#define LIN2SRGB_LUT_SIZE 4096        /* intervals over [LIN2SRGB_LUT_LOW, LIN2SRGB_LUT_HIGH] */
#define LIN2SRGB_LUT_LOW 0.0031308    /* end of the exact linear segment of gamma_encode */
#define LIN2SRGB_LUT_HIGH 3.0

static double srgb2lin_lut[256];              /* gamma_decode(i / 255) */
static double lin2srgb_lut[LIN2SRGB_LUT_SIZE + 1];
static bool luts_ready = false;

static void init_gamma_luts(void) {
    /* idempotent; also called from the library initializer in libdither.c */
    if(luts_ready)
        return;
    for(int i = 0; i < 256; i++)
        srgb2lin_lut[i] = gamma_decode((double)i / 255.0);
    for(int i = 0; i <= LIN2SRGB_LUT_SIZE; i++)
        lin2srgb_lut[i] = gamma_encode(LIN2SRGB_LUT_LOW +
                                       (LIN2SRGB_LUT_HIGH - LIN2SRGB_LUT_LOW) * (double)i / (double)LIN2SRGB_LUT_SIZE);
    luts_ready = true;
}

void dither_errordiff_init(void) {
    /* internal: pre-initializes lookup tables at library load time */
    init_gamma_luts();
}

static inline double linear_to_srgb(double v) {
    /* max interpolation error ~2e-4; the exact linear segment covers all negative values */
    if(v <= LIN2SRGB_LUT_LOW)
        return 12.92 * v;
    if(v >= LIN2SRGB_LUT_HIGH)
        return 1.055 * pow(v, 1.0 / 2.4) - 0.055;
    double t = (v - LIN2SRGB_LUT_LOW) * ((double)LIN2SRGB_LUT_SIZE / (LIN2SRGB_LUT_HIGH - LIN2SRGB_LUT_LOW));
    int i = (int)t;
    double f = t - (double)i;
    return lin2srgb_lut[i] + f * (lin2srgb_lut[i + 1] - lin2srgb_lut[i]);
}

static inline double clamp_err(double v) {
    /* range for error-carrying values; wide enough that in-gamut error feedback never
     * reaches it, narrow enough to bound error drift for out-of-gamut source material */
    return (v > 9.0 ? 9.0 : (v < -8.0 ? -8.0 : v));
}

/* ***** CONVEX HULL CONTAINMENT (for the compensation's flip budget) ***** */

static int point_in_tetra(const double p[3], const double a[3], const double b[3],
                          const double c[3], const double d[3]) {
    double m[3][3] = {{b[0]-a[0], c[0]-a[0], d[0]-a[0]},
                      {b[1]-a[1], c[1]-a[1], d[1]-a[1]},
                      {b[2]-a[2], c[2]-a[2], d[2]-a[2]}};
    double det = m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])
               + m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);
    if(fabs(det) < 1e-12)
        return 0;  /* degenerate: covered by the lower-dimensional tests */
    double rhs[3] = {p[0]-a[0], p[1]-a[1], p[2]-a[2]};
    double l1 = (rhs[0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(rhs[1]*m[2][2]-m[1][2]*rhs[2])
               + m[0][2]*(rhs[1]*m[2][1]-m[1][1]*rhs[2])) / det;
    double l2 = (m[0][0]*(rhs[1]*m[2][2]-m[1][2]*rhs[2]) - rhs[0]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])
               + m[0][2]*(m[1][0]*rhs[2]-rhs[1]*m[2][0])) / det;
    double l3 = (m[0][0]*(m[1][1]*rhs[2]-rhs[1]*m[2][1]) - m[0][1]*(m[1][0]*rhs[2]-rhs[1]*m[2][0])
               + rhs[0]*(m[1][0]*m[2][1]-m[1][1]*m[2][0])) / det;
    const double eps = 1e-9;
    return l1 >= -eps && l2 >= -eps && l3 >= -eps && l1 + l2 + l3 <= 1.0 + eps;
}

static int point_in_triangle(const double p[3], const double a[3], const double b[3], const double c[3]) {
    double u[3] = {b[0]-a[0], b[1]-a[1], b[2]-a[2]};
    double v[3] = {c[0]-a[0], c[1]-a[1], c[2]-a[2]};
    double n[3] = {u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]};
    double nn = n[0]*n[0]+n[1]*n[1]+n[2]*n[2];
    if(nn < 1e-24)
        return 0;
    double w[3] = {p[0]-a[0], p[1]-a[1], p[2]-a[2]};
    if(fabs(w[0]*n[0]+w[1]*n[1]+w[2]*n[2]) > 1e-9 * sqrt(nn))
        return 0;  /* off the plane */
    double uu = u[0]*u[0]+u[1]*u[1]+u[2]*u[2], uv = u[0]*v[0]+u[1]*v[1]+u[2]*v[2];
    double vv = v[0]*v[0]+v[1]*v[1]+v[2]*v[2], wu = w[0]*u[0]+w[1]*u[1]+w[2]*u[2];
    double wv = w[0]*v[0]+w[1]*v[1]+w[2]*v[2];
    double den = uv*uv - uu*vv;
    double s = (uv*wv - vv*wu) / den, t = (uv*wu - uu*wv) / den;
    const double eps = 1e-9;
    return s >= -eps && t >= -eps && s + t <= 1.0 + eps;
}

static int point_in_segment(const double p[3], const double a[3], const double b[3]) {
    double u[3] = {b[0]-a[0], b[1]-a[1], b[2]-a[2]};
    double uu = u[0]*u[0]+u[1]*u[1]+u[2]*u[2];
    if(uu < 1e-24)
        return 0;
    double t = ((p[0]-a[0])*u[0] + (p[1]-a[1])*u[1] + (p[2]-a[2])*u[2]) / uu;
    if(t < -1e-9 || t > 1.0 + 1e-9)
        return 0;
    double q[3] = {a[0]+t*u[0], a[1]+t*u[1], a[2]+t*u[2]};
    double d2 = (p[0]-q[0])*(p[0]-q[0]) + (p[1]-q[1])*(p[1]-q[1]) + (p[2]-q[2])*(p[2]-q[2]);
    return d2 < 1e-12;
}

static int color_in_hull(const double* pal_lin, size_t psize, const double pt[3]) {
    /* Carathéodory: a point is in the convex hull of a 3D point set iff it is inside some
     * tetrahedron/triangle/segment/point of the set. Palettes with many colors are dense
     * enough that every in-range color is considered mixable. */
    if(psize > 24)
        return 1;
    const double (*pal)[3] = (const double(*)[3])pal_lin;
    for(size_t i = 0; i < psize; i++) {
        double d2 = 0.0;
        for(int c = 0; c < 3; c++)
            d2 += (pt[c]-pal[i][c])*(pt[c]-pal[i][c]);
        if(d2 < 1e-12)
            return 1;
    }
    for(size_t i = 0; i < psize; i++)
        for(size_t j = i+1; j < psize; j++)
            if(point_in_segment(pt, pal[i], pal[j]))
                return 1;
    for(size_t i = 0; i < psize; i++)
        for(size_t j = i+1; j < psize; j++)
            for(size_t k = j+1; k < psize; k++)
                if(point_in_triangle(pt, pal[i], pal[j], pal[k]))
                    return 1;
    for(size_t i = 0; i < psize; i++)
        for(size_t j = i+1; j < psize; j++)
            for(size_t k = j+1; k < psize; k++)
                for(size_t l = k+1; l < psize; l++)
                    if(point_in_tetra(pt, pal[i], pal[j], pal[k], pal[l]))
                        return 1;
    return 0;
}

/* ***** TARGET-COUNT SOLVER (for the compensation) ***** */

static void project_simplex(double* v, size_t n, double s) {
    /* projects v onto the simplex {x >= 0, sum(x) = s} via bisection on the threshold */
    double maxv = v[0];
    for(size_t i = 1; i < n; i++)
        if(v[i] > maxv)
            maxv = v[i];
    double lo = maxv - s, hi = maxv;
    for(int it = 0; it < 80; it++) {
        double mid = 0.5 * (lo + hi);
        double sum = 0.0;
        for(size_t i = 0; i < n; i++)
            if(v[i] > mid)
                sum += v[i] - mid;
        if(sum > s)
            lo = mid;
        else
            hi = mid;
    }
    double t = 0.5 * (lo + hi);
    for(size_t i = 0; i < n; i++)
        v[i] = v[i] > t ? v[i] - t : 0.0;
}

static void solve_target_counts(const double* pal_lin, size_t psize, const double b[3],
                                const size_t* counts, size_t total, double* n) {
    /* minimizes ||A n - b||^2 over {n >= 0, sum(n) = total}: a few projected gradient steps
     * followed by pairwise coordinate descent (move count mass between palette colors with
     * exact line search), which converges quickly even on the simplex boundary. A is the
     * psize x 3 palette matrix (linear space). */
    double* at_a = calloc(psize * psize, sizeof(double));
    for(size_t i = 0; i < psize; i++)
        for(size_t j = 0; j < psize; j++)
            at_a[i * psize + j] = pal_lin[i * 3] * pal_lin[j * 3] +
                                  pal_lin[i * 3 + 1] * pal_lin[j * 3 + 1] +
                                  pal_lin[i * 3 + 2] * pal_lin[j * 3 + 2];
    /* largest eigenvalue of A^T A via power iteration (for the gradient step size) */
    double* x = calloc(psize, sizeof(double));
    double* y = calloc(psize, sizeof(double));
    for(size_t i = 0; i < psize; i++)
        x[i] = 1.0;
    double lambda = 1.0;
    for(int it = 0; it < 40; it++) {
        double norm = 0.0;
        for(size_t i = 0; i < psize; i++) {
            y[i] = 0.0;
            for(size_t j = 0; j < psize; j++)
                y[i] += at_a[i * psize + j] * x[j];
            norm += y[i] * y[i];
        }
        norm = sqrt(norm);
        if(norm < 1e-12)
            break;
        for(size_t i = 0; i < psize; i++)
            x[i] = y[i] / norm;
        lambda = norm;
    }
    double step = 0.45 / (lambda > 1e-12 ? lambda : 1.0);  // < 1 / (2 * lambda_max)
    double* grad = calloc(psize, sizeof(double));
    for(size_t i = 0; i < psize; i++)
        n[i] = (double)counts[i];
    for(int it = 0; it < 200; it++) {
        double r[3] = {-b[0], -b[1], -b[2]};
        for(size_t i = 0; i < psize; i++) {
            r[0] += pal_lin[i * 3] * n[i];
            r[1] += pal_lin[i * 3 + 1] * n[i];
            r[2] += pal_lin[i * 3 + 2] * n[i];
        }
        for(size_t i = 0; i < psize; i++)
            grad[i] = 2.0 * (pal_lin[i * 3] * r[0] + pal_lin[i * 3 + 1] * r[1] + pal_lin[i * 3 + 2] * r[2]);
        for(size_t i = 0; i < psize; i++)
            n[i] -= step * grad[i];
        project_simplex(n, psize, (double)total);
    }
    /* pairwise coordinate descent with exact line search */
    int sweeps = 300;
    if(psize > 16)
        sweeps = (int)(2000000 / (psize * psize)) + 1;  // bound the work for large palettes
    for(int it = 0; it < sweeps; it++) {
        double r[3] = {-b[0], -b[1], -b[2]};
        for(size_t i = 0; i < psize; i++) {
            r[0] += pal_lin[i * 3] * n[i];
            r[1] += pal_lin[i * 3 + 1] * n[i];
            r[2] += pal_lin[i * 3 + 2] * n[i];
        }
        if(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] < 1e-9)
            break;
        for(size_t i = 0; i < psize; i++) {
            for(size_t j = 0; j < psize; j++) {
                if(i == j)
                    continue;
                double d0 = pal_lin[j * 3] - pal_lin[i * 3];
                double d1 = pal_lin[j * 3 + 1] - pal_lin[i * 3 + 1];
                double d2 = pal_lin[j * 3 + 2] - pal_lin[i * 3 + 2];
                double dd = d0 * d0 + d1 * d1 + d2 * d2;
                if(dd < 1e-12)
                    continue;
                double delta = -(r[0] * d0 + r[1] * d1 + r[2] * d2) / dd;
                if(delta > n[i])
                    delta = n[i];
                else if(delta < -n[j])
                    delta = -n[j];
                if(delta != 0.0) {
                    n[i] -= delta;
                    n[j] += delta;
                    r[0] += delta * d0;
                    r[1] += delta * d1;
                    r[2] += delta * d2;
                }
            }
        }
    }
    free(at_a);
    free(x);
    free(y);
    free(grad);
}

/* ***** ERROR DIFFUSION DITHER FUNCTION ***** */

MODULE_API void error_diffusion_dither(const DitherImage* img, const ErrorDiffusionMatrix* m,
                                       bool serpentine, double sigma, uint8_t* out) {
    /* Error Diffusion dithering
     * img: source image to be dithered (greyscale values in linear color space, 0.0 - 1.0)
     * m: an error diffusion matrix structure
     * serpentine: if the image should be traversed in a serpentine (back and forth) manner
     * sigma: introduces jitter to the dither output to make it appear less regular
     * out: dithered output image; 0xff for white, 0x00 for black pixels; fully transparent
     *      source pixels are marked as 128
     */
    DiffusionKernel k;
    DiffusionKernel_init(&k, m);
    const int w = img->width;
    const int h = img->height;
    /* rolling error buffer: only the rows the kernel can still touch are kept in memory */
    double* errbuf = calloc((size_t)k.rows * (size_t)w, sizeof(double));
    int direction = 0; // FORWARD
    int direction_toggle = 1;
    if(serpentine) direction_toggle = 2;
    double threshold = 0.5;
    double sum_in = 0.0;   /* sum of source values (for average-preserving compensation) */
    double sum_out = 0.0;  /* sum of emitted output values */
    double carry = 0.0;    /* recycled error: the matrix's undistributed fraction (e.g. Atkinson
                              diffuses only 6/8 of the error) and side-edge drops are carried to
                              the next pixel instead of being lost, so the average is preserved */
    for(int y = 0; y < h; y++) {
        double* errrow = errbuf + (size_t)(y % k.rows) * (size_t)w;
        int start, end, step;
        if(direction == 0) {
            start = 0;
            end = w;
            step = 1;
        } else {
            start = w - 1;
            end = -1;
            step = -1;
        }
        const int mdir = direction;
        for(int x = start; x != end; x += step) {
            size_t addr = (size_t)(y * w + x);
            if(img->transparency[addr] != 0) { // dither all not fully transparent pixels
                double src = img->buffer[addr];
                double err = src + errrow[x] + carry;
                errrow[x] = 0.0;
                carry = 0.0;
                sum_in += src;
                if(sigma > 0.0)
                    threshold = box_muller(sigma, 0.5);
                if(err > threshold) {
                    out[addr] = 0xff;
                    err -= 1.0;
                    sum_out += 1.0;
                } else {
                    out[addr] = 0x00;
                }
                err /= m->divisor;
                for(int g = 0; g < k.length; g++) {
                    int xx = x + k.offset_x[g + k.length * mdir];
                    int yy = y + k.offset_y[g];
                    if(yy < h) {
                        if(-1 < xx && xx < w) {
                            errbuf[(size_t)(yy % k.rows) * (size_t)w + (size_t)xx] += err * k.weights[g + k.length * mdir];
                        } else {
                            carry += err * k.weights[g + k.length * mdir]; // side-edge drop: recycle
                        }
                    }
                }
                carry += err * (m->divisor - k.sum_weights); // undistributed fraction: recycle
            } else {
                errrow[x] = 0.0;
                out[addr] = 128;
            }
        }
        direction = (y + 1) % direction_toggle;
    }
    /* average-preserving compensation: error diffusion loses the residual error that is still
     * carried in the final rows (it has nowhere to diffuse to). We flip evenly spaced pixels
     * towards the missing output value until the global average matches the source. For source
     * material with an exactly representable average (e.g. pure black or white) the deficit is
     * zero and no pixel is touched. The golden-ratio stride spreads the flips evenly over the
     * whole image, no matter how many are needed. */
    double deficit = sum_in - sum_out;
    if(deficit > 0.5 || deficit < -0.5) {
        size_t n = (size_t)w * (size_t)h;
        long flip_cap = 2L * (long)w * (long)k.rows + 16;
        long miss_cap = 64 * flip_cap;
        uint8_t from = deficit > 0.0 ? 0x00 : 0xff;
        uint8_t to = deficit > 0.0 ? 0xff : 0x00;
        double delta = deficit > 0.0 ? 1.0 : -1.0;
        long flips = 0;
        long misses = 0;
        size_t j = 0;  // golden-ratio sweep counter
        size_t kk = 0;  // linear fallback sweep counter (full coverage)
        while(fabs(deficit) > 0.5 && flips < flip_cap && misses < miss_cap) {
            size_t addr;
            if(j < n) {
                addr = (size_t)((j * 0x9E3779B1ULL) % (uint64_t)n);
                j++;
            } else if(kk < n) {
                addr = kk;
                kk++;
            } else {
                break;
            }
            if(img->transparency[addr] != 0 && out[addr] == from) {
                out[addr] = to;
                deficit -= delta;
                flips++;
            } else {
                misses++;
            }
        }
    }
    free(errbuf);
    DiffusionKernel_free(&k);
}

MODULE_API void error_diffusion_dither_color(const ColorImage* img, const ErrorDiffusionMatrix* m,
                                             CachedPalette* lookup_pal, bool serpentine, int* out) {
    /* Color error diffusion dithering. The diffusion runs in linear color space, so the
     * spatial average of the dithered output matches the source color when viewed from
     * a distance. Color lookup still happens in the comparison space selected in the
     * CachedPalette; its input is the error-carrying sRGB float color (soft-clamped to
     * a generous range), so the feedback loop stays closed for all comparison modes. */
    init_gamma_luts();
    DiffusionKernel k;
    DiffusionKernel_init(&k, m);
    const int w = img->width;
    const int h = img->height;
    const size_t psize = lookup_pal->target_palette->size;
    /* target palette in linear color space */
    double* pal_lin = malloc(psize * 3 * sizeof(double));
    for(size_t i = 0; i < psize; i++) {
        ByteColor* bc = BytePalette_get(lookup_pal->target_palette, i);
        pal_lin[i * 3] = srgb2lin_lut[bc->r];
        pal_lin[i * 3 + 1] = srgb2lin_lut[bc->g];
        pal_lin[i * 3 + 2] = srgb2lin_lut[bc->b];
    }
    /* rolling error buffer: rows the kernel can still touch, 3 channels per pixel */
    double* errbuf = calloc((size_t)k.rows * (size_t)w * 3, sizeof(double));
    size_t* counts = calloc(psize, sizeof(size_t));  // palette color usage (for the compensation)
    size_t opaque = 0;
    int direction = 0; // FORWARD
    int direction_toggle = 1;
    if(serpentine) direction_toggle = 2;
    double sum_in[3] = {0.0, 0.0, 0.0};
    double sum_out[3] = {0.0, 0.0, 0.0};
    double carry[3] = {0.0, 0.0, 0.0};  /* recycled error (see the mono function above) */
    const double recycle = (m->divisor - k.sum_weights) / m->divisor; // undistributed fraction
    for(int y = 0; y < h; y++) {
        double* errrow = errbuf + (size_t)(y % k.rows) * (size_t)w * 3;
        int start, end, step;
        if(direction == 0) {
            start = 0;
            end = w;
            step = 1;
        } else {
            start = w - 1;
            end = -1;
            step = -1;
        }
        const int mdir = direction;
        for(int x = start; x != end; x += step) {
            size_t addr = (size_t)(y * w + x);
            ByteColor bc = img->b_srgb[addr];
            if(bc.a != 0) {  // dither all not fully transparent pixels
                double* e = errrow + (size_t)x * 3;
                double lr = srgb2lin_lut[bc.r];
                double lg = srgb2lin_lut[bc.g];
                double lb = srgb2lin_lut[bc.b];
                double vr = lr + e[0] + carry[0];
                double vg = lg + e[1] + carry[1];
                double vb = lb + e[2] + carry[2];
                e[0] = 0.0;
                e[1] = 0.0;
                e[2] = 0.0;
                carry[0] = 0.0;
                carry[1] = 0.0;
                carry[2] = 0.0;
                sum_in[0] += lr;
                sum_in[1] += lg;
                sum_in[2] += lb;
                /* look up the closest palette color; the lookup input is the error-carrying
                 * value itself (soft-clamped to a generous range), so accumulated error can
                 * steer the lookup even with non-euclidean comparison modes (luminance, hsv) */
                FloatColor fc;
                fc.r = linear_to_srgb(clamp_err(vr));
                fc.g = linear_to_srgb(clamp_err(vg));
                fc.b = linear_to_srgb(clamp_err(vb));
                size_t index = CachedPalette_find_closest_color(lookup_pal, &fc);
                out[addr] = (int)index;
                counts[index]++;
                opaque++;
                /* quantization error in linear space; the error itself is not clamped so no
                 * residual error is lost near the gamut boundary */
                const double* pl = pal_lin + index * 3;
                sum_out[0] += pl[0];
                sum_out[1] += pl[1];
                sum_out[2] += pl[2];
                double dr = vr - pl[0];
                double dg = vg - pl[1];
                double db = vb - pl[2];
                for(int g = 0; g < k.length; g++) {
                    int xx = x + k.offset_x[g + k.length * mdir];
                    int yy = y + k.offset_y[g];
                    if(yy < h) {
                        double dd = k.weights[g + k.length * mdir] / m->divisor;
                        if(-1 < xx && xx < w) {
                            double* t = errbuf + ((size_t)(yy % k.rows) * (size_t)w + (size_t)xx) * 3;
                            /* keep accumulated values bounded for out-of-gamut sources; the
                             * range is generous enough that in-gamut colors never reach it */
                            t[0] = clamp_err(t[0] + dr * dd);
                            t[1] = clamp_err(t[1] + dg * dd);
                            t[2] = clamp_err(t[2] + db * dd);
                        } else {
                            carry[0] += dr * dd; // side-edge drop: recycle
                            carry[1] += dg * dd;
                            carry[2] += db * dd;
                        }
                    }
                }
                carry[0] += dr * recycle;
                carry[1] += dg * recycle;
                carry[2] += db * recycle;
            } else {
                errrow[(size_t)x * 3] = 0.0;
                errrow[(size_t)x * 3 + 1] = 0.0;
                errrow[(size_t)x * 3 + 2] = 0.0;
                out[addr] = -1;  // transparent
            }
        }
        direction = (y + 1) % direction_toggle;
    }
    /* average-preserving compensation (see the mono function above). If the image's average
     * color lies inside the palette's gamut, the deficit is fully correctable and we solve
     * for the palette color counts that reproduce it exactly; outside the gamut the deficit
     * is largely unrepresentable, so the flip budget is limited to the boundary-residual
     * scale and the dither stays as uniform as it has always been. */
    double deficit[3] = {sum_in[0] - sum_out[0], sum_in[1] - sum_out[1], sum_in[2] - sum_out[2]};
    double norm = fmax(fabs(deficit[0]), fmax(fabs(deficit[1]), fabs(deficit[2])));
    if(norm > 0.5 && opaque > 0) {
        size_t n = (size_t)w * (size_t)h;
        double avg[3] = {sum_in[0] / (double)opaque, sum_in[1] / (double)opaque, sum_in[2] / (double)opaque};
        if(color_in_hull(pal_lin, psize, avg)) {
            /* solve for the palette color counts that reproduce the average, then flip pixels
             * (evenly spread, palette-original pixels untouched) until the counts match.
             * This converges even where per-pixel greedy adjustment would get stuck
             * (e.g. luminance mode, where the lookup is chroma-blind). */
            double* target = malloc(psize * sizeof(double));
            solve_target_counts(pal_lin, psize, sum_in, counts, opaque, target);
            long* rounded = calloc(psize, sizeof(long));
            double* frac = malloc(psize * sizeof(double));
            size_t* order = malloc(psize * sizeof(size_t));
            long total_floor = 0;
            for(size_t i = 0; i < psize; i++) {
                double t = target[i] < 0.0 ? 0.0 : target[i];
                rounded[i] = (long)t;
                frac[i] = t - (double)rounded[i];
                total_floor += rounded[i];
                order[i] = i;
            }
            long rem = (long)opaque - total_floor;  // distribute the remaining pixels
            for(size_t i = 1; i < psize; i++) {     // insertion sort by descending fraction
                size_t oi = order[i];
                size_t j = i;
                while(j > 0 && frac[order[j - 1]] < frac[oi]) {
                    order[j] = order[j - 1];
                    j--;
                }
                order[j] = oi;
            }
            for(long i = 0; i < rem && i < (long)psize; i++)
                rounded[order[i]]++;
            long* removals = calloc(psize, sizeof(long));
            long* additions = calloc(psize, sizeof(long));
            long needed = 0;
            for(size_t i = 0; i < psize; i++) {
                if((long)counts[i] > rounded[i])
                    removals[i] = (long)counts[i] - rounded[i];
                else
                    additions[i] = rounded[i] - (long)counts[i];
                needed += removals[i];
            }
            long flips = 0;
            size_t jj = 0;  // golden-ratio sweep counter
            size_t kk = 0;  // linear fallback sweep counter (full coverage)
            while(flips < needed) {
                size_t addr;
                if(jj < n) {
                    addr = (size_t)((jj * 0x9E3779B1ULL) % (uint64_t)n);
                    jj++;
                } else if(kk < n) {
                    addr = kk;
                    kk++;
                } else {
                    break;
                }
                int cur = out[addr];
                if(cur < 0 || removals[cur] == 0)
                    continue;  // transparent, or color is not over-represented
                const ByteColor* src = img->b_srgb + addr;
                bool exact = false;
                for(size_t i = 0; i < psize && !exact; i++) {
                    const ByteColor* pc = (const ByteColor*)lookup_pal->target_palette->buffer + i;
                    exact = src->r == pc->r && src->g == pc->g && src->b == pc->b;
                }
                if(exact)
                    continue;  // keep palette-original pixels untouched
                /* flip to the under-represented color that changes the pixel the least */
                const double* plcur = pal_lin + (size_t)cur * 3;
                size_t best = (size_t)cur;
                double bestd = 1.7976931348623158e+308;
                for(size_t i = 0; i < psize; i++) {
                    if(additions[i] == 0)
                        continue;
                    const double* pl = pal_lin + i * 3;
                    double dr = pl[0] - plcur[0];
                    double dg = pl[1] - plcur[1];
                    double db = pl[2] - plcur[2];
                    double d = dr * dr + dg * dg + db * db;
                    if(d < bestd) {
                        bestd = d;
                        best = i;
                    }
                }
                if(best == (size_t)cur)
                    continue;  // no under-represented color left
                out[addr] = (int)best;
                removals[cur]--;
                additions[best]--;
                flips++;
            }
            free(removals);
            free(additions);
            free(rounded);
            free(frac);
            free(order);
            free(target);
        } else {
            /* out of gamut: only the boundary residual is corrected */
            long flip_cap = 2L * (long)w * (long)k.rows + 16;
            long miss_cap = 32 * flip_cap;
            long flips = 0;
            long misses = 0;
            double norm2 = deficit[0] * deficit[0] + deficit[1] * deficit[1] + deficit[2] * deficit[2];
            /* memoized best flip per current palette index, tagged with a generation counter
             * (the deficit changes after every successful flip, starting a new generation) */
            long* memo = calloc(psize, sizeof(long));
            long gen = 1;
            size_t j = 0;  // golden-ratio sweep counter
            size_t kk = 0;  // linear fallback sweep counter (full coverage)
            while(norm > 0.5 && flips < flip_cap && misses < miss_cap) {
                size_t addr;
                if(j < n) {
                    addr = (size_t)((j * 0x9E3779B1ULL) % (uint64_t)n);
                    j++;
                } else if(kk < n) {
                    addr = kk;
                    kk++;
                } else {
                    break;
                }
                int cur = out[addr];
                if(cur < 0) {
                    misses++;
                    continue;  // transparent
                }
                const ByteColor* src = img->b_srgb + addr;
                bool exact = false;
                for(size_t i = 0; i < psize && !exact; i++) {
                    const ByteColor* pc = (const ByteColor*)lookup_pal->target_palette->buffer + i;
                    exact = src->r == pc->r && src->g == pc->g && src->b == pc->b;
                }
                if(exact) {
                    misses++;
                    continue;  // keep palette-original pixels untouched
                }
                if((memo[cur] >> 20) != gen) {
                    /* find the palette color that best reduces the remaining deficit */
                    const double* plcur = pal_lin + (size_t)cur * 3;
                    double bestnorm2 = norm2;
                    size_t best = (size_t)cur;
                    for(size_t i = 0; i < psize; i++) {
                        const double* pl = pal_lin + i * 3;
                        double dr = deficit[0] - (pl[0] - plcur[0]);
                        double dg = deficit[1] - (pl[1] - plcur[1]);
                        double db = deficit[2] - (pl[2] - plcur[2]);
                        double dn2 = dr * dr + dg * dg + db * db;
                        if(dn2 < bestnorm2) {
                            bestnorm2 = dn2;
                            best = i;
                        }
                    }
                    memo[cur] = (gen << 20) | (long)best;
                }
                long best = memo[cur] & 0xfffff;
                if(best != (long)cur) {
                    const double* plcur = pal_lin + (size_t)cur * 3;
                    const double* pl = pal_lin + (size_t)best * 3;
                    deficit[0] -= pl[0] - plcur[0];
                    deficit[1] -= pl[1] - plcur[1];
                    deficit[2] -= pl[2] - plcur[2];
                    norm2 = deficit[0] * deficit[0] + deficit[1] * deficit[1] + deficit[2] * deficit[2];
                    norm = fmax(fabs(deficit[0]), fmax(fabs(deficit[1]), fabs(deficit[2])));
                    out[addr] = (int)best;
                    gen++;
                    flips++;
                } else {
                    misses++;
                }
            }
            free(memo);
        }
    }
    free(counts);
    free(errbuf);
    free(pal_lin);
    DiffusionKernel_free(&k);
}

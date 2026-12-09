/**
 * File: Image Filters
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "gd.h"
#include "gd_intern.h"
#include "gdhelpers.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

#undef NDEBUG
/* Comment out this line to enable asserts.
 * TODO: This logic really belongs in cmake and configure.
 */
#define NDEBUG 1
#include <assert.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#define GD_RESTRICT restrict
#else
#define GD_RESTRICT
#endif

/* The blur kernels are the whole cost of this filter; ask GCC to optimize
 * them at O3 even when the surrounding build uses a lower default.  Clang
 * accepts the hot attribute but not optimize(), so keep it warning-free. */
#if defined(__GNUC__) && !defined(__clang__)
#define GD_GAUSS_HOT __attribute__((hot, optimize("O3,unroll-loops")))
#elif defined(__GNUC__)
#define GD_GAUSS_HOT __attribute__((hot))
#else
#define GD_GAUSS_HOT
#endif

typedef int(BGD_STDCALL *FuncPtr)(gdImagePtr, int, int);

#define GET_PIXEL_FUNCTION(src) (src->trueColor ? gdImageGetTrueColorPixel : gdImageGetPixel)

static int gdClampFloatToByte(float value)
{
    if (!isfinite(value)) {
        return value > 0.0f ? 255 : 0;
    }
    if (value > 255.0f) {
        return 255;
    }
    if (value < 0.0f) {
        return 0;
    }
    return (int)value;
}

#ifdef _WIN32
#define GD_SCATTER_SEED() (unsigned int)(time(0) * GetCurrentProcessId())
#else
#define GD_SCATTER_SEED() (unsigned int)(time(0) * getpid())
#endif

BGD_DECLARE(int) gdImageScatter(gdImagePtr im, int sub, int plus)
{
    gdScatter s;

    s.sub = sub;
    s.plus = plus;
    s.num_colors = 0;
    s.seed = GD_SCATTER_SEED();
    return gdImageScatterEx(im, &s);
}

BGD_DECLARE(int)
gdImageScatterColor(gdImagePtr im, int sub, int plus, int colors[], unsigned int num_colors)
{
    gdScatter s;

    s.sub = sub;
    s.plus = plus;
    s.colors = colors;
    s.num_colors = num_colors;
    s.seed = GD_SCATTER_SEED();
    return gdImageScatterEx(im, &s);
}

BGD_DECLARE(int) gdImageScatterEx(gdImagePtr im, gdScatterPtr scatter)
{
    register int x, y;
    int dest_x, dest_y;
    int pxl, new_pxl;
    unsigned int n;
    int sub = scatter->sub, plus = scatter->plus;

    if (plus == 0 && sub == 0) {
        return 1;
    } else if (sub >= plus) {
        return 0;
    }

    (void)srand(scatter->seed);

    if (scatter->num_colors) {
        for (y = 0; y < im->sy; y++) {
            for (x = 0; x < im->sx; x++) {
                dest_x = (int)(x + ((rand() % (plus - sub)) + sub));
                dest_y = (int)(y + ((rand() % (plus - sub)) + sub));

                if (!gdImageBoundsSafeMacro(im, dest_x, dest_y)) {
                    continue;
                }

                pxl = gdImageGetPixel(im, x, y);
                new_pxl = gdImageGetPixel(im, dest_x, dest_y);

                for (n = 0; n < scatter->num_colors; n++) {
                    if (pxl == scatter->colors[n]) {
                        gdImageSetPixel(im, dest_x, dest_y, pxl);
                        gdImageSetPixel(im, x, y, new_pxl);
                    }
                }
            }
        }
    } else {
        for (y = 0; y < im->sy; y++) {
            for (x = 0; x < im->sx; x++) {
                dest_x = (int)(x + ((rand() % (plus - sub)) + sub));
                dest_y = (int)(y + ((rand() % (plus - sub)) + sub));

                if (!gdImageBoundsSafeMacro(im, dest_x, dest_y)) {
                    continue;
                }

                pxl = gdImageGetPixel(im, x, y);
                new_pxl = gdImageGetPixel(im, dest_x, dest_y);

                gdImageSetPixel(im, dest_x, dest_y, pxl);
                gdImageSetPixel(im, x, y, new_pxl);
            }
        }
    }

    return 1;
}

BGD_DECLARE(int)
gdImagePixelate(gdImagePtr im, int block_size, const unsigned int mode)
{
    int x, y;

    if (block_size <= 0) {
        return 0;
    } else if (block_size == 1) {
        return 1;
    }
    switch (mode) {
    case GD_PIXELATE_UPPERLEFT:
        for (y = 0; y < im->sy; y += block_size) {
            for (x = 0; x < im->sx; x += block_size) {
                if (gdImageBoundsSafeMacro(im, x, y)) {
                    int c = gdImageGetPixel(im, x, y);
                    gdImageFilledRectangle(im, x, y, x + block_size - 1, y + block_size - 1, c);
                }
            }
        }
        break;
    case GD_PIXELATE_AVERAGE:
        for (y = 0; y < im->sy; y += block_size) {
            for (x = 0; x < im->sx; x += block_size) {
                int a, r, g, b, c;
                int total;
                int cx, cy;

                a = r = g = b = c = total = 0;
                /* sampling */
                for (cy = 0; cy < block_size; cy++) {
                    for (cx = 0; cx < block_size; cx++) {
                        if (!gdImageBoundsSafeMacro(im, x + cx, y + cy)) {
                            continue;
                        }
                        c = gdImageGetPixel(im, x + cx, y + cy);
                        a += gdImageAlpha(im, c);
                        r += gdImageRed(im, c);
                        g += gdImageGreen(im, c);
                        b += gdImageBlue(im, c);
                        total++;
                    }
                }
                /* drawing */
                if (total > 0) {
                    c = gdImageColorResolveAlpha(im, r / total, g / total, b / total, a / total);
                    gdImageFilledRectangle(im, x, y, x + block_size - 1, y + block_size - 1, c);
                }
            }
        }
        break;
    default:
        return 0;
    }
    return 1;
}

BGD_DECLARE(int) gdImageNegate(gdImagePtr src)
{
    int x, y;
    int r, g, b, a;
    int new_pxl, pxl;
    FuncPtr f;

    if (src == NULL) {
        return 0;
    }

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; ++y) {
        for (x = 0; x < src->sx; ++x) {
            pxl = f(src, x, y);
            r = gdImageRed(src, pxl);
            g = gdImageGreen(src, pxl);
            b = gdImageBlue(src, pxl);
            a = gdImageAlpha(src, pxl);

            new_pxl = gdImageColorAllocateAlpha(src, 255 - r, 255 - g, 255 - b, a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, 255 - r, 255 - g, 255 - b, a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    return 1;
}

BGD_DECLARE(int) gdImageGrayScale(gdImagePtr src)
{
    int x, y;
    int r, g, b, a;
    int new_pxl, pxl;
    FuncPtr f;
    int alpha_blending;

    if (src == NULL) {
        return 0;
    }

    alpha_blending = src->alphaBlendingFlag;
    gdImageAlphaBlending(src, gdEffectReplace);

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; ++y) {
        for (x = 0; x < src->sx; ++x) {
            pxl = f(src, x, y);
            r = gdImageRed(src, pxl);
            g = gdImageGreen(src, pxl);
            b = gdImageBlue(src, pxl);
            a = gdImageAlpha(src, pxl);
            r = g = b = (int)(.299 * r + .587 * g + .114 * b);

            new_pxl = gdImageColorAllocateAlpha(src, r, g, b, a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, r, g, b, a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    gdImageAlphaBlending(src, alpha_blending);

    return 1;
}

BGD_DECLARE(int) gdImageBrightness(gdImagePtr src, int brightness)
{
    int x, y;
    int r, g, b, a;
    int new_pxl, pxl;
    FuncPtr f;

    if (src == NULL || (brightness < -255 || brightness > 255)) {
        return 0;
    }

    if (brightness == 0) {
        return 1;
    }

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; ++y) {
        for (x = 0; x < src->sx; ++x) {
            pxl = f(src, x, y);

            r = gdImageRed(src, pxl);
            g = gdImageGreen(src, pxl);
            b = gdImageBlue(src, pxl);
            a = gdImageAlpha(src, pxl);

            r = r + brightness;
            g = g + brightness;
            b = b + brightness;

            r = (r > 255) ? 255 : ((r < 0) ? 0 : r);
            g = (g > 255) ? 255 : ((g < 0) ? 0 : g);
            b = (b > 255) ? 255 : ((b < 0) ? 0 : b);

            new_pxl = gdImageColorAllocateAlpha(src, (int)r, (int)g, (int)b, a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, (int)r, (int)g, (int)b, a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    return 1;
}

BGD_DECLARE(int) gdImageContrast(gdImagePtr src, double contrast)
{
    int x, y;
    int r, g, b, a;
    double rf, gf, bf;
    int new_pxl, pxl;

    FuncPtr f;

    if (src == NULL) {
        return 0;
    }

    f = GET_PIXEL_FUNCTION(src);

    contrast = (double)(100.0 - contrast) / 100.0;
    contrast = contrast * contrast;

    for (y = 0; y < src->sy; ++y) {
        for (x = 0; x < src->sx; ++x) {
            pxl = f(src, x, y);

            r = gdImageRed(src, pxl);
            g = gdImageGreen(src, pxl);
            b = gdImageBlue(src, pxl);
            a = gdImageAlpha(src, pxl);

            rf = (double)r / 255.0;
            rf = rf - 0.5;
            rf = rf * contrast;
            rf = rf + 0.5;
            rf = rf * 255.0;

            bf = (double)b / 255.0;
            bf = bf - 0.5;
            bf = bf * contrast;
            bf = bf + 0.5;
            bf = bf * 255.0;

            gf = (double)g / 255.0;
            gf = gf - 0.5;
            gf = gf * contrast;
            gf = gf + 0.5;
            gf = gf * 255.0;

            rf = (rf > 255.0) ? 255.0 : ((rf < 0.0) ? 0.0 : rf);
            gf = (gf > 255.0) ? 255.0 : ((gf < 0.0) ? 0.0 : gf);
            bf = (bf > 255.0) ? 255.0 : ((bf < 0.0) ? 0.0 : bf);

            new_pxl = gdImageColorAllocateAlpha(src, (int)rf, (int)gf, (int)bf, a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, (int)rf, (int)gf, (int)bf, a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    return 1;
}

BGD_DECLARE(int)
gdImageColor(gdImagePtr src, const int red, const int green, const int blue, const int alpha)
{
    int x, y;
    int new_pxl, pxl;
    FuncPtr f;

    if (src == NULL) {
        return 0;
    }

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; ++y) {
        for (x = 0; x < src->sx; ++x) {
            int r, g, b, a;

            pxl = f(src, x, y);
            r = gdImageRed(src, pxl);
            g = gdImageGreen(src, pxl);
            b = gdImageBlue(src, pxl);
            a = gdImageAlpha(src, pxl);

            r = r + red;
            g = g + green;
            b = b + blue;
            a = a + alpha;

            r = (r > 255) ? 255 : ((r < 0) ? 0 : r);
            g = (g > 255) ? 255 : ((g < 0) ? 0 : g);
            b = (b > 255) ? 255 : ((b < 0) ? 0 : b);
            a = (a > 127) ? 127 : ((a < 0) ? 0 : a);

            new_pxl = gdImageColorAllocateAlpha(src, r, g, b, a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, r, g, b, a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    return 1;
}

BGD_DECLARE(int)
gdImageConvolution(gdImagePtr src, float filter[3][3], float filter_div, float offset)
{
    int x, y, i, j, new_a;
    float new_r, new_g, new_b;
    int new_pxl, pxl = 0;
    gdImagePtr srcback;
    FuncPtr f;

    if (src == NULL) {
        return 0;
    }

    /* We need the orinal image with each safe neoghb. pixel */
    srcback = gdImageCreateTrueColor(src->sx, src->sy);
    if (srcback == NULL) {
        return 0;
    }

    gdImageSaveAlpha(srcback, 1);
    new_pxl = gdImageColorAllocateAlpha(srcback, 0, 0, 0, 127);
    gdImageFill(srcback, 0, 0, new_pxl);

    gdImageCopy(srcback, src, 0, 0, 0, 0, src->sx, src->sy);

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; y++) {
        for (x = 0; x < src->sx; x++) {
            int new_ri, new_gi, new_bi;
            new_r = new_g = new_b = 0;
            pxl = f(srcback, x, y);
            new_a = gdImageAlpha(srcback, pxl);

            for (j = 0; j < 3; j++) {
                int yv = MIN(MAX(y - 1 + j, 0), src->sy - 1);
                for (i = 0; i < 3; i++) {
                    pxl = f(srcback, MIN(MAX(x - 1 + i, 0), src->sx - 1), yv);
                    new_r += (float)gdImageRed(srcback, pxl) * filter[j][i];
                    new_g += (float)gdImageGreen(srcback, pxl) * filter[j][i];
                    new_b += (float)gdImageBlue(srcback, pxl) * filter[j][i];
                }
            }

            new_r = (new_r / filter_div) + offset;
            new_g = (new_g / filter_div) + offset;
            new_b = (new_b / filter_div) + offset;

            new_ri = gdClampFloatToByte(new_r);
            new_gi = gdClampFloatToByte(new_g);
            new_bi = gdClampFloatToByte(new_b);

            new_pxl = gdImageColorAllocateAlpha(src, new_ri, new_gi, new_bi, new_a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, new_ri, new_gi, new_bi, new_a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    gdImageDestroy(srcback);
    return 1;
}

BGD_DECLARE(int) gdImageSelectiveBlur(gdImagePtr src)
{
    int x, y, i, j;
    float new_r, new_g, new_b;
    int new_pxl, cpxl, pxl, new_a = 0;
    float flt_r[3][3];
    float flt_g[3][3];
    float flt_b[3][3];
    float flt_r_sum, flt_g_sum, flt_b_sum;

    gdImagePtr srcback;
    FuncPtr f;

    if (src == NULL) {
        return 0;
    }

    /* We need the orinal image with each safe neoghb. pixel */
    srcback = gdImageCreateTrueColor(src->sx, src->sy);
    if (srcback == NULL) {
        return 0;
    }
    gdImageCopy(srcback, src, 0, 0, 0, 0, src->sx, src->sy);

    f = GET_PIXEL_FUNCTION(src);

    for (y = 0; y < src->sy; y++) {
        for (x = 0; x < src->sx; x++) {
            flt_r_sum = flt_g_sum = flt_b_sum = 0.0;
            cpxl = f(src, x, y);

            for (j = 0; j < 3; j++) {
                for (i = 0; i < 3; i++) {
                    if ((j == 1) && (i == 1)) {
                        flt_r[1][1] = flt_g[1][1] = flt_b[1][1] = 0.5;
                    } else {
                        pxl = f(src, x - (3 >> 1) + i, y - (3 >> 1) + j);
                        new_a = gdImageAlpha(srcback, pxl);

                        new_r =
                            ((float)gdImageRed(srcback, cpxl)) - ((float)gdImageRed(srcback, pxl));

                        if (new_r < 0.0f) {
                            new_r = -new_r;
                        }
                        if (new_r != 0) {
                            flt_r[j][i] = 1.0f / new_r;
                        } else {
                            flt_r[j][i] = 1.0f;
                        }

                        new_g = ((float)gdImageGreen(srcback, cpxl)) -
                                ((float)gdImageGreen(srcback, pxl));

                        if (new_g < 0.0f) {
                            new_g = -new_g;
                        }
                        if (new_g != 0) {
                            flt_g[j][i] = 1.0f / new_g;
                        } else {
                            flt_g[j][i] = 1.0f;
                        }

                        new_b = ((float)gdImageBlue(srcback, cpxl)) -
                                ((float)gdImageBlue(srcback, pxl));

                        if (new_b < 0.0f) {
                            new_b = -new_b;
                        }
                        if (new_b != 0) {
                            flt_b[j][i] = 1.0f / new_b;
                        } else {
                            flt_b[j][i] = 1.0f;
                        }
                    }

                    flt_r_sum += flt_r[j][i];
                    flt_g_sum += flt_g[j][i];
                    flt_b_sum += flt_b[j][i];
                }
            }

            for (j = 0; j < 3; j++) {
                for (i = 0; i < 3; i++) {
                    if (flt_r_sum != 0.0) {
                        flt_r[j][i] /= flt_r_sum;
                    }
                    if (flt_g_sum != 0.0) {
                        flt_g[j][i] /= flt_g_sum;
                    }
                    if (flt_b_sum != 0.0) {
                        flt_b[j][i] /= flt_b_sum;
                    }
                }
            }

            new_r = new_g = new_b = 0.0;

            for (j = 0; j < 3; j++) {
                for (i = 0; i < 3; i++) {
                    pxl = f(src, x - (3 >> 1) + i, y - (3 >> 1) + j);
                    new_r += (float)gdImageRed(srcback, pxl) * flt_r[j][i];
                    new_g += (float)gdImageGreen(srcback, pxl) * flt_g[j][i];
                    new_b += (float)gdImageBlue(srcback, pxl) * flt_b[j][i];
                }
            }

            new_r = (new_r > 255.0f) ? 255.0f : ((new_r < 0.0f) ? 0.0f : new_r);
            new_g = (new_g > 255.0f) ? 255.0f : ((new_g < 0.0f) ? 0.0f : new_g);
            new_b = (new_b > 255.0f) ? 255.0f : ((new_b < 0.0f) ? 0.0f : new_b);
            new_pxl = gdImageColorAllocateAlpha(src, (int)new_r, (int)new_g, (int)new_b, new_a);
            if (new_pxl == -1) {
                new_pxl = gdImageColorClosestAlpha(src, (int)new_r, (int)new_g, (int)new_b, new_a);
            }
            gdImageSetPixel(src, x, y, new_pxl);
        }
    }
    gdImageDestroy(srcback);
    return 1;
}

BGD_DECLARE(int) gdImageEdgeDetectQuick(gdImagePtr src)
{
    float filter[3][3] = {{-1.0, 0.0, -1.0}, {0.0, 4.0, 0.0}, {-1.0, 0.0, -1.0}};

    return gdImageConvolution(src, filter, 1, 127);
}

BGD_DECLARE(int) gdImageGaussianBlur(gdImagePtr im)
{
    float filter[3][3] = {{1.0, 2.0, 1.0}, {2.0, 4.0, 2.0}, {1.0, 2.0, 1.0}};

    return gdImageConvolution(im, filter, 16, 0);
}

BGD_DECLARE(int) gdImageEmboss(gdImagePtr im)
{
    /*
            float filter[3][3] =	{{1.0,1.0,1.0},
                                    {0.0,0.0,0.0},
                                    {-1.0,-1.0,-1.0}};
    */
    float filter[3][3] = {{1.5, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, -1.5}};

    return gdImageConvolution(im, filter, 1, 127);
}

BGD_DECLARE(int) gdImageMeanRemoval(gdImagePtr im)
{
    float filter[3][3] = {{-1.0, -1.0, -1.0}, {-1.0, 9.0, -1.0}, {-1.0, -1.0, -1.0}};

    return gdImageConvolution(im, filter, 1, 0);
}

BGD_DECLARE(int) gdImageSmooth(gdImagePtr im, float weight)
{
    float filter[3][3] = {{1.0, 1.0, 1.0}, {1.0, 0.0, 1.0}, {1.0, 1.0, 1.0}};

    filter[1][1] = weight;

    return gdImageConvolution(im, filter, weight + 8, 0);
}

/* Return an array of coefficients for 'radius' and 'sigma' (sigma >=
 * 0 means compute it).  Result length is 2*radius+1. */
static double *gaussian_coeffs(int radius, double sigmaArg)
{
    const double sigma = (sigmaArg <= 0.0) ? (2.0 / 3.0) * radius : sigmaArg;
    const double s = 2.0 * sigma * sigma;
    double *result;
    double sum = 0;
    int x, n, count;

    count = 2 * radius + 1;

    result = gdMalloc(sizeof(double) * count);
    if (!result) {
        return NULL;
    } /* if */

    for (x = -radius; x <= radius; x++) {
        double coeff = exp(-(x * x) / s);

        sum += coeff;
        result[x + radius] = coeff;
    } /* for */

    for (n = 0; n < count; n++) {
        result[n] /= sum;
    } /* for */

    return result;
} /* gaussian_coeffs*/

/*
 * Map a sample coordinate x on a line of length n into a valid index in
 * [0, n-1].  This is the same mirror folding the original reflect()
 * implemented for the one-bounce range (-n < x < 2*n); the triangular
 * fold is simply continued with period 2*n-1 so that coordinates which
 * travel past the opposite edge bounce back the same way instead of
 * reading out of bounds.  For every x in the original supported range
 * the result is exactly the old reflect() value.
 */
static inline int gdGaussianMirror(int n, int x)
{
    int period;
    int t;

    if (n <= 0) {
        return 0;
    }
    if (x >= 0 && x < n) {
        return x;
    }
    period = 2 * n - 1;
    t = x % period;
    if (t < 0) {
        t += period;
    }
    return (t <= n - 1) ? t : period - t;
} /* gdGaussianMirror */

/*
 * The normalized Gaussian coefficients are symmetric around the center,
 * so only the r+1 non-negative halves are kept.  Two fixed-point
 * representations are used:
 *
 *  - Q16 weights with 32-bit channel accumulators for small radii
 *    (the common case, including every image size/radius pair in
 *    practice): the tap-outer loops over pixels are simple elementwise
 *    updates over contiguous rows and vectorize well.  The accumulator
 *    stays well inside int32 for radius <= GD_GAUSS_Q16_MAX_R.
 *  - Q32 weights with 64-bit accumulators for arbitrarily large radii,
 *    where Q16 would quantize the very small tail weights away.
 *
 * Quantization error is far below one output level in both paths; a
 * weighted sum is converted back to a byte with a shift, so no per-pixel
 * division is needed.  q[0] is always the center weight.
 */
#define GD_GAUSS_Q32_BITS 32
#define GD_GAUSS_Q32_SCALE ((double)(1LL << GD_GAUSS_Q32_BITS))
#define GD_GAUSS_Q32_HALF (1LL << (GD_GAUSS_Q32_BITS - 1))

#define GD_GAUSS_Q16_BITS 16
#define GD_GAUSS_Q16_SCALE 65536.0
#define GD_GAUSS_Q16_HALF 32768
#define GD_GAUSS_Q16_MAX_R 64

typedef struct {
    int radius;
    int64_t *q32;  /* r+1 symmetric Q32 weights, always allocated */
    int32_t *q16;  /* r+1 symmetric Q16 weights, only for small radii */
} gdGaussianKernel;

static int gdGaussianKernelBuild(gdGaussianKernel *kernel, int radius, const double *coeffs)
{
    int d;

    kernel->radius = radius;
    kernel->q16 = NULL;
    kernel->q32 = (int64_t *)gdMalloc(sizeof(int64_t) * (size_t)(radius + 1));
    if (!kernel->q32) {
        return 0;
    }

    kernel->q32[0] = (int64_t)(coeffs[radius] * GD_GAUSS_Q32_SCALE + 0.5);
    for (d = 1; d <= radius; d++) {
        kernel->q32[d] = (int64_t)(coeffs[radius + d] * GD_GAUSS_Q32_SCALE + 0.5);
    }

    if (radius <= GD_GAUSS_Q16_MAX_R) {
        kernel->q16 = (int32_t *)gdMalloc(sizeof(int32_t) * (size_t)(radius + 1));
        if (kernel->q16) {
            kernel->q16[0] = (int32_t)(coeffs[radius] * GD_GAUSS_Q16_SCALE + 0.5);
            for (d = 1; d <= radius; d++) {
                kernel->q16[d] = (int32_t)(coeffs[radius + d] * GD_GAUSS_Q16_SCALE + 0.5);
            }
        }
    }

    return kernel->q32[0] > 0;
} /* gdGaussianKernelBuild */

static void gdGaussianKernelFree(gdGaussianKernel *kernel)
{
    if (kernel->q32) {
        gdFree(kernel->q32);
        kernel->q32 = NULL;
    }
    if (kernel->q16) {
        gdFree(kernel->q16);
        kernel->q16 = NULL;
    }
} /* gdGaussianKernelFree */

/* Convert a fixed-point weighted sum to a byte with round-half-up
 * (matching the old uchar_clamp() rounding) and clamp to the channel
 * range (0..255 for RGB, 0..127 for the GD alpha channel). */
static inline unsigned char gdGaussianRoundQ32(int64_t sum, int max_value)
{
    int64_t value = (sum + GD_GAUSS_Q32_HALF) >> GD_GAUSS_Q32_BITS;

    if (value < 0) {
        value = 0;
    } else if (value > max_value) {
        value = max_value;
    }
    return (unsigned char)value;
} /* gdGaussianRoundQ32 */

static inline unsigned char gdGaussianRoundQ16(int32_t sum, int max_value)
{
    int value = (sum + GD_GAUSS_Q16_HALF) >> GD_GAUSS_Q16_BITS;

    if (value < 0) {
        value = 0;
    } else if (value > max_value) {
        value = max_value;
    }
    return (unsigned char)value;
} /* gdGaussianRoundQ16 */

/* Generic Q32 paths, defined below; used as fallbacks if the Q16
 * accumulator buffer cannot be allocated. */
static void gdGaussianBlurHorizontalQ32(gdImagePtr src, gdImagePtr dst,
                                       const gdGaussianKernel *kernel);
static int gdGaussianBlurVerticalQ32(gdImagePtr src, gdImagePtr dst,
                                    const gdGaussianKernel *kernel);

/* Add one symmetric tap pair (weights w for both offsets) to the four
 * channel accumulators at position x.  Used by the scalar edge regions
 * of the Q16 horizontal pass. */
static inline void gdGaussianAddPairQ16(int32_t *GD_RESTRICT ar, int32_t *GD_RESTRICT ag,
                                        int32_t *GD_RESTRICT ab, int32_t *GD_RESTRICT aa, int x,
                                        int32_t w, int pxp, int pxm)
{
    ar[x] += w * (int32_t)(gdTrueColorGetRed(pxp) + gdTrueColorGetRed(pxm));
    ag[x] += w * (int32_t)(gdTrueColorGetGreen(pxp) + gdTrueColorGetGreen(pxm));
    ab[x] += w * (int32_t)(gdTrueColorGetBlue(pxp) + gdTrueColorGetBlue(pxm));
    aa[x] += w * (int32_t)(gdTrueColorGetAlpha(pxp) + gdTrueColorGetAlpha(pxm));
} /* gdGaussianAddPairQ16 */

/*
 * Q16 horizontal pass.  The kernel is walked tap-outer over symmetric
 * pairs and accumulates into per-column channel arrays, so the inner
 * pixel loops are elementwise and contiguous.  For each pair offset d
 * the line splits into three disjoint ranges: the two edge strips where
 * mirror folding is needed (scalar) and the middle where x+d and x-d are
 * both in range (direct contiguous offsets, vectorizable).
 */
GD_GAUSS_HOT
static void gdGaussianBlurHorizontalQ16(gdImagePtr src, gdImagePtr dst,
                                        const gdGaussianKernel *kernel)
{
    const int radius = kernel->radius;
    const int width = src->sx;
    const int height = src->sy;
    const int32_t *q = kernel->q16;
    int32_t *block;
    int32_t *GD_RESTRICT acc_r, *GD_RESTRICT acc_g, *GD_RESTRICT acc_b, *GD_RESTRICT acc_a;
    int y, x, d;

    block = (int32_t *)gdMalloc(sizeof(int32_t) * (size_t)width * 4);
    if (!block) {
        /* Extremely unlikely; the Q32 path needs no per-line buffers. */
        gdGaussianBlurHorizontalQ32(src, dst, kernel);
        return;
    }
    acc_r = block;
    acc_g = block + (size_t)width;
    acc_b = block + (size_t)width * 2;
    acc_a = block + (size_t)width * 3;

    for (y = 0; y < height; y++) {
        const int *GD_RESTRICT src_row = src->tpixels[y];
        int *GD_RESTRICT dst_row = dst->tpixels[y];
        const int32_t q0 = q[0];

        for (x = 0; x < width; x++) {
            int c = src_row[x];
            acc_r[x] = q0 * (int32_t)gdTrueColorGetRed(c);
            acc_g[x] = q0 * (int32_t)gdTrueColorGetGreen(c);
            acc_b[x] = q0 * (int32_t)gdTrueColorGetBlue(c);
            acc_a[x] = q0 * (int32_t)gdTrueColorGetAlpha(c);
        }

        for (d = 1; d <= radius; d++) {
            const int32_t w = q[d];
            int left_end = d < width ? d : width;
            int middle_start = d;
            int middle_end = width - d;
            int right_start = d > width - d ? d : width - d;

            for (x = 0; x < left_end; x++) {
                int pxp = src_row[gdGaussianMirror(width, x + d)];
                int pxm = src_row[gdGaussianMirror(width, x - d)];
                gdGaussianAddPairQ16(acc_r, acc_g, acc_b, acc_a, x, w, pxp, pxm);
            }

            if (middle_end > middle_start) {
                for (x = middle_start; x < middle_end; x++) {
                    int pxp = src_row[x + d];
                    int pxm = src_row[x - d];

                    acc_r[x] += w * (int32_t)(gdTrueColorGetRed(pxp) + gdTrueColorGetRed(pxm));
                    acc_g[x] += w * (int32_t)(gdTrueColorGetGreen(pxp) + gdTrueColorGetGreen(pxm));
                    acc_b[x] += w * (int32_t)(gdTrueColorGetBlue(pxp) + gdTrueColorGetBlue(pxm));
                    acc_a[x] += w * (int32_t)(gdTrueColorGetAlpha(pxp) + gdTrueColorGetAlpha(pxm));
                }
            }

            for (x = right_start; x < width; x++) {
                int pxp = src_row[gdGaussianMirror(width, x + d)];
                int pxm = src_row[gdGaussianMirror(width, x - d)];
                gdGaussianAddPairQ16(acc_r, acc_g, acc_b, acc_a, x, w, pxp, pxm);
            }
        }

        for (x = 0; x < width; x++) {
            dst_row[x] = gdTrueColorAlpha(gdGaussianRoundQ16(acc_r[x], 0xFF),
                                          gdGaussianRoundQ16(acc_g[x], 0xFF),
                                          gdGaussianRoundQ16(acc_b[x], 0xFF),
                                          gdGaussianRoundQ16(acc_a[x], 0x7F));
        }
    }

    gdFree(block);
} /* gdGaussianBlurHorizontalQ16 */

/*
 * Q16 vertical pass.  The image is row-major; for each output row the
 * symmetric tap pairs stream whole contiguous source rows into the
 * channel accumulators, so every inner loop is a contiguous elementwise
 * update (the old column-wise walk strided by the row width and was the
 * dominant cost).
 */
GD_GAUSS_HOT
static int gdGaussianBlurVerticalQ16(gdImagePtr src, gdImagePtr dst,
                                    const gdGaussianKernel *kernel)
{
    const int radius = kernel->radius;
    const int width = src->sx;
    const int height = src->sy;
    const int32_t *q = kernel->q16;
    int32_t *block;
    int32_t *GD_RESTRICT acc_r, *GD_RESTRICT acc_g, *GD_RESTRICT acc_b, *GD_RESTRICT acc_a;
    int y, x, d;

    block = (int32_t *)gdMalloc(sizeof(int32_t) * (size_t)width * 4);
    if (!block) {
        return gdGaussianBlurVerticalQ32(src, dst, kernel);
    }
    acc_r = block;
    acc_g = block + (size_t)width;
    acc_b = block + (size_t)width * 2;
    acc_a = block + (size_t)width * 3;

    for (y = 0; y < height; y++) {
        const int *GD_RESTRICT center_row = src->tpixels[gdGaussianMirror(height, y)];
        int *GD_RESTRICT dst_row = dst->tpixels[y];
        const int32_t q0 = q[0];

        for (x = 0; x < width; x++) {
            int c = center_row[x];
            acc_r[x] = q0 * (int32_t)gdTrueColorGetRed(c);
            acc_g[x] = q0 * (int32_t)gdTrueColorGetGreen(c);
            acc_b[x] = q0 * (int32_t)gdTrueColorGetBlue(c);
            acc_a[x] = q0 * (int32_t)gdTrueColorGetAlpha(c);
        }

        for (d = 1; d <= radius; d++) {
            const int *GD_RESTRICT row_plus = src->tpixels[gdGaussianMirror(height, y + d)];
            const int *GD_RESTRICT row_minus = src->tpixels[gdGaussianMirror(height, y - d)];
            const int32_t w = q[d];

            for (x = 0; x < width; x++) {
                int cp = row_plus[x];
                int cm = row_minus[x];

                acc_r[x] += w * (int32_t)(gdTrueColorGetRed(cp) + gdTrueColorGetRed(cm));
                acc_g[x] += w * (int32_t)(gdTrueColorGetGreen(cp) + gdTrueColorGetGreen(cm));
                acc_b[x] += w * (int32_t)(gdTrueColorGetBlue(cp) + gdTrueColorGetBlue(cm));
                acc_a[x] += w * (int32_t)(gdTrueColorGetAlpha(cp) + gdTrueColorGetAlpha(cm));
            }
        }

        for (x = 0; x < width; x++) {
            dst_row[x] = gdTrueColorAlpha(gdGaussianRoundQ16(acc_r[x], 0xFF),
                                          gdGaussianRoundQ16(acc_g[x], 0xFF),
                                          gdGaussianRoundQ16(acc_b[x], 0xFF),
                                          gdGaussianRoundQ16(acc_a[x], 0x7F));
        }
    }

    gdFree(block);
    return 1;
} /* gdGaussianBlurVerticalQ16 */

/* Q32 generic horizontal pass for radii beyond the Q16 range: one output
 * pixel at a time with paired taps and 64-bit accumulators. */
GD_GAUSS_HOT
static void gdGaussianBlurHorizontalQ32(gdImagePtr src, gdImagePtr dst,
                                       const gdGaussianKernel *kernel)
{
    const int radius = kernel->radius;
    const int width = src->sx;
    const int height = src->sy;
    const int64_t *q = kernel->q32;
    int y, x, d;

    for (y = 0; y < height; y++) {
        const int *GD_RESTRICT src_row = src->tpixels[y];
        int *GD_RESTRICT dst_row = dst->tpixels[y];

        for (x = 0; x < width; x++) {
            int center = src_row[gdGaussianMirror(width, x)];
            int64_t sr = q[0] * (int64_t)gdTrueColorGetRed(center);
            int64_t sg = q[0] * (int64_t)gdTrueColorGetGreen(center);
            int64_t sb = q[0] * (int64_t)gdTrueColorGetBlue(center);
            int64_t sa = q[0] * (int64_t)gdTrueColorGetAlpha(center);

            for (d = 1; d <= radius; d++) {
                int pxp = src_row[gdGaussianMirror(width, x + d)];
                int pxm = src_row[gdGaussianMirror(width, x - d)];
                int64_t w = q[d];

                sr += w * (int64_t)(gdTrueColorGetRed(pxp) + gdTrueColorGetRed(pxm));
                sg += w * (int64_t)(gdTrueColorGetGreen(pxp) + gdTrueColorGetGreen(pxm));
                sb += w * (int64_t)(gdTrueColorGetBlue(pxp) + gdTrueColorGetBlue(pxm));
                sa += w * (int64_t)(gdTrueColorGetAlpha(pxp) + gdTrueColorGetAlpha(pxm));
            }

            dst_row[x] = gdTrueColorAlpha(gdGaussianRoundQ32(sr, 0xFF),
                                         gdGaussianRoundQ32(sg, 0xFF),
                                         gdGaussianRoundQ32(sb, 0xFF),
                                         gdGaussianRoundQ32(sa, 0x7F));
        }
    }
} /* gdGaussianBlurHorizontalQ32 */

/* Q32 generic vertical pass with contiguous row streaming. */
GD_GAUSS_HOT
static int gdGaussianBlurVerticalQ32(gdImagePtr src, gdImagePtr dst,
                                    const gdGaussianKernel *kernel)
{
    const int radius = kernel->radius;
    const int width = src->sx;
    const int height = src->sy;
    const int64_t *q = kernel->q32;
    int64_t *accumulators;
    int64_t *acc_r, *acc_g, *acc_b, *acc_a;
    int y, x, d;

    accumulators = (int64_t *)gdMalloc(sizeof(int64_t) * (size_t)width * 4);
    if (!accumulators) {
        return 0;
    }
    acc_r = accumulators;
    acc_g = accumulators + (size_t)width;
    acc_b = accumulators + (size_t)width * 2;
    acc_a = accumulators + (size_t)width * 3;

    for (y = 0; y < height; y++) {
        const int *GD_RESTRICT center_row = src->tpixels[gdGaussianMirror(height, y)];
        int *GD_RESTRICT dst_row = dst->tpixels[y];
        int64_t w0 = q[0];

        for (x = 0; x < width; x++) {
            int c = center_row[x];
            acc_r[x] = w0 * (int64_t)gdTrueColorGetRed(c);
            acc_g[x] = w0 * (int64_t)gdTrueColorGetGreen(c);
            acc_b[x] = w0 * (int64_t)gdTrueColorGetBlue(c);
            acc_a[x] = w0 * (int64_t)gdTrueColorGetAlpha(c);
        }

        for (d = 1; d <= radius; d++) {
            const int *GD_RESTRICT row_plus = src->tpixels[gdGaussianMirror(height, y + d)];
            const int *GD_RESTRICT row_minus = src->tpixels[gdGaussianMirror(height, y - d)];
            int64_t w = q[d];

            for (x = 0; x < width; x++) {
                int cp = row_plus[x];
                int cm = row_minus[x];

                acc_r[x] += w * (int64_t)(gdTrueColorGetRed(cp) + gdTrueColorGetRed(cm));
                acc_g[x] += w * (int64_t)(gdTrueColorGetGreen(cp) + gdTrueColorGetGreen(cm));
                acc_b[x] += w * (int64_t)(gdTrueColorGetBlue(cp) + gdTrueColorGetBlue(cm));
                acc_a[x] += w * (int64_t)(gdTrueColorGetAlpha(cp) + gdTrueColorGetAlpha(cm));
            }
        }

        for (x = 0; x < width; x++) {
            dst_row[x] = gdTrueColorAlpha(gdGaussianRoundQ32(acc_r[x], 0xFF),
                                          gdGaussianRoundQ32(acc_g[x], 0xFF),
                                          gdGaussianRoundQ32(acc_b[x], 0xFF),
                                          gdGaussianRoundQ32(acc_a[x], 0x7F));
        }
    }

    gdFree(accumulators);
    return 1;
} /* gdGaussianBlurVerticalQ32 */

static void gdGaussianBlurHorizontal(gdImagePtr src, gdImagePtr dst,
                                     const gdGaussianKernel *kernel)
{
    if (kernel->q16) {
        gdGaussianBlurHorizontalQ16(src, dst, kernel);
    } else {
        gdGaussianBlurHorizontalQ32(src, dst, kernel);
    }
} /* gdGaussianBlurHorizontal */

static int gdGaussianBlurVertical(gdImagePtr src, gdImagePtr dst,
                                 const gdGaussianKernel *kernel)
{
    if (kernel->q16) {
        return gdGaussianBlurVerticalQ16(src, dst, kernel);
    }
    return gdGaussianBlurVerticalQ32(src, dst, kernel);
} /* gdGaussianBlurVertical */

/* TODO: Look into turning this into a generic separable filter
 * function with Gaussian Blur being one special case.  (At the
 * moment, I can't find any other useful separable filter so for not,
 * it's just blur.) */
BGD_DECLARE(gdImagePtr)
gdImageCopyGaussianBlurred(gdImagePtr src, int radius, double sigma)
{
    gdImagePtr tmp = NULL, result = NULL, expanded = NULL;
    double *coeffs = NULL;
    gdGaussianKernel kernel;
    int ok = 1;

    kernel.q32 = NULL;
    kernel.q16 = NULL;

    if (src == NULL || radius < 1) {
        return NULL;
    } /* if */

    /* Compute the coefficients. */
    coeffs = gaussian_coeffs(radius, sigma);
    if (!coeffs) {
        return NULL;
    } /* if */

    /* Palette images are expanded into packed truecolor here instead of
     * through gdImagePaletteToTrueColor(): every palette entry -- including
     * the index registered as transparent -- contributes the RGB and alpha
     * stored in the palette.  The caller's image is only read, never
     * modified. */
    if (!src->trueColor) {
        int x, y;

        expanded = gdImageCreateTrueColor(src->sx, src->sy);
        if (!expanded) {
            gdFree(coeffs);
            return NULL;
        }

        for (y = 0; y < src->sy; y++) {
            for (x = 0; x < src->sx; x++) {
                int index = gdImageGetPixel(src, x, y);

                expanded->tpixels[y][x] = gdTrueColorAlpha(gdImageRed(src, index),
                                                           gdImageGreen(src, index),
                                                           gdImageBlue(src, index),
                                                           gdImageAlpha(src, index));
            }
        }
        src = expanded;
    } /* if */

    if (!gdGaussianKernelBuild(&kernel, radius, coeffs)) {
        ok = 0;
    }

    /* Apply the filter horizontally. */
    if (ok) {
        tmp = gdImageCreateTrueColor(src->sx, src->sy);
        if (!tmp) {
            ok = 0;
        } else {
            gdGaussianBlurHorizontal(src, tmp, &kernel);
        }
    }

    /* Apply the filter vertically. */
    if (ok) {
        result = gdImageCreateTrueColor(src->sx, src->sy);
        if (!result || !gdGaussianBlurVertical(tmp, result, &kernel)) {
            ok = 0;
        }
    }

    gdImageDestroy(tmp);
    if (expanded) {
        gdImageDestroy(expanded);
    }
    gdGaussianKernelFree(&kernel);
    gdFree(coeffs);

    if (!ok) {
        if (result) {
            gdImageDestroy(result);
        }
        return NULL;
    }

    return result;
} /* gdImageCopyGaussianBlurred*/

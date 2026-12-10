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
#include <string.h>
#include <stdlib.h>
#include <time.h>

#undef NDEBUG
/* Comment out this line to enable asserts.
 * TODO: This logic really belongs in cmake and configure.
 */
#define NDEBUG 1
#include <assert.h>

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
 * 0 means compute it).  Result length is 2*radius+1; the array is
 * symmetric around the center tap. */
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

/* Mirrors a coordinate that may lie outside [0, len-1] back into range.
 * The image edges act as mirrors.  One reflection uses the mapping the
 * original implementation had:
 *
 *   x < 0     -> -x
 *   x >= len  -> 2*len - 1 - x
 *
 * Applying that mapping repeatedly reduces to a closed form with period
 * 2*len - 1:
 *
 *   m = x mod (2*len - 1)
 *   m < len ? m : 2*len - 1 - m
 *
 * This extends the mirroring to coordinates any distance outside the
 * image, so a radius larger than the image keeps sampling edge pixels
 * with the full kernel instead of running out of bounds.
 */
static int gaussian_blur_reflect(int len, int64_t x)
{
    const int64_t period = 2 * (int64_t)len - 1;
    int64_t m = x % period;

    if (m < 0) {
        m += period;
    }
    return (int)(m < len ? m : period - m);
} /* gaussian_blur_reflect*/

/* Fixed-point kernel used by the fast path.
 *
 * The coefficients are scaled by 1 << GD_BLUR_SHIFT and renormalized so
 * they sum to exactly that value.  Since every sample is at most 255,
 * the accumulator can never exceed 255 * 2^22 < 2^31, so int32 sums are
 * overflow-free for any kernel width.
 *
 * The remaining error is the coefficient quantization: each tap is off
 * by at most 0.5 / 2^SHIFT, and a symmetric pass adds two samples per
 * tap, so the total is bounded by (radius + 1) * 510 * 0.5 / 2^SHIFT.
 * At 22 fractional bits that stays below 0.25 for radius <= 4096, which
 * keeps the final result within one unit of an exact evaluation.  Larger
 * radii take a double-precision path. */
#define GD_BLUR_SHIFT 22
#define GD_BLUR_ONE ((int32_t)1 << GD_BLUR_SHIFT)
#define GD_BLUR_FIXED_MAX_RADIUS 4096

/* Convert the double coefficients to the fixed-point kernel. */
static int32_t *gaussian_blur_fixed_coeffs(const double *coeffs, int taps)
{
    int32_t *fixed;
    int64_t sum = 0;
    int i;

    fixed = (int32_t *)gdMalloc(sizeof(int32_t) * (size_t)taps);
    if (!fixed) {
        return NULL;
    } /* if */

    for (i = 0; i < taps; i++) {
        fixed[i] = (int32_t)(coeffs[i] * (double)GD_BLUR_ONE + 0.5);
        sum += fixed[i];
    } /* for */

    /* Force the sum to exactly 1.0; the center tap absorbs the rounding
     * difference. */
    fixed[taps / 2] += (int32_t)(GD_BLUR_ONE - sum);

    return fixed;
} /* gaussian_blur_fixed_coeffs*/

/* Apply a separable Gaussian blur in a single fused pass.
 *
 * Source rows are horizontally blurred one at a time as they enter the
 * vertical kernel's window and kept in a ring buffer of 2*radius+1
 * rows, so each source row is processed exactly once and the horizontal
 * result never has to be written to a full-size intermediate image.
 *
 * Each pass is evaluated with the symmetric kernel:
 *
 *   out = c[0]*center + sum(j=1..radius) c[j] * (in[-j] + in[+j])
 *
 * The intermediate is quantized to bytes, exactly like the truecolor
 * intermediate image the old implementation used.  The convolution
 * itself runs in fixed point; the accumulated rounding is far below half
 * a unit, so the result can differ from the old double-precision
 * implementation by at most one unit per channel.
 */
typedef struct {
    int32_t *coeffs; /* fixed-point kernel, 2*radius+1 entries */
    int radius;
    int taps;
    int width;
    int height;
    size_t tablelen; /* width + 2*radius */
    size_t ringplane;
    int nslots;      /* ring rows actually needed (<= taps) */
    int *indices;      /* mirrored x coordinate, len tablelen */
    int *rowindex;     /* mirrored y coordinate, len taps cached per row */
    unsigned char *ext;  /* tablelen pixels, four planes */
    unsigned char *ring; /* taps rows, four planes */
    int32_t *acc;        /* width accumulators, four planes */
} gdBlurWork;

static void gd_blur_work_free(gdBlurWork *w)
{
    gdFree(w->coeffs);
    gdFree(w->indices);
    gdFree(w->rowindex);
    gdFree(w->ext);
    gdFree(w->ring);
    gdFree(w->acc);
} /* gd_blur_work_free*/

static int gd_blur_work_init(gdBlurWork *w, gdImagePtr src, const double *coeffs, int radius)
{
    int x;

    memset(w, 0, sizeof(*w));
    /* 2*radius+1 has to be representable before anything is allocated. */
    if (radius > (INT_MAX - 1) / 2) {
        return 0;
    } /* if */
    w->radius = radius;
    w->taps = 2 * radius + 1;
    w->width = src->sx;
    w->height = src->sy;
    w->tablelen = (size_t)src->sx + 2 * (size_t)radius;
    /* The vertical window never spans more distinct source rows than the
     * image has, so there is no need to keep more than that many ring
     * slots.  This bounds the ring buffer for oversized radii. */
    w->nslots = (w->taps < src->sy) ? w->taps : src->sy;
    w->ringplane = (size_t)w->nslots * (size_t)w->width;

    if (w->width <= 0 || w->height <= 0) {
        return 0;
    } /* if */

    w->coeffs = gaussian_blur_fixed_coeffs(coeffs, w->taps);
    w->indices = (int *)gdMalloc(sizeof(int) * w->tablelen);
    w->rowindex = (int *)gdMalloc(sizeof(int) * (size_t)w->taps);
    w->ext = (unsigned char *)gdMalloc(w->tablelen * 4);
    w->ring = (unsigned char *)gdMalloc(w->ringplane * 4);
    w->acc = (int32_t *)gdMalloc(sizeof(int32_t) * (size_t)w->width * 4);

    if (!w->coeffs || !w->indices || !w->rowindex || !w->ext || !w->ring || !w->acc) {
        gd_blur_work_free(w);
        return 0;
    } /* if */

    for (x = 0; x < (int)w->tablelen; x++) {
        w->indices[x] = gaussian_blur_reflect(w->width, (int64_t)x - radius);
    } /* for */
    return 1;
} /* gd_blur_work_init*/

/* Blur one source row horizontally into a ring slot. */
static void gd_blur_horizontal_row(gdBlurWork *w, const int *row, unsigned char *slot)
{
    const int width = w->width;
    const int radius = w->radius;
    const size_t tablelen = w->tablelen;
    const int32_t *coeffs = w->coeffs;
    unsigned char *ext = w->ext;
    int c, x, k, i;

    /* Unpack the row into the center of each plane. */
    for (x = 0; x < width; x++) {
        const int px = row[x];

        ext[x + radius] = (unsigned char)gdTrueColorGetRed(px);
        ext[tablelen + x + radius] = (unsigned char)gdTrueColorGetGreen(px);
        ext[2 * tablelen + x + radius] = (unsigned char)gdTrueColorGetBlue(px);
        ext[3 * tablelen + x + radius] = (unsigned char)gdTrueColorGetAlpha(px);
    } /* for */

    /* Fill the mirrored margins.  Every index maps into the center, so
     * this works even when the radius is larger than the row. */
    for (c = 0; c < 4; c++) {
        unsigned char *e = ext + (size_t)c * tablelen;

        for (i = 0; i < radius; i++) {
            e[i] = e[radius + w->indices[i]];
            e[radius + width + i] = e[radius + w->indices[radius + width + i]];
        } /* for */
    } /* for */

    /* Convolve with the symmetric kernel, one tap at a time across the
     * whole row (this vectorizes), then round back to bytes.  The alpha
     * channel is clamped to 127, all others to 255. */
    for (c = 0; c < 4; c++) {
        const unsigned char *e = ext + (size_t)c * tablelen;
        int32_t *a = w->acc + (size_t)c * width;
        const int32_t ccenter = coeffs[radius];
        unsigned char *out = slot + (size_t)c * w->ringplane;
        const int maxval = (c == 3) ? 0x7F : 0xFF;

        for (x = 0; x < width; x++) {
            a[x] = ccenter * (int32_t)e[x + radius];
        } /* for */

        for (k = 1; k <= radius; k++) {
            const int32_t ck = coeffs[radius - k];
            const unsigned char *left = e + radius - k;
            const unsigned char *right = e + radius + k;

            for (x = 0; x < width; x++) {
                a[x] += ck * (int32_t)(left[x] + right[x]);
            } /* for */
        } /* for */

        /* Round (add half) and clamp.  Values are non-negative. */
        for (x = 0; x < width; x++) {
            int v = (int)((a[x] + (GD_BLUR_ONE / 2)) >> GD_BLUR_SHIFT);

            if (v > maxval) {
                v = maxval;
            }
            out[x] = (unsigned char)v;
        } /* for */
    } /* for */
} /* gd_blur_horizontal_row*/

/* Vertically blur one column-run into the destination row. */
static void gd_blur_vertical_row(gdBlurWork *w, int y, int *dest)
{
    const int width = w->width;
    const int radius = w->radius;
    const int taps = w->taps;
    const int32_t *coeffs = w->coeffs;
    int c, x, j;

    /* Cache the mirrored source row for every tap position. */
    for (j = 0; j < taps; j++) {
        w->rowindex[j] = gaussian_blur_reflect(w->height, (int64_t)y + j - radius);
    } /* for */

    for (c = 0; c < 4; c++) {
        const unsigned char *plane = w->ring + (size_t)c * w->ringplane;
        int32_t *a = w->acc + (size_t)c * width;
        const int32_t ccenter = coeffs[radius];
        const unsigned char *center =
            plane + (size_t)(w->rowindex[radius] % w->nslots) * (size_t)width;

        for (x = 0; x < width; x++) {
            a[x] = ccenter * (int32_t)center[x];
        } /* for */

        for (j = 1; j <= radius; j++) {
            const int32_t cj = coeffs[radius - j];
            const unsigned char *p1 =
                plane + (size_t)(w->rowindex[radius - j] % w->nslots) * (size_t)width;
            const unsigned char *p2 =
                plane + (size_t)(w->rowindex[radius + j] % w->nslots) * (size_t)width;

            for (x = 0; x < width; x++) {
                a[x] += cj * (int32_t)(p1[x] + p2[x]);
            } /* for */
        } /* for */
    } /* for */

    for (x = 0; x < width; x++) {
        int r = (int)((w->acc[x] + (GD_BLUR_ONE / 2)) >> GD_BLUR_SHIFT);
        int g = (int)((w->acc[(size_t)width + x] + (GD_BLUR_ONE / 2)) >> GD_BLUR_SHIFT);
        int b = (int)((w->acc[2 * (size_t)width + x] + (GD_BLUR_ONE / 2)) >> GD_BLUR_SHIFT);
        int a = (int)((w->acc[3 * (size_t)width + x] + (GD_BLUR_ONE / 2)) >> GD_BLUR_SHIFT);

        if (r > 0xFF) r = 0xFF;
        if (g > 0xFF) g = 0xFF;
        if (b > 0xFF) b = 0xFF;
        if (a > 0x7F) a = 0x7F;
        dest[x] = gdTrueColorAlpha(r, g, b, a);
    } /* for */
} /* gd_blur_vertical_row*/

/* Slow, double-precision fallback.  Only used when the radius is so
 * large that rounding the kernel to fixed point could move a result by
 * more than one unit.  It keeps the same fused structure, mirroring and
 * byte-quantized intermediate, but accumulates in double. */
static void gd_blur_horizontal_row_double(const int *row, int width, int radius, int tablelen,
                                          const int *indices, const double *coeffs,
                                          unsigned char *ext, unsigned char *dst,
                                          size_t dst_stride)
{
    const int maxval[4] = {0xFF, 0xFF, 0xFF, 0x7F};
    int c, x, k, i;

    for (x = 0; x < width; x++) {
        const int px = row[x];

        ext[x + radius] = (unsigned char)gdTrueColorGetRed(px);
        ext[tablelen + x + radius] = (unsigned char)gdTrueColorGetGreen(px);
        ext[2 * tablelen + x + radius] = (unsigned char)gdTrueColorGetBlue(px);
        ext[3 * tablelen + x + radius] = (unsigned char)gdTrueColorGetAlpha(px);
    } /* for */

    for (c = 0; c < 4; c++) {
        unsigned char *e = ext + (size_t)c * tablelen;

        for (i = 0; i < radius; i++) {
            e[i] = e[radius + indices[i]];
            e[radius + width + i] = e[radius + indices[radius + width + i]];
        } /* for */
    } /* for */

    for (c = 0; c < 4; c++) {
        const unsigned char *e = ext + (size_t)c * tablelen;
        unsigned char *out = dst + (size_t)c * dst_stride;
        const unsigned char max = (unsigned char)maxval[c];

        for (x = 0; x < width; x++) {
            const unsigned char *p = e + x;
            double a = coeffs[radius] * (double)p[radius];

            for (k = 1; k <= radius; k++) {
                a += coeffs[radius - k] * (double)(p[radius - k] + p[radius + k]);
            } /* for */
            out[x] = uchar_clamp(a, max);
        } /* for */
    } /* for */
} /* gd_blur_horizontal_row_double*/

static int gaussian_blur_fused_double(gdImagePtr src, gdImagePtr dst, const double *coeffs,
                                      int radius)
{
    const int width = src->sx;
    const int height = src->sy;
    const int taps = 2 * radius + 1;
    const size_t tablelen = (size_t)width + 2 * (size_t)radius;
    const int nslots = (taps < height) ? taps : height;
    const size_t ringplane = (size_t)nslots * (size_t)width;
    int *indices, *rowindex;
    unsigned char *ext, *ring;
    int x, y, j, loaded = -1, c;

    indices = (int *)gdMalloc(sizeof(int) * tablelen);
    rowindex = (int *)gdMalloc(sizeof(int) * (size_t)taps);
    ext = (unsigned char *)gdMalloc(tablelen * 4);
    ring = (unsigned char *)gdMalloc(ringplane * 4);
    if (!indices || !rowindex || !ext || !ring) {
        gdFree(indices);
        gdFree(rowindex);
        gdFree(ext);
        gdFree(ring);
        return 0;
    } /* if */

    for (x = 0; x < (int)tablelen; x++) {
        indices[x] = gaussian_blur_reflect(width, (int64_t)x - radius);
    } /* for */

    for (y = 0; y < height; y++) {
        const int hi = (y + radius < height) ? y + radius : height - 1;
        int *dest = dst->tpixels[y];

        while (loaded < hi) {
            loaded++;
            gd_blur_horizontal_row_double(src->tpixels[loaded], width, radius, (int)tablelen,
                                          indices, coeffs, ext,
                                          ring + (size_t)(loaded % nslots) * (size_t)width,
                                          ringplane);
        } /* while */

        for (j = 0; j < taps; j++) {
            rowindex[j] = gaussian_blur_reflect(height, (int64_t)y + j - radius);
        } /* for */

        for (x = 0; x < width; x++) {
            double r = 0, g = 0, b = 0, a = 0;

            for (j = 0; j < taps; j++) {
                const int srow = rowindex[j];
                const size_t off = (size_t)(srow % nslots) * (size_t)width + x;
                const double cj = coeffs[j];

                for (c = 0; c < 4; c++) {
                    const double v = (double)ring[(size_t)c * ringplane + off];

                    if (c == 0) r += cj * v;
                    else if (c == 1) g += cj * v;
                    else if (c == 2) b += cj * v;
                    else a += cj * v;
                } /* for */
            } /* for */

            dest[x] = gdTrueColorAlpha(uchar_clamp(r, 0xFF), uchar_clamp(g, 0xFF),
                                       uchar_clamp(b, 0xFF), uchar_clamp(a, 0x7F));
        } /* for */
    } /* for */

    gdFree(indices);
    gdFree(rowindex);
    gdFree(ext);
    gdFree(ring);
    return 1;
} /* gaussian_blur_fused_double*/

static int gaussian_blur_fused(gdImagePtr src, gdImagePtr dst, const double *coeffs, int radius)
{
    gdBlurWork work;
    int y, loaded = -1;

    /* Nothing to convolve; the caller still gets a valid (blank) image,
     * as it did before. */
    if (src->sx <= 0 || src->sy <= 0) {
        return 1;
    } /* if */

    if (radius > GD_BLUR_FIXED_MAX_RADIUS) {
        return gaussian_blur_fused_double(src, dst, coeffs, radius);
    } /* if */

    if (!gd_blur_work_init(&work, src, coeffs, radius)) {
        return 0;
    } /* if */

    for (y = 0; y < work.height; y++) {
        const int hi = (y + radius < work.height) ? y + radius : work.height - 1;

        while (loaded < hi) {
            loaded++;
            gd_blur_horizontal_row(
                &work, src->tpixels[loaded],
                work.ring + (size_t)(loaded % work.nslots) * (size_t)work.width);
        } /* while */

        gd_blur_vertical_row(&work, y, dst->tpixels[y]);
    } /* for */

    gd_blur_work_free(&work);
    return 1;
} /* gaussian_blur_fused*/

/* TODO: Look into turning this into a generic separable filter
 * function with Gaussian Blur being one special case.  (At the
 * moment, I can't find any other useful separable filter so for not,
 * it's just blur.) */
BGD_DECLARE(gdImagePtr)
gdImageCopyGaussianBlurred(gdImagePtr src, int radius, double sigma)
{
    gdImagePtr result = NULL;
    double *coeffs = NULL;
    int freeSrc = 0;

    if (radius < 1) {
        return NULL;
    } /* if */

    /* Compute the coefficients. */
    coeffs = gaussian_coeffs(radius, sigma);
    if (!coeffs) {
        return NULL;
    } /* if */

    /* If the image is not truecolor, we first make a truecolor
     * scratch copy. */
    if (!src->trueColor) {
        int tcstat;

        src = gdImageClone(src);
        if (!src) {
            gdFree(coeffs);
            return NULL;
        }

        tcstat = gdImagePaletteToTrueColor(src);
        if (!tcstat) {
            gdImageDestroy(src);
            gdFree(coeffs);
            return NULL;
        } /* if */

        freeSrc = 1;
    } /* if */

    result = gdImageCreateTrueColor(src->sx, src->sy);
    if (result && !gaussian_blur_fused(src, result, coeffs, radius)) {
        gdImageDestroy(result);
        result = NULL;
    }

    gdFree(coeffs);

    if (freeSrc)
        gdImageDestroy(src);

    return result;
} /* gdImageCopyGaussianBlurred*/

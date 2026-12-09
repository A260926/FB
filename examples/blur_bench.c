/*
 * Timing and checksum driver for gdImageCopyGaussianBlurred().
 *
 * Usage: blur_bench [repeat]
 *
 * Every case prints the CPU time per call (median over the repeats) and a
 * checksum of the blurred pixels so that runs can be compared.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gd.h"

typedef struct {
	const char *name;
	int w;
	int h;
	int radius;
	double sigma;
	int palette;
} BlurCase;

static const BlurCase cases[] = {
	{"photo-1600x1067-r3", 1600, 1067, 3, 0.0, 0},
	{"photo-3000x2000-r8", 3000, 2000, 8, 0.0, 0},
	{"portrait-1800x2700-r12", 1800, 2700, 12, 4.5, 0},
	{"banner-2400x1200-r6-palette", 2400, 1200, 6, 0.0, 1},
	{"avatar-96x96-r20", 96, 96, 20, 0.0, 0},
	{"icon-32x24-r40", 32, 24, 40, 0.0, 0},
	{"strip-1x48-r5", 1, 48, 5, 0.0, 0},
};

static double cpu_ms(void)
{
	return (double)clock() * 1000.0 / (double)CLOCKS_PER_SEC;
}

static int compare_double(const void *a, const void *b)
{
	const double da = *(const double *)a;
	const double db = *(const double *)b;

	return (da > db) - (da < db);
}

static void fill_truecolor(gdImagePtr im)
{
	int x, y;

	for (y = 0; y < gdImageSY(im); y++) {
		for (x = 0; x < gdImageSX(im); x++) {
			const int r = (x * 13 + y * 3 + ((x * y) & 63)) & 255;
			const int g = (x * 5 + y * 11 + ((x + y) & 31)) & 255;
			const int b = (x * 7 + y * 17 + ((x ^ y) & 127)) & 255;
			const int a = ((x / 37 + y / 29) & 3) == 0 ? (x + y) % 128 : 0;

			im->tpixels[y][x] = gdTrueColorAlpha(r, g, b, a);
		}
	}
}

static gdImagePtr make_palette(int w, int h)
{
	gdImagePtr im = gdImageCreate(w, h);
	int colors[64];
	int i, x, y;

	if (!im) {
		return NULL;
	}
	for (i = 0; i < 64; i++) {
		colors[i] = gdImageColorAllocateAlpha(im, (i * 37) & 255, (i * 91) & 255,
		                                      (i * 53) & 255, (i % 5) * 20);
	}
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			gdImageSetPixel(im, x, y, colors[((x / 23) + (y / 17) * 3 + ((x * y) & 7)) & 63]);
		}
	}
	return im;
}

static unsigned long checksum(gdImagePtr im)
{
	unsigned long sum = 1469598103UL;
	int x, y;

	for (y = 0; y < gdImageSY(im); y++) {
		for (x = 0; x < gdImageSX(im); x++) {
			sum = (sum ^ (unsigned long)(unsigned int)im->tpixels[y][x]) * 16777619UL;
			sum &= 0xffffffffUL;
		}
	}
	return sum;
}

int main(int argc, char **argv)
{
	const int repeat = argc > 1 ? atoi(argv[1]) : 3;
	size_t c;

	if (repeat < 1) {
		fprintf(stderr, "repeat must be >= 1\n");
		return 2;
	}

	printf("%-30s %10s %10s\n", "case", "cpu_ms", "checksum");
	for (c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
		const BlurCase *bc = &cases[c];
		gdImagePtr src;
		double *times = malloc(sizeof(double) * (size_t)repeat);
		unsigned long sum = 0;
		int i;

		if (bc->palette) {
			src = make_palette(bc->w, bc->h);
		} else {
			src = gdImageCreateTrueColor(bc->w, bc->h);
			if (src) {
				fill_truecolor(src);
			}
		}
		if (!src || !times) {
			fprintf(stderr, "%s: allocation failed\n", bc->name);
			return 1;
		}

		for (i = 0; i < repeat; i++) {
			gdImagePtr out;
			const double t0 = cpu_ms();

			out = gdImageCopyGaussianBlurred(src, bc->radius, bc->sigma);
			times[i] = cpu_ms() - t0;
			if (!out) {
				fprintf(stderr, "%s: blur returned NULL\n", bc->name);
				return 1;
			}
			sum = checksum(out);
			gdImageDestroy(out);
		}
		qsort(times, (size_t)repeat, sizeof(double), compare_double);
		printf("%-30s %10.1f %10lx\n", bc->name, times[repeat / 2], sum);
		fflush(stdout);

		free(times);
		gdImageDestroy(src);
	}
	return 0;
}

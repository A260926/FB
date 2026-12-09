// SPDX-License-Identifier: BSD-3-Clause
// Fits AR models to the same series under a few unit conversions and prints
// what comes out, then times a long series.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "../header/ctsa.h"

static double *load(const char *path, int *n) {
	FILE *f = fopen(path, "r");
	int cap = 256, k = 0;
	double v, *x;
	if (!f) {
		printf("Cannot open %s\n", path);
		exit(100);
	}
	x = (double*)malloc(sizeof(double) * cap);
	while (fscanf(f, "%lf", &v) == 1) {
		if (k == cap) {
			cap *= 2;
			x = (double*)realloc(x, sizeof(double) * cap);
		}
		x[k++] = v;
	}
	fclose(f);
	*n = k;
	return x;
}

static void fit(const char *label, double *x, int N, int method) {
	int i;
	double xp[3], am[3];
	ar_object obj = ar_init(method, N);
	ar_exec(obj, x);
	ar_predict(obj, x, 3, xp, am);
	printf("%-26s %-6s p=%-3d retval=%d var=%-12.6g phi=", label, method == 0 ? "YW" : "Burg",
		obj->p, obj->retval, obj->var);
	for (i = 0; i < obj->p && i < 4; ++i) {
		printf("%s%.4f", i ? "," : "", obj->phi[i]);
	}
	if (obj->p > 4) {
		printf(",...");
	}
	printf("  pred=%.6g %.6g %.6g\n", xp[0], xp[1], xp[2]);
	ar_free(obj);
}

static double gauss(unsigned long long *s) {
	double u1, u2;
	*s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
	u1 = ((*s >> 11) + 0.5) / 9007199254740992.0;
	*s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
	u2 = ((*s >> 11) + 0.5) / 9007199254740992.0;
	return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

int main(int argc, char **argv) {
	const char *dir = argc > 1 ? argv[1] : "../data";
	char path[1024];
	int i, N, m, L;
	double *x, *y, *par;
	clock_t t0;
	unsigned long long s = 12345;
	struct { const char *name; double a, b; } tr[] = {
		{ "as stored", 1.0, 0.0 },
		{ "x 0.001", 0.001, 0.0 },
		{ "x 1000", 1000.0, 0.0 },
		{ "+ 273.15", 1.0, 273.15 },
	};

	snprintf(path, sizeof(path), "%s/lynx.txt", dir);
	x = load(path, &N);
	y = (double*)malloc(sizeof(double) * N);
	printf("== lynx (N=%d)\n", N);
	for (m = 0; m < 2; ++m) {
		for (i = 0; i < 4; ++i) {
			char label[64];
			int k;
			for (k = 0; k < N; ++k) {
				y[k] = tr[i].a * x[k] + tr[i].b;
			}
			snprintf(label, sizeof(label), "lynx %s", tr[i].name);
			fit(label, y, N, m);
		}
	}
	free(x);
	free(y);

	N = 500;
	x = (double*)malloc(sizeof(double) * N);
	for (i = 0; i < N; ++i) {
		x[i] = 42.0;
	}
	printf("== constant series (N=%d)\n", N);
	fit("constant 42", x, N, 0);
	fit("constant 42", x, N, 1);
	free(x);

	N = 200000;
	L = 100;
	x = (double*)malloc(sizeof(double) * N);
	par = (double*)malloc(sizeof(double) * L);
	{
		double a = 0.0, b = 0.0, c = 0.0, e;
		for (i = -500; i < N; ++i) {
			e = 0.6 * a - 0.25 * b + 0.15 * c + gauss(&s);
			c = b; b = a; a = e;
			if (i >= 0) {
				x[i] = 20.0 + 0.5 * e;
			}
		}
	}
	printf("== long series (N=%d)\n", N);
	for (m = 0; m < 2; ++m) {
		t0 = clock();
		fit("long", x, N, m);
		printf("   fit cpu %.2f s\n", (double)(clock() - t0) / CLOCKS_PER_SEC);
	}
	for (m = 0; m < 2; ++m) {
		t0 = clock();
		pacf_opt(x, N, m, par, L);
		printf("pacf %-4s lags 1..3: %.4f %.4f %.4f   cpu %.2f s\n", m == 0 ? "YW" : "Burg",
			par[0], par[1], par[2], (double)(clock() - t0) / CLOCKS_PER_SEC);
	}
	free(x);
	free(par);
	return 0;
}

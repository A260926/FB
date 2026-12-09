/* SPDX-License-Identifier: BSD-3-Clause
 *
 * arverify.c - verification of the AR estimator requirements:
 *   1. invariance of order/coefficients under positive scaling and shifts
 *   2. accuracy on long synthetic AR series (including seasonal lags),
 *      stationarity of every fitted model
 *   3. PACF accuracy versus an extended-precision reference
 *   4. input-error handling (constant / NaN / Inf / too short)
 *   5. runtime of order selection, fit and PACF on 200k-point series
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include "../header/ctsa.h"

static int failures = 0;
static int checks = 0;

static void check(int ok, const char *msg) {
	++checks;
	if (!ok) {
		++failures;
		printf("FAIL: %s\n", msg);
	}
}

static int all_finite(const double *x, int n) {
	int i;
	for (i = 0; i < n; ++i) {
		if (!isfinite(x[i])) {
			return 0;
		}
	}
	return 1;
}

static double gauss(unsigned long long *s) {
	double u1, u2;
	*s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
	u1 = ((*s >> 11) + 0.5) / 9007199254740992.0;
	*s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
	u2 = ((*s >> 11) + 0.5) / 9007199254740992.0;
	return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

static double stddev(const double *x, int n) {
	int i;
	double m = 0.0, v = 0.0;
	for (i = 0; i < n; ++i) {
		m += x[i];
	}
	m /= (double)n;
	for (i = 0; i < n; ++i) {
		double d = x[i] - m;
		v += d * d;
	}
	return sqrt(v / (double)n);
}

/* Inverse Levinson: recover reflection coefficients from AR coefficients.
 * A stationary fit has every reflection coefficient strictly inside (-1,1).
 */
static int is_stationary(const double *phi, int p) {
	double *a = malloc(sizeof(double) * p);
	double *b = malloc(sizeof(double) * p);
	int k, j, ok = 1;
	for (j = 0; j < p; ++j) {
		a[j] = phi[j];
	}
	for (k = p; k >= 1; --k) {
		double kk = a[k - 1];
		if (fabs(kk) >= 1.0) {
			ok = 0;
			break;
		}
		for (j = 0; j < k - 1; ++j) {
			b[j] = (a[j] - kk * a[k - 2 - j]) / (1.0 - kk * kk);
		}
		for (j = 0; j < k - 1; ++j) {
			a[j] = b[j];
		}
	}
	free(a);
	free(b);
	return ok;
}

/* ---- extended precision PACF references (long double) ----------------- */

static void ref_yw_pacf(const double *xv, int n, int M, long double *out) {
	long double m = 0.0L, s0;
	long double *z = malloc(sizeof(long double) * n);
	long double *r = malloc(sizeof(long double) * (M + 1));
	long double *coef = calloc((size_t)M, sizeof(long double));
	long double *prev = malloc(sizeof(long double) * M);
	int k, j;
	long double err = 1.0L;
	for (j = 0; j < n; ++j) {
		m += (long double)xv[j];
	}
	m /= (long double)n;
	s0 = 0.0L;
	for (j = 0; j < n; ++j) {
		z[j] = (long double)xv[j] - m;
		s0 += z[j] * z[j];
	}
	r[0] = 1.0L;
	for (k = 1; k <= M; ++k) {
		long double s = 0.0L;
		for (j = 0; j < n - k; ++j) {
			s += z[j] * z[j + k];
		}
		r[k] = s / s0;
	}
	for (k = 1; k <= M; ++k) {
		long double kk = r[k];
		for (j = 0; j < k - 1; ++j) {
			kk -= coef[j] * r[k - 1 - j];
		}
		kk /= err;
		for (j = 0; j < k - 1; ++j) {
			prev[j] = coef[j];
		}
		for (j = 0; j < k - 1; ++j) {
			coef[j] = prev[j] - kk * prev[k - 2 - j];
		}
		coef[k - 1] = kk;
		err *= 1.0L - kk * kk;
		out[k - 1] = kk;
	}
	free(z);
	free(r);
	free(coef);
	free(prev);
}

static void ref_burg_pacf(const double *xv, int n, int M, long double *out) {
	long double m = 0.0L;
	long double *f = malloc(sizeof(long double) * n);
	long double *b = malloc(sizeof(long double) * n);
	long double *coef = calloc((size_t)M, sizeof(long double));
	long double *prev = malloc(sizeof(long double) * M);
	int i, j, nn = n - 1;
	long double den, num, kk;
	for (j = 0; j < n; ++j) {
		m += (long double)xv[j];
	}
	m /= (long double)n;
	den = 0.0L;
	for (j = 0; j < n; ++j) {
		f[j] = b[j] = (long double)xv[j] - m;
		den += f[j] * f[j];
	}
	den = 2.0L * den - f[0] * f[0] - b[nn] * b[nn];
	for (i = 0; i < M; ++i) {
		num = 0.0L;
		for (j = 0; j <= nn - i - 1; ++j) {
			num += f[i + j + 1] * b[j];
		}
		kk = -2.0L * num / den;
		out[i] = -kk;
		for (j = 0; j < i; ++j) {
			prev[j] = coef[j];
		}
		for (j = 0; j < i; ++j) {
			coef[j] = prev[j] + kk * prev[i - 1 - j];
		}
		coef[i] = kk;
		for (j = 0; j <= nn - i - 1; ++j) {
			long double fn = f[i + j + 1], bn = b[j];
			f[i + j + 1] = fn + kk * bn;
			b[j] = bn + kk * fn;
		}
		den = den * (1.0L - kk * kk) - f[i + 1] * f[i + 1]
			- b[nn - i - 1] * b[nn - i - 1];
	}
	free(f);
	free(b);
	free(coef);
	free(prev);
}

/* ---- requirement 1 ----------------------------------------------------- */

static void test_invariance(double *base, int N) {
	static const double mult[] = {1.0, 0.001, 1000.0, 100000.0};
	static const double shift[] = {0.0, 273.15, -1000000.0, 300.0};
	int method, mi, bi, L = 5;
	double sd = stddev(base, N);
	double *y = malloc(sizeof(double) * N);

	for (method = 0; method <= 1; ++method) {
		ar_object ref = ar_init(method, N);
		double rp[5], ra[5];
		ar_exec(ref, base);
		ar_predict(ref, base, L, rp, ra);
		check(ref->retval == 1, "reference fit succeeds");

		for (mi = 0; mi < 4; ++mi) {
			for (bi = 0; bi < 4; ++bi) {
				double a = mult[mi], bb = shift[bi];
				double maxphi, relvar, relamse, maxpred, tol;
				int i;
				ar_object obj;
				double xp[5], am[5];
				char msg[128];
				for (i = 0; i < N; ++i) {
					y[i] = a * base[i] + bb;
				}
				obj = ar_init(method, N);
				ar_exec(obj, y);
				ar_predict(obj, y, L, xp, am);
				snprintf(msg, sizeof(msg),
					"method %d order invariant under a=%g b=%g",
					method, a, bb);
				check(obj->retval == 1 && obj->p == ref->p, msg);

				maxphi = 0.0;
				for (i = 0; i < ref->p; ++i) {
					double d = fabs(obj->phi[i] - ref->phi[i]);
					if (d > maxphi) {
						maxphi = d;
					}
				}
				snprintf(msg, sizeof(msg),
					"method %d coefficients invariant (a=%g b=%g d=%.3g)",
					method, a, bb, maxphi);
				check(maxphi < 1e-6, msg);

				relvar = fabs(obj->var / (a * a * ref->var) - 1.0);
				snprintf(msg, sizeof(msg),
					"method %d variance scales by a^2 (rel %.3g)",
					method, relvar);
				check(relvar < 1e-6, msg);

				relamse = 0.0;
				maxpred = 0.0;
				tol = 1e-6 * a * sd;
				for (i = 0; i < L; ++i) {
					double e = fabs(am[i] / (a * a * ra[i]) - 1.0);
					double pe = fabs(xp[i] - (a * rp[i] + bb));
					if (e > relamse) {
						relamse = e;
					}
					if (pe > maxpred) {
						maxpred = pe;
					}
				}
				snprintf(msg, sizeof(msg),
					"method %d prediction variance scales (rel %.3g)",
					method, relamse);
				check(relamse < 1e-5, msg);
				snprintf(msg, sizeof(msg),
					"method %d predictions transform (err %.3g tol %.3g)",
					method, maxpred, tol);
				check(maxpred <= tol, msg);
				check(all_finite(xp, L) && all_finite(am, L),
					"predictions finite");
				ar_free(obj);
			}
		}
		ar_free(ref);
	}
	free(y);
}

/* ---- requirement 2 ----------------------------------------------------- */

static void test_known_ar3(void) {
	/* x_t = 0.6 x_{t-1} - 0.25 x_{t-2} + 0.15 x_{t-3} + e_t */
	const int N = 200000;
	const double truth[3] = {0.6, -0.25, 0.15};
	unsigned long long s = 987654321ULL;
	double *x = malloc(sizeof(double) * N);
	double a1 = 0.0, a2 = 0.0, a3 = 0.0, e;
	int i, method;
	for (i = -500; i < N; ++i) {
		e = 0.6 * a1 - 0.25 * a2 + 0.15 * a3 + gauss(&s);
		a3 = a2;
		a2 = a1;
		a1 = e;
		if (i >= 0) {
			x[i] = e;
		}
	}
	for (method = 0; method <= 1; ++method) {
		ar_object obj = ar_init(method, N);
		double maxd;
		int k;
		ar_exec(obj, x);
		check(obj->retval == 1, "AR(3) fit succeeds");
		check(obj->p >= 3, "AR(3) order at least 3");
		maxd = 0.0;
		for (k = 0; k < 3; ++k) {
			double d = fabs(obj->phi[k] - truth[k]);
			if (d > maxd) {
				maxd = d;
			}
		}
		check(maxd < 0.03, "AR(3) coefficients within 0.03 of truth");
		check(is_stationary(obj->phi, obj->p), "AR(3) model stationary");
		ar_free(obj);
	}
	/* Agreement between the two estimators over the common order range.
	 * AIC may legitimately stop at different (near-tied) orders when the
	 * per-parameter penalty is tiny, so orders themselves are not required
	 * to match; the shared coefficients are.
	 */
	{
		ar_object o0 = ar_init(0, N);
		ar_object o1 = ar_init(1, N);
		double maxd = 0.0;
		int k, p;
		ar_exec(o0, x);
		ar_exec(o1, x);
		p = o0->p < o1->p ? o0->p : o1->p;
		for (k = 0; k < p; ++k) {
			double d = fabs(o0->phi[k] - o1->phi[k]);
			if (d > maxd) {
				maxd = d;
			}
		}
		check(maxd < 0.02, "YW/Burg shared coefficients within 0.02");
		/* The extra coefficients Burg sometimes keeps must be negligible. */
		if (o1->p > 3) {
			double extra = 0.0;
			for (k = 3; k < o1->p; ++k) {
				if (fabs(o1->phi[k]) > extra) {
					extra = fabs(o1->phi[k]);
				}
			}
			check(extra < 0.02, "Burg extra-order coefficients negligible");
		}
		ar_free(o0);
		ar_free(o1);
	}
	free(x);
}

static void test_seasonal(int lag, double coef, int N) {
	/* x_t = coef * x_{t-lag} + e_t needs an order reaching `lag`. */
	unsigned long long s = (unsigned long long)(lag * 7919ULL + N);
	double *x = malloc(sizeof(double) * N);
	int i, method;
	for (i = 0; i < N; ++i) {
		double past = i >= lag ? x[i - lag] : 0.0;
		x[i] = coef * past + gauss(&s);
	}
	for (method = 0; method <= 1; ++method) {
		ar_object obj = ar_init(method, N);
		char msg[128];
		double d;
		ar_exec(obj, x);
		snprintf(msg, sizeof(msg),
			"seasonal lag %d fit succeeds (p=%d)", lag, obj->p);
		check(obj->retval == 1 && obj->p >= lag, msg);
		if (obj->retval == 1 && obj->p >= lag) {
			d = fabs(obj->phi[lag - 1] - coef);
			snprintf(msg, sizeof(msg),
				"seasonal lag %d coefficient within 0.03 (d=%.4f)",
				lag, d);
			check(d < 0.03, msg);
			check(is_stationary(obj->phi, obj->p),
				"seasonal model stationary");
		}
		ar_free(obj);
	}
	free(x);
}

/* ---- requirement 3 ----------------------------------------------------- */

static void test_pacf_accuracy(void) {
	const int N = 20000;
	const int M = 100;
	unsigned long long s = 424242ULL;
	double *x = malloc(sizeof(double) * N);
	double *par = malloc(sizeof(double) * M);
	long double *ref = malloc(sizeof(long double) * M);
	double maxyw, maxburg;
	int i;
	/* Temperature-like series: mean far from zero, small fluctuations. */
	for (i = 0; i < N; ++i) {
		x[i] = 300.0 + 0.5 * gauss(&s) + 0.3 * (i > 0 ? x[i - 1] - 300.0 : 0.0);
	}

	pacf_opt(x, N, 0, par, M);
	ref_yw_pacf(x, N, M, ref);
	maxyw = 0.0;
	for (i = 0; i < M; ++i) {
		double d = fabs((double)ref[i] - par[i]);
		if (d > maxyw) {
			maxyw = d;
		}
	}
	check(maxyw <= 1e-8, "YW PACF within 1e-8 of extended-precision ref");
	check(all_finite(par, M), "YW PACF finite");

	pacf_opt(x, N, 1, par, M);
	ref_burg_pacf(x, N, M, ref);
	maxburg = 0.0;
	for (i = 0; i < M; ++i) {
		double d = fabs((double)ref[i] - par[i]);
		if (d > maxburg) {
			maxburg = d;
		}
	}
	check(maxburg <= 0.01, "Burg PACF within 0.01 of extended-precision ref");
	check(all_finite(par, M), "Burg PACF finite");
	printf("   pacf max errors: YW %.3g, Burg %.3g (M=%d)\n",
		maxyw, maxburg, M);

	free(x);
	free(par);
	free(ref);
}

/* ---- requirement 4 ----------------------------------------------------- */

static void expect_input_error(double *x, int N, const char *label) {
	int method;
	for (method = 0; method <= 1; ++method) {
		ar_object obj = ar_init(method, N);
		double xp[3], am[3];
		char msg[128];
		ar_exec(obj, x);
		snprintf(msg, sizeof(msg), "%s -> retval 0 (method %d)",
			label, method);
		check(obj->retval == 0, msg);
		check(all_finite(obj->params, obj->ordermax),
			"failed fit params finite");
		check(all_finite(obj->res, N), "failed fit residuals finite");
		check(isfinite(obj->var) && obj->var == 0.0,
			"failed fit variance is finite zero");
		ar_predict(obj, x, 3, xp, am);
		check(all_finite(xp, 3) && all_finite(am, 3),
			"failed fit predictions finite");
		ar_free(obj);
	}
}

static void test_bad_inputs(void) {
	int i;
	double *x;

	x = malloc(sizeof(double) * 500);
	for (i = 0; i < 500; ++i) {
		x[i] = 42.0;
	}
	expect_input_error(x, 500, "constant 42");
	for (i = 0; i < 500; ++i) {
		x[i] = -7.25;
	}
	expect_input_error(x, 500, "constant -7.25");
	for (i = 0; i < 500; ++i) {
		x[i] = 1.0e9;
	}
	expect_input_error(x, 500, "constant 1e9");
	for (i = 0; i < 500; ++i) {
		x[i] = (double)i;
		x[200 + i % 50] = NAN;
	}
	expect_input_error(x, 500, "series with NaN runs");
	for (i = 0; i < 500; ++i) {
		x[i] = 1.0 + 0.01 * i;
	}
	x[10] = INFINITY;
	expect_input_error(x, 500, "series with Inf");
	free(x);

	x = malloc(sizeof(double) * 2);
	x[0] = 1.0;
	x[1] = 2.0;
	expect_input_error(x, 2, "two-point series");
	x[0] = NAN;
	expect_input_error(x, 2, "two-point NaN");
	free(x);

	x = malloc(sizeof(double) * 1);
	x[0] = 3.5;
	expect_input_error(x, 1, "one-point series");
	free(x);

	/* PACF on bad inputs must produce finite zeros, never crash. */
	{
		double par[10];
		x = malloc(sizeof(double) * 300);
		for (i = 0; i < 300; ++i) {
			x[i] = 5.0;
		}
		pacf_opt(x, 300, 0, par, 10);
		check(all_finite(par, 10), "YW PACF finite on constant input");
		pacf_opt(x, 300, 1, par, 10);
		check(all_finite(par, 10), "Burg PACF finite on constant input");
		for (i = 0; i < 300; ++i) {
			x[i] = NAN;
		}
		pacf_opt(x, 300, 0, par, 10);
		check(all_finite(par, 10), "YW PACF finite on NaN input");
		pacf_opt(x, 300, 1, par, 10);
		check(all_finite(par, 10), "Burg PACF finite on NaN input");
		free(x);
	}

	/* The void ar()/yw()/burg() entry points must stay finite on bad data. */
	{
		double phi[8], var;
		int k;
		x = malloc(sizeof(double) * 300);
		for (i = 0; i < 300; ++i) {
			x[i] = 9.0;
		}
		ar(x, 300, 4, 0, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "ar(YW) finite on constant");
		ar(x, 300, 4, 1, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "ar(Burg) finite on constant");
		ar(x, 300, 4, 2, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "ar(MLE) finite on constant");
		yw(x, 300, 4, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "yw finite on constant");
		burg(x, 300, 4, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "burg finite on constant");
		x[5] = NAN;
		ar(x, 300, 4, 0, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "ar finite on NaN");
		ar(x, 300, 4, 1, phi, &var);
		check(all_finite(phi, 4) && isfinite(var), "burg path finite on NaN");
		free(x);

		/* And they must produce a real fit on a normal series. */
		{
			unsigned long long s = 99ULL;
			x = malloc(sizeof(double) * 1000);
			for (i = 0; i < 1000; ++i) {
				x[i] = gauss(&s);
			}
			ar(x, 1000, 3, 0, phi, &var);
			check(all_finite(phi, 3) && var > 0.0, "ar(YW) fits normal data");
			ar(x, 1000, 3, 1, phi, &var);
			check(all_finite(phi, 3) && var > 0.0, "ar(Burg) fits normal data");
			ar(x, 1000, 3, 2, phi, &var);
			check(all_finite(phi, 3) && var > 0.0, "ar(MLE) fits normal data");
			for (k = 0; k < 3; ++k) {
				check(fabs(phi[k]) < 1.0, "normal-fit coefficient stationary");
			}
			free(x);
		}
	}

	/* A normal series must report success. */
	{
		unsigned long long s = 7ULL;
		int method;
		x = malloc(sizeof(double) * 1000);
		for (i = 0; i < 1000; ++i) {
			x[i] = gauss(&s);
		}
		for (method = 0; method <= 1; ++method) {
			ar_object obj = ar_init(method, 1000);
			ar_exec(obj, x);
			check(obj->retval == 1, "normal series reports success");
			ar_free(obj);
		}
		free(x);
	}
}

/* ---- requirement 5 (timing; instruction count tracked separately) ------ */

static void test_speed(void) {
	const int N = 200000;
	const int M = 120;
	unsigned long long s = 555ULL;
	double *x = malloc(sizeof(double) * N);
	double *par = malloc(sizeof(double) * M);
	clock_t t0;
	int method, i;
	double a = 0.0, b = 0.0, c = 0.0, e;
	for (i = -500; i < N; ++i) {
		e = 0.6 * a - 0.25 * b + 0.15 * c + gauss(&s);
		c = b;
		b = a;
		a = e;
		if (i >= 0) {
			x[i] = 20.0 + 0.5 * e;
		}
	}
	for (method = 0; method <= 1; ++method) {
		ar_object obj = ar_init(method, N);
		t0 = clock();
		ar_exec(obj, x);
		printf("   method %d auto-order+fit: %.3f s CPU (p=%d)\n",
			method, (double)(clock() - t0) / CLOCKS_PER_SEC, obj->p);
		ar_free(obj);

		t0 = clock();
		pacf_opt(x, N, method, par, M);
		printf("   method %d pacf(M=%d): %.3f s CPU\n", method, M,
			(double)(clock() - t0) / CLOCKS_PER_SEC);
		check(all_finite(par, M), "speed-test PACF finite");
	}
	free(x);
	free(par);
}

/* ---- MLE (method 2) smoke test ---------------------------------------- */

static void test_mle(void) {
	const int N = 5000;
	unsigned long long s = 2024ULL;
	double *x = malloc(sizeof(double) * N);
	ar_object obj;
	int i;
	for (i = 0; i < N; ++i) {
		x[i] = gauss(&s) + (i > 0 ? 0.4 * x[i - 1] : 0.0);
	}
	obj = ar_init(2, N);
	ar_exec(obj, x);
	check(obj->retval == 1, "MLE fit reports success");
	check(obj->p >= 1 && obj->p <= obj->ordermax, "MLE order in range");
	check(all_finite(obj->phi, obj->p), "MLE coefficients finite");
	check(isfinite(obj->var) && obj->var > 0.0, "MLE variance positive");
	check(is_stationary(obj->phi, obj->p), "MLE model stationary");
	ar_free(obj);

	/* MLE must also reject constant input with retval 0. */
	for (i = 0; i < N; ++i) {
		x[i] = 3.5;
	}
	obj = ar_init(2, N);
	ar_exec(obj, x);
	check(obj->retval == 0, "MLE rejects constant input");
	check(isfinite(obj->var), "MLE failed-fit variance finite");
	ar_free(obj);
	free(x);
}

int main(void) {
	int N;
	double *lynx = malloc(sizeof(double) * 4096);
	/* Matches the other tests: run from the top-level build directory. */
	FILE *f = fopen("../data/lynx.txt", "r");
	int cap = 4096, k = 0;
	if (!f) {
		printf("cannot open ../data/lynx.txt (run from the build directory)\n");
		return 2;
	}
	while (fscanf(f, "%lf", &lynx[k]) == 1) {
		++k;
		if (k == cap) {
			cap *= 2;
			lynx = realloc(lynx, sizeof(double) * cap);
		}
	}
	fclose(f);
	N = k;

	printf("== 1. scale/shift invariance (lynx N=%d)\n", N);
	test_invariance(lynx, N);

	printf("== 2. known-coefficient long series\n");
	test_known_ar3();
	test_seasonal(24, 0.7, 50000);
	test_seasonal(48, 0.65, 200000);

	printf("== 3. PACF accuracy vs extended precision\n");
	test_pacf_accuracy();

	printf("== 4. bad input handling\n");
	test_bad_inputs();

	printf("== 4b. MLE method smoke test\n");
	test_mle();

	printf("== 5. timing on 200k points\n");
	test_speed();

	free(lynx);
	printf("\n%d checks, %d failures\n", checks, failures);
	return failures == 0 ? 0 : 1;
}

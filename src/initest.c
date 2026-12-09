// SPDX-License-Identifier: BSD-3-Clause
/*
 * initest.c
 *
 *  Created on: Jul 13, 2014
 *      Author: Rafat Hussain
 */

#include "initest.h"

/*
 * Shared AR (Yule-Walker / Burg) utilities.
 *
 * Every estimator below works on the mean-removed series and only on the
 * scale-free autocorrelation sequence. As a result, adding a constant or
 * multiplying by a positive factor leaves the selected order and the AR
 * coefficients unchanged, while the innovation variance scales with the
 * square of the multiplier. Invalid inputs (too short, non-finite samples,
 * zero variance) are reported through the library's retval convention
 * (0 = input error, 1 = success) instead of producing NaNs or unit-root
 * models, and all outputs are kept finite.
 */

/* Returns 1 if every sample is finite, 0 otherwise. */
static int ar_all_finite(const double *x, int N) {
	int i;

	for (i = 0; i < N; ++i) {
		if (!(isfinite(x[i]))) {
			return 0;
		}
	}

	return 1;
}

/*
 * Input check shared by both estimators. N is the number of observations,
 * p the requested AR order. Returns 1 if the series can be fit, 0 on input
 * error.
 */
static int ar_valid_input(const double *x, int N, int p) {
	if (x == NULL || N < 3 || p < 1 || p >= N) {
		return 0;
	}

	return ar_all_finite(x, N);
}

/*
 * Removes the sample mean in place. Returns the biased (1/N) variance of
 * the centred series. A variance at the numerical floor marks a constant
 * series. Uses a two-pass mean plus Kahan-compensated summation so that
 * centring a series whose mean is far from zero stays accurate.
 */
static double ar_demean(double *x, int N) {
	int i;
	double m, s, c, d, snew, scale, sdev;

	m = 0.0;
	for (i = 0; i < N; ++i) {
		m += x[i];
	}
	m = m / (double)N;

	s = 0.0;
	c = 0.0;
	scale = 0.0;
	for (i = 0; i < N; ++i) {
		x[i] -= m;
		if (fabs(x[i]) > scale) {
			scale = fabs(x[i]);
		}
		d = x[i] * x[i] - c;
		snew = s + d;
		c = (snew - s) - d;
		s = snew;
	}

	if (!(scale > 0.0)) {
		return 0.0;
	}

	sdev = sqrt(s / (double)N);
	/* Relative floor: anything this close to a constant is constant. */
	if (!(sdev > scale * 1.0e-12)) {
		return 0.0;
	}

	return s / (double)N;
}

/*
 * Biased autocorrelation r[0..M-1] of an already centred series, scaled so
 * that r[0] = 1. The biased estimator is what the Yule-Walker equations and
 * Burg's method expect, and it always yields a positive-definite Toeplitz
 * matrix for stationary fits.
 */
static void ar_autocorr(const double *x, int N, double *r, int M) {
	int k, t;
	double s0, s;

	s0 = 0.0;
	for (t = 0; t < N; ++t) {
		s0 += x[t] * x[t];
	}

	r[0] = 1.0;
	for (k = 1; k < M; ++k) {
		s = 0.0;
		for (t = 0; t < N - k; ++t) {
			s += x[t] * x[t + k];
		}
		r[k] = s / s0;
	}
}

/*
 * Levinson-Durbin recursion on the autocorrelation sequence r[0..p]
 * (r[0] = 1). phi[0..p-1] receives the AR coefficients in the public API
 * convention (X_t = sum phi_i X_{t-i} + e_t), *ref receives the last
 * reflection coefficient in that same convention (the order-p partial
 * autocorrelation) and *pe the relative prediction error. If errs is not
 * NULL it receives the relative prediction error of every order 1..p.
 * Returns 0 if the recursion loses stationarity.
 */
static int ar_levinson(const double *r, int p, double *phi, double *ref,
	double *pe, double *errs) {
	int k, j;
	double kk, err, *coef, *prev;

	coef = (double*)malloc(sizeof(double) * p);
	prev = (double*)malloc(sizeof(double) * p);

	err = 1.0;
	for (k = 1; k <= p; ++k) {
		kk = r[k];
		for (j = 0; j < k - 1; ++j) {
			kk -= coef[j] * r[k - 1 - j];
		}
		if (err <= 0.0) {
			free(coef);
			free(prev);
			return 0;
		}
		kk = kk / err;

		for (j = 0; j < k - 1; ++j) {
			prev[j] = coef[j];
		}
		for (j = 0; j < k - 1; ++j) {
			coef[j] = prev[j] - kk * prev[k - 2 - j];
		}
		coef[k - 1] = kk;
		err *= (1.0 - kk * kk);

		if (errs != NULL) {
			errs[k - 1] = err;
		}

		if (!(err > 0.0) || fabs(kk) >= 1.0) {
			free(coef);
			free(prev);
			return 0;
		}
	}

	for (j = 0; j < p; ++j) {
		phi[j] = coef[j];
	}
	*ref = coef[p - 1];
	*pe = err;

	free(coef);
	free(prev);
	return 1;
}

/*
 * Burg's algorithm on an already centred series, run once up to order p.
 * Reflection coefficients are stored in refl[0..p-1], the order-p AR
 * coefficients in phi[0..p-1]. *pe receives the canonical Burg innovation
 * variance of the order-p fit (in the units of the input). If errs is not
 * NULL it receives the innovation variance of every order 1..p, which is
 * what the AIC order selection compares. The forward/backward prediction
 * energies are accumulated per order in a single pass, which is what makes
 * automatic order selection and the partial autocorrelation linear in the
 * series length instead of quadratic.
 */
static int ar_burg_core(const double *x, int N, int p, double *phi,
	double *refl, double *pe, double *errs) {
	int i, j, n;
	double num, den, kk, energy, varp;
	double *f, *b, *coef, *prev;

	n = N - 1;
	f = (double*)malloc(sizeof(double) * N);
	b = (double*)malloc(sizeof(double) * N);
	coef = (double*)malloc(sizeof(double) * p);
	prev = (double*)malloc(sizeof(double) * p);

	den = 0.0;
	for (i = 0; i < N; ++i) {
		f[i] = x[i];
		b[i] = x[i];
		den += x[i] * x[i];
	}
	den = 2.0 * den - x[0] * x[0] - x[n] * x[n];
	varp = 0.0;

	for (i = 0; i < p; ++i) {
		num = 0.0;
		for (j = 0; j <= n - i - 1; ++j) {
			num += f[i + j + 1] * b[j];
		}
		if (!(den > 0.0)) {
			free(f);
			free(b);
			free(coef);
			free(prev);
			return 0;
		}
		kk = -2.0 * num / den;
		/* Keep the model strictly stationary. */
		if (!isfinite(kk) || fabs(kk) >= 1.0) {
			free(f);
			free(b);
			free(coef);
			free(prev);
			return 0;
		}
		refl[i] = kk;

		for (j = 0; j < i; ++j) {
			prev[j] = coef[j];
		}
		for (j = 0; j < i; ++j) {
			coef[j] = prev[j] + kk * prev[i - 1 - j];
		}
		coef[i] = kk;

		/* Canonical Burg innovation variance for order i+1. */
		energy = den * (1.0 - kk * kk);
		varp = energy / (2.0 * (double)(N - (i + 1)));
		if (errs != NULL) {
			errs[i] = varp;
		}

		for (j = 0; j <= n - i - 1; ++j) {
			double fn = f[i + j + 1];
			double bn = b[j];
			f[i + j + 1] = fn + kk * bn;
			b[j] = bn + kk * fn;
		}

		den = energy - f[i + 1] * f[i + 1]
			- b[n - i - 1] * b[n - i - 1];
	}

	/* Burg coefficients use the opposite sign for the reflections. */
	for (j = 0; j < p; ++j) {
		phi[j] = -coef[j];
	}
	*pe = varp;

	free(f);
	free(b);
	free(coef);
	free(prev);
	return 1;
}

void innalg(double *vec, int l, int N,double *v, double *theta) {
	int i,j,lag,ct,ct2,index1,index2;
	double temp,temp2;
	double *acov;
	// IMPORTANT - The program does not store the matrix as laid out
	// in Brockwell and Davis

	// theta is a (N+1)X(N+1) matrix so choose the value of N accordingly. The recommended
	// value is N = 17 which will make theta a 18*18 double vector so allocate memory
	// accordingly.

	// theta11 is accessed at theta[1*(N+1) + 1]

	// with thetaxy accessed at theta[x*(N+1)+y]

	// The coefficients of Moving Average MA(q) are stored at
	// theta[N*(N+1)+1+i] where i = 0,1,2,...,q-1. Multiply these entries by -1.0
	// to get the MA(q) coefficients.

	// Output v is a 1X(N+1) vector with v[0] = autocovariance at lag 0.

	// see ma_inn function below

	lag = N+1;

	acov = (double*) malloc(sizeof(double) * lag);
	autocovar(vec,l,acov,lag);
	//mdisplay(acov,1,lag);
	v[0] = acov[0];

	for(i = 0; i < lag;++i) {
		index1 = i * lag;
		for(j = 0; j < lag;++j) {
			theta[index1+j] = 0.0;
		}
	}

	for(i = 1; i < lag;++i) {
		index1 = i * lag;
		for(j = 0; j < i;++j) {
			index2 = j * lag;
			temp = 0.0;
			for(ct = 0; ct < j;++ct) {
				temp += (theta[index2 + j - ct] * theta[index1 + i - ct]* v[ct]);
			}
			theta[index1 + i - j] = (acov[i-j]-temp)*1.0/v[j];
		}
		temp2 = 0.0;

		for(ct2 = 0; ct2 < i;++ct2) {
			temp2 += (v[ct2]*theta[index1 + i - ct2]*theta[index1 + i - ct2]);
		}

		v[i]=v[0]-temp2;
	}


	free(acov);
}

void ma_inn(double *inp, int N,int q, double* theta, int lag) {

	// Moving Average Parameters for a MA(q) process using Innovations
	// Algorithm. lag is typically set at <= 17
	int i;
	double *v,*thetap;

	thetap = (double*) malloc(sizeof(double) * (lag+1) * (lag+1));
	v = (double*) malloc(sizeof(double) * (lag+1));
	innalg(inp,N,lag,v,thetap);
	for(i = 0; i < q; ++i) {
		theta[i] = -thetap[lag*(lag+1) + 1 + i];
	}

	free(v);
	free(thetap);
}

// Free to use for any purpose, so ~CC0?
// SPDX-License-Identifier: CC0
/*
 * Burg's method. The series is centred internally so an additive constant
 * cannot change the coefficients, and all failure modes return finite
 * outputs together with a status code.
 *
 * Returns 1 on success, 0 on input error (bad length/order, NaN/Inf,
 * constant series or a non-stationary fit). On failure phi is zeroed, *var
 * is set to zero and every output stays finite.
 */
int burgalg(double *x, int N, int p, double *phi, double *var) {
	int i, n, ok;
	double v0, *z, pe, *refl;

	/*
	 * Historical call convention: the public burg() wrapper passes N-1,
	 * while ar_estimate/ar() also pass N-1 and pacf_burg used to do the
	 * same. Recover the actual observation count, which always equals the
	 * first argument plus one for an in-tree caller.
	 */
	n = N + 1;

	if (!ar_valid_input(x, n, p)) {
		if (var != NULL) {
			*var = 0.0;
		}
		if (phi != NULL) {
			for (i = 0; i < p; ++i) {
				phi[i] = 0.0;
			}
		}
		return 0;
	}

	z = (double*)malloc(sizeof(double) * n);
	refl = (double*)malloc(sizeof(double) * p);
	for (i = 0; i < n; ++i) {
		z[i] = x[i];
	}

	v0 = ar_demean(z, n);
	if (!(v0 > 0.0)) {
		if (var != NULL) {
			*var = 0.0;
		}
		if (phi != NULL) {
			for (i = 0; i < p; ++i) {
				phi[i] = 0.0;
			}
		}
		free(z);
		free(refl);
		return 0;
	}

	ok = ar_burg_core(z, n, p, phi, refl, &pe, NULL);
	free(z);
	free(refl);

	if (!ok || !isfinite(pe) || pe <= 0.0) {
		if (var != NULL) {
			*var = 0.0;
		}
		if (phi != NULL) {
			for (i = 0; i < p; ++i) {
				phi[i] = 0.0;
			}
		}
		return 0;
	}

	/* pe is already the canonical Burg variance, in input units. */
	if (var != NULL) {
		*var = pe;
	}

	return 1;
}


/*
 * Yule-Walker fit without the innovation variance. The series is centred
 * internally, so shifting it by a constant cannot change the coefficients.
 * On any input error phi is zeroed and every output stays finite.
 */
void ywalg(double *x, int N, int p, double *phi) {
	int i;
	double v0, *z, *r, refl, pe;

	for (i = 0; i < p; ++i) {
		phi[i] = 0.0;
	}

	if (!ar_valid_input(x, N, p)) {
		return;
	}

	z = (double*)malloc(sizeof(double) * N);
	r = (double*)malloc(sizeof(double) * (p + 1));
	for (i = 0; i < N; ++i) {
		z[i] = x[i];
	}

	v0 = ar_demean(z, N);
	if (!(v0 > 0.0)) {
		free(z);
		free(r);
		return;
	}

	ar_autocorr(z, N, r, p + 1);

	if (!ar_levinson(r, p, phi, &refl, &pe, NULL) || !isfinite(pe) || pe <= 0.0) {
		for (i = 0; i < p; ++i) {
			phi[i] = 0.0;
		}
	}

	free(z);
	free(r);
}

/*
 * Yule-Walker fit with the innovation variance. Same centring and
 * validation rules as ywalg().
 *
 * Returns 1 on success, 0 on input error (bad length/order, NaN/Inf,
 * constant series or a non-stationary fit).
 */
int ywalg2(double *x, int N, int p, double *phi, double *var) {
	int i;
	double v0, *z, *r, refl, pe;

	if (phi != NULL) {
		for (i = 0; i < p; ++i) {
			phi[i] = 0.0;
		}
	}
	if (var != NULL) {
		*var = 0.0;
	}

	if (!ar_valid_input(x, N, p)) {
		return 0;
	}

	z = (double*)malloc(sizeof(double) * N);
	r = (double*)malloc(sizeof(double) * (p + 1));
	for (i = 0; i < N; ++i) {
		z[i] = x[i];
	}

	v0 = ar_demean(z, N);
	if (!(v0 > 0.0)) {
		if (var != NULL) {
			*var = 0.0;
		}
		free(z);
		free(r);
		return 0;
	}

	ar_autocorr(z, N, r, p + 1);

	if (!ar_levinson(r, p, phi, &refl, &pe, NULL) || !isfinite(pe) || pe <= 0.0) {
		if (phi != NULL) {
			for (i = 0; i < p; ++i) {
				phi[i] = 0.0;
			}
		}
		if (var != NULL) {
			*var = v0;
		}
		free(z);
		free(r);
		return 0;
	}

	if (var != NULL) {
		*var = v0 * pe;
	}

	free(z);
	free(r);
	return 1;
}

void hralg(double *x, int N, int p,int q, double *phi,double *theta, double *var) {
	int m,i,t,pq,j,k;
	double wmean,sos;
	double *inp,*phim,*a,*z,*zt,*A,*b,*temp;
	int *ipiv;

	inp = (double*)malloc(sizeof(double)* N);

	if (p > q) {
		m = p;
	}
	else {
		m = q;
	}

	if (m < 10  && N > p+q+20) {
		m = 10;
	}
	else {
		m = m + 1;
	}

	pq = p + q;

	phim = (double*)malloc(sizeof(double)* m);
	a = (double*)malloc(sizeof(double)* N);
	z = (double*)malloc(sizeof(double)* (N - m - q) * pq);
	zt = (double*)malloc(sizeof(double)* (N - m - q) * pq);
	A = (double*)malloc(sizeof(double)* pq * pq);
	b = (double*)malloc(sizeof(double)* pq);
	temp = (double*)malloc(sizeof(double)* pq);
	ipiv = (int*)malloc(sizeof(int)* pq);

	wmean = mean(x, N);

	for (i = 0; i < N; ++i) {
		inp[i] = x[i] - wmean;
	}

	// Estimate AR(m) coefficients

	ywalg(inp, N, m, phim);

	for (i = 0; i < N; ++i) {
		a[i] = 0.0;
	}

	for (t = m; t < N; ++t) {
		a[t] = inp[t];
		for (i = 0; i < m; ++i) {
			a[t] -= phim[i] * inp[t - i - 1];
		}
	}

	for (i = 0; i < N - m - q; ++i) {
		t = i * pq;
		for (j = 0; j < p; ++j) {
			z[t + j] = inp[m + q + i - j - 1];
		}

		for (k = 0; k < q; ++k) {
			z[t + p + k] = -a[m + q + i - k - 1];
		}
	}

	mtranspose(z, N - m - q, pq, zt);
	mmult(zt, z, A, pq, N - m - q, pq);
	mmult(zt, inp + m + q, b, pq, N - m - q, 1);


	ludecomp(A, pq, ipiv);
	linsolve(A, pq, b, ipiv, temp);

	for (i = 0; i < p; ++i) {
		phi[i] = temp[i];
	}

	for (i = p; i < pq; ++i) {
		theta[i-p] = temp[i];
	}
	sos = 0.0;
	for (t = m+q; t < N; ++t) {
		wmean = inp[t];
		for (i = 0; i < p; ++i) {
			wmean -= (phi[i] * inp[t - i - 1]);
		}

		for (i = 0; i < q; ++i) {
			wmean += (theta[i] * a[t - i - 1]);
		}

		sos += (wmean*wmean);
	}

	*var = sos / (N - m - q);

	free(inp);
	free(phim);
	free(a);
	free(z);
	free(zt);
	free(A);
	free(b);
	free(ipiv);
	free(temp);
}

void hrstep2(double *inp, int N, int m, int p, int q, int pq, double *a, double *sos, double *var) {
	double *z, *zt, *A, *b, *temp;
	int *ipiv;
	int i,j,k,t;
	double wmean;

	z = (double*)malloc(sizeof(double)* (N - m - q) * pq);
	zt = (double*)malloc(sizeof(double)* (N - m - q) * pq);
	A = (double*)malloc(sizeof(double)* pq * pq);
	b = (double*)malloc(sizeof(double)* pq);
	temp = (double*)malloc(sizeof(double)* pq);
	ipiv = (int*)malloc(sizeof(int)* pq);

	for (i = 0; i < N - m - q; ++i) {
		t = i * pq;
		for (j = 0; j < p; ++j) {
			z[t + j] = inp[m + q + i - j - 1];
		}

		for (k = 0; k < q; ++k) {
			z[t + p + k] = -a[m + q + i - k - 1];
		}
	}

	mtranspose(z, N - m - q, pq, zt);
	mmult(zt, z, A, pq, N - m - q, pq);
	mmult(zt, inp + m + q, b, pq, N - m - q, 1);


	ludecomp(A, pq, ipiv);
	linsolve(A, pq, b, ipiv, temp);

	*sos = 0.0;

	for (t = m + q; t < N; ++t) {
		wmean = inp[t];
		for (i = 0; i < p; ++i) {
			wmean -= (temp[i] * inp[t - i - 1]);
		}

		for (i = 0; i < q; ++i) {
			wmean += (temp[i+p] * a[t - i - 1]);
		}

		*sos += (wmean*wmean);
	}

	*var = *sos / (N - m - q);

	free(z);
	free(zt);
	free(A);
	free(b);
	free(ipiv);
	free(temp);
}


/*
 * Burg partial autocorrelation: all M reflection coefficients come from a
 * single Burg run instead of refitting orders 1..M separately. Invalid
 * inputs yield finite zeros.
 */
void pacf_burg(double* vec, int N, double* par, int M) {
	int i, n;
	double *z, *phi, *refl, pe;

	for (i = 0; i < M; ++i) {
		par[i] = 0.0;
	}

	/* Public convention passes the observation count. */
	n = N;
	if (!ar_valid_input(vec, n, 1) || M < 1 || M >= n) {
		return;
	}

	z = (double*)malloc(sizeof(double) * n);
	phi = (double*)malloc(sizeof(double) * M);
	refl = (double*)malloc(sizeof(double) * M);
	for (i = 0; i < n; ++i) {
		z[i] = vec[i];
	}

	if (ar_demean(z, n) <= 0.0) {
		free(z);
		free(phi);
		free(refl);
		return;
	}

	if (ar_burg_core(z, n, M, phi, refl, &pe, NULL)) {
		/*
		 * The lattice stores minus the partial autocorrelation; the PACF
		 * convention used by pacf_yw() and the public API is the opposite
		 * sign, so negate each reflection coefficient.
		 */
		for (i = 0; i < M; ++i) {
			par[i] = isfinite(refl[i]) ? -refl[i] : 0.0;
		}
	}
	else {
		for (i = 0; i < M; ++i) {
			par[i] = 0.0;
		}
	}

	free(z);
	free(phi);
	free(refl);
}

/*
 * Yule-Walker partial autocorrelation: one autocorrelation calculation and
 * a single Levinson-Durbin run give the reflection coefficients of every
 * order up to M. Invalid inputs yield finite zeros.
 */
void pacf_yw(double* vec, int N, double* par, int M) {
	int i, k, j;
	double v0, s0, err, kk, *z, *r, *coef, *prev;

	for (i = 0; i < M; ++i) {
		par[i] = 0.0;
	}

	if (!ar_valid_input(vec, N, 1) || M < 1 || M >= N) {
		return;
	}

	z = (double*)malloc(sizeof(double) * N);
	r = (double*)malloc(sizeof(double) * (M + 1));
	coef = (double*)malloc(sizeof(double) * M);
	prev = (double*)malloc(sizeof(double) * M);

	for (i = 0; i < N; ++i) {
		z[i] = vec[i];
	}
	/* Compensated centring keeps the ACF accurate when the mean is large. */
	v0 = ar_demean(z, N);
	if (!(v0 > 0.0)) {
		free(z);
		free(r);
		free(coef);
		free(prev);
		return;
	}
	s0 = v0 * (double)N;

	r[0] = 1.0;
	for (k = 1; k <= M; ++k) {
		double s = 0.0;
		for (j = 0; j < N - k; ++j) {
			s += z[j] * z[j + k];
		}
		r[k] = s / s0;
	}

	err = 1.0;
	for (k = 1; k <= M; ++k) {
		kk = r[k];
		for (j = 0; j < k - 1; ++j) {
			kk -= coef[j] * r[k - 1 - j];
		}
		if (!(err > 0.0)) {
			break;
		}
		kk = kk / err;

		for (j = 0; j < k - 1; ++j) {
			prev[j] = coef[j];
		}
		for (j = 0; j < k - 1; ++j) {
			coef[j] = prev[j] - kk * prev[k - 2 - j];
		}
		coef[k - 1] = kk;
		err *= (1.0 - kk * kk);

		/* The PACF at lag k is the order-k reflection coefficient. */
		par[k - 1] = isfinite(kk) ? kk : 0.0;
	}

	free(z);
	free(r);
	free(coef);
	free(prev);
}

/*
 * Per-order Yule-Walker innovation variances for automatic order selection.
 * A single autocorrelation calculation plus one Levinson run produces the
 * prediction error of every order 1..pmax. errs[k-1] is the innovation
 * variance of the order-k fit. Returns 1 on success, 0 on input error; on
 * failure every entry is set to a finite value.
 */
int yw_order_errors(const double *x, int N, int pmax, double *errs) {
	int i;
	double v0, *z, *r, refl, pe, *phi;

	for (i = 0; i < pmax; ++i) {
		errs[i] = 0.0;
	}

	if (!ar_valid_input(x, N, pmax)) {
		return 0;
	}

	z = (double*)malloc(sizeof(double) * N);
	r = (double*)malloc(sizeof(double) * (pmax + 1));
	phi = (double*)malloc(sizeof(double) * pmax);
	for (i = 0; i < N; ++i) {
		z[i] = x[i];
	}

	v0 = ar_demean(z, N);
	if (!(v0 > 0.0)) {
		free(z);
		free(r);
		free(phi);
		return 0;
	}

	ar_autocorr(z, N, r, pmax + 1);

	if (!ar_levinson(r, pmax, phi, &refl, &pe, errs)) {
		for (i = 0; i < pmax; ++i) {
			errs[i] = 0.0;
		}
		free(z);
		free(r);
		free(phi);
		return 0;
	}

	for (i = 0; i < pmax; ++i) {
		errs[i] *= v0;
		if (!(isfinite(errs[i]) && errs[i] > 0.0)) {
			errs[i] = 0.0;
		}
	}

	free(z);
	free(r);
	free(phi);
	return 1;
}

/*
 * Per-order Burg innovation variances for automatic order selection. All
 * orders come from one forward/backward lattice pass. errs[k-1] is the
 * innovation variance of the order-k fit. Returns 1 on success, 0 on input
 * error; on failure every entry is set to a finite value.
 */
int burg_order_errors(const double *x, int N, int pmax, double *errs) {
	int i, n;
	double v0, *z, *refl, pe, *phi;

	for (i = 0; i < pmax; ++i) {
		errs[i] = 0.0;
	}

	/* Matches burgalg(): callers pass the observation count minus one. */
	n = N + 1;

	if (!ar_valid_input(x, n, pmax)) {
		return 0;
	}

	z = (double*)malloc(sizeof(double) * n);
	refl = (double*)malloc(sizeof(double) * pmax);
	phi = (double*)malloc(sizeof(double) * pmax);
	for (i = 0; i < n; ++i) {
		z[i] = x[i];
	}

	v0 = ar_demean(z, n);
	if (!(v0 > 0.0)) {
		free(z);
		free(refl);
		free(phi);
		return 0;
	}

	if (!ar_burg_core(z, n, pmax, phi, refl, &pe, errs)) {
		for (i = 0; i < pmax; ++i) {
			errs[i] = 0.0;
		}
		free(z);
		free(refl);
		free(phi);
		return 0;
	}

	/* errs already hold absolute Burg variances in the input units. */
	for (i = 0; i < pmax; ++i) {
		if (!(isfinite(errs[i]) && errs[i] > 0.0)) {
			errs[i] = 0.0;
		}
	}

	free(z);
	free(refl);
	free(phi);
	return 1;
}

void pacf_mle(double* vec, int N, double* par, int M) {
	// Using Box-Jenkins Conditional MLE
	double var, thetac, eps;
	double *phi, *theta, *varcovar, *res;
	int i, p, mean, k,ret;

	res = (double*)malloc(sizeof(double)* N);
	theta = (double*)malloc(sizeof(double)* 0);

	eps = macheps();
	mean = 1;

	for (i = 0; i < M; ++i) {
		p = i + 1;
		k = p + mean;
		phi = (double*)malloc(sizeof(double)* p);
		varcovar = (double*)malloc(sizeof(double)* k * k);
		ret = nlalsm(vec, N, p, 0, 0, phi, theta, mean, &thetac, &var, eps, varcovar, res);
		//ret = css(vec, N, 6, p, 0, 0, phi, theta, &thetac, &var, res, &loglik, varcovar);
		par[i] = phi[i];
		free(phi);
		free(varcovar);
	}

	free(theta);
	free(res);
}



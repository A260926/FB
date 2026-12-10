// SPDX-License-Identifier: BSD-3-Clause
/*
 * initest.c
 *
 *  Created on: Jul 13, 2014
 *      Author: Rafat Hussain
 */

#include "initest.h"
#include <math.h>
#include <string.h>
#include <float.h>

/* =====================================================================
 * Robust, scale/shift-invariant AR estimation core
 *
 * The original Yule-Walker / Burg implementations had several defects
 * that made results depend on the units of the series:
 *
 *   - burgalg() never removed the mean, so an additive offset (for
 *     example Celsius -> Kelvin, +273.15) dominated the inner products
 *     and biased the reflection coefficients toward one;
 *   - order selection in ar_estimate() compared every AIC candidate
 *     against a hard-wired zero baseline and discarded the order-1
 *     value, so the selected order moved when the series was rescaled
 *     (the log-variance term shifts by a constant that crossed zero);
 *   - pacf_yw()/pacf_burg() re-ran a complete order-k fit for every
 *     lag, costing O(M^2 N) instead of a single incremental pass.
 *
 * The engine below centers the series with a compensated mean, builds
 * the autocovariances once (O(N M)) and runs Levinson-Durbin or the
 * incremental Burg recursion for all orders in O(M^2) / O(N M).
 *
 * Every quantity is equivariant under x -> a*x + b with a > 0:
 * coefficients and partial autocorrelations are unchanged (to rounding
 * error) while covariance / variance estimates scale by a^2.
 * ===================================================================== */

/* A series with fewer than three points cannot identify even a first
 * order model; the AR object reports this as the library input-error
 * status (retval = 0). */
#define AR_MIN_N 3

static int ar_finite_check(const double *x, int N) {
	int i;
	if (x == NULL || N <= 0) {
		return 0;
	}
	for (i = 0; i < N; ++i) {
		if (!isfinite(x[i])) {
			return 0;
		}
	}
	return 1;
}

/* Compensated (Kahan) summation for the mean.  A plain sequential sum
 * loses accuracy when a large offset is added to a modestly varying
 * signal (e.g. a temperature near 300 K), which would otherwise leak
 * into the centered series and break shift invariance at tight
 * tolerances. */
static double ar_kahan_mean(const double *x, int N) {
	double sum = 0.0;
	double comp = 0.0;
	int i;
	for (i = 0; i < N; ++i) {
		double v = x[i] - comp;
		double t = sum + v;
		comp = (t - sum) - v;
		sum = t;
	}
	return sum / (double)N;
}

/* Public wrapper so the AR object stores the same accurate mean that
 * the fitting core centers on. */
double ar_robust_mean(const double *x, int N) {
	return ar_kahan_mean(x, N);
}

/* The collector-failure case emits a run of exactly repeated values.
 * Such a segment has zero variance and cannot be fitted by an AR model;
 * treat it as an input error regardless of the constant's magnitude. */
static int ar_exact_constant(const double *x, int N) {
	int i;
	for (i = 1; i < N; ++i) {
		if (x[i] != x[0]) {
			return 0;
		}
	}
	return 1;
}

/* Validation shared by every AR / PACF entry point. */
int ar_validate_input(const double *x, int N) {
	if (!ar_finite_check(x, N)) {
		return 0;
	}
	if (N < AR_MIN_N) {
		return 0;
	}
	if (ar_exact_constant(x, N)) {
		return 0;
	}
	return 1;
}

static void ar_center(const double *x, int N, double mean, double *z) {
	int i;
	for (i = 0; i < N; ++i) {
		z[i] = x[i] - mean;
	}
}

/* gamma[k] = (1/N) * sum_{t=0}^{N-1-k} z[t] * z[t+k] for k = 0..M-1.
 * All lags are accumulated in a single pass over the series with four
 * independent accumulators per lag (accuracy and instruction-level
 * parallelism).  The divisor N matches the historical ctsa convention. */
static void ar_autocovariances(const double *z, int N, int M, double *gamma) {
	int k, t;
	for (k = 0; k < M; ++k) {
		int n = N - k;
		double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
		t = 0;
		for (; t + 3 < n; t += 4) {
			s0 += z[t] * z[t + k];
			s1 += z[t + 1] * z[t + 1 + k];
			s2 += z[t + 2] * z[t + 2 + k];
			s3 += z[t + 3] * z[t + 3 + k];
		}
		for (; t < n; ++t) {
			s0 += z[t] * z[t + k];
		}
		gamma[k] = ((s0 + s1) + (s2 + s3)) / (double)N;
	}
}

/* Incremental Yule-Walker (Levinson-Durbin) on autocovariances
 * gamma[0..M] (lag 0 unnormalised, divisor N).
 *
 * Coefficient convention is the one used throughout ctsa:
 *     x_t = phi[0] x_{t-1} + ... + phi[m-1] x_{t-m} + eps_t
 * so the m-th partial autocorrelation is phi^{(m)}_m (the last
 * coefficient of the order-m fit).
 *
 * Outputs (any may be NULL):
 *   phiM : coefficients of the order-M model, length M
 *   pacf : partial autocorrelations at lags 1..M, length M
 *   evar : innovation variance of the order-k model, length M
 *   phis : if non-NULL, M*M array receiving the coefficient vector of
 *          every order k in row (k-1) (stride M); lets a caller pick
 *          the AIC order without re-fitting
 * Returns 1 on success and 0 if the covariance is degenerate. */
int ar_yw_levinson(const double *gamma, int M, double *phiM, double *pacf, double *evar, double *phis) {
	double g0, v;
	double *r, *phi, *tmp;
	int m, j;

	if (gamma == NULL || M <= 0) {
		return 0;
	}
	g0 = gamma[0];
	if (!isfinite(g0) || !(g0 > 0.0)) {
		return 0;
	}
	for (j = 0; j <= M; ++j) {
		if (!isfinite(gamma[j])) {
			return 0;
		}
	}

	r = (double *)malloc((size_t)(M + 1) * sizeof(double));
	phi = (double *)malloc((size_t)M * sizeof(double));
	tmp = (double *)malloc((size_t)M * sizeof(double));
	if (r == NULL || phi == NULL || tmp == NULL) {
		free(r);
		free(phi);
		free(tmp);
		return 0;
	}

	r[0] = 1.0;
	for (j = 1; j <= M; ++j) {
		r[j] = gamma[j] / g0;
	}

	/* v is the normalised innovation variance of the current order,
	 * v_m = prod_{k=1..m} (1 - kappa_k^2). */
	v = 1.0;
	for (m = 1; m <= M; ++m) {
		double num = r[m];
		double kappa;
		double kc;

		for (j = 1; j < m; ++j) {
			num -= phi[j - 1] * r[m - j];
		}
		if (!(v > 0.0)) {
			free(r); free(phi); free(tmp);
			return 0;
		}
		kappa = num / v;
		if (!isfinite(kappa)) {
			free(r); free(phi); free(tmp);
			return 0;
		}
		/* A positive-definite YW Toeplitz system gives |kappa| < 1.
		 * The clamp only absorbs round-off / degenerate edges and
		 * guarantees every returned model is stationary. */
		kc = kappa;
		if (kc >= 1.0) {
			kc = 1.0 - 1.0e-14;
		} else if (kc <= -1.0) {
			kc = -1.0 + 1.0e-14;
		}

		if (m == 1) {
			phi[0] = kc;
		} else {
			for (j = 0; j < m - 1; ++j) {
				tmp[j] = phi[j] - kc * phi[m - 2 - j];
			}
			tmp[m - 1] = kc;
			memcpy(phi, tmp, (size_t)m * sizeof(double));
		}

		v *= (1.0 - kc * kc);
		if (pacf != NULL) {
			pacf[m - 1] = kc;
		}
		if (evar != NULL) {
			evar[m - 1] = g0 * v;
		}
		if (phis != NULL) {
			memcpy(&phis[(size_t)(m - 1) * M], phi, (size_t)m * sizeof(double));
		}
	}

	if (phiM != NULL) {
		memcpy(phiM, phi, (size_t)M * sizeof(double));
	}

	free(r);
	free(phi);
	free(tmp);
	return 1;
}

/* Centered Yule-Walker fit of order p to the raw series x. */
int ar_yw_fit(const double *x, int N, int p, double *phi, double *var) {
	double mean;
	double *z, *gamma, *pacf, *evar;
	int ok;
	int i;

	if (phi != NULL && p > 0) {
		for (i = 0; i < p; ++i) {
			phi[i] = 0.0;
		}
	}
	if (var != NULL) {
		*var = 0.0;
	}
	if (p <= 0 || p > N - 1 || !ar_validate_input(x, N)) {
		return 0;
	}

	mean = ar_kahan_mean(x, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	gamma = (double *)malloc((size_t)(p + 1) * sizeof(double));
	pacf = (double *)malloc((size_t)p * sizeof(double));
	evar = (double *)malloc((size_t)p * sizeof(double));
	if (z == NULL || gamma == NULL || pacf == NULL || evar == NULL) {
		free(z); free(gamma); free(pacf); free(evar);
		return 0;
	}

	ar_center(x, N, mean, z);
	ar_autocovariances(z, N, p + 1, gamma);
	ok = ar_yw_levinson(gamma, p, phi, pacf, evar, NULL);
	if (ok && var != NULL) {
		*var = evar[p - 1];
	}

	free(z);
	free(gamma);
	free(pacf);
	free(evar);
	return ok;
}

/* Incremental Burg recursion for every order 1..M on the already
 * centered series z[0..N-1].  The k-th reflection coefficient in the
 * ctsa model convention is kappa_k = phi^{(k)}_k (positive for a
 * positively autocorrelated series); the classic Collomb-style
 * reflection u has the opposite sign, kappa = -u.
 *
 * The forward/backward errors are updated in place exactly as in the
 * standard Burg lattice; the stage energy is accumulated from the
 * updated errors so the denominator passed to the next stage is the
 * exact trimmed energy (robust against rounding).
 *
 * Outputs (any may be NULL):
 *   phiM : coefficients of the order-M model, length M
 *   pacf : Burg partial autocorrelations at lags 1..M, length M
 *   evar : Burg residual variance for order k, length M
 *   phis : if non-NULL, M*M array receiving the coefficient vector of
 *          every order k in row (k-1) (stride M)
 * Returns 1 on success. */
int ar_burg_all_centered(const double *z, int N, int M, double *phiM, double *pacf, double *evar, double *phis) {
	double *f, *b, *phi, *tmp;
	double energy;
	int k, j, t;

	if (z == NULL || M <= 0 || M > N - 1) {
		return 0;
	}

	f = (double *)malloc((size_t)N * sizeof(double));
	b = (double *)malloc((size_t)N * sizeof(double));
	phi = (double *)malloc((size_t)M * sizeof(double));
	tmp = (double *)malloc((size_t)M * sizeof(double));
	if (f == NULL || b == NULL || phi == NULL || tmp == NULL) {
		free(f); free(b); free(phi); free(tmp);
		return 0;
	}

	for (t = 0; t < N; ++t) {
		f[t] = z[t];
		b[t] = z[t];
	}
	for (j = 0; j < M; ++j) {
		phi[j] = 0.0;
	}

	/* Order-0 combined energy used by the first reflection:
	 * forward errors z[1..N-1] plus backward errors z[0..N-2]. */
	energy = 0.0;
	for (t = 1; t < N; ++t) {
		energy += f[t] * f[t];
	}
	for (t = 0; t < N - 1; ++t) {
		energy += b[t] * b[t];
	}
	if (!isfinite(energy) || !(energy > 0.0)) {
		free(f); free(b); free(phi); free(tmp);
		return 0;
	}

	for (k = 1; k <= M; ++k) {
		int cnt = N - k; /* pairs (f[k+j], b[j]), j = 0..cnt-1 */
		double cross = 0.0;
		double kappa, kc, ecur;
		int t2;

		for (j = 0; j < cnt; ++j) {
			cross += f[k + j] * b[j];
		}
		kappa = 2.0 * cross / energy;
		if (!isfinite(kappa)) {
			free(f); free(b); free(phi); free(tmp);
			return 0;
		}
		/* Burg reflections are bounded by one by Cauchy-Schwarz;
		 * clamp only floating-point edge cases to keep the lattice
		 * and the resulting AR polynomial stationary. */
		kc = kappa;
		if (kc >= 1.0) {
			kc = 1.0 - 1.0e-14;
		} else if (kc <= -1.0) {
			kc = -1.0 + 1.0e-14;
		}

		/* Levinson coefficient update with the Burg reflection. */
		if (k == 1) {
			phi[0] = kc;
		} else {
			for (j = 0; j < k - 1; ++j) {
				tmp[j] = phi[j] - kc * phi[k - 2 - j];
			}
			tmp[k - 1] = kc;
			memcpy(phi, tmp, (size_t)k * sizeof(double));
		}

		/* Joint forward/backward lattice update (minimal form). */
		for (j = 0; j < cnt; ++j) {
			double ft = f[k + j];
			double bj = b[j];
			f[k + j] = ft - kc * bj;
			b[j] = bj - kc * ft;
		}

		/* The Burg orthogonality identity gives the updated combined
		 * energy as (1-kappa^2) times the stage energy. */
		ecur = (1.0 - kc * kc) * energy;
		if (evar != NULL) {
			/* Same normalisation as the historical burgalg: the
			 * combined forward+backward energy divided by the number
			 * of errors on each side (2*cnt terms). */
			evar[k - 1] = ecur / (2.0 * (double)cnt);
		}
		if (pacf != NULL) {
			pacf[k - 1] = kc;
		}
		if (phis != NULL) {
			memcpy(&phis[(size_t)(k - 1) * M], phi, (size_t)k * sizeof(double));
		}

		/* Trim the endpoint errors that the next higher order excludes
		 * to obtain the denominator energy for stage k+1. */
		energy = ecur - f[k] * f[k] - b[cnt - 1] * b[cnt - 1];
		if (!isfinite(energy) || energy < 0.0) {
			/* Rounding/clamp edge: rebuild the exact trimmed energy. */
			double e2 = 0.0;
			for (t2 = k + 1; t2 < N; ++t2) {
				e2 += f[t2] * f[t2];
			}
			for (j = 0; j < cnt - 1; ++j) {
				e2 += b[j] * b[j];
			}
			if (!isfinite(e2) || e2 < 0.0) {
				free(f); free(b); free(phi); free(tmp);
				return 0;
			}
			energy = e2;
		}
	}

	if (phiM != NULL) {
		memcpy(phiM, phi, (size_t)M * sizeof(double));
	}

	free(f);
	free(b);
	free(phi);
	free(tmp);
	return 1;
}

/* Centered Burg fit of order p to the raw series x. */
int ar_burg_fit(const double *x, int N, int p, double *phi, double *var) {
	double mean;
	double *z, *pacf, *evar;
	int ok;
	int i;

	if (phi != NULL && p > 0) {
		for (i = 0; i < p; ++i) {
			phi[i] = 0.0;
		}
	}
	if (var != NULL) {
		*var = 0.0;
	}
	if (p <= 0 || p > N - 1 || !ar_validate_input(x, N)) {
		return 0;
	}

	mean = ar_kahan_mean(x, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	pacf = (double *)malloc((size_t)p * sizeof(double));
	evar = (double *)malloc((size_t)p * sizeof(double));
	if (z == NULL || pacf == NULL || evar == NULL) {
		free(z); free(pacf); free(evar);
		return 0;
	}

	ar_center(x, N, mean, z);
	ok = ar_burg_all_centered(z, N, p, phi, pacf, evar, NULL);
	if (ok && var != NULL) {
		*var = evar[p - 1];
	}

	free(z);
	free(pacf);
	free(evar);
	return ok;
}

/* Default maximum AR order used by ar_init()/ar_estimate():
 * pmax = min(N-1, (int)(10*log(N))).  The MLE path additionally caps
 * the order at 12. */
int ar_default_pmax(int N, int method) {
	int logn = (int)(10.0 * log((double)N));
	int pmax;
	if (logn < 0) {
		logn = 0;
	}
	pmax = N - 1;
	if (logn < pmax) {
		pmax = logn;
	}
	if (method == 2 && pmax > 12) {
		pmax = 12;
	}
	return pmax;
}

/* Automatic order selection with the library's existing AIC rule
 *
 *     AIC(k) = log(sigma2_k) + 2*k/N
 *
 * evaluated for every k = 1..pmax on equal footing (the previous
 * implementation discarded k=1 and compared against a zero baseline,
 * which made the argmin depend on the absolute scale of sigma2).
 * The log-variance shift under rescaling is a constant across orders,
 * so the selected order is invariant to positive scaling and, after
 * centering, to additive shifts as well.
 *
 * method 0 = Yule-Walker, method 1 = Burg.  If outvars is non-NULL it
 * receives the per-order residual variances (length pmax).
 * Returns the selected order (>= 1) or 0 for invalid input. */
int ar_auto_select_order(const double *x, int N, int method, int pmax, double *outvars) {
	double mean;
	double *z, *gamma = NULL, *pacf, *evar;
	int k, best = 0;
	double bestaic = DBL_MAX;

	if (pmax <= 0 || !ar_validate_input(x, N)) {
		return 0;
	}
	if (pmax > N - 1) {
		pmax = N - 1;
	}

	mean = ar_kahan_mean(x, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	pacf = (double *)malloc((size_t)pmax * sizeof(double));
	evar = (double *)malloc((size_t)pmax * sizeof(double));
	if (z == NULL || pacf == NULL || evar == NULL) {
		free(z); free(pacf); free(evar);
		return 0;
	}
	ar_center(x, N, mean, z);

	if (method == 0) {
		gamma = (double *)malloc((size_t)(pmax + 1) * sizeof(double));
		if (gamma == NULL) {
			free(z); free(pacf); free(evar);
			return 0;
		}
		ar_autocovariances(z, N, pmax + 1, gamma);
		if (!ar_yw_levinson(gamma, pmax, NULL, pacf, evar, NULL)) {
			free(gamma); free(z); free(pacf); free(evar);
			return 0;
		}
	} else if (method == 1) {
		if (!ar_burg_all_centered(z, N, pmax, NULL, pacf, evar, NULL)) {
			free(z); free(pacf); free(evar);
			return 0;
		}
	} else {
		free(gamma); free(z); free(pacf); free(evar);
		return 0;
	}

	for (k = 0; k < pmax; ++k) {
		double aic;
		if (!isfinite(evar[k]) || !(evar[k] > 0.0)) {
			continue;
		}
		if (outvars != NULL) {
			outvars[k] = evar[k];
		}
		aic = log(evar[k]) + 2.0 * (double)(k + 1) / (double)N;
		if (aic < bestaic) {
			bestaic = aic;
			best = k + 1;
		}
	}

	free(gamma);
	free(z);
	free(pacf);
	free(evar);
	return best;
}

/* One-pass automatic fit used by ar_exec: runs the incremental estimator
 * up to pmax, selects the AIC order and returns that order's coefficient
 * vector and residual variance directly (no second re-fit).
 * phiOut must have room for at least pmax doubles.  Returns 1 on
 * success and 0 for invalid/degenerate input. */
int ar_auto_fit(const double *x, int N, int method, int pmax, int *pbest,
                 double *phiOut, double *varOut) {
	double mean;
	double *z, *gamma = NULL, *pacf, *evar, *phis;
	int k, best = 0;
	double bestaic = DBL_MAX;

	if (pbest != NULL) {
		*pbest = 0;
	}
	if (pmax <= 0 || phiOut == NULL || !ar_validate_input(x, N)) {
		return 0;
	}
	if (pmax > N - 1) {
		pmax = N - 1;
	}

	mean = ar_kahan_mean(x, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	pacf = (double *)malloc((size_t)pmax * sizeof(double));
	evar = (double *)malloc((size_t)pmax * sizeof(double));
	phis = (double *)malloc((size_t)pmax * pmax * sizeof(double));
	if (z == NULL || pacf == NULL || evar == NULL || phis == NULL) {
		free(z); free(pacf); free(evar); free(phis);
		return 0;
	}
	ar_center(x, N, mean, z);

	if (method == 0) {
		gamma = (double *)malloc((size_t)(pmax + 1) * sizeof(double));
		if (gamma == NULL) {
			free(z); free(pacf); free(evar); free(phis);
			return 0;
		}
		ar_autocovariances(z, N, pmax + 1, gamma);
		if (!ar_yw_levinson(gamma, pmax, NULL, pacf, evar, phis)) {
			free(gamma); free(z); free(pacf); free(evar); free(phis);
			return 0;
		}
	} else if (method == 1) {
		if (!ar_burg_all_centered(z, N, pmax, NULL, pacf, evar, phis)) {
			free(z); free(pacf); free(evar); free(phis);
			return 0;
		}
	} else {
		free(gamma); free(z); free(pacf); free(evar); free(phis);
		return 0;
	}

	for (k = 0; k < pmax; ++k) {
		double aic;
		if (!isfinite(evar[k]) || !(evar[k] > 0.0)) {
			continue;
		}
		aic = log(evar[k]) + 2.0 * (double)(k + 1) / (double)N;
		if (aic < bestaic) {
			bestaic = aic;
			best = k + 1;
		}
	}

	if (best > 0) {
		int j;
		for (j = 0; j < best; ++j) {
			phiOut[j] = phis[(size_t)(best - 1) * pmax + j];
		}
		if (varOut != NULL) {
			*varOut = evar[best - 1];
		}
		if (pbest != NULL) {
			*pbest = best;
		}
	}

	free(gamma);
	free(z);
	free(pacf);
	free(evar);
	free(phis);
	return best > 0 ? 1 : 0;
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

/* Burg AR fit.  The N argument is the number of samples in x (the
 * historical callers used to pass N-1, which silently dropped the last
 * observation; the public burg() wrapper and ar() now pass the full
 * length).  The series is centered internally, so the coefficients
 * are invariant to additive shifts and positive rescaling. */
void burgalg(double *x, int N, int p, double *phi,double *var) {
	(void)ar_burg_fit((const double *)x, N, p, phi, var);
}


void ywalg(double *x, int N, int p, double *phi) {
	double v;
	(void)ar_yw_fit((const double *)x, N, p, phi, &v);
}

void ywalg2(double *x, int N, int p, double *phi,double *var) {
	(void)ar_yw_fit((const double *)x, N, p, phi, var);
}

void hralg(double *x, int N, int p,int q, double *phi, double *theta, double *var) {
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


void pacf_burg(double* vec, int N, double* par, int M) {
	int i, Meff;
	double mean;
	double *z, *pacf;

	if (par == NULL || M <= 0) {
		return;
	}
	for (i = 0; i < M; ++i) {
		par[i] = 0.0;
	}
	if (!ar_validate_input(vec, N)) {
		return;
	}
	Meff = (M < N - 1) ? M : N - 1;
	mean = ar_kahan_mean(vec, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	pacf = (double *)malloc((size_t)Meff * sizeof(double));
	if (z == NULL || pacf == NULL) {
		free(z);
		free(pacf);
		return;
	}
	ar_center(vec, N, mean, z);
	if (ar_burg_all_centered(z, N, Meff, NULL, pacf, NULL, NULL)) {
		for (i = 0; i < Meff; ++i) {
			par[i] = pacf[i];
		}
	}
	free(z);
	free(pacf);
}

void pacf_yw(double* vec, int N, double* par, int M) {
	int i, Meff;
	double mean;
	double *z, *gamma, *pacf;

	if (par == NULL || M <= 0) {
		return;
	}
	for (i = 0; i < M; ++i) {
		par[i] = 0.0;
	}
	if (!ar_validate_input(vec, N)) {
		return;
	}
	Meff = (M < N - 1) ? M : N - 1;
	mean = ar_kahan_mean(vec, N);
	z = (double *)malloc((size_t)N * sizeof(double));
	gamma = (double *)malloc((size_t)(Meff + 1) * sizeof(double));
	pacf = (double *)malloc((size_t)Meff * sizeof(double));
	if (z == NULL || gamma == NULL || pacf == NULL) {
		free(z);
		free(gamma);
		free(pacf);
		return;
	}
	ar_center(vec, N, mean, z);
	ar_autocovariances(z, N, Meff + 1, gamma);
	if (ar_yw_levinson(gamma, Meff, NULL, pacf, NULL, NULL)) {
		for (i = 0; i < Meff; ++i) {
			par[i] = pacf[i];
		}
	}
	free(z);
	free(gamma);
	free(pacf);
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

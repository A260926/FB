#ifndef BL_REF_H
#define BL_REF_H
/*
 * Independent reference for the band-limited extension, used by
 * tests/bandlimited.c.  It never calls into the production reconstruction:
 * it integrates the piecewise linear signal itself and derives the kernel
 * step/ramp tables from the numeric definition in the task statement.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#define BLR_NODES 4096
#define BLR_PI 3.14159265358979323846264338327950288

typedef struct {
	double S[BLR_NODES + 1];
	double R[BLR_NODES + 1];
	double K[BLR_NODES];        /* kernel on each 1/128 cell = dS/du    */
	int    ready;
} blr_kernel;

static double blr_sinc(double x)
{
	if (x == 0.0)
		return 1.0;
	x *= BLR_PI;
	return sin(x) / x;
}

static void blr_prepare(blr_kernel * k)
{
	double raw[BLR_NODES + 1];
	double sum;
	int j;

	if (k->ready)
		return;

	for (j = 0; j <= BLR_NODES; j++)
	{
		double u = (double)j / 128.0;
		raw[j] = blr_sinc(0.9 * (u - 16.0)) *
		         (1.0 - cos(2.0 * BLR_PI * u / 32.0)) / 2.0;
	}
	k->S[0] = 0.0;
	for (j = 1; j <= BLR_NODES; j++)
		k->S[j] = k->S[j - 1] + 0.5 * (raw[j - 1] + raw[j]) / 128.0;
	sum = k->S[BLR_NODES];
	if (!(sum > 0.0))
		sum = 1.0;
	for (j = 0; j <= BLR_NODES; j++)
		k->S[j] /= sum;

	k->R[0] = 0.0;
	for (j = 1; j <= BLR_NODES; j++)
		k->R[j] = k->R[j - 1] + 0.5 * (k->S[j - 1] + k->S[j]) / 128.0;

	/* K[i] = mean kernel over cell [i/128,(i+1)/128]. */
	for (j = 0; j < BLR_NODES; j++)
		k->K[j] = k->S[j + 1] - k->S[j];

	k->ready = 1;
}

static double blr_step(const blr_kernel * k, double u)
{
	double pos, frac;
	int idx;

	if (u <= 0.0)
		return 0.0;
	if (u >= 32.0)
		return 1.0;
	pos = u * 128.0;
	idx = (int)pos;
	if (idx >= BLR_NODES)
		return 1.0;
	frac = pos - (double)idx;
	return k->S[idx] + frac * (k->S[idx + 1] - k->S[idx]);
}

static double blr_ramp(const blr_kernel * k, double u)
{
	double pos, frac;
	int idx;

	if (u <= 0.0)
		return 0.0;
	if (u >= 32.0)
		return u - 16.0;
	pos = u * 128.0;
	idx = (int)pos;
	if (idx >= BLR_NODES)
		return u - 16.0;
	frac = pos - (double)idx;
	return k->R[idx] + frac * (k->R[idx + 1] - k->R[idx]);
}

/*
 * Contribution of one linear piece f(t) = fa + m*(t-a) over [a,b] to the
 * kernel output at time t.  This is the analytic integral of the causal
 * kernel, not the production scatter loop.
 */
static double blr_piece(const blr_kernel * k, double a, double b,
                        double fa, double m, double t)
{
	double fb = fa + m * (b - a);
	double u1 = t - a;
	double u2 = t - b;
	return fa * blr_step(k, u1) - fb * blr_step(k, u2)
	     + m * (blr_ramp(k, u1) - blr_ramp(k, u2));
}

#endif

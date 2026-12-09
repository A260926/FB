/* Exhaustive exact-bit reference dump for the six Wilcoxon entry points.
 * Doubles are printed with %a so any last-bit difference shows as text.
 * Usage: reftest > out.txt ; diff baseline.txt new.txt must be empty. */
#define MATHLIB_STANDALONE 1
#include <Rmath.h>
#include <stdio.h>
#include <math.h>
#include <stdint.h>

static uint64_t rng = 0x123456789abcdef0ULL;
static double unif(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (double)(rng >> 11) * (1.0 / 9007199254740992.0);
}

static void px(const char *tag, double v)
{
    if (isnan(v)) printf("%s nan\n", tag);
    else printf("%s %a\n", tag, v);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int n, m, k;

    /* ---------------- signed rank ---------------- */
    for (n = 1; n <= 235; n++) {
	int u = n * (n + 1) / 2;
	int xs[40], nx = 0;
	xs[nx++] = 0;
	xs[nx++] = 1;
	xs[nx++] = 2;
	xs[nx++] = u / 4;
	xs[nx++] = u / 2 - 1;
	xs[nx++] = u / 2;
	xs[nx++] = u / 2 + 1;
	xs[nx++] = (3 * u) / 4;
	xs[nx++] = u - 2;
	xs[nx++] = u - 1;
	xs[nx++] = u;
	for (k = 0; k < 16; k++)
	    xs[nx++] = (int)(unif() * (u + 1));
	for (k = 0; k < nx; k++) {
	    int x = xs[k];
	    if (x < 0 || x > u) continue;
	    printf("sr n=%d x=%d\n", n, x);
	    px("  d0", dsignrank((double)x, (double)n, 0));
	    px("  d1", dsignrank((double)x, (double)n, 1));
	    px("  pLL", psignrank((double)x, (double)n, 1, 0));
	    px("  pLU", psignrank((double)x, (double)n, 1, 1));
	    px("  pUL", psignrank((double)x, (double)n, 0, 0));
	    px("  pUU", psignrank((double)x, (double)n, 0, 1));
	    px("  pm1", psignrank((double)x - 1.0, (double)n, 1, 0));
	}
	/* non-integer and out-of-range x */
	printf("sr-edge n=%d\n", n);
	px("  dfrac", dsignrank(1.5, (double)n, 0));
	px("  dneg", dsignrank(-1.0, (double)n, 0));
	px("  dbig", dsignrank((double)u + 1.0, (double)n, 0));
	px("  pneg", psignrank(-1.0, (double)n, 1, 0));
	px("  pbig", psignrank((double)u, (double)n, 1, 0));
    }
    /* quantiles across the same n range */
    static const double ps[] = {
	0.0, 1.0, 0.5, 1e-12, 1e-6, 0.25, 0.75,
	1.0 - 1e-12, 2.220446049250313e-16, 0.999999999999
    };
    for (n = 1; n <= 235; n++) {
	for (k = 0; k < (int)(sizeof(ps)/sizeof(ps[0])); k++) {
	    printf("srq n=%d p=%a\n", n, ps[k]);
	    px("  qLL", qsignrank(ps[k], (double)n, 1, 0));
	    px("  qLU", qsignrank(log(ps[k] > 0 ? ps[k] : 1e-300),
				 (double)n, 1, 1));
	    px("  qUL", qsignrank(ps[k], (double)n, 0, 0));
	}
	printf("srqe n=%d\n", n);
	px("  qbadlo", qsignrank(-0.1, (double)n, 1, 0));
	px("  qbadhi", qsignrank(1.1, (double)n, 1, 0));
	px("  qnan", qsignrank(NAN, (double)n, 1, 0));
    }
    /* degenerate arguments */
    px("sr n0d", dsignrank(0.0, 0.0, 0));
    px("sr nneg", psignrank(0.0, -3.0, 1, 0));
    px("sr nnan", dsignrank(NAN, 5.0, 0));
    px("sr xnan", dsignrank(NAN, 5.0, 0));
    px("sr qnnan", qsignrank(0.5, NAN, 1, 0));
    px("sr fracn", psignrank(2.0, 4.5, 1, 0)); /* forceint -> 4 */

    /* ---------------- rank sum ---------------- */
    int pairs[256][2], np = 0;
    for (m = 1; m <= 12; m++)
	for (n = 1; n <= 12; n++) {
	    pairs[np][0] = m; pairs[np][1] = n; np++;
	}
    static const int big[] = {50, 52, 55, 60, 64, 68, 70, 71, 72};
    for (m = 0; m < 9; m++)
	for (n = 0; n < 9; n++) {
	    pairs[np][0] = big[m]; pairs[np][1] = big[n]; np++;
	}
    for (k = 0; k < 16; k++) {
	pairs[np][0] = 50 + (int)(unif() * 23);
	pairs[np][1] = 50 + (int)(unif() * 23);
	np++;
    }
    for (k = 0; k < np; k++) {
	int mm = pairs[k][0], nn = pairs[k][1];
	int u = mm * nn;
	int qs[30], nq = 0, j;
	qs[nq++] = 0; qs[nq++] = 1; qs[nq++] = u / 4;
	qs[nq++] = u / 2 - 1; qs[nq++] = u / 2; qs[nq++] = u / 2 + 1;
	qs[nq++] = (3 * u) / 4; qs[nq++] = u - 1; qs[nq++] = u;
	for (j = 0; j < 14; j++)
	    qs[nq++] = (int)(unif() * (u + 1));
	for (j = 0; j < nq; j++) {
	    int q = qs[j];
	    if (q < 0 || q > u) continue;
	    printf("wx m=%d n=%d q=%d\n", mm, nn, q);
	    px("  d0", dwilcox((double)q, (double)mm, (double)nn, 0));
	    px("  d1", dwilcox((double)q, (double)mm, (double)nn, 1));
	    px("  pLL", pwilcox((double)q, (double)mm, (double)nn, 1, 0));
	    px("  pLU", pwilcox((double)q, (double)mm, (double)nn, 1, 1));
	    px("  pUL", pwilcox((double)q, (double)mm, (double)nn, 0, 0));
	    px("  pUU", pwilcox((double)q, (double)mm, (double)nn, 0, 1));
	    px("  pm1", pwilcox((double)q - 1.0, (double)mm, (double)nn, 1, 0));
	}
	printf("wx-edge m=%d n=%d\n", mm, nn);
	px("  dfrac", dwilcox(1.5, (double)mm, (double)nn, 0));
	px("  dneg", dwilcox(-1.0, (double)mm, (double)nn, 0));
	px("  dbig", dwilcox((double)u + 1.0, (double)mm, (double)nn, 0));
	px("  pneg", pwilcox(-1.0, (double)mm, (double)nn, 1, 0));
	px("  pbig", pwilcox((double)u, (double)mm, (double)nn, 1, 0));
    }
    for (k = 0; k < np; k++) {
	int mm = pairs[k][0], nn = pairs[k][1];
	for (int j = 0; j < (int)(sizeof(ps)/sizeof(ps[0])); j++) {
	    printf("wxq m=%d n=%d p=%a\n", mm, nn, ps[j]);
	    px("  qLL", qwilcox(ps[j], (double)mm, (double)nn, 1, 0));
	    px("  qLU", qwilcox(log(ps[j] > 0 ? ps[j] : 1e-300),
			       (double)mm, (double)nn, 1, 1));
	    px("  qUL", qwilcox(ps[j], (double)mm, (double)nn, 0, 0));
	}
	printf("wxqe m=%d n=%d\n", mm, nn);
	px("  qbadlo", qwilcox(-0.1, (double)mm, (double)nn, 1, 0));
	px("  qnan", qwilcox(NAN, (double)mm, (double)nn, 1, 0));
    }
    px("wx m0", dwilcox(0.0, 0.0, 5.0, 0));
    px("wx nneg", pwilcox(0.0, 5.0, -2.0, 1, 0));
    px("wx mnan", dwilcox(1.0, NAN, 5.0, 0));
    return 0;
}

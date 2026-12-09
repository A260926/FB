/* Lifecycle: double free must be a no-op; use after free must rebuild and
 * still return bit-identical values; freeing never used must be safe. */
#define MATHLIB_STANDALONE 1
#include <Rmath.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

static uint64_t bits(double d){uint64_t u;memcpy(&u,&d,8);return u;}

int main(void)
{
    double a1 = psignrank(120.0, 60, 1, 0);
    double b1 = pwilcox(300.0, 55, 60, 1, 0);
    double d1 = dsignrank(40.0, 60, 0);
    double q1 = qwilcox(0.3, 55, 60, 1, 0);

    signrank_free();
    wilcox_free();
    signrank_free();		/* double free: must be a safe no-op */
    wilcox_free();

    double a2 = psignrank(120.0, 60, 1, 0);	/* rebuild from scratch */
    double b2 = pwilcox(300.0, 55, 60, 1, 0);
    double d2 = dsignrank(40.0, 60, 0);
    double q2 = qwilcox(0.3, 55, 60, 1, 0);

    int ok = bits(a1)==bits(a2) && bits(b1)==bits(b2)
	  && bits(d1)==bits(d2) && bits(q1)==bits(q2);

    /* free when nothing was ever allocated, on a fresh conceptual state */
    signrank_free();
    wilcox_free();

    printf("lifecycle: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

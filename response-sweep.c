#include "cubature.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int integrand_test(unsigned dim, size_t n, const double *x, void *data,
                          unsigned fdim, double *out)
{
    size_t *seen = data;
    *seen += n;
    for (size_t i = 0; i < n; ++i) {
        out[i*fdim] = 1e8 * (1 + sin(7*x[i*dim]));
        out[i*fdim+1] = 1 + cos(33*x[i*dim+1]);
    }
    return 0;
}

int main(void)
{
    double lo[] = {0, 0}, hi[] = {1, 1};
    double v[2], e[2];
    double ref[] = {1e8*(1+(1-cos(7.0))/7.0), 1+sin(33.0)/33.0};
    for (size_t limit=100; limit<=10000; limit*=10) {
        size_t seen=0;
        int p = pcubature_v(2, integrand_test, &seen, 2, lo, hi, limit, 1e-10,
                           1e-7, ERROR_INDIVIDUAL, v, e);
        printf("p limit %zu seen %zu status %d error %.9g %.9g estimate %.9g %.9g\n",
               limit, seen, p, v[0]-ref[0], v[1]-ref[1], e[0], e[1]);
        seen=0;
        int h = hcubature_v(2, integrand_test, &seen, 2, lo, hi, limit, 1e-10,
                           1e-7, ERROR_INDIVIDUAL, v, e);
        printf("h limit %zu seen %zu status %d error %.9g %.9g estimate %.9g %.9g\n",
               limit, seen, h, v[0]-ref[0], v[1]-ref[1], e[0], e[1]);
    }
}

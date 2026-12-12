#include <libnova/transform.h>
#include <libnova/nutation.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

static double batch(int mixed)
{
    double total = 0.0;
    clock_t start = clock();
    for (unsigned i = 0; i < 32000; ++i) {
        struct ln_lnlat_posn point = { (i * 43u % 36000) * .01, (i * 283u % 17000) * .01 - 85.0 };
        struct ln_equ_posn projected;
        double day = mixed ? 2460000.0 + ((i * 92821u) % 45219u) * .13 : 2460000.0;
        ln_get_equ_from_ecl(&point, day, &projected);
        ln_get_ecl_from_equ(&projected, day, &point);
        total += point.lat;
    }
    double elapsed = (double)(clock() - start) / CLOCKS_PER_SEC;
    printf("%s catalog CPU %.6f s (latitude sum %.9f)\n",
           mixed ? "Mixed-date" : "Single-date", elapsed, total);
    return elapsed;
}

int main(void)
{
    const double day = 2460143.25;
    struct ln_lnlat_posn point = { 75.0, -12.0 };
    struct ln_nutation base;
    struct ln_equ_posn before, after;
    ln_get_nutation(day, &base);
    ln_get_equ_from_ecl(&point, day + 0.063, &before);
    ln_get_nutation(day + 1.7, &base);
    ln_get_equ_from_ecl(&point, day + 0.063, &after);
    printf("Catalog order shift %.12g degrees of declination\n", after.dec - before.dec);

    ln_get_nutation(day, &base);
    point.lng = 90.0;
    point.lat = 90.0 - base.ecliptic - 2e-7;
    ln_get_equ_from_ecl(&point, day, &after);
    printf("Polar band expected Dec %.11f, returned %.11f\n", 90.0 - 2e-7, after.dec);
    batch(0);
    batch(1);
    return 0;
}

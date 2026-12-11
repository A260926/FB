// Beta quantile report.
//
// Usage:
//   beta_quantiles                 print the built-in report
//   beta_quantiles a b p [p ...]   print quantiles of Beta(a, b) at the given levels
//
// Each line shows the level p, the quantile x = I^{-1}_p(a, b) and the CDF evaluated
// back at that quantile, I_x(a, b). The last block times a batch of quantiles of the
// kind used for t / F critical values and binomial interval endpoints.

#include <gcem.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>

static void
report(double a, double b, double p)
{
    const double x = gcem::incomplete_beta_inv(a, b, p);
    const double c = gcem::incomplete_beta(a, b, x);
    std::printf("  Beta(%-8g, %-8g)  p=%-7g  quantile=%-24.17g cdf(quantile)=%.17g\n", a, b, p, x, c);
}

int
main(int argc, char** argv)
{
    if (argc >= 4) {
        const double a = std::atof(argv[1]);
        const double b = std::atof(argv[2]);
        for (int i = 3; i < argc; ++i) {
            report(a, b, std::atof(argv[i]));
        }
        return 0;
    }

    std::printf("posterior bands (5%%, 50%%, 95%%):\n");
    const double shapes[][2] = { {3.5, 120.0}, {12.0, 40.0}, {0.04, 75.0}, {2.0, 0.04}, {0.6, 0.6} };
    for (const auto& s : shapes) {
        report(s[0], s[1], 0.05);
        report(s[0], s[1], 0.50);
        report(s[0], s[1], 0.95);
    }

    // batch: two-sided t critical values and binomial interval endpoints
    const int reps = 200;
    volatile double sink = 0;
    int calls = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int r = 0; r < reps; ++r) {
        for (int df = 2; df <= 40; df += 2) {
            sink = sink + gcem::incomplete_beta_inv(df / 2.0, 0.5, 0.05);
            ++calls;
        }
        for (int k = 1; k <= 9; ++k) {
            sink = sink + gcem::incomplete_beta_inv(double(k), double(201 - k), 0.025);
            ++calls;
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
    std::printf("batch: %d quantiles, %.2f us per quantile\n", calls, us / calls);
    return 0;
}

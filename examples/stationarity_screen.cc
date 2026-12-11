// Stationarity screening demo: runs the KPSS and ADF checks of
// StationaryCheckVisitor over a few batches of synthetic metric series
// and prints what the screen would report.
#include <DataFrame/DataFrame.h>
#include <DataFrame/DataFrameStatsVisitors.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <random>
#include <vector>

using namespace hmdf;
using IdxT = unsigned long;

static long  live_bytes { 0 }, peak_bytes { 0 };
static bool  tracking { false };

void *operator new(std::size_t n)  {
    char *p = static_cast<char *>(std::malloc(n + 16));
    if (! p)  throw std::bad_alloc();
    *reinterpret_cast<std::size_t *>(p) = n;
    if (tracking)  {
        live_bytes += long(n);
        if (live_bytes > peak_bytes)  peak_bytes = live_bytes;
    }
    return p + 16;
}
void operator delete(void *q) noexcept  {
    if (! q)  return;
    char *p = static_cast<char *>(q) - 16;
    if (tracking)  live_bytes -= long(*reinterpret_cast<std::size_t *>(p));
    std::free(p);
}
void operator delete(void *q, std::size_t) noexcept  { operator delete(q); }

static std::vector<double>
metric(std::mt19937_64 &g, std::size_t n, double phi, double slope)  {
    std::normal_distribution<double> nd(0.0, 2.0);
    std::vector<double>              v(n);
    double                           e { 0 };

    for (std::size_t i = 0; i < n; ++i)  {
        e = phi * e + nd(g);
        v[i] = 120.0 + slope * double(i) + e;
    }
    return (v);
}

static double kpss_level(const std::vector<double> &v)  {
    std::vector<IdxT>                    idx(v.size());
    StationaryCheckVisitor<double, IdxT> sc { stationary_test::kpss };

    sc.pre();
    sc(idx.begin(), idx.end(), v.begin(), v.end());
    sc.post();
    return (sc.get_kpss_statistic());
}

static double adf(const std::vector<double> &v, std::size_t lag, bool trend)  {
    std::vector<IdxT>                    idx(v.size());
    StationaryCheckVisitor<double, IdxT> sc {
        stationary_test::adf, { .adf_lag = lag, .adf_with_trend = trend } };

    sc.pre();
    sc(idx.begin(), idx.end(), v.begin(), v.end());
    sc.post();
    return (sc.get_adf_statistic());
}

int main()  {
    std::mt19937_64 g { 20261211 };

    std::printf("KPSS screen (share of series flagged non-stationary at 5%%):\n");
    for (const double phi : { 0.0, 0.3, 0.7 })  {
        for (const double slope : { 0.0, 0.02 })  {
            int flagged { 0 };

            for (int r = 0; r < 200; ++r)
                if (kpss_level(metric(g, 500, phi, slope)) <= 0.025)
                    flagged += 1;
            std::printf("  stationary metric  ar=%.1f  trend=%s  n=500  flagged=%5.1f%%\n",
                        phi, slope != 0 ? "yes" : "no ", flagged / 2.0);
        }
    }
    {
        std::normal_distribution<double> nd;
        int                              flagged { 0 };

        for (int r = 0; r < 200; ++r)  {
            std::vector<double> v(800);
            double              s { 0 };

            for (auto &x : v)  { s += nd(g); x = s; }
            if (kpss_level(v) <= 0.025)  flagged += 1;
        }
        std::printf("  random walk                         n=800  flagged=%5.1f%%\n",
                    flagged / 2.0);
    }

    std::printf("\nADF statistic of one counter-like series under constant offsets:\n");
    {
        std::normal_distribution<double> nd(0.0, 300.0);
        std::vector<double>              x(2000);
        double                           s { 0 };

        for (auto &v : x)  { s = 0.9 * s + nd(g); v = std::round(s); }
        for (const double off : { 0.0, 1e4, 1e6, 1e8, 1e10 })  {
            std::vector<double> w(x);

            for (auto &v : w)  v += off;
            std::printf("  offset=%-8g  adf(lag=3)=%.10g  adf(lag=3,trend)=%.10g\n",
                        off, adf(w, 3, false), adf(w, 3, true));
        }
    }

    std::printf("\nPeak heap of one long ADF run:\n");
    {
        auto v = metric(g, 150000, 0.5, 0.0);

        live_bytes = peak_bytes = 0;
        tracking = true;
        const double st = adf(v, 20, true);
        tracking = false;
        std::printf("  n=150000 lag=20 trend  adf=%.5g  peak_heap=%.1f MiB\n",
                    st, double(peak_bytes) / 1048576.0);
    }
    return (0);
}

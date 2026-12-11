// Small standalone benchmark for the C++ core, calling rips_dm the same way
// the Cython binding (pyRipser.pyx) does.
//
//   make -C bench run                 # default: 280 points on a noisy torus
//   ./bench/ripser_bench 320 2 2      # <n_points> <maxdim> <coeff>
#include "../src/ripser/ripser.cpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <random>
#include <sys/resource.h>

static size_t g_news = 0;
void* operator new(size_t n)
{
    ++g_news;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

int main(int argc, char** argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 280;
    int maxdim = argc > 2 ? atoi(argv[2]) : 2;
    int coeff = argc > 3 ? atoi(argv[3]) : 2;

    std::mt19937_64 rng(2024);
    std::uniform_real_distribution<double> U(0, 2 * M_PI);
    std::normal_distribution<double> N(0, 0.08);
    std::vector<std::array<double, 3>> pts(n);
    for (auto& p : pts) {
        double a = U(rng), b = U(rng);
        p = {(2 + std::cos(a)) * std::cos(b) + N(rng),
             (2 + std::cos(a)) * std::sin(b) + N(rng), std::sin(a) + N(rng)};
    }
    // condensed distance matrix, same layout as scipy.spatial.distance.pdist
    std::vector<float> D;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            double s = 0;
            for (int d = 0; d < 3; ++d)
                s += (pts[i][d] - pts[j][d]) * (pts[i][d] - pts[j][d]);
            D.push_back((float) std::sqrt(s));
        }

    size_t news0 = g_news;
    auto t0 = std::chrono::steady_clock::now();
    ripserResults res = rips_dm(D.data(), (int) D.size(), coeff, maxdim,
                                std::numeric_limits<float>::infinity(), 0);
    auto t1 = std::chrono::steady_clock::now();
    size_t news = g_news - news0;

    for (size_t d = 0; d < res.births_and_deaths_by_dim.size(); ++d)
        printf("H%zu: %zu intervals\n", d,
               res.births_and_deaths_by_dim[d].size() / 2);
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    printf("points=%d edges=%d time=%.1f ms heap_allocations=%zu maxrss=%.1f MiB\n",
           n, res.num_edges,
           std::chrono::duration<double, std::milli>(t1 - t0).count(), news,
#ifdef __APPLE__
           ru.ru_maxrss / 1048576.0);
#else
           ru.ru_maxrss / 1024.0);
#endif
    return 0;
}

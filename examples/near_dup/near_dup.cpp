/* Near-duplicate screening demo.
 *
 * One incoming ticket text is compared against a pool of stored tickets with
 * fuzz::CachedRatio / CachedIndel (score_cutoff set), the way a dedup job
 * calls rapidfuzz in its hot loop. Texts are mixed CJK / ASCII and a few
 * hundred to ~1500 code points long.
 *
 * Prints matches, throughput and heap allocations per comparison.
 */
#include <rapidfuzz/fuzz.hpp>
#include <rapidfuzz/distance/Indel.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

static std::atomic<uint64_t> g_allocs{0};
void* operator new(std::size_t n)
{
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ULL + 1) {}
    uint64_t next()
    {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    size_t below(size_t n) { return static_cast<size_t>(next() % n); }
};

static char32_t rand_char(Rng& r)
{
    size_t k = r.below(100);
    if (k < 70) {
        /* skewed pick from a few hundred common CJK ideographs */
        size_t a = r.below(500), b = r.below(500);
        return static_cast<char32_t>(0x4E00 + 7 * (a < b ? a : b));
    }
    if (k < 85) return static_cast<char32_t>('a' + r.below(26));
    if (k < 93) return static_cast<char32_t>('0' + r.below(10));
    if (k < 97) return U' ';
    return static_cast<char32_t>(0x3001 + r.below(3));
}

static std::u32string make_text(Rng& r, size_t len)
{
    std::u32string s;
    s.reserve(len);
    for (size_t i = 0; i < len; ++i)
        s.push_back(rand_char(r));
    return s;
}

static std::u32string mutate(Rng& r, const std::u32string& s, size_t percent)
{
    std::u32string out;
    out.reserve(s.size() + s.size() / 4);
    for (char32_t c : s) {
        if (r.below(1000) < percent * 10) {
            switch (r.below(3)) {
            case 0: break;                                           /* delete */
            case 1: out.push_back(rand_char(r)); break;              /* replace */
            default: out.push_back(c); out.push_back(rand_char(r)); /* insert */
            }
        }
        else
            out.push_back(c);
    }
    return out;
}

int main(int argc, char** argv)
{
    size_t pool = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 2000;
    size_t queries = argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 8;
    double cutoff = 80.0;

    Rng r(20261209);
    std::vector<std::u32string> bases;
    for (size_t i = 0; i < 64; ++i)
        bases.push_back(make_text(r, 250 + r.below(1300)));

    std::vector<std::u32string> stored;
    for (size_t i = 0; i < pool; ++i) {
        const auto& b = bases[r.below(bases.size())];
        stored.push_back(mutate(r, b, 3 + r.below(40)));
    }

    std::vector<std::u32string> incoming;
    for (size_t q = 0; q < queries; ++q)
        incoming.push_back(mutate(r, bases[r.below(bases.size())], 2 + r.below(8)));

    size_t matches = 0;
    uint64_t checksum = 0;
    uint64_t allocs_before = g_allocs.load();
    auto t0 = std::chrono::steady_clock::now();
    uint64_t scorer_allocs = 0;
    for (const auto& q : incoming) {
        uint64_t a0 = g_allocs.load();
        rapidfuzz::fuzz::CachedRatio<char32_t> ratio(q);
        rapidfuzz::CachedIndel<char32_t> indel(q);
        scorer_allocs += g_allocs.load() - a0;
        for (const auto& s : stored) {
            double sc = ratio.similarity(s, cutoff);
            if (sc > 0) {
                ++matches;
                size_t d = indel.distance(s, (q.size() + s.size()) / 5);
                checksum = checksum * 31 + d;
            }
        }
    }
    auto t1 = std::chrono::steady_clock::now();
    uint64_t loop_allocs = g_allocs.load() - allocs_before - scorer_allocs;

    double secs = std::chrono::duration<double>(t1 - t0).count();
    size_t comparisons = pool * queries;
    std::printf("comparisons            %zu\n", comparisons);
    std::printf("matches (ratio >= %.0f)  %zu  checksum %llu\n", cutoff, matches,
                static_cast<unsigned long long>(checksum));
    std::printf("elapsed                %.3f s\n", secs);
    std::printf("throughput             %.0f comparisons/s\n", static_cast<double>(comparisons) / secs);
    std::printf("heap allocs/compare    %.3f\n", static_cast<double>(loop_allocs) / static_cast<double>(comparisons));
    return 0;
}

// Comprehensive randomized acceptance check + benchmark for the shard rollup task.
#include <hll.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace datasketches;
using Clock = std::chrono::steady_clock;

struct Shard { uint8_t lg; uint64_t lo; uint64_t hi; }; // id range [lo, hi)

static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

static std::vector<uint8_t> build_image(const Shard& s, target_hll_type tt = HLL_4) {
  hll_sketch sk(s.lg, tt);
  for (uint64_t id = s.lo; id < s.hi; ++id) sk.update(id);
  return sk.serialize_compact();
}

static uint64_t exact_union(std::vector<Shard> ss) {
  std::sort(ss.begin(), ss.end(), [](const Shard& a, const Shard& b) { return a.lo < b.lo; });
  uint64_t total = 0, hi = 0;
  for (auto& s : ss) {
    uint64_t lo = std::max(s.lo, hi);
    if (s.hi > lo) { total += s.hi - lo; hi = s.hi; }
  }
  return total;
}

// The exact rollup pattern used by examples/shard_rollup/rollup_report.cpp.
static double stock_rollup(const std::vector<std::vector<uint8_t>>& imgs,
                           const std::vector<size_t>& order, uint8_t lg_max) {
  hll_union u(lg_max);
  for (size_t i : order) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
  auto result = u.get_result(HLL_4);
  auto bytes = result.serialize_compact();
  return hll_sketch::deserialize(bytes.data(), bytes.size()).get_estimate();
}

static std::vector<size_t> permutation(std::mt19937_64& rng, size_t n) {
  std::vector<size_t> p(n);
  for (size_t i = 0; i < n; ++i) p[i] = i;
  std::shuffle(p.begin(), p.end(), rng);
  return p;
}

int main(int argc, char** argv) {
  const int trials = argc > 1 ? std::atoi(argv[1]) : 60;
  std::mt19937_64 rng(20261211);

  double sum_abs_re = 0; double sum_signed_re = 0; double max_abs_re = 0;
  double worst_order_diff = 0; double worst_iso_diff = 0;
  double max_size_ratio = 0;
  int size_cases = 0;

  // ---- Criterion 1/2/3/5 across randomized combos ----
  for (int t = 0; t < trials; ++t) {
    const int n = 2 + rng() % 11; // 2..12 shards
    const bool mixed = (rng() % 2 == 0);
    const uint8_t lg_common = 12 + rng() % 3; // 12..14 for same-precision family
    std::vector<Shard> shards;
    std::vector<std::vector<uint8_t>> imgs;
    // universe of ids ~ up to 400k; ranges overlap heavily sometimes
    const uint64_t universe = 120000 + rng() % 300000;
    for (int i = 0; i < n; ++i) {
      uint8_t lg;
      if (mixed) lg = 10 + rng() % 5;            // 10..14
      else lg = lg_common;
      // skew: mostly medium/large, occasionally tiny
      uint64_t len;
      const int kind = rng() % 10;
      if (kind < 2) len = 20 + rng() % 400;          // tiny shard
      else if (kind < 5) len = 2000 + rng() % 20000; // small
      else len = 20000 + rng() % 180000;             // big
      uint64_t lo = rng() % universe;
      uint64_t hi = lo + len;
      if (hi > universe + 60000) hi = universe + 60000;
      shards.push_back({lg, lo, hi});
      imgs.push_back(build_image(shards.back()));
    }
    uint64_t exact = exact_union(shards);
    uint8_t lg_max = 0; for (auto& s : shards) lg_max = std::max(lg_max, s.lg);

    auto order0 = permutation(rng, n);
    double e0 = stock_rollup(imgs, order0, lg_max);
    double e1 = stock_rollup(imgs, [&]{ auto p = order0; std::reverse(p.begin(), p.end()); return p; }(), lg_max);
    double order_diff = std::fabs(e0 - e1) / std::max(1.0, e0);
    worst_order_diff = std::max(worst_order_diff, order_diff);

    // a few extra random orders for the order criterion
    for (int k = 0; k < 4; ++k) {
      auto p = permutation(rng, n);
      double e = stock_rollup(imgs, p, lg_max);
      worst_order_diff = std::max(worst_order_diff, std::fabs(e - e0) / std::max(1.0, e0));
    }

    double re = std::fabs(e0 / (double)exact - 1.0);
    sum_abs_re += re; sum_signed_re += e0 / exact - 1.0; max_abs_re = std::max(max_abs_re, re);

    // size criterion: output HLL4 image vs register bytes at result lgK (== min seen for stock union)
    {
      hll_union u(lg_max);
      for (size_t i : order0) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
      auto r = u.get_result(HLL_4);
      auto bytes = r.serialize_compact();
      uint8_t lg_out = r.get_lg_config_k();
      double reg_bytes = double(1u << (lg_out - 1)); // HLL_4 register nibble bytes
      double ratio = bytes.size() / reg_bytes;
      max_size_ratio = std::max(max_size_ratio, ratio);
      ++size_cases;
    }

    // criterion 3: same-precision family -> union composite vs single-stream composite
    if (!mixed) {
      hll_sketch single(lg_common, HLL_4);
      for (auto& s : shards) for (uint64_t id = s.lo; id < s.hi; ++id) single.update(id);
      hll_union u(lg_common);
      for (size_t i : order0) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
      auto merged = u.get_result(HLL_4);
      double du = merged.get_composite_estimate();
      double ds = single.get_composite_estimate();
      worst_iso_diff = std::max(worst_iso_diff, std::fabs(du - ds) / std::max(1.0, ds));
      // also literal get_estimate() comparison for awareness
      double ge_u = merged.get_estimate();
      double ge_s = single.get_estimate();
      if (t < 5) std::printf("  [iso] trial %d lg=%d unionComp=%.3f singleComp=%.3f d=%.2e | getEst U=%.3f S=%.3f d=%.2e\n",
                             t, (int)lg_common, du, ds, std::fabs(du-ds)/ds, ge_u, ge_s, std::fabs(ge_u-ge_s)/ge_s);
    }

    if (t < 12 || re > 0.03)
      std::printf("trial %3d n=%2d mixed=%d minLg=%d maxLg=%d exact=%8llu est=%11.1f RE=%+6.2f%% orderD=%.1e sizeR=%.3f\n",
                  t, n, mixed ? 1 : 0,
                  [&]{ uint8_t m=21; for(auto&s:shards) m=std::min(m,s.lg); return (int)m; }(),
                  (int)lg_max, (unsigned long long)exact, e0, 100.0*(e0/exact-1), order_diff, max_size_ratio);
  }

  std::printf("\n==== randomized suite (%d trials) ====\n", trials);
  std::printf("mean |relative error| = %.4f%%   mean signed = %+.4f%%   max |RE| = %.2f%%\n",
              100*sum_abs_re/trials, 100*sum_signed_re/trials, 100*max_abs_re);
  std::printf("worst order rel diff   = %.3e (limit 1e-9)\n", worst_order_diff);
  std::printf("worst iso composite d  = %.3e (limit 1e-12)\n", worst_iso_diff);
  std::printf("worst size ratio       = %.4f (limit 1.4) over %d cases\n", max_size_ratio, size_cases);

  // ---- Criterion 4: benchmark stock rollup on a fixed heavy workload ----
  const int M = 256;
  std::vector<Shard> bshards;
  std::vector<std::vector<uint8_t>> bimgs;
  for (int i = 0; i < M; ++i) {
    uint8_t lg = 12 + (i % 3); // 12..14
    uint64_t lo = (uint64_t)(i * 37000) % 5000000;
    uint64_t len = 40000 + (i % 7) * 15000; // 40k..130k
    bshards.push_back({lg, lo, lo + len});
    bimgs.push_back(build_image(bshards.back()));
  }
  std::vector<size_t> border(M);
  for (int i = 0; i < M; ++i) border[i] = i;
  const int REP = 20;
  double t0 = now_s();
  volatile double sink = 0;
  for (int r = 0; r < REP; ++r) sink += stock_rollup(bimgs, border, 14);
  double stock_dt = (now_s() - t0) / REP;
  std::printf("\n==== benchmark: %d shards, stock rollup avg %.3f ms/run (sink=%g) ====\n",
              M, stock_dt * 1e3, (double)sink);
  return 0;
}

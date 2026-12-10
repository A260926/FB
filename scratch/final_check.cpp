// Final validation for shard_rollup.hpp + the SIMD library merge kernel.
#include "shard_rollup.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using namespace datasketches;
using Clock = std::chrono::steady_clock;
static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

struct Shard { uint8_t lg; uint64_t lo, hi; };

static std::vector<uint8_t> image_of(const Shard& s) {
  hll_sketch sk(s.lg, HLL_4);
  for (uint64_t id = s.lo; id < s.hi; ++id) sk.update(id);
  return sk.serialize_compact();
}

static uint64_t exact_union(std::vector<Shard> ss) {
  std::sort(ss.begin(), ss.end(), [](const Shard& a, const Shard& b) { return a.lo < b.lo; });
  uint64_t total = 0, hi = 0;
  for (auto& s : ss) { uint64_t lo = std::max(s.lo, hi); if (s.hi > lo) { total += s.hi - lo; hi = s.hi; } }
  return total;
}

static double stock_rollup(const std::vector<std::vector<uint8_t>>& imgs, const std::vector<size_t>& order, uint8_t lgmax) {
  hll_union u(lgmax);
  for (size_t i : order) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
  auto r = u.get_result(HLL_4);
  auto b = r.serialize_compact();
  return hll_sketch::deserialize(b.data(), b.size()).get_estimate();
}

static std::vector<uint8_t> read_hll4_regs(const std::vector<uint8_t>& img) {
  const uint8_t lg = img[3]; const uint32_t K = 1u << lg; const uint8_t cmin = img[6];
  uint32_t auxCount = 0; std::memcpy(&auxCount, img.data() + 36, 4);
  std::vector<uint8_t> aux(K, 0);
  const uint8_t* ap = img.data() + 40 + (K >> 1);
  for (uint32_t a = 0; a < auxCount; ++a) {
    uint32_t c; std::memcpy(&c, ap + 4*a, 4);
    aux[HllUtil<>::getLow26(c) & (K-1)] = HllUtil<>::getValue(c);
  }
  std::vector<uint8_t> regs(K);
  for (uint32_t i = 0; i < K; ++i) {
    uint8_t nib = img[40 + (i >> 1)];
    nib = (i & 1) ? (nib >> 4) : (nib & 0x0f);
    regs[i] = (nib == 0x0f) ? aux[i] : (uint8_t)(nib + cmin);
  }
  return regs;
}

int main() {
  std::mt19937_64 rng(99);
  volatile double sink = 0;
  double max_est_diff = 0, max_order_byte_diff = 0;
  double max_fast_diff = 0, max_fallback_diff = 0;
  double sum_re = 0; int trials = 300;
  int fast_path_count = 0;
  double max_size_ratio = 0;

  for (int t = 0; t < trials; ++t) {
    const int n = 1 + rng() % 10;
    const int family = t % 4;
    std::vector<Shard> ss;
    std::vector<std::vector<uint8_t>> imgs;
    const uint64_t universe = 5000 + rng() % 400000;
    for (int i = 0; i < n; ++i) {
      uint8_t lg;
      if (family == 0) lg = (uint8_t)(12 + rng() % 3);          // same precision 12..14
      else if (family == 1) lg = (uint8_t)(10 + rng() % 5);     // mixed 10..14
      else if (family == 2) lg = (uint8_t)(8 + rng() % 9);      // wider 8..16 stress
      else lg = (uint8_t)(10 + rng() % 5);
      uint64_t len;
      int k = rng() % 10;
      if (k < 2) len = 5 + rng() % 300;                          // tiny (may stay LIST/SET!)
      else if (k < 5) len = 500 + rng() % 8000;
      else len = 10000 + rng() % 120000;
      uint64_t lo = rng() % universe;
      ss.push_back({lg, lo, lo + len});
      imgs.push_back(image_of(ss.back()));
    }
    uint8_t lgmax = 0; for (auto& s : ss) lgmax = std::max(lgmax, s.lg);
    uint64_t exact = exact_union(ss);

    std::vector<size_t> order(n); for (int i=0;i<n;++i) order[i]=i;
    std::shuffle(order.begin(), order.end(), rng);
    double est_stock = stock_rollup(imgs, order, lgmax);

    auto fr = rollup_shard_images(imgs, lgmax);
    if (fr.fast_path) ++fast_path_count;
    double d = std::fabs(fr.estimate - est_stock) / std::max(1.0, est_stock);
    max_est_diff = std::max(max_est_diff, d);
    if (fr.fast_path) max_fast_diff = std::max(max_fast_diff, d);
    else max_fallback_diff = std::max(max_fallback_diff, d);
    if (d > 1e-6) {
      std::printf("BIGDIFF trial %d family=%d fast=%d n=%d lgmax=%d d=%.3e frEst=%.3f stockEst=%.3f\n  lgs:",
                  t, family, fr.fast_path?1:0, n, (int)lgmax, d, fr.estimate, est_stock);
      for (auto& s : ss) std::printf(" %d", (int)s.lg);
      std::printf("\n  sizes:");
      for (auto& im : imgs) std::printf(" %zu", im.size());
      std::printf("\n");
    }
    double re = std::fabs(fr.estimate / (double)exact - 1.0);
    sum_re += re;
    uint32_t reg_bytes = 1u << (fr.lg_k - 1);
    max_size_ratio = std::max(max_size_ratio, double(fr.image.size()) / reg_bytes);

    // order invariance: permuted input copies
    std::vector<std::vector<uint8_t>> perm;
    for (size_t i : order) perm.push_back(imgs[i]);
    auto fr2 = rollup_shard_images(perm, lgmax);
    if (fr.fast_path && fr2.fast_path) {
      if (fr2.image != fr.image) {
        max_order_byte_diff = 1.0;
        std::printf("FAST ORDER BYTE MISMATCH trial %d\n", t);
      }
    } else {
      double od = std::fabs(fr2.estimate - fr.estimate) / std::max(1.0, fr.estimate);
      if (od > 1e-9) std::printf("FALLBACK ORDER DIFF trial %d: %.3e (%.3f vs %.3f)\n", t, od, fr.estimate, fr2.estimate);
    }

    // register equivalence fast image vs stock result image (when both HLL4)
    if (fr.fast_path) {
      hll_union u(lgmax);
      for (size_t i : order) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
      auto sr = u.get_result(HLL_4);
      auto simg = sr.serialize_compact();
      if (simg[0] == 10 && (simg[7] & 3) == 2 && ((simg[7]>>2)&3)==0 && simg[3]==fr.lg_k) {
        auto rf = read_hll4_regs(fr.image);
        auto rs = read_hll4_regs(simg);
        if (rf != rs) {
          uint32_t mm = 0; for (size_t i=0;i<rf.size();++i) mm += rf[i]!=rs[i];
          std::printf("REG MISMATCH trial %d: %u/%zu\n", t, mm, rf.size());
        }
      }
    }

    // two-level rollup on selected trials
    if (t % 25 == 0 && n >= 4) {
      const int groups = 3;
      std::vector<std::vector<uint8_t>> level1;
      for (int g = 0; g < groups; ++g) {
        std::vector<std::vector<uint8_t>> gi;
        for (int i = 0; i < n; ++i) if (i % groups == g) gi.push_back(imgs[i]);
        if (!gi.empty()) { auto gr = rollup_shard_images(gi, lgmax); level1.push_back(gr.image); }
      }
      auto daily = rollup_shard_images(level1, lgmax);
      double d2 = std::fabs(daily.estimate - fr.estimate) / std::max(1.0, fr.estimate);
      if (d2 > 1e-12) std::printf("TWO-LEVEL DIFF trial %d: %.3e (daily=%.3f direct=%.3f)\n", t, d2, daily.estimate, fr.estimate);
      if (t < 5) std::printf("two-level trial %d: exact=%llu direct=%.1f (%.2f%%) daily=%.1f (%.2f%%)\n",
                             t, (unsigned long long)exact, fr.estimate, 100*(fr.estimate/exact-1),
                             daily.estimate, 100*(daily.estimate/exact-1));
    }
  }

  std::printf("\n==== final_check (%d trials, fast_path %d) ====\n", trials, fast_path_count);
  std::printf("mean |RE| fast rollup      = %.4f%%\n", 100*sum_re/trials);
  std::printf("max est rel diff fast-vs-stock = %.3e (fast-path %.3e, fallback %.3e; want <=1e-12)\n",
              max_est_diff, max_fast_diff, max_fallback_diff);
  std::printf("order byte mismatch flag       = %.1f (0 = identical images)\n", max_order_byte_diff);
  std::printf("worst image/HLL4-regbytes ratio= %.4f (limit 1.4)\n", max_size_ratio);

  // ---- benchmark: stock pattern vs production fast API ----
  for (int kind = 0; kind < 2; ++kind) {
    const int M = 512;
    std::vector<std::vector<uint8_t>> imgs;
    std::mt19937_64 br(5);
    for (int i = 0; i < M; ++i) {
      uint8_t lg = kind == 0 ? 12 : (uint8_t)(10 + br() % 5);
      uint64_t lo = (uint64_t)(i * 29000) % 8000000;
      uint64_t len = 30000 + (i % 9) * 12000;
      hll_sketch sk(lg, HLL_4);
      for (uint64_t id = lo; id < lo + len; ++id) sk.update(id);
      imgs.push_back(sk.serialize_compact());
    }
    std::vector<size_t> ord(M); for (int i=0;i<M;++i) ord[i]=i;
    const int REP = 60;
    double ts=0, tf=0;
    for (int r=0;r<REP;++r) {
      double t0=now_s(); sink += stock_rollup(imgs, ord, 14); double t1=now_s();
      auto fr = rollup_shard_images(imgs, 14); sink += fr.estimate; double t2=now_s();
      ts += t1-t0; tf += t2-t1;
    }
    std::printf("BENCH kind=%d M=%d stock=%.4fms fast=%.4fms ratio=%.3f (target <0.30)\n",
                kind, M, 1e3*ts/REP, 1e3*tf/REP, tf/ts);
  }
  std::printf("sink=%g\n", (double)sink);
  return 0;
}

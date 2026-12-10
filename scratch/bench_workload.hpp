// Shared deterministic workload for rollup performance comparisons.
#ifndef BENCH_WORKLOAD_HPP
#define BENCH_WORKLOAD_HPP
#include <hll.hpp>
#include <cstdint>
#include <random>
#include <vector>

using namespace datasketches;

struct BenchWorkload {
  std::vector<std::vector<uint8_t>> images;
  uint8_t lg_max;
  int M;
};

// kind 0: all lg12 (same precision); kind 1: lg 10..14 random mixed;
// kind 2: lg 12..14 cycling (the example's fleet-upgrade shape);
// kind 3: lg 10..14 mixed, all shards mature HLL mode (len >= 5000);
// kind 4: all lg12 with skew, every shard mature HLL (len >= 1000).
static BenchWorkload build_workload(int M, int kind, uint64_t seed = 20261211) {
  std::mt19937_64 rng(seed);
  BenchWorkload w;
  w.M = M;
  w.lg_max = 14;
  w.images.reserve(M);
  for (int i = 0; i < M; ++i) {
    uint8_t lg;
    if (kind == 0) lg = 12;
    else if (kind == 2) lg = (uint8_t)(12 + (i % 3));
    else if (kind == 4) lg = 12;
    else lg = (uint8_t)(10 + rng() % 5);
    // skew: most shards medium-large, a few quiet ones
    uint64_t len;
    int bucket = rng() % 10;
    if (kind == 3) {
      len = 5000 + rng() % 155000; // all past SET->HLL promotion at every lg 10..14
    } else if (kind == 4) {
      if (bucket < 2) len = 1000 + rng() % 2000; // quiet but HLL at lg12 (threshold ~384)
      else if (bucket < 5) len = 8000 + rng() % 40000;
      else len = 40000 + rng() % 120000;
    } else if (bucket < 2) len = 300 + rng() % 4000;
    else if (bucket < 5) len = 8000 + rng() % 40000;
    else len = 40000 + rng() % 120000;
    uint64_t lo = (uint64_t)(i * 37000 + (rng() % 1000)) % 8000000;
    hll_sketch sk(lg, HLL_4);
    for (uint64_t id = lo; id < lo + len; ++id) sk.update(id);
    w.images.push_back(sk.serialize_compact());
  }
  return w;
}

// The exact rollup pattern shipped in examples/shard_rollup/rollup_report.cpp.
static double stock_rollup_pattern(const std::vector<std::vector<uint8_t>>& images, uint8_t lg_max) {
  hll_union u(lg_max);
  for (const auto& image : images) {
    u.update(hll_sketch::deserialize(image.data(), image.size()));
  }
  auto result = u.get_result(HLL_4);
  auto bytes = result.serialize_compact();
  return hll_sketch::deserialize(bytes.data(), bytes.size()).get_estimate();
}
#endif

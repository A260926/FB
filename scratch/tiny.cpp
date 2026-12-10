// Focused: tiny LIST/SET shards + order dependence through the public union.
#include <hll.hpp>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <random>

using namespace datasketches;

static std::vector<uint8_t> img(uint8_t lg, uint64_t lo, uint64_t n, target_hll_type tt = HLL_4) {
  hll_sketch sk(lg, tt);
  for (uint64_t i = 0; i < n; ++i) sk.update(lo + i);
  return sk.serialize_compact();
}

static double roll(const std::vector<std::vector<uint8_t>>& imgs, std::vector<size_t> ord, uint8_t lgmax,
                   const char* tag) {
  hll_union u(lgmax);
  for (size_t i : ord) {
    auto sk = hll_sketch::deserialize(imgs[i].data(), imgs[i].size());
    std::printf("    shard %zu: mode=%d tgt=%d lg=%d bytes=%zu\n", i,
                (int)(imgs[i][7] & 3), (int)((imgs[i][7] >> 2) & 3), (int)sk.get_lg_config_k(), imgs[i].size());
    u.update(std::move(sk));
  }
  auto r = u.get_result(HLL_4);
  auto b = r.serialize_compact();
  auto rd = hll_sketch::deserialize(b.data(), b.size());
  std::printf("  %s: result lg=%d mode=%d imgBytes=%zu est=%.6f composite=%.6f\n", tag,
              (int)rd.get_lg_config_k(), (int)(b[7] & 3), b.size(), rd.get_estimate(), rd.get_composite_estimate());
  return rd.get_estimate();
}

int main() {
  // combo A: genuinely tiny shards (LIST/SET) at lg12 + one big HLL
  {
    std::printf("== A: tiny 10/50/200 + big 50000, all lg12, lgmax=12 ==\n");
    std::vector<std::vector<uint8_t>> imgs = {
      img(12, 0, 10), img(12, 100, 50), img(12, 500, 200), img(12, 100000, 50000)};
    double f = roll(imgs, {0,1,2,3}, 12, "fwd");
    double r = roll(imgs, {3,2,1,0}, 12, "rev");
    std::printf("  order rel diff=%.3e\n", std::fabs(f-r)/std::max(1.0,f));
  }
  // combo B: tiny shards at mixed lg 10/11/12 plus big lg14
  {
    std::printf("== B: tiny mixed lg + big lg14, lgmax=14 ==\n");
    std::vector<std::vector<uint8_t>> imgs = {
      img(10, 0, 30), img(11, 1000, 120), img(12, 5000, 300), img(14, 200000, 80000)};
    double f = roll(imgs, {0,1,2,3}, 14, "fwd");
    double r = roll(imgs, {3,2,1,0}, 14, "rev");
    std::printf("  fwd=%.3f rev=%.3f order rel diff=%.3e\n", f, r, std::fabs(f-r)/std::max(1.0,f));
  }
  // combo C: all tiny, total coupons < SET threshold
  {
    std::printf("== C: all tiny (7+13+25), lg12 ==\n");
    std::vector<std::vector<uint8_t>> imgs = {img(12,0,7), img(12,100,13), img(12,500,25)};
    double f = roll(imgs, {0,1,2}, 12, "fwd");
    double r = roll(imgs, {2,1,0}, 12, "rev");
    hll_sketch single(12, HLL_4);
    for (auto [lo,n] : std::vector<std::pair<uint64_t,uint64_t>>{{0,7},{100,13},{500,25}})
      for (uint64_t i=0;i<n;++i) single.update(lo+i);
    std::printf("  fwd=%.6f rev=%.6f single est=%.6f composite=%.6f orderDiff=%.3e\n",
                f, r, single.get_estimate(), single.get_composite_estimate(), std::fabs(f-r)/std::max(1.0,f));
  }
  return 0;
}

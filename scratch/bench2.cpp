// Stage-level profiling of the stock rollup pipeline at scale.
#include <hll.hpp>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace datasketches;
using Clock = std::chrono::steady_clock;
static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

struct Shard { uint8_t lg; uint64_t lo; uint64_t len; };

int main() {
  volatile double sink = 0;
  for (int M : {64, 256, 1024, 4096}) {
    std::vector<Shard> ss;
    std::vector<std::vector<uint8_t>> imgs;
    for (int i = 0; i < M; ++i) {
      uint8_t lg = (uint8_t)(12 + (i % 3));
      uint64_t lo = (uint64_t)(i * 37000) % 5000000;
      uint64_t len = 40000 + (i % 7) * 15000;
      hll_sketch sk(lg, HLL_4);
      for (uint64_t id = lo; id < lo + len; ++id) sk.update(id);
      ss.push_back({lg, lo, len});
      imgs.push_back(sk.serialize_compact());
    }
    const int REP = 5;
    double t_deser = 0, t_union = 0, t_result = 0, t_ser = 0, t_rd = 0, t_all = 0;
    volatile double sink = 0;
    for (int r = 0; r < REP; ++r) {
      double t0 = now_s();
      std::vector<hll_sketch> sks;
      sks.reserve(M);
      for (auto& im : imgs) sks.emplace_back(hll_sketch::deserialize(im.data(), im.size()));
      double t1 = now_s();
      hll_union u(14);
      for (auto& sk : sks) u.update(sk);
      double t2 = now_s();
      auto res = u.get_result(HLL_4);
      double t3 = now_s();
      auto bytes = res.serialize_compact();
      double t4 = now_s();
      auto rd = hll_sketch::deserialize(bytes.data(), bytes.size());
      sink += rd.get_estimate();
      double t5 = now_s();
      t_deser += t1 - t0; t_union += t2 - t1; t_result += t3 - t2; t_ser += t4 - t3; t_rd += t5 - t4; t_all += t5 - t0;
    }
    std::printf("M=%4d imgBytes=%8zu  all=%7.3fms  deser=%6.3f union=%6.3f result=%6.3f ser=%6.3f redeser=%6.3f\n",
                M, imgs[0].size() * 0 + [&]{ size_t s=0; for(auto&i:imgs)s+=i.size(); return s; }(),
                1e3*t_all/REP, 1e3*t_deser/REP, 1e3*t_union/REP, 1e3*t_result/REP, 1e3*t_ser/REP, 1e3*t_rd/REP);
  }
  std::printf("sink=%g\n", (double)sink);
  return 0;
}

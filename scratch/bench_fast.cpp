// Times the production fast rollup API against the same workload.
#include "shard_rollup.hpp"
#include "bench_workload.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>

using Clock = std::chrono::steady_clock;
static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

int main(int argc, char** argv) {
  int M = argc > 1 ? std::atoi(argv[1]) : 1024;
  int kind = argc > 2 ? std::atoi(argv[2]) : 1;
  int rep = argc > 3 ? std::atoi(argv[3]) : 20;
  auto w = build_workload(M, kind);
  volatile double sink = 0;
  auto warm = rollup_shard_images(w.images, w.lg_max);
  sink += warm.estimate;
  double t0 = now_s();
  for (int r = 0; r < rep; ++r) {
    auto res = rollup_shard_images(w.images, w.lg_max);
    sink += res.estimate;
  }
  double dt = (now_s() - t0) / rep;
  size_t bytes = 0; for (auto& im : w.images) bytes += im.size();
  std::printf("FAST   M=%d kind=%d rep=%d imgMB=%.2f avg=%.4f ms/run fastPath=%d lg=%d imgBytes=%zu ratioReg=%.4f (sink=%g)\n",
              M, kind, rep, bytes / 1e6, dt * 1e3, warm.fast_path ? 1 : 0, (int)warm.lg_k,
              warm.image.size(), double(warm.image.size()) / (1u << (warm.lg_k - 1)), (double)sink);
  return 0;
}

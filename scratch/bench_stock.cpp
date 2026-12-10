// Times the stock example rollup pattern; compiles against either baseline or current headers.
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
  // warmup
  sink += stock_rollup_pattern(w.images, w.lg_max);
  double t0 = now_s();
  for (int r = 0; r < rep; ++r) sink += stock_rollup_pattern(w.images, w.lg_max);
  double dt = (now_s() - t0) / rep;
  size_t bytes = 0; for (auto& im : w.images) bytes += im.size();
  std::printf("STOCK  M=%d kind=%d rep=%d imgMB=%.2f avg=%.4f ms/run  (sink=%g)\n",
              M, kind, rep, bytes / 1e6, dt * 1e3, (double)sink);
  return 0;
}

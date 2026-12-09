// Line-by-line conversion benchmark: feeds every line of a UTF-8 text file
// through opencc::SimpleConverter, the way the message gateway calls it, and
// prints throughput, CPU cost and heap activity of the conversion loop.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <new>
#include <string>
#include <vector>
#include <sys/resource.h>
#if defined(__APPLE__)
#include <libproc.h>
#include <unistd.h>
#endif

#include "SimpleConverter.hpp"

static bool counting = false;
static uint64_t heapCalls = 0;

void* operator new(std::size_t n) {
  if (counting) heapCalls++;
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n) {
  if (counting) heapCalls++;
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  if (counting) heapCalls++;
  return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  if (counting) heapCalls++;
  return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static double cpuSeconds() {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec +
         ru.ru_stime.tv_usec / 1e6;
}

static uint64_t retiredInstructions() {
#if defined(__APPLE__)
  rusage_info_v4 ri;
  if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t*)&ri) == 0)
    return ri.ri_instructions;
#endif
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr,
                 "usage: %s <config.json> <dictionary dir> <input.txt> "
                 "[output.txt]\n",
                 argv[0]);
    return 2;
  }
  std::vector<std::string> lines;
  {
    std::ifstream in(argv[3], std::ios::binary);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
  }
  uint64_t bytes = 0;
  for (const auto& l : lines) bytes += l.size();

  opencc::SimpleConverter converter(argv[1],
                                    std::vector<std::string>{argv[2]});
  for (size_t i = 0; i < lines.size() && i < 64; i++)
    (void)converter.Convert(lines[i]);

  std::vector<std::string> results;
  results.reserve(lines.size());
  const double c0 = cpuSeconds();
  const uint64_t i0 = retiredInstructions();
  const auto t0 = std::chrono::steady_clock::now();
  counting = true;
  for (const auto& l : lines) {
    std::string converted = converter.Convert(l);
    counting = false;
    results.push_back(std::move(converted));
    counting = true;
  }
  counting = false;
  const auto t1 = std::chrono::steady_clock::now();
  const uint64_t i1 = retiredInstructions();
  const double c1 = cpuSeconds();

  if (argc > 4) {
    FILE* out = std::fopen(argv[4], "wb");
    if (out) {
      for (const auto& r : results) {
        std::fwrite(r.data(), 1, r.size(), out);
        std::fputc('\n', out);
      }
      std::fclose(out);
    }
  }
  const double wall = std::chrono::duration<double>(t1 - t0).count();
  std::printf("lines            %zu\n", lines.size());
  std::printf("input            %.2f MiB\n", bytes / 1048576.0);
  std::printf("wall             %.3f s (%.2f MiB/s)\n", wall,
              bytes / 1048576.0 / wall);
  std::printf("cpu              %.3f s\n", c1 - c0);
  if (i1 > i0)
    std::printf("instructions     %.1f per input byte\n",
                double(i1 - i0) / bytes);
  std::printf("heap allocations %.2f per line\n",
              double(heapCalls) / lines.size());
  return 0;
}

/*
 * progressive_fuzz_driver.cc - Offline driver for the libFuzzer entry points
 * exported by progressive_fuzzer.cc.
 *
 * A real libFuzzer build supplies main() itself; this file exists so the
 * harness can be built and exercised with only the toolchain in this tree.
 * It feeds each command-line file through LLVMFuzzerTestOneInput and, when
 * invoked with --mutate, drives LLVMFuzzerCustomMutator in a fixed-seed loop
 * to validate the MaxSize handling offline.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
extern "C" size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size,
                                          size_t max_size, unsigned int seed);

static std::vector<uint8_t> read_file(const char *path)
{
  std::ifstream f(path, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  const std::string &s = ss.str();
  return std::vector<uint8_t>(s.begin(), s.end());
}

int main(int argc, char **argv)
{
  if (argc >= 2 && std::string(argv[1]) == "--mutate") {
    if (argc < 3) {
      fprintf(stderr, "usage: %s --mutate FILE [iterations]\n", argv[0]);
      return 2;
    }
    std::vector<uint8_t> buf = read_file(argv[2]);
    int iterations = argc >= 4 ? atoi(argv[3]) : 64;
    const size_t kMaxSize = 1u << 20;
    buf.resize(kMaxSize);
    size_t size = read_file(argv[2]).size();
    for (int i = 0; i < iterations; i++) {
      size = LLVMFuzzerCustomMutator(buf.data(), size, kMaxSize,
                                     (unsigned int)(i + 1));
      if (size > kMaxSize) {
        fprintf(stderr, "mutator exceeded MaxSize\n");
        return 1;
      }
      LLVMFuzzerTestOneInput(buf.data(), size);
    }
    printf("MUTATE-DRIVER iterations=%d last_size=%zu\n", iterations, size);
    return 0;
  }

  for (int i = 1; i < argc; i++) {
    std::vector<uint8_t> data = read_file(argv[i]);
    LLVMFuzzerTestOneInput(data.data(), data.size());
    printf("FUZZ-DRIVER consumed %s (%zu bytes)\n", argv[i], data.size());
  }
  return 0;
}

/**
 * Copyright (c) 2016-present, Facebook, Inc.
 * All rights reserved.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// Negative-sampling diagnostics: builds the negative-sampling loss for a
// vocabulary, draws negatives the way a training thread does, and prints how
// often each word-count class was drawn.
//
//   negstats zipf <vocab-size> [samples]
//   negstats file <counts.txt> [samples]     (one word count per line)

#include <sys/resource.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "densematrix.h"
#include "loss.h"

using namespace fasttext;

namespace {

class NegativeSampler : public NegativeSamplingLoss {
 public:
  NegativeSampler(
      std::shared_ptr<Matrix>& wo,
      const std::vector<int64_t>& counts)
      : NegativeSamplingLoss(wo, 5, counts) {}
  int32_t next(int32_t target, std::minstd_rand& rng) {
    return getNegative(target, rng);
  }
};

double cpuSeconds() {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6;
}

long maxRssMiB() {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
  return ru.ru_maxrss / (1024 * 1024);
#else
  return ru.ru_maxrss / 1024;
#endif
}

int countClass(int64_t c) {
  if (c <= 16) {
    return (int)c;
  }
  int b = 0;
  while (c > 1) {
    c >>= 1;
    b++;
  }
  return 100 + b;
}

std::string className(int k) {
  if (k < 100) {
    return std::to_string(k);
  }
  int b = k - 100;
  return std::to_string(1LL << b) + "-" + std::to_string((1LL << (b + 1)) - 1);
}

} // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(
        stderr,
        "usage: negstats zipf <vocab-size> [samples]\n"
        "       negstats file <counts.txt> [samples]\n");
    return 2;
  }
  std::string kind = argv[1];
  int64_t samples = argc > 3 ? std::atoll(argv[3]) : 20000000;
  std::vector<int64_t> counts;
  if (kind == "zipf") {
    int64_t v = std::atoll(argv[2]);
    for (int64_t r = 0; r < v; r++) {
      int64_t c = (int64_t)(3.0e8 / std::pow(r + 30.0, 1.3));
      counts.push_back(c < 5 ? 5 : c);
    }
  } else {
    std::ifstream in(argv[2]);
    int64_t c;
    while (in >> c) {
      counts.push_back(c);
    }
  }
  if (counts.empty()) {
    std::fprintf(stderr, "empty vocabulary\n");
    return 1;
  }
  long rssBefore = maxRssMiB();
  std::shared_ptr<Matrix> wo = std::make_shared<DenseMatrix>(1, 1);
  NegativeSampler sampler(wo, counts);
  long rssAfter = maxRssMiB();

  std::minstd_rand rng(1);
  std::vector<uint64_t> hits(counts.size(), 0);
  double t0 = cpuSeconds();
  for (int64_t i = 0; i < samples; i++) {
    hits[sampler.next(-1, rng)]++;
  }
  double t = cpuSeconds() - t0;

  std::map<int, std::pair<int64_t, uint64_t>> classes;
  for (size_t i = 0; i < counts.size(); i++) {
    auto& e = classes[countClass(counts[i])];
    e.first++;
    e.second += hits[i];
  }
  std::printf("vocab %zu words, %lld samples\n", counts.size(), (long long)samples);
  std::printf("%-22s %10s %14s %14s\n", "count", "words", "draws", "draws/word");
  for (auto& kv : classes) {
    std::printf(
        "%-22s %10lld %14llu %14.3f\n",
        className(kv.first).c_str(),
        (long long)kv.second.first,
        (unsigned long long)kv.second.second,
        (double)kv.second.second / (double)kv.second.first);
  }
  std::printf("cpu per sample: %.1f ns\n", t * 1e9 / (double)samples);
  std::printf("peak rss: %ld MiB before build, %ld MiB after build\n", rssBefore, rssAfter);
  return 0;
}

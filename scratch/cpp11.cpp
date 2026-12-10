// C++11 compatibility smoke test for the modified library + fast rollup header.
#include "shard_rollup.hpp"
#include <cstdio>
#include <vector>

int main() {
  std::vector<std::vector<uint8_t> > images;
  for (int shard = 0; shard < 4; ++shard) {
    datasketches::hll_sketch sk(12, datasketches::HLL_4);
    for (uint64_t id = (uint64_t)shard * 10000; id < (uint64_t)(shard + 1) * 10000; ++id) {
      sk.update(id);
    }
    images.push_back(sk.serialize_compact());
  }
  datasketches::shard_rollup_result r = datasketches::rollup_shard_images(images, 12);
  std::printf("cpp11 ok fast=%d lg=%d bytes=%zu est=%.1f\n",
              r.fast_path ? 1 : 0, (int)r.lg_k, r.image.size(), r.estimate);
  return 0;
}

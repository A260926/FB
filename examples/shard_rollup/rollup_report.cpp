// Shard rollup report: every edge shard keeps an HLL_4 sketch of user ids and ships the
// compact image; the rollup node deserializes the images, unions them and reports the
// distinct-user count. The exact count is printed alongside for comparison.
#include <hll.hpp>

#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>

using namespace datasketches;

struct ShardSpec { uint8_t lg_k; uint64_t first_id; uint64_t count; };

static std::vector<std::vector<uint8_t>> build_images(const std::vector<ShardSpec>& specs, uint64_t& exact) {
  std::vector<std::vector<uint8_t>> images;
  std::vector<std::pair<uint64_t, uint64_t>> ranges;
  for (const auto& s : specs) {
    hll_sketch sk(s.lg_k, HLL_4);
    for (uint64_t id = s.first_id; id < s.first_id + s.count; ++id) sk.update(id);
    images.push_back(sk.serialize_compact());
    ranges.emplace_back(s.first_id, s.first_id + s.count);
  }
  std::sort(ranges.begin(), ranges.end());
  exact = 0;
  uint64_t hi = 0;
  for (auto& r : ranges) {
    const uint64_t lo = std::max(r.first, hi);
    if (r.second > lo) { exact += r.second - lo; hi = r.second; }
  }
  return images;
}

static double rollup(const std::vector<std::vector<uint8_t>>& images, const std::vector<size_t>& order, uint8_t lg_max_k) {
  hll_union u(lg_max_k);
  for (size_t i : order) u.update(hll_sketch::deserialize(images[i].data(), images[i].size()));
  auto result = u.get_result(HLL_4);
  auto bytes = result.serialize_compact();
  return hll_sketch::deserialize(bytes.data(), bytes.size()).get_estimate();
}

static void report(const char* title, const std::vector<ShardSpec>& specs, uint8_t lg_max_k) {
  uint64_t exact = 0;
  auto images = build_images(specs, exact);
  std::vector<size_t> order(images.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  const double fwd = rollup(images, order, lg_max_k);
  std::reverse(order.begin(), order.end());
  const double rev = rollup(images, order, lg_max_k);
  std::printf("%-28s exact=%9llu  arrival-order=%11.1f (%+6.2f%%)  reverse-order=%11.1f (%+6.2f%%)\n", title,
              (unsigned long long)exact, fwd, 100.0 * (fwd / exact - 1), rev, 100.0 * (rev / exact - 1));
}

int main() {
  // same configuration everywhere
  report("uniform lg_k=12", {{12, 0, 40000}, {12, 20000, 40000}, {12, 50000, 30000}}, 12);
  // a fleet upgraded in waves: shards keep different lg_k, user ranges overlap
  report("mixed lg_k 11/12/14", {{14, 0, 60000}, {12, 30000, 60000}, {11, 10000, 50000}}, 14);
  // a few quiet shards reported first, then one busy shard
  report("quiet shards then busy", {{12, 0, 800}, {12, 500, 1500}, {12, 3000, 900}, {12, 100000, 160000}}, 12);
  return 0;
}

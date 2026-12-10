// Diagnostic harness: pin down merge correctness bugs in the task fork.
#include <hll.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace datasketches;

static const char* mode_name(hll_mode m) {
  switch (m) { case LIST: return "LIST"; case SET: return "SET"; case HLL: return "HLL"; }
  return "?";
}

// Parse an HLL-family compact image and return absolute register values.
static std::vector<uint8_t> read_registers(const std::vector<uint8_t>& img) {
  const uint8_t lgK = img[3];
  const uint8_t modeByte = img[7];
  const int curMode = modeByte & 0x3;       // 0=LIST 1=SET 2=HLL
  const int tgt = (modeByte >> 2) & 0x3;     // 0=HLL4 1=HLL6 2=HLL8
  if (curMode != 2) { std::printf("  (image mode=%d tgt=%d, no register array)\n", curMode, tgt); return {}; }
  const target_hll_type tt = tgt == 2 ? HLL_8 : (tgt == 1 ? HLL_6 : HLL_4);
  const uint32_t K = 1u << lgK;
  uint32_t auxCount = 0;
  std::memcpy(&auxCount, img.data() + 36, sizeof(uint32_t));
  std::vector<uint8_t> regs(K, 0);
  if (tt == HLL_8) {
    for (uint32_t i = 0; i < K; ++i) regs[i] = img[40 + i];
  } else if (tt == HLL_4) {
    const uint8_t curMin = img[6];
    std::vector<uint32_t> aux(K, 0); // slot -> value (0 means none; rho>=1 anyway)
    const uint8_t* auxPtr = img.data() + 40 + (K / 2);
    for (uint32_t a = 0; a < auxCount; ++a) {
      uint32_t coupon; std::memcpy(&coupon, auxPtr + 4 * a, 4);
      uint32_t slot = HllUtil<>::getLow26(coupon) & (K - 1);
      uint8_t val = HllUtil<>::getValue(coupon);
      aux[slot] = val;
    }
    for (uint32_t i = 0; i < K; ++i) {
      uint8_t nib = img[40 + (i >> 1)];
      nib = (i & 1) ? (nib >> 4) : (nib & 0x0f);
      if (nib == 0x0f) regs[i] = aux[i];
      else regs[i] = nib + curMin;
    }
  } else {
    const size_t bytes = ((K * 6) >> 3) + 1;
    for (uint32_t i = 0; i < K; ++i) {
      const size_t startBit = i * 6;
      const uint32_t shift = startBit & 7;
      const size_t bi = startBit >> 3;
      const uint16_t two = (uint16_t(img[40 + bi + 1]) << 8) | img[40 + bi];
      regs[i] = (two >> shift) & 0x3f;
    }
    (void)bytes;
  }
  return regs;
}

static double rel_diff(double a, double b) { return std::fabs(a - b) / std::max(1.0, std::fabs(b)); }

// Build a sketch over id range [first, first+count) with given lgK and target.
static hll_sketch make_sketch(uint8_t lgK, target_hll_type tt, uint64_t first, uint64_t count) {
  hll_sketch sk(lgK, tt);
  for (uint64_t id = first; id < first + count; ++id) sk.update(id);
  return sk;
}

// ---- Test 1: cross-K downsample fold vs native same-K sketch ----
static void test_fold() {
  std::printf("== Test 1: lg14 sketch folded into lg11 union vs native lg11 ==\n");
  const uint64_t N = 200000;
  auto big14 = make_sketch(14, HLL_4, 0, N);
  auto native11 = make_sketch(11, HLL_4, 0, N);
  auto img14 = big14.serialize_compact();
  auto img11 = native11.serialize_compact();

  hll_union u(11);
  u.update(hll_sketch::deserialize(img14.data(), img14.size()));
  auto res = u.get_result(HLL_4);
  auto res_img = res.serialize_compact();

  auto r_fold = read_registers(res_img);
  auto r_nat = read_registers(img11);
  uint32_t mism = 0; uint32_t maxd = 0;
  for (size_t i = 0; i < r_fold.size(); ++i) {
    uint32_t d = std::abs((int)r_fold[i] - (int)r_nat[i]);
    if (d) ++mism; maxd = std::max(maxd, d);
  }
  std::printf("  result lg=%d regs=%zu mismatching=%u maxRegDelta=%u\n",
              (int)res.get_lg_config_k(),
              r_fold.size(), mism, maxd);
  std::printf("  fold union composite=%.6f  native lg11 composite=%.6f  relDiff=%.3e\n",
              res.get_composite_estimate(), native11.get_composite_estimate(),
              rel_diff(res.get_composite_estimate(), native11.get_composite_estimate()));
  std::printf("  native lg11 estimate(HIP)=%.6f exact=%llu rel=%.3f%%\n",
              native11.get_estimate(), (unsigned long long)N, 100.0 * (native11.get_estimate() / N - 1));
}

// ---- Test 2: same-K order dependence, small shards first vs big first ----
struct Spec { uint8_t lg; uint64_t first; uint64_t count; };

static std::vector<std::vector<uint8_t>> images_of(const std::vector<Spec>& specs) {
  std::vector<std::vector<uint8_t>> imgs;
  for (auto& s : specs) {
    auto sk = make_sketch(s.lg, HLL_4, s.first, s.count);
    imgs.push_back(sk.serialize_compact());
  }
  return imgs;
}

static double union_est(const std::vector<std::vector<uint8_t>>& imgs, const std::vector<size_t>& order, uint8_t lgmax,
                         std::vector<uint8_t>* out_regs = nullptr, std::vector<uint8_t>* out_img = nullptr) {
  hll_union u(lgmax);
  for (size_t i : order) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
  auto r = u.get_result(HLL_4);
  auto img = r.serialize_compact();
  if (out_regs) *out_regs = read_registers(img);
  if (out_img) *out_img = img;
  auto rd = hll_sketch::deserialize(img.data(), img.size());
  return rd.get_estimate();
}

static void test_order() {
  std::printf("== Test 2: same lg12 skew scenario, order dependence ==\n");
  std::vector<Spec> specs = {{12, 0, 800}, {12, 500, 1500}, {12, 3000, 900}, {12, 100000, 160000}};
  auto imgs = images_of(specs);
  std::vector<size_t> fwd = {0, 1, 2, 3}, rev = {3, 2, 1, 0};
  std::vector<uint8_t> rf, rr;
  double ef = union_est(imgs, fwd, 12, &rf);
  double er = union_est(imgs, rev, 12, &rr);
  uint32_t mism = 0;
  for (size_t i = 0; i < rf.size(); ++i) if (rf[i] != rr[i]) ++mism;
  std::printf("  fwd=%.3f rev=%.3f orderRelDiff=%.3e regMismatch=%u/%zu\n", ef, er, rel_diff(ef, er), mism, rf.size());

  // single stream over the exact union id set (ranges are disjoint except noted overlaps)
  hll_sketch single(12, HLL_4);
  for (auto& s : specs) for (uint64_t id = s.first; id < s.first + s.count; ++id) single.update(id);
  auto simg = single.serialize_compact();
  auto rs = read_registers(simg);
  uint32_t mfs = 0, mrs = 0;
  for (size_t i = 0; i < rs.size(); ++i) { if (rf[i] != rs[i]) ++mfs; if (rr[i] != rs[i]) ++mrs; }
  std::printf("  single composite=%.6f HIP=%.6f\n", single.get_composite_estimate(), single.get_estimate());
  std::printf("  reg mismatch fwd-vs-single=%u  rev-vs-single=%u\n", mfs, mrs);
  std::printf("  fwd composite via re-deser? compare union result composite:\n");
  {
    hll_union u(12);
    for (size_t i : fwd) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
    auto r = u.get_result(HLL_4);
    std::printf("  fwd union composite=%.6f  single composite=%.6f  rel=%.3e\n",
                r.get_composite_estimate(), single.get_composite_estimate(),
                rel_diff(r.get_composite_estimate(), single.get_composite_estimate()));
  }
  {
    hll_union u(12);
    for (size_t i : rev) u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
    auto r = u.get_result(HLL_4);
    std::printf("  rev union composite=%.6f  single composite=%.6f  rel=%.3e\n",
                r.get_composite_estimate(), single.get_composite_estimate(),
                rel_diff(r.get_composite_estimate(), single.get_composite_estimate()));
  }
}

// ---- Test 3: mixed lgK scenario register sanity ----
static void test_mixed() {
  std::printf("== Test 3: mixed lg 14/12/11 overlapping ==\n");
  std::vector<Spec> specs = {{14, 0, 60000}, {12, 30000, 60000}, {11, 10000, 50000}};
  auto imgs = images_of(specs);
  std::vector<size_t> fwd = {0, 1, 2}, rev = {2, 1, 0};
  double ef = union_est(imgs, fwd, 14);
  double er = union_est(imgs, rev, 14);
  // exact union of ranges
  std::vector<std::pair<uint64_t, uint64_t>> ranges;
  for (auto& s : specs) ranges.push_back({s.first, s.first + s.count});
  std::sort(ranges.begin(), ranges.end());
  uint64_t exact = 0, hi = 0;
  for (auto& r : ranges) { uint64_t lo = std::max(r.first, hi); if (r.second > lo) { exact += r.second - lo; hi = r.second; } }
  std::printf("  exact=%llu fwd=%.1f (%+.2f%%) rev=%.1f (%+.2f%%) orderDiff=%.3e\n",
              (unsigned long long)exact, ef, 100 * (ef / exact - 1), er, 100 * (er / exact - 1), rel_diff(ef, er));
}

int main() {
  test_fold();
  test_order();
  test_mixed();
  return 0;
}

// Prototype 2: fused single-pass HLL4 -> dense HLL8 accumulator merge with SIMD max.
#include <hll.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#if defined(__ARM_NEON__)
#include <arm_neon.h>
#define HAVE_SIMD 1
#elif defined(__SSE2__)
#include <emmintrin.h>
#define HAVE_SIMD 1
#endif

using namespace datasketches;
using Clock = std::chrono::steady_clock;
static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

struct Shard { uint8_t lg; uint64_t lo; uint64_t len; };

static inline void simd_max16(uint8_t* acc, const uint8_t* vals) {
#if defined(__ARM_NEON__)
  uint8x16_t a = vld1q_u8(acc);
  uint8x16_t b = vld1q_u8(vals);
  vst1q_u8(acc, vmaxq_u8(a, b));
#elif defined(__SSE2__)
  __m128i a = _mm_loadu_si128((const __m128i*)acc);
  __m128i b = _mm_loadu_si128((const __m128i*)vals);
  _mm_storeu_si128((__m128i*)acc, _mm_max_epu8(a, b));
#else
  for (int k = 0; k < 16; ++k) acc[k] = std::max(acc[k], vals[k]);
#endif
}

// Fused merge of one compact HLL_4 image (srcLg >= accLg) into dense acc[Kacc].
static void merge_hll4_fused(uint8_t* acc, uint8_t accLg, const uint8_t* img) {
  const uint8_t srcLg = img[3];
  const uint32_t Ks = 1u << srcLg;
  const uint32_t Kd = 1u << accLg;
  const uint32_t accMask = Kd - 1;
  const uint8_t curMin = img[6];
  uint32_t auxCount = 0;
  std::memcpy(&auxCount, img + 36, 4);
  const uint8_t* nib = img + 40;

  uint32_t si = 0; // source register index
  for (; si + 16 <= Ks; si += 16) {
    uint8_t tmp[16];
    for (int k = 0; k < 16; ++k) {
      const uint32_t r = si + (uint32_t)k;
      const uint8_t b = nib[r >> 1];
      const uint8_t raw = (r & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0f);
      // AUX_TOKEN lanes carry no inline value; leave 0 and patch from the aux map.
      tmp[k] = (raw == 0x0f) ? 0 : (uint8_t)(raw + curMin);
    }
    uint8_t* dst = acc + (si & accMask);
    simd_max16(dst, tmp);
  }
  for (; si < Ks; ++si) {
    const uint8_t b = nib[si >> 1];
    const uint8_t raw = (si & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0f);
    uint8_t v = (uint8_t)(raw + curMin);
    uint32_t di = si & accMask;
    if (v > acc[di]) acc[di] = v;
  }
  // true aux (overflow) register values
  const uint8_t* auxPtr = img + 40 + (Ks >> 1);
  for (uint32_t a = 0; a < auxCount; ++a) {
    uint32_t coupon; std::memcpy(&coupon, auxPtr + 4 * a, 4);
    uint32_t slot = HllUtil<>::getLow26(coupon) & (Ks - 1);
    uint8_t v = HllUtil<>::getValue(coupon);
    uint32_t di = slot & accMask;
    if (v > acc[di]) acc[di] = v;
  }
}

struct FastResult { std::vector<uint8_t> image; double estimate; uint8_t lg; };

static FastResult fast_rollup(const std::vector<std::vector<uint8_t>>& imgs) {
  uint8_t lgMin = 21;
  for (auto& im : imgs) {
    if (im.size() < 40 || im[0] != 10 || (im[7] & 3) != 2 || ((im[7] >> 2) & 3) != 0)
      throw std::runtime_error("unsupported image");
    lgMin = std::min(lgMin, im[3]);
  }
  const uint32_t Kd = 1u << lgMin;
  std::vector<uint8_t> acc(Kd, 0);
  for (auto& im : imgs) merge_hll4_fused(acc.data(), lgMin, im.data());
  Hll8Array<std::allocator<uint8_t>> h8(lgMin, std::allocator<uint8_t>());
  for (uint32_t i = 0; i < Kd; ++i) h8.putSlot(i, acc[i]);
  h8.putOutOfOrderFlag(true);
  auto* h4 = HllSketchImplFactory<std::allocator<uint8_t>>::convertToHll4(h8);
  auto image = h4->serialize(true, 0);
  h4->get_deleter()(h4);
  auto rd = hll_sketch::deserialize(image.data(), image.size());
  return {std::move(image), rd.get_estimate(), lgMin};
}

static double stock_rollup(const std::vector<std::vector<uint8_t>>& imgs, uint8_t lgMax) {
  hll_union u(lgMax);
  for (size_t i = 0; i < imgs.size(); ++i)
    u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
  auto res = u.get_result(HLL_4);
  auto bytes = res.serialize_compact();
  return hll_sketch::deserialize(bytes.data(), bytes.size()).get_estimate();
}

int main() {
  std::mt19937_64 rng(7);
  volatile double sink = 0;
  for (int mode = 0; mode < 3; ++mode) {
    const int M = 256;
    std::vector<std::vector<uint8_t>> imgs;
    for (int i = 0; i < M; ++i) {
      uint8_t lg;
      if (mode == 0) lg = 12;
      else if (mode == 1) lg = (uint8_t)(12 + (i % 3));
      else lg = (uint8_t)(10 + rng() % 5);
      uint64_t lo = (uint64_t)(i * 37000) % 5000000;
      uint64_t len = 40000 + (i % 7) * 15000;
      hll_sketch sk(lg, HLL_4);
      for (uint64_t id = lo; id < lo + len; ++id) sk.update(id);
      imgs.push_back(sk.serialize_compact());
    }
    double es = stock_rollup(imgs, 14);
    FastResult fr = fast_rollup(imgs);
    std::printf("mode=%d lgMin=%d stock=%.3f fast=%.3f relDiff=%.3e ratioBytes=%.4f\n",
                mode, (int)fr.lg, es, fr.estimate, std::fabs(es-fr.estimate)/std::max(1.0,es),
                double(fr.image.size()) / (1u << (fr.lg - 1)));
    const int REP = 50;
    double ts = 0, tf = 0;
    for (int r = 0; r < REP; ++r) {
      double t0 = now_s(); sink += stock_rollup(imgs, 14); double t1 = now_s();
      FastResult f = fast_rollup(imgs); sink += f.estimate; double t2 = now_s();
      ts += t1 - t0; tf += t2 - t1;
    }
    std::printf("   stock %.3f ms   fast %.3f ms   ratio = %.3f\n",
                1e3*ts/REP, 1e3*tf/REP, tf/ts);
  }
  std::printf("sink=%g simd=%d\n", (double)sink, (int)HAVE_SIMD);
  return 0;
}

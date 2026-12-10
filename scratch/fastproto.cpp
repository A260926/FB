// Prototype: direct SIMD-friendly HLL4 image bulk rollup vs stock hll_union.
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
#define HAVE_NEON 1
#elif defined(__SSE2__)
#include <emmintrin.h>
#define HAVE_SSE2 1
#endif

using namespace datasketches;
using Clock = std::chrono::steady_clock;
static double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

struct Shard { uint8_t lg; uint64_t lo; uint64_t len; };

// ---- SIMD nibble decode + max merge helpers ----

// Merge dense source registers src[0..n) into acc[0..n) (both absolute rho).
static inline void merge_dense_max(uint8_t* acc, const uint8_t* src, uint32_t n) {
  uint32_t i = 0;
#if defined(HAVE_NEON)
  for (; i + 16 <= n; i += 16) {
    uint8x16_t a = vld1q_u8(acc + i);
    uint8x16_t b = vld1q_u8(src + i);
    vst1q_u8(acc + i, vmaxq_u8(a, b));
  }
#elif defined(HAVE_SSE2)
  for (; i + 16 <= n; i += 16) {
    __m128i a = _mm_loadu_si128((const __m128i*)(acc + i));
    __m128i b = _mm_loadu_si128((const __m128i*)(src + i));
    _mm_storeu_si128((__m128i*)(acc + i), _mm_max_epu8(a, b));
  }
#endif
  for (; i < n; ++i) acc[i] = std::max(acc[i], src[i]);
}

// Decode one compact HLL_4 image's registers into dense out[0..Ksrc).
// Aux token slots are patched from the image aux coupons.
static void decode_hll4(const uint8_t* img, size_t len, uint8_t lg, uint8_t* out) {
  const uint32_t K = 1u << lg;
  const uint8_t curMin = img[6];
  uint32_t auxCount = 0;
  std::memcpy(&auxCount, img + 36, 4);
  const uint8_t* nib = img + 40;
  for (uint32_t i = 0; i < K; ++i) {
    uint8_t b = nib[i >> 1];
    uint8_t raw = (i & 1) ? (b >> 4) : (b & 0x0f);
    out[i] = raw + curMin; // token 0xf patched below with the true aux value
  }
  // patch aux tokens
  const uint8_t* auxPtr = img + 40 + (K >> 1);
  for (uint32_t a = 0; a < auxCount; ++a) {
    uint32_t coupon; std::memcpy(&coupon, auxPtr + 4 * a, 4);
    uint32_t slot = HllUtil<>::getLow26(coupon) & (K - 1);
    out[slot] = HllUtil<>::getValue(coupon);
  }
  (void)len;
}

struct FastResult { std::vector<uint8_t> image; double estimate; uint8_t lg; };

// Direct bulk rollup of compact HLL_4 images; common lg = min across inputs.
static FastResult fast_rollup(const std::vector<std::vector<uint8_t>>& imgs) {
  uint8_t lgMin = 21;
  for (auto& im : imgs) {
    if (im.size() < 40 || im[0] != 10 || (im[7] & 3) != 2 || ((im[7] >> 2) & 3) != 0)
      throw std::runtime_error("fast_rollup: unsupported image (need compact HLL_4 HLL mode)");
    lgMin = std::min(lgMin, im[3]);
  }
  const uint32_t Kd = 1u << lgMin;
  std::vector<uint8_t> acc(Kd, 0);
  std::vector<uint8_t> dense;
  for (auto& im : imgs) {
    const uint8_t lg = im[3];
    const uint32_t Ks = 1u << lg;
    dense.resize(Ks);
    decode_hll4(im.data(), im.size(), lg, dense.data());
    const uint32_t blocks = Ks / Kd; // 2^(lg-lgMin)
    for (uint32_t q = 0; q < blocks; ++q) {
      merge_dense_max(acc.data(), dense.data() + q * Kd, Kd);
    }
  }
  // Canonical encoding through the library's HLL8 -> HLL4 conversion (format unchanged).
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
    std::vector<Shard> ss;
    std::vector<std::vector<uint8_t>> imgs;
    for (int i = 0; i < M; ++i) {
      uint8_t lg;
      if (mode == 0) lg = 12;                    // same precision
      else if (mode == 1) lg = (uint8_t)(12 + (i % 3)); // cycle 12/13/14
      else lg = (uint8_t)(10 + rng() % 5);       // random mixed 10..14
      uint64_t lo = (uint64_t)(i * 37000) % 5000000;
      uint64_t len = 40000 + (i % 7) * 15000;
      hll_sketch sk(lg, HLL_4);
      for (uint64_t id = lo; id < lo + len; ++id) sk.update(id);
      imgs.push_back(sk.serialize_compact());
    }
    // correctness equivalence
    double es = stock_rollup(imgs, 14);
    FastResult fr = fast_rollup(imgs);
    double ef = fr.estimate;
    std::printf("mode=%d M=%d lgMin=%d  stock=%.3f fast=%.3f relDiff=%.3e imgBytes=%zu ratio=%.4f\n",
                mode, M, (int)fr.lg, es, ef, std::fabs(es-ef)/std::max(1.0,es),
                fr.image.size(), double(fr.image.size()) / (1u << (fr.lg - 1)));

    const int REP = 30;
    double ts = 0, tf = 0;
    volatile double sink = 0;
    for (int r = 0; r < REP; ++r) {
      double t0 = now_s(); sink += stock_rollup(imgs, 14); double t1 = now_s();
      FastResult f = fast_rollup(imgs); sink += f.estimate; double t2 = now_s();
      ts += t1 - t0; tf += t2 - t1;
    }
    std::printf("   stock %.3f ms   fast %.3f ms   ratio fast/stock = %.3f\n",
                1e3*ts/REP, 1e3*tf/REP, tf/ts);
  }
  std::printf("sink=%g\n", (double)sink);
  return 0;
}

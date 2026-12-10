// Prototype 3: full fast rollup = fused SIMD merge + direct canonical HLL4 encoder.
#include <hll.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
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

// ---------------- fast merge kernel (shared design) ----------------

static inline void max16(uint8_t* acc, const uint8_t* v) {
#if defined(__ARM_NEON__)
  vst1q_u8(acc, vmaxq_u8(vld1q_u8(acc), vld1q_u8(v)));
#elif defined(__SSE2__)
  _mm_storeu_si128((__m128i*)acc, _mm_max_epu8(_mm_loadu_si128((const __m128i*)acc),
                                               _mm_loadu_si128((const __m128i*)v)));
#else
  for (int k = 0; k < 16; ++k) acc[k] = std::max(acc[k], v[k]);
#endif
}

// Merge compact HLL_4 image (srcLg >= accLg) into dense acc[2^accLg].
static void merge_hll4(uint8_t* acc, uint8_t accLg, const uint8_t* img) {
  const uint8_t srcLg = img[3];
  const uint32_t Ks = 1u << srcLg, Kd = 1u << accLg, amask = Kd - 1;
  const uint8_t cmin = img[6];
  uint32_t auxCount = 0; std::memcpy(&auxCount, img + 36, 4);
  const uint8_t* nib = img + 40;

  uint32_t si = 0;
  for (; si + 16 <= Ks; si += 16) {
    uint8_t tmp[16];
#if defined(__ARM_NEON__)
    // Nibble unpack via NEON, staged into the chunk buffer in slot order.
    uint8x8_t raw = vld1_u8(nib + (si >> 1));
    uint8x8_t lo = vand_u8(raw, vdup_n_u8(0x0f));
    uint8x8_t hi = vshr_n_u8(raw, 4);
    for (int k = 0; k < 8; ++k) {
      tmp[2*k]     = (uint8_t)(lo[k] == 0x0f ? 0 : lo[k] + cmin);
      tmp[2*k + 1] = (uint8_t)(hi[k] == 0x0f ? 0 : hi[k] + cmin);
    }
#else
    for (int k = 0; k < 16; ++k) {
      const uint32_t r = si + (uint32_t)k;
      const uint8_t b = nib[r >> 1];
      const uint8_t rawN = (r & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0f);
      tmp[k] = (rawN == 0x0f) ? 0 : (uint8_t)(rawN + cmin);
    }
#endif
    max16(acc + (si & amask), tmp);
  }
  for (; si < Ks; ++si) {
    const uint8_t b = nib[si >> 1];
    const uint8_t rawN = (si & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0f);
    if (rawN == 0x0f) continue; // aux patch below
    uint8_t v = (uint8_t)(rawN + cmin);
    uint32_t di = si & amask;
    if (v > acc[di]) acc[di] = v;
  }
  const uint8_t* auxPtr = img + 40 + (Ks >> 1);
  for (uint32_t a = 0; a < auxCount; ++a) {
    uint32_t coupon; std::memcpy(&coupon, auxPtr + 4*a, 4);
    uint32_t slot = HllUtil<>::getLow26(coupon) & (Ks - 1);
    uint8_t v = HllUtil<>::getValue(coupon);
    uint32_t di = slot & amask;
    if (v > acc[di]) acc[di] = v;
  }
}

// Direct canonical compact HLL_4 encoder for a dense absolute register vector.
static std::vector<uint8_t> encode_hll4(const uint8_t* regs, uint8_t lg, bool ooo) {
  const uint32_t K = 1u << lg;
  uint8_t cmin = 255;
  for (uint32_t i = 0; i < K; ++i) cmin = std::min(cmin, regs[i]);
  if (K == 0) cmin = 0;
  uint32_t numAtMin = 0, auxCount = 0;
  std::vector<uint32_t> aux;
  aux.reserve(16);
  for (uint32_t i = 0; i < K; ++i) {
    uint32_t d = regs[i] - cmin;
    if (d == 0) ++numAtMin;
    if (d >= 15) { ++auxCount; aux.push_back(HllUtil<>::pair(i, regs[i])); }
  }
  double kxq0 = (double)K, kxq1 = 0.0;
  for (uint32_t i = 0; i < K; ++i) {
    uint8_t v = regs[i];
    if (v > 0) {
      double p = 1.0 / std::pow(2.0, v); // inv_pow2
      if (v < 32) kxq0 += p - 1.0; else kxq1 += p - 1.0;
    }
  }
  uint8_t lgAux = 0;
  if (auxCount > 0) lgAux = HllUtil<>::computeLgArrInts(HLL, auxCount, lg);
  const size_t size = 40 + (K >> 1) + auxCount * 4;
  std::vector<uint8_t> img(size, 0);
  img[0] = 10; img[1] = 1; img[2] = 7; img[3] = lg; img[4] = lgAux;
  uint8_t flags = 8 /*compact*/ | (ooo ? 16 : 0);
  bool empty = true; for (uint32_t i=0;i<K;++i) if (regs[i]) { empty=false; break; }
  if (empty) flags |= 4;
  img[5] = flags; img[6] = cmin; img[7] = 0x02; // HLL mode + HLL_4 target
  double hip = 0.0;
  std::memcpy(img.data() + 8, &hip, 8);
  std::memcpy(img.data() + 16, &kxq0, 8);
  std::memcpy(img.data() + 24, &kxq1, 8);
  std::memcpy(img.data() + 32, &numAtMin, 4);
  std::memcpy(img.data() + 36, &auxCount, 4);
  for (uint32_t i = 0; i < K; ++i) {
    uint32_t d = regs[i] - cmin;
    uint8_t nib = d >= 15 ? 0x0f : (uint8_t)d;
    if ((i & 1) == 0) img[40 + (i >> 1)] |= nib & 0x0f;
    else img[40 + (i >> 1)] |= (uint8_t)((nib & 0x0f) << 4);
  }
  uint8_t* ap = img.data() + 40 + (K >> 1);
  for (uint32_t c : aux) { std::memcpy(ap, &c, 4); ap += 4; }
  return img;
}

static double estimate_from_image(const std::vector<uint8_t>& img) {
  return hll_sketch::deserialize(img.data(), img.size()).get_composite_estimate();
}

static std::vector<uint8_t> fast_rollup_image(const std::vector<std::vector<uint8_t>>& imgs, double* est_out = nullptr) {
  uint8_t lgMin = 21;
  for (auto& im : imgs) {
    if (im.size() < 40 || im[0] != 10 || (im[7] & 3) != 2 || ((im[7] >> 2) & 3) != 0)
      throw std::runtime_error("unsupported image");
    lgMin = std::min(lgMin, im[3]);
  }
  const uint32_t Kd = 1u << lgMin;
  std::vector<uint8_t> acc(Kd, 0);
  for (auto& im : imgs) merge_hll4(acc.data(), lgMin, im.data());
  auto img = encode_hll4(acc.data(), lgMin, true);
  if (est_out) *est_out = estimate_from_image(img);
  return img;
}

static double stock_rollup(const std::vector<std::vector<uint8_t>>& imgs, uint8_t lgMax) {
  hll_union u(lgMax);
  for (size_t i = 0; i < imgs.size(); ++i)
    u.update(hll_sketch::deserialize(imgs[i].data(), imgs[i].size()));
  auto res = u.get_result(HLL_4);
  auto bytes = res.serialize_compact();
  return hll_sketch::deserialize(bytes.data(), bytes.size()).get_estimate();
}

struct Shard { uint8_t lg; uint64_t lo; uint64_t len; };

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
    double ef = 0; auto fim = fast_rollup_image(imgs, &ef);
    uint8_t lgOut = fim[3];
    std::printf("mode=%d lgOut=%d stock=%.3f fast=%.3f relDiff=%.3e ratioBytes=%.4f\n",
                mode, (int)lgOut, es, ef, std::fabs(es-ef)/std::max(1.0,es),
                double(fim.size()) / (1u << (lgOut - 1)));
    const int REP = 100;
    double ts = 0, tf = 0;
    for (int r = 0; r < REP; ++r) {
      double t0 = now_s(); sink += stock_rollup(imgs, 14); double t1 = now_s();
      double e; auto f = fast_rollup_image(imgs, &e); sink += e; double t2 = now_s();
      ts += t1 - t0; tf += t2 - t1;
    }
    std::printf("   stock %.4f ms   fast %.4f ms   ratio = %.3f\n",
                1e3*ts/REP, 1e3*tf/REP, tf/ts);
  }
  std::printf("sink=%g simd=%d\n", (double)sink, (int)HAVE_SIMD);
  return 0;
}

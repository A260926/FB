/*
 * Licensed to the Apache Software Foundation (ASF) under one
 * or more contributor license agreements.  See the NOTICE file
 * distributed with this work for additional information
 * regarding copyright ownership.  The ASF licenses this file
 * to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance
 * with the License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
 * KIND, either express or implied.  See the License for the
 * specific language governing permissions and limitations
 * under the License.
 */

#ifndef _HLLMERGEKERNEL_INTERNAL_HPP_
#define _HLLMERGEKERNEL_INTERNAL_HPP_

#include "HllUtil.hpp"
#include "AuxHashMap.hpp"

#include <algorithm>
#include <cstdint>

#if defined(HLL_MERGE_FORCE_SCALAR)
  #define HLL_MERGE_SIMD 0
#elif defined(__ARM_NEON__)
  #include <arm_neon.h>
  #define HLL_MERGE_SIMD 1
  #define HLL_MERGE_NEON 1
#elif defined(__SSE2__)
  #include <emmintrin.h>
  #define HLL_MERGE_SIMD 1
  #define HLL_MERGE_SSE2 1
#else
  #define HLL_MERGE_SIMD 0
#endif

namespace datasketches {
namespace hll_merge_detail {

// Element-wise max of 16 bytes.
static inline void max16(uint8_t* dst, const uint8_t* src) {
#if HLL_MERGE_NEON
  vst1q_u8(dst, vmaxq_u8(vld1q_u8(dst), vld1q_u8(src)));
#elif HLL_MERGE_SSE2
  _mm_storeu_si128(reinterpret_cast<__m128i*>(dst),
      _mm_max_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(dst)),
                   _mm_loadu_si128(reinterpret_cast<const __m128i*>(src))));
#else
  for (int k = 0; k < 16; ++k) { dst[k] = std::max(dst[k], src[k]); }
#endif
}

// Merge HLL_4 nibble-packed registers into a dense HLL_8-style register array.
//
// Slot convention (see HllUtil::coupon): a register slot is the low lgK bits of
// the hash-derived address. Therefore when src_lg >= dst_lg the coarser
// destination slot of source slot s is (s & ((1 << dst_lg) - 1)); source slots
// are split into contiguous blocks of 2^dst_lg registers, and the whole kernel is
// a sequence of element-wise maxima over those blocks. The operation is pure
// max, hence commutative and associative: the result is independent of order.
//
// Raw AUX_TOKEN nibbles (0x0f) are merged as zero placeholders; callers must
// fold the auxiliary map entries afterwards with patch_aux_coupons().
template<typename A = std::allocator<uint8_t>>
inline void merge_hll4_nibbles(uint8_t* dst, uint8_t dst_lg,
                               const uint8_t* nibbles, uint8_t src_lg,
                               uint8_t cur_min) {
  const uint32_t src_k = 1u << src_lg;
  const uint32_t dst_mask = (1u << dst_lg) - 1;

  uint32_t si = 0; // source register index, 16-register chunks
  for (; si + 16 <= src_k; si += 16) {
    uint8_t* out = dst + (si & dst_mask);
#if HLL_MERGE_NEON
    // Eight packed bytes hold sixteen nibbles: byte k has the low nibble of
    // register (si + 2k) and the high nibble of register (si + 2k + 1).
    const uint8x8_t raw = vld1_u8(nibbles + (si >> 1));
    const uint16x8_t wide = vmovl_u8(raw);
    const uint16x8_t lo16 = vandq_u16(wide, vdupq_n_u16(0x000f));
    const uint16x8_t hi16 = vshrq_n_u16(wide, 4);
    // Interleave low/high nibbles into slot order, then narrow to bytes.
    const uint16x8_t z1 = vzip1q_u16(lo16, hi16);
    const uint16x8_t z2 = vzip2q_u16(lo16, hi16);
    const uint8x8_t n1 = vmovn_u16(z1);
    const uint8x8_t n2 = vmovn_u16(z2);
    uint8x16_t nib = vcombine_u8(n1, n2);
    // AUX_TOKEN lanes become zero; the aux map supplies their true value.
    const uint8x16_t token = vceqq_u8(nib, vdupq_n_u8(0x0f));
    nib = vandq_u8(nib, vmvnq_u8(token));
    const uint8x16_t absolute = vaddq_u8(nib, vdupq_n_u8(cur_min));
    vst1q_u8(out, vmaxq_u8(vld1q_u8(out), absolute));
#elif HLL_MERGE_SSE2
    const __m128i raw = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(nibbles + (si >> 1)));
    const __m128i wide = _mm_unpacklo_epi8(raw, _mm_setzero_si128());
    const __m128i lo16 = _mm_and_si128(wide, _mm_set1_epi16(0x000f));
    const __m128i hi16 = _mm_srli_epi16(wide, 4);
    const __m128i z1 = _mm_unpacklo_epi16(lo16, hi16);
    const __m128i z2 = _mm_unpackhi_epi16(lo16, hi16);
    __m128i nib = _mm_packus_epi16(z1, z2); // nibbles in slot order, 0..15
    const __m128i token = _mm_cmpeq_epi8(nib, _mm_set1_epi8(0x0f));
    nib = _mm_andnot_si128(token, nib);
    const __m128i absolute = _mm_add_epi8(nib, _mm_set1_epi8(static_cast<char>(cur_min)));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out),
        _mm_max_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(out)), absolute));
#else
    uint8_t vals[16];
    for (int k = 0; k < 16; ++k) {
      const uint32_t r = si + static_cast<uint32_t>(k);
      const uint8_t b = nibbles[r >> 1];
      const uint8_t raw_nib = (r & 1u) ? static_cast<uint8_t>(b >> 4)
                                       : static_cast<uint8_t>(b & 0x0f);
      vals[k] = (raw_nib == hll_constants::AUX_TOKEN) ? 0
                                                      : static_cast<uint8_t>(raw_nib + cur_min);
    }
    max16(out, vals);
#endif
  }

  // Scalar tail (fewer than 16 registers).
  for (; si < src_k; ++si) {
    const uint8_t b = nibbles[si >> 1];
    const uint8_t raw_nib = (si & 1u) ? static_cast<uint8_t>(b >> 4)
                                     : static_cast<uint8_t>(b & 0x0f);
    if (raw_nib == hll_constants::AUX_TOKEN) { continue; } // patched from aux map
    const uint8_t value = static_cast<uint8_t>(raw_nib + cur_min);
    const uint32_t di = si & dst_mask;
    if (value > dst[di]) { dst[di] = value; }
  }
}

// Fold an HLL_4 auxiliary hash map into the dense destination registers.
template<typename A = std::allocator<uint8_t>>
inline void patch_aux_coupons(uint8_t* dst, uint8_t dst_lg, const AuxHashMap<A>* aux) {
  if (aux == nullptr) { return; }
  const uint32_t dst_mask = (1u << dst_lg) - 1;
  for (const uint32_t coupon : *aux) {
    const uint32_t slot = HllUtil<A>::getLow26(coupon) & dst_mask;
    const uint8_t value = HllUtil<A>::getValue(coupon);
    if (value > dst[slot]) { dst[slot] = value; }
  }
}

// Merge a dense HLL_8 register array (src_lg >= dst_lg) into dst with the same
// low-bit fold, using vectorized contiguous block maxima.
template<typename A = std::allocator<uint8_t>>
inline void merge_hll8_dense(uint8_t* dst, uint8_t dst_lg,
                             const uint8_t* src, uint8_t src_lg) {
  const uint32_t dst_k = 1u << dst_lg;
  const uint32_t src_k = 1u << src_lg;
  const uint32_t blocks = src_k / dst_k;
  for (uint32_t q = 0; q < blocks; ++q) {
    const uint8_t* block = src + q * dst_k;
    uint32_t i = 0;
    for (; i + 16 <= dst_k; i += 16) { max16(dst + i, block + i); }
    for (; i < dst_k; ++i) { dst[i] = std::max(dst[i], block[i]); }
  }
}

} // namespace hll_merge_detail
} // namespace datasketches

#endif // _HLLMERGEKERNEL_INTERNAL_HPP_

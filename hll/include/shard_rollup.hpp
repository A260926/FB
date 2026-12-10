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

#ifndef _SHARD_ROLLUP_HPP_
#define _SHARD_ROLLUP_HPP_

// Fast shard rollup for the monthly UV reconciliation pipeline.
//
// Edge clusters keep an HLL_4 sketch per shard and ship its compact image.
// The rollup node unions the images. This header provides a bulk merger that
// works directly on the serialized HLL_4 register images:
//
//   * register-wise maximum merge with the correct low-bit fold for mixed
//     lg_k (the same canonical union the public hll_union produces, but with
//     a fused SIMD kernel and no per-shard sketch objects / replay),
//   * a single canonical HLL_4 compact encoding of the result, so the wire
//     format is the unchanged DataSketches HLL_4 format and the image can be
//     consumed by any existing datasketches reader,
//   * exact order independence (max is commutative/associative) and bit-level
//     isomorphism with a single-stream sketch at the common lg_k.
//
// Images that are not compact HLL_4 HLL-mode register images (e.g. warmup
// LIST/SET coupon images of very quiet shards, or HLL_6/HLL_8 images) are
// transparently routed through the standard hll_union path, so the result is
// always correct.

#include "hll.hpp"
#include "HllMergeKernel-internal.hpp"
#include "inv_pow2.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace datasketches {

struct shard_rollup_result {
  /// Compact HLL-family image of the union (canonical HLL_4 on the fast path).
  std::vector<uint8_t> image;
  /// Cardinality estimate of the returned image.
  double estimate;
  /// Effective lg_config_k of the union (minimum lg_k seen, capped by lg_max_k).
  uint8_t lg_k;
  /// Number of input images merged.
  size_t shard_count;
  /// True when the direct HLL_4 kernel produced the image; false for the
  /// compatibility hll_union fallback.
  bool fast_path;
};

namespace shard_rollup_detail {

inline bool is_compact_hll4_register_image(const std::vector<uint8_t>& img) {
  if (img.size() < hll_constants::HLL_BYTE_ARR_START) { return false; }
  if (img[hll_constants::PREAMBLE_INTS_BYTE] != hll_constants::HLL_PREINTS) { return false; }
  if (img[hll_constants::SER_VER_BYTE] != hll_constants::SER_VER) { return false; }
  if (img[hll_constants::FAMILY_BYTE] != hll_constants::FAMILY_ID) { return false; }
  const uint8_t mode_byte = img[hll_constants::MODE_BYTE];
  if ((mode_byte & 0x3) != static_cast<uint8_t>(hll_mode::HLL)) { return false; }
  if (((mode_byte >> 2) & 0x3) != 0) { return false; } // target HLL_4
  if ((img[hll_constants::FLAGS_BYTE] & hll_constants::COMPACT_FLAG_MASK) == 0) { return false; }
  const uint8_t lg_k = img[hll_constants::LG_K_BYTE];
  if (lg_k < hll_constants::MIN_LOG_K || lg_k > hll_constants::MAX_LOG_K) { return false; }
  uint32_t aux_count = 0;
  std::memcpy(&aux_count, img.data() + hll_constants::AUX_COUNT_INT, sizeof(uint32_t));
  const size_t expected = hll_constants::HLL_BYTE_ARR_START
      + HllArray<std::allocator<uint8_t>>::hll4ArrBytes(lg_k) + aux_count * sizeof(uint32_t);
  return img.size() >= expected;
}

// Canonical compact HLL_4 encoding of a dense absolute register vector.
// Mirrors the representation maintained by Hll4Array: curMin is the minimum
// register value, nibbles store (register - curMin) for differences below 15,
// and larger values are carried by the compact auxiliary coupon list.
inline std::vector<uint8_t> encode_canonical_hll4(const uint8_t* regs, uint8_t lg_k, bool out_of_order) {
  const uint32_t k = 1u << lg_k;
  uint8_t cur_min = regs[0];
  for (uint32_t i = 1; i < k; ++i) { cur_min = std::min(cur_min, regs[i]); }

  uint32_t num_at_cur_min = 0;
  uint32_t aux_count = 0;
  std::vector<uint32_t> aux_coupons;
  aux_coupons.reserve(16);
  bool all_zero = true;
  for (uint32_t i = 0; i < k; ++i) {
    if (regs[i] != 0) { all_zero = false; }
    const uint32_t delta = static_cast<uint32_t>(regs[i]) - cur_min;
    if (delta == 0) { ++num_at_cur_min; }
    if (delta >= hll_constants::AUX_TOKEN) {
      ++aux_count;
      aux_coupons.push_back(HllUtil<std::allocator<uint8_t>>::pair(i, regs[i]));
    }
  }

  // Same split/summation as HllArray::check_rebuild_kxq_cur_min so the
  // composite estimate is bit-for-bit the one the union path would compute.
  double kxq0 = static_cast<double>(k);
  double kxq1 = 0.0;
  for (uint32_t i = 0; i < k; ++i) {
    const uint8_t v = regs[i];
    if (v > 0) {
      const double inv = inv_pow2(v);
      if (v < 32) { kxq0 += inv - 1.0; }
      else        { kxq1 += inv - 1.0; }
    }
  }

  uint8_t lg_aux_arr_ints = 0;
  if (aux_count > 0) {
    lg_aux_arr_ints = HllUtil<std::allocator<uint8_t>>::computeLgArrInts(HLL, aux_count, lg_k);
  }

  const size_t image_size = hll_constants::HLL_BYTE_ARR_START
      + HllArray<std::allocator<uint8_t>>::hll4ArrBytes(lg_k)
      + aux_count * sizeof(uint32_t);
  std::vector<uint8_t> image(image_size, 0);

  image[hll_constants::PREAMBLE_INTS_BYTE] = hll_constants::HLL_PREINTS;
  image[hll_constants::SER_VER_BYTE] = hll_constants::SER_VER;
  image[hll_constants::FAMILY_BYTE] = hll_constants::FAMILY_ID;
  image[hll_constants::LG_K_BYTE] = lg_k;
  image[hll_constants::LG_ARR_BYTE] = lg_aux_arr_ints;
  uint8_t flags = hll_constants::COMPACT_FLAG_MASK | (out_of_order ? hll_constants::OUT_OF_ORDER_FLAG_MASK : 0);
  if (all_zero) { flags |= hll_constants::EMPTY_FLAG_MASK; }
  image[hll_constants::FLAGS_BYTE] = flags;
  image[hll_constants::HLL_CUR_MIN_BYTE] = cur_min;
  image[hll_constants::MODE_BYTE] = 0x02; // curMode = HLL, target = HLL_4

  const double hip_accum = 0.0; // unions are out-of-order; HIP is not used
  std::memcpy(image.data() + hll_constants::HIP_ACCUM_DOUBLE, &hip_accum, sizeof(double));
  std::memcpy(image.data() + hll_constants::KXQ0_DOUBLE, &kxq0, sizeof(double));
  std::memcpy(image.data() + hll_constants::KXQ1_DOUBLE, &kxq1, sizeof(double));
  std::memcpy(image.data() + hll_constants::CUR_MIN_COUNT_INT, &num_at_cur_min, sizeof(uint32_t));
  std::memcpy(image.data() + hll_constants::AUX_COUNT_INT, &aux_count, sizeof(uint32_t));

  uint8_t* registers = image.data() + hll_constants::HLL_BYTE_ARR_START;
  for (uint32_t i = 0; i < k; ++i) {
    const uint32_t delta = static_cast<uint32_t>(regs[i]) - cur_min;
    const uint8_t nibble = (delta >= hll_constants::AUX_TOKEN)
        ? hll_constants::AUX_TOKEN : static_cast<uint8_t>(delta);
    if ((i & 1u) == 0) { registers[i >> 1] = static_cast<uint8_t>((registers[i >> 1] & 0xf0) | (nibble & 0x0f)); }
    else               { registers[i >> 1] = static_cast<uint8_t>((registers[i >> 1] & 0x0f) | ((nibble & 0x0f) << 4)); }
  }

  uint8_t* aux_ptr = registers + HllArray<std::allocator<uint8_t>>::hll4ArrBytes(lg_k);
  for (uint32_t coupon : aux_coupons) {
    std::memcpy(aux_ptr, &coupon, sizeof(uint32_t));
    aux_ptr += sizeof(uint32_t);
  }
  return image;
}

inline shard_rollup_result stock_fallback(const std::vector<std::vector<uint8_t>>& images, uint8_t lg_max_k) {
  hll_union union_op(lg_max_k);
  for (const auto& image : images) {
    union_op.update(hll_sketch::deserialize(image.data(), image.size()));
  }
  hll_sketch result = union_op.get_result(HLL_4);
  std::vector<uint8_t> image = result.serialize_compact();
  const double estimate = hll_sketch::deserialize(image.data(), image.size()).get_estimate();
  return {std::move(image), estimate, result.get_lg_config_k(), images.size(), false};
}

} // namespace shard_rollup_detail

/**
 * Union a batch of serialized shard HLL images into one compact HLL_4 image.
 *
 * @param images compact serialized HLL sketches produced by edge shards
 * @param lg_max_k upper bound on the effective union lg_k (matches hll_union);
 *        the result precision is the smallest lg_k seen among the images and
 *        this cap, exactly as for hll_union
 * @return the canonical union image, its estimate and effective lg_k
 */
inline shard_rollup_result rollup_shard_images(const std::vector<std::vector<uint8_t>>& images,
                                               uint8_t lg_max_k = hll_constants::MAX_LOG_K) {
  if (images.empty()) {
    hll_union empty_union(lg_max_k);
    hll_sketch result = empty_union.get_result(HLL_4);
    std::vector<uint8_t> image = result.serialize_compact();
    return {std::move(image), result.get_estimate(), result.get_lg_config_k(), 0, false};
  }

  for (const auto& image : images) {
    if (!shard_rollup_detail::is_compact_hll4_register_image(image)) {
      return shard_rollup_detail::stock_fallback(images, lg_max_k);
    }
  }

  uint8_t lg_min = hll_constants::MAX_LOG_K;
  for (const auto& image : images) { lg_min = std::min(lg_min, image[hll_constants::LG_K_BYTE]); }
  const uint8_t lg_out = std::min(lg_min, lg_max_k);
  const uint32_t k_out = 1u << lg_out;
  std::vector<uint8_t> accumulator(k_out, 0);

  for (const auto& image : images) {
    const uint8_t src_lg = image[hll_constants::LG_K_BYTE];
    const uint8_t cur_min = image[hll_constants::HLL_CUR_MIN_BYTE];
    const uint8_t* nibbles = image.data() + hll_constants::HLL_BYTE_ARR_START;
    hll_merge_detail::merge_hll4_nibbles<std::allocator<uint8_t>>(
        accumulator.data(), lg_out, nibbles, src_lg, cur_min);

    uint32_t aux_count = 0;
    std::memcpy(&aux_count, image.data() + hll_constants::AUX_COUNT_INT, sizeof(uint32_t));
    const uint32_t src_k = 1u << src_lg;
    const uint8_t* aux_ptr = image.data() + hll_constants::HLL_BYTE_ARR_START
        + HllArray<std::allocator<uint8_t>>::hll4ArrBytes(src_lg);
    const uint32_t dst_mask = k_out - 1;
    for (uint32_t a = 0; a < aux_count; ++a) {
      uint32_t coupon = 0;
      std::memcpy(&coupon, aux_ptr + a * sizeof(uint32_t), sizeof(uint32_t));
      const uint32_t slot = HllUtil<std::allocator<uint8_t>>::getLow26(coupon) & (src_k - 1);
      const uint8_t value = HllUtil<std::allocator<uint8_t>>::getValue(coupon);
      const uint32_t dst_slot = slot & dst_mask;
      if (value > accumulator[dst_slot]) { accumulator[dst_slot] = value; }
    }
  }

  std::vector<uint8_t> image = shard_rollup_detail::encode_canonical_hll4(
      accumulator.data(), lg_out, /*out_of_order=*/true);
  const double estimate = hll_sketch::deserialize(image.data(), image.size()).get_estimate();
  return {std::move(image), estimate, lg_out, images.size(), true};
}

} // namespace datasketches

#endif // _SHARD_ROLLUP_HPP_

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

#ifndef _HLL8ARRAY_INTERNAL_HPP_
#define _HLL8ARRAY_INTERNAL_HPP_

#include "Hll8Array.hpp"

namespace datasketches {

template<typename A>
Hll8Array<A>::Hll8Array(uint8_t lgConfigK, const A& allocator):
HllArray<A>(lgConfigK, target_hll_type::HLL_8, allocator)
{
  const int numBytes = this->hll8ArrBytes(lgConfigK);
  this->hllByteArr_.resize(numBytes, 0);
}

template<typename A>
Hll8Array<A>::Hll8Array(const HllArray<A>& other):
  HllArray<A>(other.getLgConfigK(), target_hll_type::HLL_8, other.getAllocator())
{
  const int numBytes = this->hll8ArrBytes(this->lgConfigK_);
  this->hllByteArr_.resize(numBytes, 0);
  this->oooFlag_ = other.isOutOfOrderFlag();
  uint32_t num_zeros = 1 << this->lgConfigK_;
  
  for (const auto coupon : other) { // all = false, so skip empty values
    num_zeros--;
    internalCouponUpdate(coupon); // updates KxQ registers
  }
  
  this->numAtCurMin_ = num_zeros;
  this->hipAccum_ = other.getHipAccum();
  this->rebuild_kxq_curmin_ = false;
}

template<typename A>
std::function<void(HllSketchImpl<A>*)> Hll8Array<A>::get_deleter() const {
  return [](HllSketchImpl<A>* ptr) {
    Hll8Array<A>* hll = static_cast<Hll8Array<A>*>(ptr);
    using Hll8Alloc = typename std::allocator_traits<A>::template rebind_alloc<Hll8Array<A>>;
    Hll8Alloc hll8Alloc(hll->getAllocator());
    hll->~Hll8Array();
    hll8Alloc.deallocate(hll, 1);
  };
}

template<typename A>
Hll8Array<A>* Hll8Array<A>::copy() const {
  return HllUtil<A>::template newObject<Hll8Array<A>>(this->getAllocator(), *this);
}

template<typename A>
uint8_t Hll8Array<A>::getSlot(uint32_t slotNo) const {
  return this->hllByteArr_[slotNo];
}

template<typename A>
void Hll8Array<A>::putSlot(uint32_t slotNo, uint8_t value) {
  this->hllByteArr_[slotNo] = value;
}

template<typename A>
uint32_t Hll8Array<A>::getHllByteArrBytes() const {
  return this->hll8ArrBytes(this->lgConfigK_);
}

template<typename A>
HllSketchImpl<A>* Hll8Array<A>::couponUpdate(uint32_t coupon) {
  internalCouponUpdate(coupon);
  return this;
}

template<typename A>
void Hll8Array<A>::internalCouponUpdate(uint32_t coupon) {
  const uint32_t configKmask = (1 << this->lgConfigK_) - 1;
  const uint32_t slotNo = HllUtil<A>::getLow26(coupon) & configKmask;
  const uint8_t newVal = HllUtil<A>::getValue(coupon);

  const uint8_t curVal = this->hllByteArr_[slotNo];
  if (newVal > curVal) {
    // A prior HLL merge may have left the estimator state stale. Rebuild it before applying
    // an incremental update for a changed register.
    this->check_rebuild_kxq_cur_min();
    this->hllByteArr_[slotNo] = newVal;
    this->hipAndKxQIncrementalUpdate(curVal, newVal);
    this->numAtCurMin_ -= curVal == 0; // interpret numAtCurMin as num zeros
  }
}

template<typename A>
void Hll8Array<A>::mergeList(const CouponList<A>& src) {
  for (const auto coupon: src) {
    internalCouponUpdate(coupon);
  }
}

template<typename A>
void Hll8Array<A>::mergeHll(const HllArray<A>& src) {
  // at this point src_k >= dst_k
  const uint8_t src_lg_k = src.getLgConfigK();
  const uint8_t dst_lg_k = this->getLgConfigK();
  const uint32_t src_k = static_cast<uint32_t>(1) << src_lg_k;
  const uint32_t dst_k = static_cast<uint32_t>(1) << dst_lg_k;
  const uint32_t dst_mask = dst_k - 1;
  const bool same_k = (src_lg_k == dst_lg_k);
  uint8_t* data = this->hllByteArr_.data();
  const auto& src_arr = src.getHllArray();

  switch (src.getTgtHllType()) {
  case target_hll_type::HLL_8: {
    const uint8_t* src_data = src_arr.data();
    if (same_k) {
      // The compiler turns this into an efficient vectorized loop; the packed-word
      // SWAR form is slower on targets with byte-wise SIMD max.
      for (uint32_t i = 0; i < dst_k; ++i) {
        data[i] = std::max(data[i], src_data[i]);
      }
    } else {
      // downsampling folds several source registers into one destination register
      for (uint32_t i = 0; i < src_k; ++i) {
        const uint32_t j = i & dst_mask;
        data[j] = std::max(data[j], src_data[i]);
      }
    }
    break;
  }
  case target_hll_type::HLL_6: {
    const uint8_t* ptr = src_arr.data();
    if (same_k) {
      for (uint32_t g = 0; g < dst_k / 4; ++g) {
        const uint32_t i = 4 * g;
        const uint8_t b0 = ptr[3 * g];
        const uint8_t b1 = ptr[3 * g + 1];
        const uint8_t b2 = ptr[3 * g + 2];
        data[i] = std::max(data[i], static_cast<uint8_t>(b0 & 0x3f));
        data[i + 1] = std::max(data[i + 1], static_cast<uint8_t>((b0 >> 6) | ((b1 & 0x0f) << 2)));
        data[i + 2] = std::max(data[i + 2], static_cast<uint8_t>((b1 >> 4) | ((b2 & 0x03) << 4)));
        data[i + 3] = std::max(data[i + 3], static_cast<uint8_t>(b2 >> 2));
      }
    } else {
      uint32_t i = 0;
      while (i < src_k) {
        const uint8_t b0 = *ptr++;
        const uint8_t b1 = *ptr++;
        const uint8_t b2 = *ptr++;
        data[i & dst_mask] = std::max(data[i & dst_mask], static_cast<uint8_t>(b0 & 0x3f));
        data[(i + 1) & dst_mask] = std::max(data[(i + 1) & dst_mask],
            static_cast<uint8_t>((b0 >> 6) | ((b1 & 0x0f) << 2)));
        data[(i + 2) & dst_mask] = std::max(data[(i + 2) & dst_mask],
            static_cast<uint8_t>((b1 >> 4) | ((b2 & 0x03) << 4)));
        data[(i + 3) & dst_mask] = std::max(data[(i + 3) & dst_mask], static_cast<uint8_t>(b2 >> 2));
        i += 4;
      }
    }
    break;
  }
  default: { // HLL_4
    const auto& src4 = static_cast<const Hll4Array<A>&>(src);
    const uint8_t cur_min = src4.getCurMin();
    // Unlike HLL_6/HLL_8, an HLL_4 image may have registers whose actual value equals
    // curMin (raw nibble 0). Those must be merged too: dropping them loses data and
    // makes the result depend on the order shards arrive in.
    // A 256-entry table expands one packed byte into two register bytes, 0 is a real value.
    uint16_t lut[256];
    uint8_t expanded[16];
    for (uint8_t i = 0; i < hll_constants::AUX_TOKEN; ++i) {
      expanded[i] = static_cast<uint8_t>(cur_min + i);
    }
    expanded[hll_constants::AUX_TOKEN] = 0; // patched from the aux map afterwards
    for (uint32_t b = 0; b < 256; ++b) {
      lut[b] = static_cast<uint16_t>(expanded[b & hll_constants::loNibbleMask])
          | (static_cast<uint16_t>(expanded[b >> 4]) << 8);
    }
    const uint8_t* src_data = src_arr.data();
    if (same_k) {
      for (uint32_t b = 0; b < (dst_k >> 1); ++b) {
        const uint16_t v = lut[src_data[b]];
        const uint32_t i0 = b << 1;
        data[i0] = std::max(data[i0], static_cast<uint8_t>(v & 0xff));
        data[i0 + 1] = std::max(data[i0 + 1], static_cast<uint8_t>(v >> 8));
      }
    } else {
      uint32_t nibble_idx = 0;
      for (uint32_t b = 0; b < (src_k >> 1); ++b) {
        const uint16_t v = lut[src_data[b]];
        const uint32_t j0 = nibble_idx & dst_mask;
        const uint32_t j1 = (nibble_idx + 1) & dst_mask;
        data[j0] = std::max(data[j0], static_cast<uint8_t>(v & 0xff));
        data[j1] = std::max(data[j1], static_cast<uint8_t>(v >> 8));
        nibble_idx += 2;
      }
    }
    AuxHashMap<A>* aux = src4.getAuxHashMap();
    if (aux != nullptr) {
      for (const uint32_t coupon: *aux) {
        const uint32_t j = HllUtil<A>::getLow26(coupon) & dst_mask;
        data[j] = std::max(data[j], HllUtil<A>::getValue(coupon));
      }
    }
    break;
  }
  }
  this->setRebuildKxqCurminFlag(true);
}


}

#endif // _HLL8ARRAY_INTERNAL_HPP_

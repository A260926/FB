// field_view.h
//
// Non-owning, numpy-free views used to address possibly strided input
// arrays by logical C-order flat index.
//
// The marchers keep their original flat addressing (cell i ranges over
// the logical shape in C order), so a view only has to translate a
// logical flat index to a physical byte offset. Contiguous inputs take
// a trivial direct-index fast path; only genuinely strided arrays pay
// the coordinate decomposition.
//
// All arithmetic in the marchers stays double precision, exactly as it
// did after PyArray_FROMANY(..., NPY_DOUBLE) in the old code: an element
// of any supported numeric dtype is converted to double with a
// round-to-nearest cast, the same conversion NumPy performs. Reading
// through the view avoids materialising a full-size double copy, which
// is what keeps strided, transposed and single-precision inputs within
// the memory budget.

#pragma once

#include <cstdint>
#include <cstring>

const int FMM_MAX_DIM = 12;

namespace fmm_detail {

// IEEE-754 half precision (numpy float16) to float, implemented directly
// so the conversion does not depend on a compiler-specific half type.
inline double half_to_double(const void *p)
{
  std::uint16_t h;
  std::memcpy(&h, p, sizeof(h));
  std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
  std::uint32_t exp = (h >> 10) & 0x1fu;
  std::uint32_t mant = h & 0x3ffu;
  std::uint32_t f;
  if (exp == 0) {
    if (mant == 0) {
      f = sign;
    } else {
      // subnormal: normalize
      exp = 127 - 15 + 1;
      while ((mant & 0x400u) == 0) { mant <<= 1; --exp; }
      mant &= 0x3ffu;
      f = sign | (exp << 23) | (mant << 13);
    }
  } else if (exp == 31) {
    f = sign | 0x7f800000u | (mant << 13); // inf or nan
  } else {
    f = sign | ((exp - 15 + 127) << 23) | (mant << 13);
  }
  float v;
  std::memcpy(&v, &f, sizeof(v));
  return static_cast<double>(v);
}

} // namespace fmm_detail

class DoubleField
{
 public:
  enum Kind {
    F64, F32, F16,
    I8, U8, I16, U16, I32, U32, I64, U64, BOOL
  };

  DoubleField() : data_(nullptr), ndim_(0), kind_(F64), elemsize_(8),
                  contiguous_(false)
  {
    for (int d = 0; d < FMM_MAX_DIM; ++d) { strideB_[d] = 0; shape_[d] = 0; }
  }

  DoubleField(const void *data, int ndim, const int *shape,
              const int64_t *strideB, Kind kind)
    : data_(data), ndim_(ndim), kind_(kind),
      elemsize_(kindSize(kind))
  {
    for (int d = 0; d < ndim; ++d) {
      shape_[d] = shape[d];
      strideB_[d] = strideB[d];
    }
    contiguous_ = isContiguous();
  }

  // Contiguous double convenience constructor used by the C++ test harness.
  DoubleField(const double *data, int ndim, const int *shape)
    : data_(data), ndim_(ndim), kind_(F64), elemsize_(8), contiguous_(true)
  {
    for (int d = 0; d < ndim; ++d) shape_[d] = shape[d];
    int64_t s = static_cast<int64_t>(sizeof(double));
    for (int d = ndim - 1; d >= 0; --d) {
      strideB_[d] = s;
      s *= shape_[d];
    }
  }

  bool valid() const { return data_ != nullptr; }

  double get(int i) const
  {
    // Hot fast paths for the dominant contiguous double and float inputs:
    // a single indexed load, no per-element switch or memcpy.
    if (contiguous_) {
      if (kind_ == F64)
        return static_cast<const double *>(data_)[i];
      if (kind_ == F32)
        return static_cast<double>(static_cast<const float *>(data_)[i]);
      return decode(static_cast<const char *>(data_) +
                    static_cast<int64_t>(i) * elemsize_);
    }
    return decode(static_cast<const char *>(data_) + byteOffset(i));
  }

  double operator()(int i) const { return get(i); }

 private:
  static std::size_t kindSize(Kind kind)
  {
    switch (kind) {
      case F64: case I64: case U64: return 8;
      case F32: case I32: case U32: return 4;
      case F16: case I16: case U16: return 2;
      case I8: case U8: case BOOL: return 1;
    }
    return 8;
  }

  std::size_t elemsize() const { return elemsize_; }

  double decode(const char *p) const
  {
    switch (kind_) {
      case F64: { double v; std::memcpy(&v, p, 8); return v; }
      case F32: { float v; std::memcpy(&v, p, 4); return static_cast<double>(v); }
      case F16: return fmm_detail::half_to_double(p);
      case I8:  { std::int8_t v;  std::memcpy(&v, p, 1); return static_cast<double>(v); }
      case U8:  { std::uint8_t v; std::memcpy(&v, p, 1); return static_cast<double>(v); }
      case I16: { std::int16_t v;  std::memcpy(&v, p, 2); return static_cast<double>(v); }
      case U16: { std::uint16_t v; std::memcpy(&v, p, 2); return static_cast<double>(v); }
      case I32: { std::int32_t v;  std::memcpy(&v, p, 4); return static_cast<double>(v); }
      case U32: { std::uint32_t v; std::memcpy(&v, p, 4); return static_cast<double>(v); }
      case I64: { std::int64_t v;  std::memcpy(&v, p, 8); return static_cast<double>(v); }
      case U64: { std::uint64_t v; std::memcpy(&v, p, 8); return static_cast<double>(v); }
      case BOOL: { unsigned char v; std::memcpy(&v, p, 1); return v ? 1.0 : 0.0; }
    }
    return 0.0;
  }

  bool isContiguous() const
  {
    int64_t expected = static_cast<int64_t>(elemsize_);
    for (int d = ndim_ - 1; d >= 0; --d) {
      if (strideB_[d] != expected) return false;
      expected *= shape_[d];
    }
    return true;
  }

  int64_t byteOffset(int i) const
  {
    int64_t off = 0;
    int rem = i;
    for (int d = ndim_ - 1; d >= 0; --d) {
      int coord = rem % shape_[d];
      rem /= shape_[d];
      off += static_cast<int64_t>(coord) * strideB_[d];
    }
    return off;
  }

  const void *data_;
  int64_t strideB_[FMM_MAX_DIM];
  int shape_[FMM_MAX_DIM];
  int ndim_;
  Kind kind_;
  std::size_t elemsize_;
  bool contiguous_;
};

// Truthy view for masks (masked-array mask and extension mask).
// Supports byte/bool, 32/64-bit integer and 32/64-bit float storage with
// arbitrary strides; an element counts as set when its value is non-zero.
class MaskField
{
 public:
  enum Kind { BYTE, INT16, INT32, INT64, FLOAT32, FLOAT64 };

  MaskField() : data_(nullptr), ndim_(0), kind_(BYTE), present_(false)
  {
    for (int d = 0; d < FMM_MAX_DIM; ++d) { strideB_[d] = 0; shape_[d] = 0; }
  }

  MaskField(const void *data, int ndim, const int *shape,
            const int64_t *strideB, Kind kind)
    : data_(data), ndim_(ndim), kind_(kind), present_(data != nullptr)
  {
    for (int d = 0; d < ndim; ++d) {
      shape_[d] = shape[d];
      strideB_[d] = strideB[d];
    }
  }

  // A default-constructed MaskField reads as all-zero.
  bool present() const { return present_; }

  bool get(int i) const
  {
    if (!present_) return false;
    const char *p = static_cast<const char *>(data_) + byteOffset(i);
    switch (kind_) {
      case BYTE: {
        unsigned char v;
        std::memcpy(&v, p, 1);
        return v != 0;
      }
      case INT16: {
        int16_t v;
        std::memcpy(&v, p, 2);
        return v != 0;
      }
      case INT32: {
        int32_t v;
        std::memcpy(&v, p, 4);
        return v != 0;
      }
      case INT64: {
        int64_t v;
        std::memcpy(&v, p, 8);
        return v != 0;
      }
      case FLOAT32: {
        float v;
        std::memcpy(&v, p, 4);
        return v != 0.0f;
      }
      case FLOAT64: {
        double v;
        std::memcpy(&v, p, 8);
        return v != 0.0;
      }
    }
    return false;
  }

  bool operator()(int i) const { return get(i); }

 private:
  int64_t byteOffset(int i) const
  {
    int64_t off = 0;
    int rem = i;
    for (int d = ndim_ - 1; d >= 0; --d) {
      int coord = rem % shape_[d];
      rem /= shape_[d];
      off += static_cast<int64_t>(coord) * strideB_[d];
    }
    return off;
  }

  const void *data_;
  int64_t strideB_[FMM_MAX_DIM];
  int shape_[FMM_MAX_DIM];
  int ndim_;
  Kind kind_;
  bool present_;
};

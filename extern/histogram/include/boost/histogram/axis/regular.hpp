// Copyright 2015-2018 Hans Dembinski
//
// Distributed under the Boost Software License, Version 1.0.
// (See accompanying file LICENSE_1_0.txt
// or copy at http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_HISTOGRAM_AXIS_REGULAR_HPP
#define BOOST_HISTOGRAM_AXIS_REGULAR_HPP

#include <boost/core/nvp.hpp>
#include <boost/histogram/axis/interval_view.hpp>
#include <boost/histogram/axis/iterator.hpp>
#include <boost/histogram/axis/metadata_base.hpp>
#include <boost/histogram/axis/option.hpp>
#include <boost/histogram/detail/convert_integer.hpp>
#include <boost/histogram/detail/relaxed_equal.hpp>
#include <boost/histogram/detail/replace_type.hpp>
#include <boost/histogram/fwd.hpp>
#include <boost/mp11/utility.hpp>
#include <boost/throw_exception.hpp>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace boost {
namespace histogram {
namespace detail {

template <class T>
using get_scale_type_helper = typename T::value_type;

template <class T>
using get_scale_type = mp11::mp_eval_or<T, detail::get_scale_type_helper, T>;

struct one_unit {};

template <class T>
T operator*(T&& t, const one_unit&) {
  return std::forward<T>(t);
}

template <class T>
T operator/(T&& t, const one_unit&) {
  return std::forward<T>(t);
}

template <class T>
using get_unit_type_helper = typename T::unit_type;

template <class T>
using get_unit_type = mp11::mp_eval_or<one_unit, detail::get_unit_type_helper, T>;

template <class T, class R = get_scale_type<T>>
R get_scale(const T& t) {
  return t / get_unit_type<T>();
}

} // namespace detail

namespace axis {

namespace transform {

/// Identity transform for equidistant bins.
struct id {
  /// Pass-through.
  template <class T>
  static T forward(T&& x) noexcept {
    return std::forward<T>(x);
  }

  /// Pass-through.
  template <class T>
  static T inverse(T&& x) noexcept {
    return std::forward<T>(x);
  }

  template <class Archive>
  void serialize(Archive&, unsigned /* version */) {}
};

/// Log transform for equidistant bins in log-space.
struct log {
  /// Returns log(x) of external value x.
  template <class T>
  static T forward(T x) {
    return std::log(x);
  }

  /// Returns exp(x) for internal value x.
  template <class T>
  static T inverse(T x) {
    return std::exp(x);
  }

  template <class Archive>
  void serialize(Archive&, unsigned /* version */) {}
};

/// Sqrt transform for equidistant bins in sqrt-space.
struct sqrt {
  /// Returns sqrt(x) of external value x.
  template <class T>
  static T forward(T x) {
    return std::sqrt(x);
  }

  /// Returns x^2 of internal value x.
  template <class T>
  static T inverse(T x) {
    return x * x;
  }

  template <class Archive>
  void serialize(Archive&, unsigned /* version */) {}
};

/// Pow transform for equidistant bins in pow-space.
struct pow {
  double power = 1; /**< power index */

  /// Make transform with index p.
  explicit pow(double p) : power(p) {}
  pow() = default;

  /// Returns pow(x, power) of external value x.
  template <class T>
  auto forward(T x) const {
    return std::pow(x, power);
  }

  /// Returns pow(x, 1/power) of external value x.
  template <class T>
  auto inverse(T x) const {
    return std::pow(x, 1.0 / power);
  }

  bool operator==(const pow& o) const noexcept { return power == o.power; }

  template <class Archive>
  void serialize(Archive& ar, unsigned /* version */) {
    ar& make_nvp("power", power);
  }
};

} // namespace transform

#ifndef BOOST_HISTOGRAM_DOXYGEN_INVOKED
// Type envelope to mark value as step size
template <class T>
struct step_type {
  T value;
};
#endif

/**
  Helper function to mark argument as step size.
 */
template <class T>
step_type<T> step(T t) {
  return step_type<T>{t};
}

/** Axis for equidistant intervals on the real line.

  The most common binning strategy. Very fast. Binning is a O(1) operation.

  If the axis has an overflow bin (the default), a value on the upper edge of the last
  bin is put in the overflow bin. The axis range represents a semi-open interval.

  If the overflow bin is deactivated, then a value on the upper edge of the last bin is
  still counted towards the last bin. The axis range represents a closed interval.

  The options `growth` and `circular` are mutually exclusive.

  @tparam Value input value type, must be floating point.
  @tparam Transform builtin or user-defined transform type.
  @tparam MetaData type to store meta data.
  @tparam Options see boost::histogram::axis::option.
 */
template <class Value, class Transform, class MetaData, class Options>
class regular : public iterator_mixin<regular<Value, Transform, MetaData, Options>>,
                protected detail::replace_default<Transform, transform::id>,
                public metadata_base_t<MetaData> {
  // these must be private, so that they are not automatically inherited
  using value_type = Value;
  using transform_type = detail::replace_default<Transform, transform::id>;
  using metadata_base = metadata_base_t<MetaData>;
  using metadata_type = typename metadata_base::metadata_type;
  using options_type =
      detail::replace_default<Options, decltype(option::underflow | option::overflow)>;

  using unit_type = detail::get_unit_type<value_type>;
  using internal_value_type = detail::get_scale_type<value_type>;

public:
  constexpr regular() = default;

  /** Construct n bins over real transformed range [start, stop).

    @param trans    transform instance to use.
    @param n        number of bins.
    @param start    low edge of first bin.
    @param stop     high edge of last bin.
    @param meta     description of the axis (optional).
    @param options  see boost::histogram::axis::option (optional).

    The constructor throws `std::invalid_argument` if n is zero, or if start and stop
    produce an invalid range after transformation.

    The arguments meta and alloc are passed by value. If you move either of them into the
    axis and the constructor throws, their values are lost. Do not move if you cannot
    guarantee that the bin description is not valid.
   */
  regular(transform_type trans, unsigned n, value_type start, value_type stop,
          metadata_type meta = {}, options_type options = {})
      : transform_type(std::move(trans))
      , metadata_base(std::move(meta))
      , size_(static_cast<index_type>(n))
      , min_(this->forward(detail::get_scale(start)))
      , delta_(this->forward(detail::get_scale(stop)) - min_) {
    // static_asserts were moved here from class scope to satisfy deduction in gcc>=11
    static_assert(std::is_nothrow_move_constructible<transform_type>::value,
                  "transform must be no-throw move constructible");
    static_assert(std::is_nothrow_move_assignable<transform_type>::value,
                  "transform must be no-throw move assignable");
    static_assert(std::is_floating_point<internal_value_type>::value,
                  "regular axis requires floating point type");
    static_assert(!(options.test(option::circular) && options.test(option::growth)),
                  "circular and growth options are mutually exclusive");
    if (size() <= 0) BOOST_THROW_EXCEPTION(std::invalid_argument("bins > 0 required"));
    if (!std::isfinite(min_) || !std::isfinite(delta_))
      BOOST_THROW_EXCEPTION(
          std::invalid_argument("forward transform of start or stop invalid"));
    if (delta_ == 0)
      BOOST_THROW_EXCEPTION(std::invalid_argument("range of axis is zero"));
    build_edge_cache();
  }

  /** Construct n bins over real range [start, stop).

     @param n        number of bins.
     @param start    low edge of first bin.
     @param stop     high edge of last bin.
     @param meta     description of the axis (optional).
     @param options  see boost::histogram::axis::option (optional).
   */
  explicit regular(unsigned n, value_type start, value_type stop, metadata_type meta = {},
                   options_type options = {})
      : regular({}, n, start, stop, std::move(meta), options) {}

  /** Construct bins with the given step size over real transformed range
     [start, stop).

     @param trans    transform instance to use.
     @param step     width of a single bin.
     @param start    low edge of first bin.
     @param stop     upper limit of high edge of last bin (see below).
     @param meta     description of the axis (optional).
     @param options  see boost::histogram::axis::option (optional).

     The axis computes the number of bins as n = abs(stop - start) / step,
     rounded down. This means that stop is an upper limit to the actual value
     (start + n * step).
   */
  template <class T>
  explicit regular(transform_type trans, step_type<T> step, value_type start,
                   value_type stop, metadata_type meta = {}, options_type options = {})
      : regular(trans, static_cast<index_type>(std::abs(stop - start) / step.value),
                start,
                start + static_cast<index_type>(std::abs(stop - start) / step.value) *
                            step.value,
                std::move(meta), options) {}

  /** Construct bins with the given step size over real range [start, stop).

     @param step     width of a single bin.
     @param start    low edge of first bin.
     @param stop     upper limit of high edge of last bin (see below).
     @param meta     description of the axis (optional).
     @param options  see boost::histogram::axis::option (optional).

     The axis computes the number of bins as n = abs(stop - start) / step,
     rounded down. This means that stop is an upper limit to the actual value
     (start + n * step).
   */
  template <class T>
  explicit regular(step_type<T> step, value_type start, value_type stop,
                   metadata_type meta = {}, options_type options = {})
      : regular({}, step, start, stop, std::move(meta), options) {}

  /// Constructor used by algorithm::reduce to shrink and rebin (not for users).
  regular(const regular& src, index_type begin, index_type end, unsigned merge)
      : regular(src.transform(), (end - begin) / merge, src.value(begin), src.value(end),
                src.metadata()) {
    assert((end - begin) % merge == 0);
    if (options_type::test(option::circular) && !(begin == 0 && end == src.size()))
      BOOST_THROW_EXCEPTION(std::invalid_argument("cannot shrink circular axis"));
  }
  /// Return instance of the transform type.
  const transform_type& transform() const noexcept { return *this; }

  /// Return index for value argument.
  index_type index(value_type x) const noexcept {
    // Runs in hot loop, please measure impact of changes.
    //
    // The bin assignment must agree exactly with the edges reported by value():
    // bin i is [value(i), value(i+1)). The index from the forward transform
    // alone, (forward(x) - min) / delta * size, suffers from floating point
    // rounding, so a reading on (or one ULP from) a reported edge can land one
    // bin off in either direction. We reconcile against edge_value_, which
    // caches the reported real-space edges value(k). Comparing in real space is
    // required because two distinct real values can round to the same
    // forward-transformed value. The reconciliation is gated: only readings
    // whose transformed index lands within edge_tolerance of an integer can
    // possibly be mis-binned, so the (cache-miss) edge comparisons are skipped
    // for ordinary in-bin readings. The cache itself is immutable after
    // construction, hence the hot path calls forward() exactly once per
    // reading and never inverse().
    const auto fx = this->forward(x / unit_type{});
    if (size_ == 0) return 0; // default-constructed axis has no bins or edge cache
    if (options_type::test(option::circular)) {
      if (!std::isfinite(fx)) return size(); // NaN or non-finite -> overflow slot
      auto zr = (fx - min_) * inv_delta_;
      zr -= std::floor(zr);
      const auto zn = zr * size();
      auto i = static_cast<index_type>(zn);
      if (i >= size()) i = size() - 1; // zr == 1.0 wraps into the last bin
      const auto j = static_cast<index_type>(std::nearbyint(zn));
      if (std::fabs(zn - static_cast<internal_value_type>(j)) <= edge_tol_) {
        // wrap x into the base period [value(0), value(size)) for edge compare
        const auto period = edge_value_[size_] - edge_value_[0];
        auto red = std::fmod(x - edge_value_[0], period);
        if (red < 0) red += period;
        const auto y = edge_value_[0] + red;
        if (j >= size_) {
          // full-period seam: a wrapped value back at the start belongs to bin 0
          if (size_ == 1 || y < edge_value_[1]) return 0;
          i = size_ - 1;
        } else if (j >= 1 && y < edge_value_[j]) {
          i = j - 1;
        } else {
          i = j;
        }
      }
      return i;
    }
    if (std::isnan(fx)) return size(); // NaN goes to the overflow slot
    const auto zn = (fx - min_) * index_scale_;
    const bool reversed = delta_ < 0;
    if (!reversed) {
      if (zn < 0.0) {
        // the first edge can round to a tiny negative transformed index
        if (x < edge_value_[0]) return -1;
        return 0;
      }
      if (zn >= size_) {
        // transformed index at/past the end; the real-space edge decides
        // whether rounding merely pushed an interior reading up
        if (x < edge_value_[size_]) {
          auto i = size_ - 1;
          if (near_integer(zn, i) && i > 0 && x < edge_value_[i]) --i;
          return i;
        }
        // half-open interval: the upper edge goes to overflow, unless the
        // axis has no overflow bin, where the last bin is closed
        if (!options_type::test(option::overflow) && x == edge_value_[size_])
          return size() - 1;
        return size();
      }
      // interior fast path: the gate fires only when the truncated index lies
      // within edge_tol_ of an integer; ordinary in-bin readings pay just one
      // fabs comparison and never touch the edge cache.
      auto i = static_cast<index_type>(zn);
      const auto j = static_cast<index_type>(std::nearbyint(zn));
      if (std::fabs(zn - static_cast<internal_value_type>(j)) <= edge_tol_) {
        if (x >= edge_value_[size_]) {
          if (!options_type::test(option::overflow) && x == edge_value_[size_])
            return size() - 1;
          return size();
        }
        if (x < edge_value_[0]) return -1;
        // x belongs to bin j iff it reaches edge j; rounding can only move it
        // one bin below the nearest integer
        i = (j >= 1 && x < edge_value_[j]) ? j - 1 : j;
      }
      return i;
    }
    // reversed axis: edges descend, bin i is (value(i+1), value(i)] and an
    // interior edge value(j) still belongs to bin j.
    if (zn < 0.0) {
      if (x > edge_value_[0]) return -1;
      return 0;
    }
    if (zn >= size_) {
      if (x > edge_value_[size_]) {
        auto i = size_ - 1;
        if (near_integer(zn, i) && i > 0 && x > edge_value_[i]) --i;
        return i;
      }
      if (!options_type::test(option::overflow) && x == edge_value_[size_])
        return size() - 1;
      return size();
    }
    auto i = static_cast<index_type>(zn);
    if (near_integer(zn, i)) {
      if (x <= edge_value_[size_]) {
        if (!options_type::test(option::overflow) && x == edge_value_[size_])
          return size() - 1;
        return size();
      }
      if (x > edge_value_[0]) return -1;
      // descending edges: reconcile at most one bin in either direction
      if (i + 1 < size_ && x <= edge_value_[i + 1]) ++i;
      else if (i > 0 && x > edge_value_[i]) --i;
    }
    return i;
  }

  // True when the (real-valued) transformed index lies close enough to an
  // integer that floating point rounding of an exact edge reading could have
  // moved the truncated index. Sized conservatively: across linear, log, sqrt
  // and pow axes (including powers up to 200 and 200k bins) the observed error
  // stays below ~120 ulps of the transformed index, while ordinary in-bin
  // readings essentially never enter this band. The band is precomputed per
  // axis, so the hot-path test is two comparisons only.
  bool near_integer(internal_value_type zn, index_type i) const noexcept {
    const auto d = zn - static_cast<internal_value_type>(i);
    return d <= edge_tol_ || (internal_value_type{1} - d) <= edge_tol_;
  }

  /// Returns index and shift (if axis has grown) for the passed argument.
  std::pair<index_type, index_type> update(value_type x) noexcept {
    assert(options_type::test(option::growth));
    if (size_ == 0) return {0, 0}; // default-constructed axis has no edge cache
    const auto fx = this->forward(x / unit_type{});
    const auto z = (fx - min_) / delta_;
    if (z < 1) {
      if (z >= 0) {
        // in range: reconcile the truncated index exactly like index() so a
        // reading on an interior reported edge never lands off
        auto i = static_cast<axis::index_type>(z * size());
        const auto zn = (fx - min_) * index_scale_;
        if (delta_ >= 0) {
          if (i >= size()) i = size() - 1;
          const auto j = static_cast<axis::index_type>(std::nearbyint(zn));
          if (std::fabs(zn - static_cast<internal_value_type>(j)) <= edge_tol_)
            i = (j >= 1 && x < edge_value_[j]) ? j - 1 : j;
        } else if (near_integer(zn, i)) {
          if (i + 1 < size_ && x <= edge_value_[i + 1]) ++i;
          else if (i > 0 && x > edge_value_[i]) --i;
        }
        return {i, 0};
      }
      // A reading on the first reported edge can round to slightly negative z
      // for a non-perfectly-monotonic transform; it is still the first bin.
      if (delta_ >= 0 && x >= edge_value_[0]) return {0, 0};
      if (z != -std::numeric_limits<internal_value_type>::infinity()) {
        const auto stop = min_ + delta_;
        const auto i = static_cast<axis::index_type>(std::floor(z * size()));
        min_ += i * (delta_ / size());
        delta_ = stop - min_;
        size_ -= i;
        build_edge_cache();
        return {0, -i};
      }
      // z is -infinity
      return {-1, 0};
    }
    // z either beyond range, infinite, or NaN
    if (z < std::numeric_limits<internal_value_type>::infinity()) {
      const auto i = static_cast<axis::index_type>(z * size());
      const auto n = i - size() + 1;
      delta_ /= size();
      delta_ *= size() + n;
      size_ += n;
      build_edge_cache();
      return {i, -n};
    }
    // z either infinite or NaN
    return {size(), 0};
  }

  /// Return value for fractional index argument.
  value_type value(real_index_type i) const noexcept {
    auto z = i / size();
    if (!options_type::test(option::circular) && z < 0.0)
      z = -std::numeric_limits<internal_value_type>::infinity() * delta_;
    else if (options_type::test(option::circular) || z <= 1.0)
      z = (1.0 - z) * min_ + z * (min_ + delta_);
    else {
      z = std::numeric_limits<internal_value_type>::infinity() * delta_;
    }
    return static_cast<value_type>(this->inverse(z) * unit_type());
  }

  /// Return bin for index argument.
  decltype(auto) bin(index_type idx) const noexcept {
    return interval_view<regular>(*this, idx);
  }

  /// Returns the number of bins, without over- or underflow.
  index_type size() const noexcept { return size_; }

  /// Returns the options.
  static constexpr unsigned options() noexcept { return options_type::value; }

  template <class V, class T, class M, class O>
  bool operator==(const regular<V, T, M, O>& o) const noexcept {
    return detail::relaxed_equal{}(transform(), o.transform()) && size() == o.size() &&
           min_ == o.min_ && delta_ == o.delta_ &&
           detail::relaxed_equal{}(this->metadata(), o.metadata());
  }
  template <class V, class T, class M, class O>
  bool operator!=(const regular<V, T, M, O>& o) const noexcept {
    return !operator==(o);
  }

  template <class Archive>
  void serialize(Archive& ar, unsigned /* version */) {
    ar& make_nvp("transform", static_cast<transform_type&>(*this));
    ar& make_nvp("size", size_);
    ar& make_nvp("meta", this->metadata());
    ar& make_nvp("min", min_);
    ar& make_nvp("delta", delta_);
    if (Archive::is_loading::value) build_edge_cache();
  }

private:
  // Cache the reported real-space edges value(k) for k = 0..size(). Comparing
  // the reading against these reproduces the [value(i), value(i+1)) bin
  // assignment bit-exactly, including when two distinct real values map to the
  // same forward-transformed value (e.g. near the upper end of a log axis).
  // The cache is built once (paying one inverse() call per edge up front) and
  // never mutated, so the fill hot path needs no synchronization and never
  // calls inverse() per reading.
  void build_edge_cache() {
    edge_value_.assign(static_cast<std::size_t>(size_) + 1, value_type{0});
    for (index_type k = 0; k <= size_; ++k)
      edge_value_[static_cast<std::size_t>(k)] = this->value(k);
    // Reciprocal scales turn the per-reading division in the hot path into a
    // multiplication. value() and the serialized min_/delta_ are unchanged.
    inv_delta_ = internal_value_type{1} / delta_;
    index_scale_ = static_cast<internal_value_type>(size_) * inv_delta_;
    // |zn| <= size(), so eps * (size() + 1) bounds one ulp of the transformed
    // index; factor 256 gives headroom for steep custom transforms.
    edge_tol_ = 256.0 * std::numeric_limits<internal_value_type>::epsilon() *
                (static_cast<internal_value_type>(size_) + 1);
  }

  index_type size_{0};
  internal_value_type min_{0}, delta_{1};
  internal_value_type inv_delta_{0}, index_scale_{0}, edge_tol_{0};
  std::vector<value_type> edge_value_;

  template <class V, class T, class M, class O>
  friend class regular;
};

#if __cpp_deduction_guides >= 201606

template <class T>
regular(unsigned, T, T)
    -> regular<detail::convert_integer<T, double>, transform::id, null_type>;

template <class T, class M>
regular(unsigned, T, T, M) -> regular<detail::convert_integer<T, double>, transform::id,
                                      detail::replace_cstring<std::decay_t<M>>>;

template <class T, class M, unsigned B>
regular(unsigned, T, T, M, const option::bitset<B>&)
    -> regular<detail::convert_integer<T, double>, transform::id,
               detail::replace_cstring<std::decay_t<M>>, option::bitset<B>>;

template <class Tr, class T, class = detail::requires_transform<Tr, T>>
regular(Tr, unsigned, T, T) -> regular<detail::convert_integer<T, double>, Tr, null_type>;

template <class Tr, class T, class M>
regular(Tr, unsigned, T, T, M) -> regular<detail::convert_integer<T, double>, Tr,
                                          detail::replace_cstring<std::decay_t<M>>>;

template <class Tr, class T, class M, unsigned B>
regular(Tr, unsigned, T, T, M, const option::bitset<B>&)
    -> regular<detail::convert_integer<T, double>, Tr,
               detail::replace_cstring<std::decay_t<M>>, option::bitset<B>>;

#endif

/// Regular axis with circular option already set.
template <class Value = double, class MetaData = use_default, class Options = use_default>
#ifndef BOOST_HISTOGRAM_DOXYGEN_INVOKED
using circular = regular<Value, transform::id, MetaData,
                         decltype(detail::replace_default<Options, option::overflow_t>{} |
                                  option::circular)>;
#else
class circular;
#endif

} // namespace axis
} // namespace histogram
} // namespace boost

#endif

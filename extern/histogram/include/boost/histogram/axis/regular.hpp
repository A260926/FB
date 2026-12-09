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
    // The reported edge table is the single source of truth for bin lookup.
    rebuild_edge_cache();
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
      : transform_type(src.transform())
      , metadata_base(metadata_type{src.metadata()})
      , size_(static_cast<index_type>((end - begin) / merge))
      , min_(src.min_)
      , delta_(src.delta_) {
    assert((end - begin) % merge == 0);
    if (options_type::test(option::circular) && !(begin == 0 && end == src.size()))
      BOOST_THROW_EXCEPTION(std::invalid_argument("cannot shrink circular axis"));
    if (!(begin == 0 && end == src.size())) {
      // A sub-range shrink/rebin re-grids the kept interval from the reported
      // outer edges (the historical behavior). A full-range integer rebin
      // instead keeps the source transformed grid below, so every merged edge
      // is exactly the corresponding source edge and the result is bitwise
      // identical to a directly constructed coarse axis.
      min_ = this->forward(detail::get_scale(src.value(begin)));
      delta_ = this->forward(detail::get_scale(src.value(end))) - min_;
    }
    if (!std::isfinite(min_) || !std::isfinite(delta_) || delta_ == 0)
      BOOST_THROW_EXCEPTION(
          std::invalid_argument("forward transform of start or stop invalid"));
    rebuild_edge_cache();
  }

  /// Return instance of the transform type.
  const transform_type& transform() const noexcept { return *this; }

  /// Return index for value argument.
  index_type index(value_type x) const noexcept {
    // Runs in hot loop, please measure impact of changes
    if (std::isnan(x)) return size(); // NaN is reported at the overflow coordinate
    const auto& e = edge_table();
    if (options_type::test(option::circular)) return index_circular(x, e);

    // The transformed coordinate is only used as an O(1) anchor; the final
    // bucket is decided by exact comparisons against the reported edges.
    const auto z = normalized_coordinate(x);
    if (!std::isfinite(z)) return z < 0 ? -1 : size(); // transform produced +/-inf/NaN
    index_type hint;
    if (z < 0.0)
      hint = -1;
    else if (z >= 1.0)
      hint = size_;
    else
      hint = static_cast<index_type>(z * size());
    return bracket_edges(e, x, hint, e[static_cast<std::size_t>(size_)] >= e[0]);
  }

  /// Returns index and shift (if axis has grown) for the passed argument.
  std::pair<index_type, index_type> update(value_type x) noexcept {
    assert(options_type::test(option::growth));
    const auto& e = edge_table();
    const index_type n = size_;
    // Values inside the currently reported edge range are already covered by
    // the axis; they must never make a growth axis expand. Classify them with
    // the same edge-exact rule as index().
    if (!std::isnan(x) && x >= e[0] &&
        x <= e[static_cast<std::size_t>(n)]) {
      const auto z = normalized_coordinate(x);
      if (std::isfinite(z)) {
        index_type hint;
        if (z < 0.0)
          hint = -1;
        else if (z >= 1.0)
          hint = n;
        else
          hint = static_cast<index_type>(z * n);
        return {bracket_edges(e, x, hint,
                              e[static_cast<std::size_t>(n)] >= e[0]),
                0};
      }
      return {z < 0 ? -1 : n, 0};
    }

    const auto z = normalized_coordinate(x);
    if (z < 1) { // don't use i here!
      if (z >= 0) {
        const auto i = static_cast<axis::index_type>(z * size());
        return {i, 0};
      }
      if (z != -std::numeric_limits<internal_value_type>::infinity()) {
        const auto stop = min_ + delta_;
        const auto i = static_cast<axis::index_type>(std::floor(z * size()));
        min_ += i * (delta_ / size());
        delta_ = stop - min_;
        size_ -= i;
        rebuild_edge_cache();
        return {0, -i};
      }
      // z is -infinity
      return {-1, 0};
    }
    // z either beyond range, infinite, or NaN
    if (z < std::numeric_limits<internal_value_type>::infinity()) {
      const auto i = static_cast<axis::index_type>(z * size());
      const auto n_grow = i - size() + 1;
      delta_ /= size();
      delta_ *= size() + n_grow;
      size_ += n_grow;
      rebuild_edge_cache();
      return {i, -n_grow};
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
    // The edge table is derived state; rebuild it after loading (and refresh
    // it on saving, which is a no-op for a live axis).
    rebuild_edge_cache();
  }

private:
  index_type size_{0};
  internal_value_type min_{0}, delta_{1};

  // Bitwise copy of the reported edges value(0)..value(size()). Built once per
  // construction / deserialization / growth step and only read afterwards, so
  // concurrent fills on a shared axis are safe. Mutable so a default-created
  // axis can materialize the table on first lookup as a defensive fallback.
  mutable std::vector<value_type> edge_cache_;

  // Transformed normalized coordinate used as the O(1) lookup anchor. Exactly
  // one forward transform evaluation per lookup.
  internal_value_type normalized_coordinate(value_type x) const noexcept {
    return (this->forward(x / unit_type{}) - min_) / delta_;
  }

  // (Re)build the cached reported-edge table with the same arithmetic as
  // value(), so axis.edges and the lookup table are bitwise identical.
  void rebuild_edge_cache() const {
    edge_cache_.resize(static_cast<std::size_t>(size_) + 1);
    for (index_type i = 0; i <= size_; ++i)
      edge_cache_[static_cast<std::size_t>(i)] = value(i);
  }

  const std::vector<value_type>& edge_table() const {
    if (edge_cache_.empty()) rebuild_edge_cache();
    return edge_cache_;
  }

  // Correct the fast-grid hint against the exact reported edge doubles using
  // left-closed/right-open semantics along the axis order. The hint is
  // normally within one bin; the loops converge to the unique bracket for any
  // hint, making the result identical to an independent recount with edges.
  index_type bracket_edges(const std::vector<value_type>& e, value_type x,
                           index_type hint, bool increasing) const noexcept {
    const index_type n = size_;
    if (hint < 0) hint = 0;
    if (hint > n) hint = n;
    index_type i = hint;
    if (increasing) {
      while (i < n && x >= e[static_cast<std::size_t>(i) + 1]) ++i;
      while (i > 0 && x < e[static_cast<std::size_t>(i)]) --i;
      if (i == n) {
        // Upper edge of the last bin is inclusive when overflow is absent.
        if (!options_type::test(option::overflow) &&
            x == e[static_cast<std::size_t>(n)])
          return n - 1;
        return n; // overflow coordinate; x == upper edge with overflow present
      }
      if (x < e[0]) return -1; // underflow coordinate
      return i;
    }
    // Decreasing edge table (reversed range): index order runs from the high
    // start edge e[0] to the low stop edge e[n].
    while (i < n && x <= e[static_cast<std::size_t>(i) + 1]) ++i;
    while (i > 0 && x > e[static_cast<std::size_t>(i)]) --i;
    if (i == n) {
      if (!options_type::test(option::overflow) &&
          x == e[static_cast<std::size_t>(n)])
        return n - 1;
      return n;
    }
    if (x > e[0]) return -1;
    return i;
  }

  // Circular lookup: wrap x into the edge-defined ring [e[0], e[n]) and apply
  // the same edge-exact bracket; the seam e[n] is equivalent to e[0] (bin 0).
  index_type index_circular(value_type x,
                           const std::vector<value_type>& e) const noexcept {
    const index_type n = size_;
    const auto z = normalized_coordinate(x);
    if (!std::isfinite(z)) return n; // mirrors the upstream fall-through
    double w = z - std::floor(z);
    index_type hint = static_cast<index_type>(w * n);
    if (hint < 0) hint = 0;
    if (hint >= n) hint = n - 1;

    const value_type e0 = e[0];
    const value_type period = e[static_cast<std::size_t>(n)] - e0;
    value_type y = x;
    if (period > 0) {
      y = e0 + std::fmod(x - e0, period);
      if (y < e0) y += period;
      if (!(y < e[static_cast<std::size_t>(n)]))
        y = std::nextafter(e[static_cast<std::size_t>(n)], e0);
    }
    return bracket_edges(e, y, hint, true);
  }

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

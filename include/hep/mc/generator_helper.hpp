#ifndef HEP_MC_GENERATOR_HELPER_HPP
#define HEP_MC_GENERATOR_HELPER_HPP

/*
 * hep-mc - A Template Library for Monte Carlo Integration
 * Copyright (C) 2014-2018  Christopher Schwan
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <type_traits>

namespace hep
{

/// \cond INTERNAL

/// Wrapper around a random number engine that forwards every call to the wrapped engine and counts
/// how many random numbers were drawn. Counting the draws exactly (instead of estimating them from
/// the number of `std::generate_canonical` calls) keeps the checkpoint's random number bookkeeping
/// independent of the standard library's implementation of `std::generate_canonical`.
template <typename R>
class counting_engine
{
public:
    /// Type of the random numbers produced by the wrapped engine.
    using result_type = typename R::result_type;

    /// Constructor. The wrapped engine is copied.
    explicit counting_engine(R const& engine)
        : engine_(engine)
        , count_(0)
    {
    }

    /// Smallest value the wrapped engine can produce.
    static constexpr result_type min()
    {
        return R::min();
    }

    /// Largest value the wrapped engine can produce.
    static constexpr result_type max()
    {
        return R::max();
    }

    /// Returns the next random number of the wrapped engine and increments the draw counter.
    result_type operator()()
    {
        ++count_;
        return engine_();
    }

    /// Advances the wrapped engine by `n` random numbers, counting them as draws.
    void discard(unsigned long long n)
    {
        engine_.discard(n);
        count_ += n;
    }

    /// Returns the number of random numbers drawn so far.
    unsigned long long count() const
    {
        return count_;
    }

    /// Returns the wrapped engine, advanced to the position corresponding to the draws made so far.
    R const& engine() const
    {
        return engine_;
    }

private:
    R engine_;
    unsigned long long count_;
};

template <typename T, typename R>
inline std::size_t random_number_usage()
{
    using S = typename std::remove_reference<R>::type;

    // the number of random bits
    std::size_t const b = std::numeric_limits<T>::digits;

    // the number of different numbers the generator can generate
    long double const r = static_cast <long double> (S::max())
        - static_cast <long double> (S::min()) + 1.0L;

    // the number of bits needed to hold the value of 'r'
    std::size_t const log2r = std::log2(r);

    std::size_t const k = std::max<std::size_t>(1, (b + log2r - 1UL) / log2r);

    return k;
}

inline std::size_t discard_before(std::size_t total_calls, std::size_t rank, std::size_t world)
{
    std::size_t const before = (total_calls / world) * rank +
        (((total_calls % world) < rank) ? total_calls % world : rank);

    return before;
}

inline std::size_t discard_after(
    std::size_t total_calls,
    std::size_t calls,
    std::size_t rank,
    std::size_t world
) {
    std::size_t const before = discard_before(total_calls, rank, world);
    std::size_t const after = ((before + calls) < total_calls) ?
        (total_calls - before - calls) : 0;

    return after;
}

/// \endcond

}

#endif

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

/// Wraps a random number engine and counts the exact number of calls to its `operator()`.
///
/// A single call to `std::generate_canonical` may consume more than one draw from the underlying
/// engine (depending on the engine's `result_type` and the requested number of bits), so counting
/// the generated random numbers is not sufficient to reconstruct the engine state when resuming
/// from a checkpoint. This wrapper forwards every call and records the exact count.
template <typename RandomNumberEngine>
class counting_generator
{
public:
    /// The result type of the wrapped engine.
    using result_type = typename RandomNumberEngine::result_type;

    /// The smallest value the engine can produce.
    static constexpr result_type min() noexcept
    {
        return RandomNumberEngine::min();
    }

    /// The largest value the engine can produce.
    static constexpr result_type max() noexcept
    {
        return RandomNumberEngine::max();
    }

    /// Wraps `generator` without taking ownership of it.
    explicit counting_generator(RandomNumberEngine& generator)
        : generator_(generator)
    {
    }

    /// Draws one number from the wrapped engine and increments the draw counter.
    result_type operator()()
    {
        ++draws_;
        return generator_();
    }

    /// Resets the counter used to measure the draws of one iteration.
    void reset_draws()
    {
        draws_ = 0;
    }

    /// Returns the number of engine calls since the last call to \ref reset_draws.
    std::size_t draws() const
    {
        return draws_;
    }

private:
    RandomNumberEngine& generator_;
    std::size_t draws_ = 0;
};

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

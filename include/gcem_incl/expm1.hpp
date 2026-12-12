/*################################################################################
  ##
  ##   Copyright (C) 2016-2024 Keith O'Hara
  ##
  ##   This file is part of the GCE-Math C++ library.
  ##
  ##   Licensed under the Apache License, Version 2.0 (the "License");
  ##   you may not use this file except in compliance with the License.
  ##   You may obtain a copy of the License at
  ##
  ##       http://www.apache.org/licenses/LICENSE-2.0
  ##
  ##   Unless required by applicable law or agreed to in writing, software
  ##   distributed under the License is distributed on an "AS IS" BASIS,
  ##   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  ##   See the License for the specific language governing permissions and
  ##   limitations under the License.
  ##
  ################################################################################*/

/*
 * compile-time exponential function
 */

#ifndef _gcem_expm1_HPP
#define _gcem_expm1_HPP

namespace internal
{

template<typename T>
constexpr
T
expm1_series(const T term, const T x, const int k)
noexcept
{   // sum_{k >= 1} x^k / k!, starting from term = x^1/1!
    return( k > 20 ? \
                T(0) :
            // else
                term + expm1_series(term * x / T(k + 1), x, k + 1) );
}

template<typename T>
constexpr
T
expm1_compute(const T x)
noexcept
{
    return expm1_series(x, x, 1);
}

template<typename T>
constexpr
T
expm1_check(const T x)
noexcept
{
    return( // NaN check
            is_nan(x) ? \
                GCLIM<T>::quiet_NaN() :
            //
            is_posinf(x) ? \
                GCLIM<T>::infinity() :
            //
            is_neginf(x) ? \
                - T(1) :
            //
            abs(x) > T(1e-04) ? \
            // if
                exp(x) - T(1) :
            // else
                expm1_compute(x) );
}

}

/**
 * Compile-time exponential-minus-1 function
 *
 * @param x a real-valued input.
 * @return \f$ \exp(x) - 1 \f$ using \f[ \exp(x) = \sum_{k=0}^\infty \dfrac{x^k}{k!} \f] 
 */

template<typename T>
constexpr
return_t<T>
expm1(const T x)
noexcept
{
    return internal::expm1_check( static_cast<return_t<T>>(x) );
}

#endif

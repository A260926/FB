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

#ifndef _gcem_lbeta_HPP
#define _gcem_lbeta_HPP

namespace internal
{

//
// D(p, q) = ln Gamma(q+p) - ln Gamma(q), for q >= 6.
//
// Subtracting the two log-gammas directly cancels catastrophically when q is
// large. Expanding the Stirling form instead leaves
//
//   D = p ln q + (q + p - 1/2) ln(1 + p/q) - p + S(q+p) - S(q),
//
// where the q ln q terms cancel identically and every remaining term is
// O(p ln q); log1p keeps ln(1 + p/q) accurate when p << q.

template<typename T>
constexpr
T
lgamma_difference(const T p, const T q)
noexcept
{
    return( p*log(q) + (q + p - T(0.5))*log1p(p/q) - p
                + lgamma_stirling_remainder(q + p) - lgamma_stirling_remainder(q) );
}

//
// ln B(a,b), avoiding the catastrophic cancellation of
// lgamma(a) + lgamma(b) - lgamma(a+b).
//
// Writing m = min(a,b), M = max(a,b),
//
//   ln B(a,b) = ln Gamma(m) - [ln Gamma(M+m) - ln Gamma(M)] = lgamma(m) - D(m,M).
//
// When M is large this is evaluated through the cancellation-free difference
// above. In the regime that matters most (one shape much smaller than the
// other) both ln Gamma(m) and D(m,M) are small, so no precision is lost.

template<typename T>
constexpr
T
lbeta_begin(const T a, const T b)
noexcept
{
    return( (a >= b) ? \
                (a >= T(11)) ? \
                    lgamma(b) - lgamma_difference(b, a) :
                    (lgamma(a) + lgamma(b)) - lgamma(a + b) :
            // a < b
                (b >= T(11)) ? \
                    lgamma(a) - lgamma_difference(a, b) :
                    (lgamma(a) + lgamma(b)) - lgamma(a + b) );
}

}

/**
 * Compile-time log-beta function
 *
 * @param a a real-valued input.
 * @param b a real-valued input.
 * @return the log-beta function using \f[ \ln \text{B}(\alpha,\beta) := \ln \int_0^1 t^{\alpha - 1} (1-t)^{\beta - 1} dt = \ln \Gamma(\alpha) + \ln \Gamma(\beta) - \ln \Gamma(\alpha + \beta) \f]
 * where \f$ \Gamma \f$ denotes the gamma function.
 */

template<typename T1, typename T2>
constexpr
common_return_t<T1,T2>
lbeta(const T1 a, const T2 b)
noexcept
{
    return( internal::lbeta_begin( static_cast<common_return_t<T1,T2>>(a),
                                   static_cast<common_return_t<T1,T2>>(b) ) );
}

#endif

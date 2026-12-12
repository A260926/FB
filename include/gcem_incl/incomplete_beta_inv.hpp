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
 * inverse of the incomplete beta function
 *
 * The quantile is found by solving, for t = ln(x),
 *
 *     g(t) = ln I_x(a,b) - ln p = 0,
 *
 * with a safeguarded Newton iteration. Working with ln(x) keeps the iteration
 * well-scaled over the enormous dynamic range of the quantile (x can be as
 * small as 1e-300), and working with ln(p) keeps full relative accuracy in the
 * tails.
 *
 * By the symmetry I_x(a,b) = 1 - I_{1-x}(b,a), the problem is mapped to the
 * side whose quantile is the smaller of x and 1-x: if p <= I_{1/2}(a,b) the
 * quantile is <= 1/2 and is computed directly, otherwise the complement is
 * computed for (b,a,1-p) and subtracted from one. This keeps full resolution
 * near both endpoints and makes the reflection identity hold by construction.
 *
 * g is increasing in t, so a point with g < 0 is a lower bound for the root
 * and a point with g > 0 an upper bound. Newton steps are clipped to the
 * bracket, so convergence is guaranteed from any starting point.
 *
 * The recursion is split across helpers so that every transcendental quantity
 * is evaluated exactly once per step; C++11 constexpr forbids local variables.
 */

#ifndef _gcem_incomplete_beta_inv_HPP
#define _gcem_incomplete_beta_inv_HPP

namespace internal
{

//
// ln I_x(a,b), evaluated in log space; lb is ln B(a,b), passed in because it
// is constant along the iteration and its lgamma evaluation is expensive.
//
// The continued fraction is evaluated on whichever side gives the smaller
// argument, so the result stays accurate deep in the tails where I_x itself is
// far below the smallest representable double.

template<typename T>
constexpr
T
incomplete_beta_log_cf_small(const T a, const T b, const T z, const T lb)
noexcept
{   // ln( (exp(leading)/a) * cf ) = leading - ln a + ln(cf)
    return( a*log(z) + b*log1p(-z) - lb - log(a)
                + log(incomplete_beta_cf(a,b,z,T(1),
                      incomplete_beta_d_update(a,b,z,T(1),0),
                      incomplete_beta_d_update(a,b,z,T(1),0),1)) );
}

template<typename T>
constexpr
T
incomplete_beta_log(const T a, const T b, const T z, const T lb)
noexcept
{
    return( z > T(0) && z < T(1) ? \
            (z < (a + T(1))/(a + b + T(2)) ? \
                incomplete_beta_log_cf_small(a,b,z,lb) :
                // else use 1 - I_{1-z}(b,a), keeping full relative accuracy
                // of the small complement through log1p
                log1p( - exp( incomplete_beta_log_cf_small(b,a,T(1) - z,lb) ) ) ) :
            // out of range
            (z <= T(0) ? - GCLIM<T>::infinity() : T(0)) );
}

//
// derivative of ln I_x(a,b) with respect to t = ln(x):
//
//   d/dt ln I_x = x I'_x / I_x = exp(leading - ln(1-x) - ln I_x),
//   leading = a ln x + b ln(1-x) - ln B(a,b).
//
// log_I is supplied by the caller (it already holds ln I_x).

template<typename T>
constexpr
T
incomplete_beta_log_deriv(const T a, const T b, const T z, const T log_I, const T lb)
noexcept
{
    return( exp( a*log(z) + b*log1p(-z) - lb - log1p(-z) - log_I ) );
}

//
// initial value on the small side:
//
//     x0 = exp( (ln p + ln a + ln B(a,b)) / a ),
//
// from I_x(a,b) ~ x^a / (a B(a,b)) for small x. Clamped to (0, 1/2].

template<typename T>
constexpr
T
incomplete_beta_inv_clamp(const T x, const T lb, const T ub)
noexcept
{
    return( x < lb ? lb : (x > ub ? ub : x) );
}

template<typename T>
constexpr
T
incomplete_beta_inv_initial_val(const T a, const T p, const T lb)
noexcept
{
    return incomplete_beta_inv_clamp( exp( (log(p) + log(a) + lb) / a ),
                                      GCLIM<T>::min(), T(0.5) );
}

//
// The recursion threads (t, lo, hi, g) through a chain of helpers so that each
// of the derivative, the Newton candidate and the log-CDF is evaluated once.

template<typename T>
constexpr
T
incomplete_beta_inv_recur(const T t, const T lo, const T hi, const T g, const T a, const T b,
                          const T log_p, const T lb, const int iter_count) noexcept;

template<typename T>
constexpr
T
incomplete_beta_inv_recur_step(const T t, const T lo, const T hi, const T g, const T deriv) noexcept;

template<typename T>
constexpr
T
incomplete_beta_inv_recur3(const T tn, const T lo, const T hi, const T g_n, const T a, const T b,
                           const T log_p, const T lb, const int iter_count,
                           const T t_prev)
noexcept
{   // tighten the bracket with the sign of g at tn, then continue
    // (converged when the step in t is below the double-precision resolution
    //  of t, i.e. |tn - t_prev| <= eps * (1 + |t_prev|))
    return( abs(tn - t_prev) <= T(1e-15)*(T(1) + abs(t_prev)) ? \
                exp(tn) :
            // else
                incomplete_beta_inv_recur( tn,
                    (g_n < T(0) ? tn : lo),
                    (g_n < T(0) ? hi : tn),
                    g_n, a, b, log_p, lb, iter_count + 1 ) );
}

template<typename T>
constexpr
T
incomplete_beta_inv_recur2(const T tn, const T lo, const T hi, const T a, const T b,
                           const T log_p, const T lb, const int iter_count, const T t_prev)
noexcept
{
    return incomplete_beta_inv_recur3( tn, lo, hi,
                incomplete_beta_log(a,b,exp(tn),lb) - log_p,
                a, b, log_p, lb, iter_count, t_prev );
}

template<typename T>
constexpr
T
incomplete_beta_inv_recur(const T t, const T lo, const T hi, const T g, const T a, const T b,
                          const T log_p, const T lb, const int iter_count)
noexcept
{
    return( iter_count > GCEM_INCML_BETA_INV_MAX_ITER || abs(g) <= T(1e-15) ? \
                // converged, or out of iterations
                exp(t) :
            // else: one safeguarded Newton step, then recur2
            incomplete_beta_inv_recur2(
                incomplete_beta_inv_recur_step(t, lo, hi, g,
                    incomplete_beta_log_deriv(a,b,exp(t),g + log_p,lb)),
                lo, hi, a, b, log_p, lb, iter_count, t) );
}

template<typename T>
constexpr
T
incomplete_beta_inv_recur_step(const T t, const T lo, const T hi, const T g, const T deriv)
noexcept
{
    return( (t - g/deriv > lo && t - g/deriv < hi) ? \
                t - g/deriv :
            // else bisect; the loop keeps lo < hi, so this stays inside
                T(0.5)*(lo + hi) );
}

//
// Driver for the small side: bracket t = ln(x) in [ln(tiny), ln(1/2)].

template<typename T>
constexpr
T
incomplete_beta_inv_small_lb(const T a, const T b, const T p, const T lb)
noexcept
{   // lb = ln B(a,b), already computed
    return incomplete_beta_inv_recur(
               log(incomplete_beta_inv_initial_val(a,p,lb)),
               - T(1000), log(T(0.5)),
               incomplete_beta_log(a,b,incomplete_beta_inv_initial_val(a,p,lb),lb) - log(p),
               a, b, log(p), lb, 1 );
}

template<typename T>
constexpr
T
incomplete_beta_inv_small(const T a, const T b, const T p)
noexcept
{
    return incomplete_beta_inv_small_lb(a, b, p, static_cast<T>(lbeta(a,b)));
}

template<typename T>
constexpr
T
incomplete_beta_inv_check_lb(const T a, const T b, const T p, const T lb)
noexcept
{
    return( // pick the side whose quantile is the smaller of x and 1-x
            log(p) <= incomplete_beta_log(a,b,T(0.5),lb) ? \
                incomplete_beta_inv_small_lb(a,b,p,lb) :
                T(1) - incomplete_beta_inv_small(b,a,T(1) - p) );
}

template<typename T>
constexpr
T
incomplete_beta_inv_check(const T a, const T b, const T p)
noexcept
{
    return( // NaN check
            any_nan(a, b, p) ? \
                GCLIM<T>::quiet_NaN() :
            // a <= 0 or b <= 0
            (a <= T(0) || b <= T(0)) ? \
                GCLIM<T>::quiet_NaN() :
            // p outside [0,1]
            (p < T(0) || p > T(1)) ? \
                GCLIM<T>::quiet_NaN() :
            // p == 0 or p == 1: return the corresponding endpoint
            p == T(0) ? \
                T(0) :
            p == T(1) ? \
                T(1) :
            // else choose the smaller side (ln B is symmetric, compute once)
            incomplete_beta_inv_check_lb(a, b, p, static_cast<T>(lbeta(a,b))) );
}

template<typename T1, typename T2, typename T3, typename TC = common_t<T1,T2,T3>,
         typename TR = common_return_t<T1,T2,T3>>
constexpr
TC
incomplete_beta_inv_type_check(const T1 a, const T2 b, const T3 p)
noexcept
{   // compute in a floating-point type so integer inputs still work
    return static_cast<TC>( incomplete_beta_inv_check(static_cast<TR>(a),
                                                     static_cast<TR>(b),
                                                     static_cast<TR>(p)) );
}

}

/**
 * Compile-time inverse incomplete beta function
 *
 * @param a a real-valued, non-negative input.
 * @param b a real-valued, non-negative input.
 * @param p a real-valued input with values in the unit-interval.
 *
 * @return Computes the inverse incomplete beta function, a value \f$ x \f$ such that
 * \f[ f(x) := \frac{\text{B}(x;\alpha,\beta)}{\text{B}(\alpha,\beta)} - p \f]
 * equal to zero, for a given \c p.
 * GCE-Math finds this root using a safeguarded Newton iteration applied to
 * \f$ \ln I_x(a,b) \f$ in the variable \f$ t = \ln x \f$.
 */

template<typename T1, typename T2, typename T3>
constexpr
common_t<T1,T2,T3>
incomplete_beta_inv(const T1 a, const T2 b, const T3 p)
noexcept
{
    return internal::incomplete_beta_inv_type_check(a,b,p);
}

#endif

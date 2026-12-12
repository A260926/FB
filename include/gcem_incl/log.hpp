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
 * compile-time natural logarithm function
 */

#ifndef _gcem_log_HPP
#define _gcem_log_HPP

namespace internal
{

// continued fraction seems to be a better approximation for small x
// see http://functions.wolfram.com/ElementaryFunctions/Log/10/0005/

#if __cplusplus >= 201402L // C++14 version

template<typename T>
constexpr
T
log_cf_main(const T xx, const int depth_end)
noexcept
{
    int depth = GCEM_LOG_MAX_ITER_SMALL - 1;
    T res = T(2*(depth+1) - 1);

    while (depth > depth_end - 1) {
        res = T(2*depth - 1) - T(depth*depth) * xx / res;

        --depth;
    }

    return res;
}

#else // C++11 version

template<typename T>
constexpr
T
log_cf_main(const T xx, const int depth)
noexcept
{
    return( depth < GCEM_LOG_MAX_ITER_SMALL ? \
            // if 
                T(2*depth - 1) - T(depth*depth) * xx / log_cf_main(xx,depth+1) :
            // else 
                T(2*depth - 1) );
}

#endif

template<typename T>
constexpr
T
log_cf_begin(const T x)
noexcept
{ 
    return( T(2)*x/log_cf_main(x*x,1) );
}

template<typename T>
constexpr
T
log_main(const T x)
noexcept
{ 
    return( log_cf_begin((x - T(1))/(x + T(1))) );
}

constexpr
long double
log_mantissa_integer(const int x)
noexcept
{
    return( x == 2  ? 0.6931471805599453094172321214581765680755L :
            x == 3  ? 1.0986122886681096913952452369225257046475L :
            x == 4  ? 1.3862943611198906188344642429163531361510L :
            x == 5  ? 1.6094379124341003746007593332261876395256L :
            x == 6  ? 1.7917594692280550008124773583807022727230L :
            x == 7  ? 1.9459101490553133051053527434431797296371L :
            x == 8  ? 2.0794415416798359282516963643745297042265L :
            x == 9  ? 2.1972245773362193827904904738450514092950L :
            x == 10 ? 2.3025850929940456840179914546843642076011L :
                      0.0L );
}

template<typename T>
constexpr
T
log_mantissa(const T x)
noexcept
{   // divide by the integer part of x, which will be in [1,10], then adjust using tables
    return( log_main(x/T(static_cast<int>(x))) + T(log_mantissa_integer(static_cast<int>(x))) );
}

template<typename T>
constexpr
T
log_mantissa_bin(const T x, const llint_t e)
noexcept
{   // binary reduction to [1,2), then log_main + e*ln2
    return( x >= T(18446744073709551616.0) ? \
                log_mantissa_bin(x / T(18446744073709551616.0), e + llint_t(64)) :
            x >= T(4294967296.0) ? \
                log_mantissa_bin(x / T(4294967296.0), e + llint_t(32)) :
            x >= T(65536.0) ? \
                log_mantissa_bin(x / T(65536.0), e + llint_t(16)) :
            x >= T(256.0) ? \
                log_mantissa_bin(x / T(256.0), e + llint_t(8)) :
            x >= T(16.0) ? \
                log_mantissa_bin(x / T(16.0), e + llint_t(4)) :
            x >= T(4.0) ? \
                log_mantissa_bin(x / T(4.0), e + llint_t(2)) :
            x >= T(2.0) ? \
                log_mantissa_bin(x / T(2.0), e + llint_t(1)) :
            x >= T(1.0) ? \
                log_main(x) + T(e) * T(GCEM_LOG_2) :
            x < T(2.3283064365386963e-10) ? \
                log_mantissa_bin(x * T(4294967296.0), e - llint_t(32)) :
            x < T(1.52587890625e-05) ? \
                log_mantissa_bin(x * T(65536.0), e - llint_t(16)) :
            x < T(0.00390625) ? \
                log_mantissa_bin(x * T(256.0), e - llint_t(8)) :
            // else
                log_mantissa_bin(x * T(2.0), e - llint_t(1)) );
}

template<typename T>
constexpr
T
log_breakup(const T x)
noexcept
{   // x = m * 2^e, with m in [1,2)
    //
    // Scaling by powers of two is exact, so the reduction itself introduces no
    // rounding error. The previous decimal reduction could disagree between
    // mantissa() and find_exponent() for values close to powers of ten, which
    // made log() wrong by a full ln(10) there (e.g. log(1e-73)).
    return( log_mantissa_bin(x, 0) );
}

template<typename T>
constexpr
T
log_check(const T x)
noexcept
{
    return( is_nan(x) ? \
                GCLIM<T>::quiet_NaN() :
            // x < 0
            x < T(0) ? \
                GCLIM<T>::quiet_NaN() :
            // x ~= 0
            GCLIM<T>::min() > x ? \
                - GCLIM<T>::infinity() :
            // indistinguishable from 1
            GCLIM<T>::min() > abs(x - T(1)) ? \
                T(0) : 
            // 
            x == GCLIM<T>::infinity() ? \
                GCLIM<T>::infinity() :
            // else
                (x < T(0.5) || x > T(1.5)) ?
                // if 
                    log_breakup(x) :
                // else
                    log_main(x) );
}

template<typename T>
constexpr
return_t<T>
log_integral_check(const T x)
noexcept
{
    return( std::is_integral<T>::value ? \
                x == T(0) ? \
                    - GCLIM<return_t<T>>::infinity() :
                x > T(1) ? \
                    log_check( static_cast<return_t<T>>(x) ) :
                    static_cast<return_t<T>>(0) :
            log_check( static_cast<return_t<T>>(x) ) );
}

}

/**
 * Compile-time natural logarithm function
 *
 * @param x a real-valued input.
 * @return \f$ \log_e(x) \f$ using \f[ \log\left(\frac{1+x}{1-x}\right) = \dfrac{2x}{1-\dfrac{x^2}{3-\dfrac{4x^2}{5 - \dfrac{9x^3}{7 - \ddots}}}}, \ \ x \in [-1,1] \f] 
 * The continued fraction argument is split into two parts: \f$ x = a \times 10^c \f$, where \f$ c \f$ is an integer.
 */

template<typename T>
constexpr
return_t<T>
log(const T x)
noexcept
{
    return internal::log_integral_check( x );
}

#endif

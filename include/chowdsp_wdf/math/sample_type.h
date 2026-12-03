#ifndef CHOWDSP_WDF_SAMPLE_TYPE_H
#define CHOWDSP_WDF_SAMPLE_TYPE_H

#include <cmath>
#include <limits>
#include <type_traits>

#ifndef DOXYGEN

namespace chowdsp
{
#if ! (JUCE_MODULE_AVAILABLE_chowdsp_dsp)
/** Useful structs for determining the internal data type of SIMD types */
namespace SampleTypeHelpers
{
    template <typename T, bool = std::is_floating_point<T>::value>
    struct ElementType
    {
        using Type = T;
    };

    template <typename T>
    struct ElementType<T, false>
    {
        using Type = typename T::value_type;
    };
} // namespace SampleTypeHelpers
#endif

/** Type alias for a SIMD numeric type */
template <typename T>
using NumericType = typename SampleTypeHelpers::ElementType<T>::Type;

/** Returns true if all the elements in a SIMD vector are equal */
inline bool all (bool x)
{
    return x;
}

/** Ternary select operation */
template <typename T>
inline T select (bool b, const T& t, const T& f)
{
    return b ? t : f;
}

#if defined(XSIMD_HPP)
/** Returns true if all the lanes of x are finite (SIMD) */
template <typename T>
inline bool isFinite (const xsimd::batch<T>& x)
{
    using Scalar = NumericType<T>;
    const auto inf = xsimd::batch<T> (std::numeric_limits<Scalar>::infinity());
    return xsimd::all ((x < inf) & (x > -inf));
}

/** Returns true if all the lanes of x are strictly positive (SIMD) */
template <typename T>
inline bool isPositive (const xsimd::batch<T>& x)
{
    return xsimd::all (x > xsimd::batch<T> ((NumericType<T>) 0));
}
#endif

/** Returns true if x is finite (scalar) */
template <typename T>
inline typename std::enable_if<std::is_floating_point<T>::value, bool>::type isFinite (T x)
{
    return std::isfinite (x);
}

/** Returns true if x is strictly positive (scalar) */
template <typename T>
inline typename std::enable_if<std::is_floating_point<T>::value, bool>::type isPositive (T x)
{
    return x > (T) 0;
}

/** Converts a double to the given sample type (broadcasting for SIMD types). */
template <typename T>
inline typename std::enable_if<std::is_floating_point<T>::value, T>::type fromDouble (double x)
{
    return static_cast<T> (x);
}

#if defined(XSIMD_HPP)
template <typename T>
inline typename std::enable_if<! std::is_floating_point<T>::value, T>::type fromDouble (double x)
{
    return T ((NumericType<T>) x);
}
#endif
} // namespace chowdsp

#endif // DOXYGEN

#endif //CHOWDSP_WDF_SAMPLE_TYPE_H

/**
 * @file Dct.h
 *
 * Discrete Cosine Transform (DCT) calculation.
 *
 * This file is part of the Aquila DSP library.
 * Aquila is free software, licensed under the MIT/X11 License. A copy of
 * the license is provided with the library in the LICENSE file.
 *
 * @package Aquila
 * @version 3.0.0-dev
 * @author Zbigniew Siciarz
 * @date 2007-2014
 * @license http://www.opensource.org/licenses/mit-license.php MIT
 * @since 3.0.0
 */

#ifndef DCT_H
#define DCT_H

#include "../global.h"
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace Aquila
{
    /**
     * An implementation of the Discrete Cosine Transform.
     */
    class AQUILA_EXPORT Dct
    {
    public:
        /**
         * Initializes the transform.
         */
        Dct():
            cosineCache()
        {
        }

        /**
         * Destroys the transform object.
         */
        ~Dct()
        {
        }

        std::vector<double> dct(const std::vector<double>& data, std::size_t outputLength);

        /**
         * Calculates the DCT into an existing output vector.
         *
         * When @p output already has the requested length, no heap
         * allocation is performed. The numerical result is identical
         * to that of the value-returning dct() overload.
         *
         * @param data input data vector
         * @param outputLength how many coefficients to calculate
         * @param output destination vector (resized if necessary)
         */
        void dct(const std::vector<double>& data, std::size_t outputLength,
                 std::vector<double>& output);

    private:
        /**
         * Key type for the cache, using input and output length.
         */
        typedef std::pair<std::size_t, std::size_t> cosineCacheKeyType;

        /**
         * Cache type. Each entry stores the cosine table as one contiguous
         * block of outputLength x inputLength values (row n, column k).
         */
        typedef std::map<cosineCacheKeyType, std::vector<double> > cosineCacheType;

        /**
         * Cache object, implemented as a map.
         */
        cosineCacheType cosineCache;

        const double* getCachedCosines(std::size_t inputLength, std::size_t outputLength);
    };
}

#endif // DCT_H

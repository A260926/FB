/**
 * @file Dct.cpp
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

#include "Dct.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace Aquila
{
    /**
     * Calculates the Discrete Cosine Transform, type II.
     *
     * See http://en.wikipedia.org/wiki/Discrete_cosine_transform for
     * explanation what DCT-II is.
     *
     * Uses cosine value caching in order to speed up computations.
     *
     * @param data input data vector
     * @param outputLength how many coefficients to return
     * @return vector of DCT coefficients
     */
    std::vector<double> Dct::dct(const std::vector<double>& data, std::size_t outputLength)
    {
        // zero-initialize output vector
        std::vector<double> output(outputLength, 0.0);
        dct(data, outputLength, output);
        return output;
    }

    /**
     * Calculates the Discrete Cosine Transform, type II, reusing a buffer.
     *
     * The math is exactly the same as for the value-returning overload;
     * only the result storage is reused across calls.
     *
     * @param data input data vector
     * @param outputLength how many coefficients to calculate
     * @param output destination buffer (zeroed and resized as needed)
     */
    void Dct::dct(const std::vector<double>& data, std::size_t outputLength,
                  std::vector<double>& output)
    {
        if (output.size() != outputLength)
        {
            output.assign(outputLength, 0.0);
        }
        else
        {
            std::fill(output.begin(), output.end(), 0.0);
        }
        std::size_t inputLength = data.size();

        // DCT scaling factor
        double c0 = std::sqrt(1.0 / inputLength);
        double cn = std::sqrt(2.0 / inputLength);
        // cached cosine values
        const double* cosines = getCachedCosines(inputLength, outputLength);

        for (std::size_t n = 0; n < outputLength; ++n)
        {
            const double* row = cosines + n * inputLength;
            double value = 0.0;
            for (std::size_t k = 0; k < inputLength; ++k)
            {
                // cumulative addition in a local variable reproduces the
                // exact operation order of the original implementation
                value += data[k] * row[k];
            }
            output[n] = value * ((0 == n) ? c0 : cn);
        }
    }

    /**
     * Returns a table of DCT cosine values stored in memory cache.
     *
     * The two params unambigiously identify which cache to use.
     *
     * @param inputLength length of the input vector
     * @param outputLength length of the output vector
     * @return pointer to the contiguous outputLength x inputLength table
     */
    const double* Dct::getCachedCosines(std::size_t inputLength, std::size_t outputLength)
    {
        auto key = std::make_pair(inputLength, outputLength);

        // if we have that key cached, return immediately
        auto found = cosineCache.find(key);
        if (found != cosineCache.end())
        {
            return found->second.data();
        }

        // nothing in cache for that pair, calculate cosines
        std::vector<double> table(outputLength * inputLength);
        for (std::size_t n = 0; n < outputLength; ++n)
        {
            double* row = table.data() + n * inputLength;
            for (std::size_t k = 0; k < inputLength; ++k)
            {
                // from the definition of DCT-II
                row[k] = std::cos((M_PI * (2 * k + 1) * n) /
                                  (2.0 * inputLength));
            }
        }
        const double* result = table.data();
        cosineCache[key] = std::move(table);

        return result;
    }
}

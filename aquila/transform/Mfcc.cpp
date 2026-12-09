/**
 * @file Mfcc.cpp
 *
 * Calculation of MFCC signal features.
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

#include "Mfcc.h"
#include "../source/SignalSource.h"

#include <cmath>
#include <cstddef>

namespace Aquila
{
    namespace
    {
        /**
         * Number of Mel triangular filters in the bank (the historical
         * default of MelFilterBank).
         */
        const std::size_t MEL_BANK_SIZE = 24;

        /**
         * Mel filter width in Mel scale (the historical default).
         */
        const FrequencyType MEL_FILTER_WIDTH = 200.0;

        /**
         * Converts frequency from Mel scale to linear scale.
         *
         * Same formula as MelFilter::melToLinear().
         */
        FrequencyType melToLinear(FrequencyType melFrequency)
        {
            return 700.0 * (std::exp(melFrequency / 1127.01048) - 1.0);
        }
    }

    /**
     * Calculates a set of MFCC features from a given source.
     *
     * @param source input signal
     * @param numFeatures how many features to calculate
     * @return vector of MFCC features of length numFeatures
     */
    std::vector<double> Mfcc::calculate(const SignalSource &source,
                                        std::size_t numFeatures)
    {
        std::vector<double> result;
        calculateInto(source, numFeatures, result);
        return result;
    }

    /**
     * Calculates MFCC features into a reusable output vector.
     *
     * @param source input signal
     * @param numFeatures how many features to calculate
     * @param output vector receiving the features (reused storage)
     */
    void Mfcc::calculateInto(const SignalSource& source,
                             std::size_t numFeatures,
                             std::vector<double>& output)
    {
        calculateArray(source.toArray(), source.getSampleFrequency(),
                       numFeatures, output);
    }

    /**
     * Builds the cached Mel filter model for the given sample frequency.
     *
     * The coefficient shapes and bin positions are computed with the exact
     * same arithmetic as MelFilterBank/MelFilter::createFilter() and
     * generateFilterSpectrum(); only the storage layout differs (packed
     * nonzero terms plus per-filter offsets) so that the per-frame dot
     * products touch only the bins where a triangular filter is nonzero.
     *
     * @param sampleFrequency sample frequency in Hz
     */
    void Mfcc::ensureModel(FrequencyType sampleFrequency)
    {
        if (m_modelFrequency == sampleFrequency)
        {
            return;
        }
        m_modelFrequency = sampleFrequency;

        m_melTerms.clear();
        m_melTerms.reserve(MEL_BANK_SIZE * 8);
        m_melFilterStart[0] = 0;

        for (std::size_t filterNum = 0; filterNum < MEL_BANK_SIZE; ++filterNum)
        {
            // calculate frequencies in Mel scale, exactly as MelFilter does
            const FrequencyType melMinFreq =
                static_cast<FrequencyType>(filterNum) * MEL_FILTER_WIDTH / 2.0;
            const FrequencyType melCenterFreq =
                melMinFreq + MEL_FILTER_WIDTH / 2.0;
            const FrequencyType melMaxFreq =
                melMinFreq + MEL_FILTER_WIDTH;

            // convert frequencies to linear scale
            const FrequencyType minFreq = melToLinear(melMinFreq);
            const FrequencyType centerFreq = melToLinear(melCenterFreq);
            const FrequencyType maxFreq = melToLinear(melMaxFreq);

            // find spectral peak positions corresponding to frequencies
            std::size_t minPos = static_cast<std::size_t>(
                static_cast<FrequencyType>(m_inputSize) * minFreq / sampleFrequency);
            std::size_t maxPos = static_cast<std::size_t>(
                static_cast<FrequencyType>(m_inputSize) * maxFreq / sampleFrequency);
            // limit maxPos not to write out of bounds of the spectrum
            if (maxPos > m_inputSize - 1)
            {
                maxPos = m_inputSize - 1;
            }

            if (maxPos > minPos)
            {
                for (std::size_t k = minPos; k <= maxPos; ++k)
                {
                    const FrequencyType currentFreq =
                        static_cast<FrequencyType>(k) * sampleFrequency /
                        static_cast<FrequencyType>(m_inputSize);
                    if (currentFreq < minFreq)
                    {
                        continue;
                    }

                    double coefficient = 0.0;
                    if (currentFreq < centerFreq)
                    {
                        // ascending slope of the triangle
                        coefficient = (currentFreq - minFreq) * 1.0 /
                                      (centerFreq - minFreq);
                    }
                    else if (currentFreq < maxFreq)
                    {
                        // descending slope of the triangle
                        coefficient = (maxFreq - currentFreq) * 1.0 /
                                      (maxFreq - centerFreq);
                    }
                    else
                    {
                        continue;
                    }

                    // Zero-weight terms contribute +0.0 to the dot product
                    // and can be omitted without changing the result.
                    if (coefficient != 0.0)
                    {
                        m_melTerms.push_back(MelTerm{k, coefficient});
                    }
                }
            }

            m_melFilterStart[filterNum + 1] = m_melTerms.size();
        }
    }

    /**
     * Runs the full MFCC chain on one frame's sample array using cached
     * tables and reusable scratch buffers.
     *
     * @param samples frame samples (m_inputSize values)
     * @param sampleFrequency sample frequency in Hz
     * @param numFeatures number of DCT coefficients to return
     * @param output vector receiving the features
     */
    void Mfcc::calculateArray(const SampleType* samples,
                              FrequencyType sampleFrequency,
                              std::size_t numFeatures,
                              std::vector<double>& output)
    {
        ensureModel(sampleFrequency);

        // FFT (same Ooura plan and arithmetic as the allocating path)
        m_fft->fftInto(samples, m_spectrum);

        // Magnitudes once per bin; MelFilter::apply used to compute
        // std::abs() of the same bins for every filter.
        if (m_magnitude.size() != m_inputSize)
        {
            m_magnitude.resize(m_inputSize);
        }
        for (std::size_t i = 0; i < m_inputSize; ++i)
        {
            m_magnitude[i] = std::abs(m_spectrum[i]);
        }

        // Mel filter bank: sparse dot products in increasing bin order,
        // matching the full-length accumulation order of MelFilter::apply.
        m_melOutput.resize(MEL_BANK_SIZE);
        for (std::size_t filterNum = 0; filterNum < MEL_BANK_SIZE; ++filterNum)
        {
            double value = 0.0;
            for (std::size_t t = m_melFilterStart[filterNum];
                 t < m_melFilterStart[filterNum + 1]; ++t)
            {
                const MelTerm& term = m_melTerms[t];
                value += m_magnitude[term.bin] * term.coefficient;
            }
            m_melOutput[filterNum] = value;
        }

        // DCT-II cosine table, cached per feature count. The formula and
        // scaling factors are identical to Aquila::Dct.
        if (m_dctFeatures != numFeatures ||
            m_dctCosines.size() != numFeatures * MEL_BANK_SIZE)
        {
            m_dctCosines.resize(numFeatures * MEL_BANK_SIZE);
            for (std::size_t n = 0; n < numFeatures; ++n)
            {
                for (std::size_t k = 0; k < MEL_BANK_SIZE; ++k)
                {
                    m_dctCosines[n * MEL_BANK_SIZE + k] =
                        std::cos((M_PI * static_cast<double>(2 * k + 1) *
                                  static_cast<double>(n)) /
                                 (2.0 * static_cast<double>(MEL_BANK_SIZE)));
                }
            }
            m_dctFeatures = numFeatures;
        }

        output.assign(numFeatures, 0.0);
        const double c0 = std::sqrt(1.0 / static_cast<double>(MEL_BANK_SIZE));
        const double cn = std::sqrt(2.0 / static_cast<double>(MEL_BANK_SIZE));

        for (std::size_t n = 0; n < numFeatures; ++n)
        {
            double value = 0.0;
            const double* cosineRow = &m_dctCosines[n * MEL_BANK_SIZE];
            for (std::size_t k = 0; k < MEL_BANK_SIZE; ++k)
            {
                value += m_melOutput[k] * cosineRow[k];
            }
            output[n] = value * (0 == n ? c0 : cn);
        }
    }
}

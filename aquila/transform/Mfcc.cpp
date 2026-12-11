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
#include "Dct.h"
#include "../source/SignalSource.h"
#include "../filter/MelFilterBank.h"
#include <algorithm>
#include <cmath>

namespace Aquila
{
    /**
     * (Re)builds the Mel filter bank for the given sample frequency.
     *
     * The filter bank depends only on the sample frequency and the FFT
     * size, so it is cached and rebuilt only when the frequency changes,
     * which allows files with mixed sample rates to share one Mfcc
     * instance. The filter spectra are also copied into a single flat
     * matrix so that the per-frame work can be done without touching the
     * individual filter objects.
     *
     * @param sampleFrequency sample frequency of the incoming source
     */
    void Mfcc::ensureFilterBank(FrequencyType sampleFrequency)
    {
        if (m_bank && m_cachedFrequency == sampleFrequency)
        {
            return;
        }

        m_bank.reset(new MelFilterBank(sampleFrequency, m_inputSize));
        const std::size_t filters = m_bank->size();
        m_melMatrix.resize(filters * m_inputSize);
        m_filterRanges.assign(filters,
            std::make_pair(m_inputSize, m_inputSize));
        for (std::size_t i = 0; i < filters; ++i)
        {
            const std::vector<double>& filterSpectrum =
                m_bank->getFilters()[i].getSpectrum();
            std::copy(filterSpectrum.begin(), filterSpectrum.end(),
                      m_melMatrix.begin() +
                          static_cast<std::ptrdiff_t>(i * m_inputSize));

            // locate the half-open interval on which the triangle is nonzero
            const double* row = m_melMatrix.data() +
                                static_cast<std::ptrdiff_t>(i * m_inputSize);
            std::size_t first = 0;
            while (first < m_inputSize && row[first] == 0.0)
            {
                ++first;
            }
            std::size_t last = m_inputSize;
            while (last > first && row[last - 1] == 0.0)
            {
                --last;
            }
            m_filterRanges[i] = std::make_pair(first, last);
        }
        m_cachedFrequency = sampleFrequency;
    }

    /**
     * Calculates a set of MFCC features from a given source.
     *
     * The FFT spectrum, Mel filter bank, filter outputs and DCT buffers
     * are all reused between calls, so a steady-state call only allocates
     * the returned result vector. The calculations themselves are unchanged
     * relative to the non-reusing implementation.
     *
     * @param source input signal
     * @param numFeatures how many MFCC features to calculate
     * @return vector of MFCC features of length numFeatures
     */
    std::vector<double> Mfcc::calculate(const SignalSource &source,
                                        std::size_t numFeatures)
    {
        std::vector<double> result;
        calculate(source, numFeatures, result);
        return result;
    }

    /**
     * Calculates a set of MFCC features, reusing the output vector.
     *
     * @param source input signal
     * @param numFeatures how many MFCC features to calculate
     * @param output destination vector holding the MFCC features
     */
    void Mfcc::calculate(const SignalSource &source,
                         std::size_t numFeatures, std::vector<double>& output)
    {
        m_fft->fftTo(source.toArray(), m_spectrum);

        ensureFilterBank(source.getSampleFrequency());
        const std::size_t filters = m_bank->size();
        if (m_filterOutput.size() != filters)
        {
            m_filterOutput.resize(filters);
        }
        if (m_magnitude.size() != m_inputSize)
        {
            m_magnitude.resize(m_inputSize);
        }

        // the magnitude spectrum is shared by all filters; evaluate it
        // once per frame instead of once per filter
        for (std::size_t k = 0; k < m_inputSize; ++k)
        {
            m_magnitude[k] = std::abs(m_spectrum[k]);
        }

        // dot product of each filter triangle with the magnitude spectrum;
        // only the filter's nonzero support interval is visited, which
        // yields exactly the same sum as MelFilter::apply
        for (std::size_t i = 0; i < filters; ++i)
        {
            const double* filterRow =
                m_melMatrix.data() + static_cast<std::ptrdiff_t>(i * m_inputSize);
            const std::size_t first = m_filterRanges[i].first;
            const std::size_t last = m_filterRanges[i].second;
            double value = 0.0;
            for (std::size_t k = first; k < last; ++k)
            {
                value += m_magnitude[k] * filterRow[k];
            }
            m_filterOutput[i] = value;
        }

        m_dct.dct(m_filterOutput, numFeatures, output);
    }
}

/**
 * @file Mfcc.h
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

#ifndef MFCC_H
#define MFCC_H

#include "../global.h"
#include "FftFactory.h"
#include "Dct.h"
#include "../filter/MelFilterBank.h"
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace Aquila
{
    class SignalSource;

    /**
     * The Mfcc class implements calculation of MFCC features from input signal.
     *
     * MFCC coefficients are commonly used in speech recognition. The common
     * workflow is to split input signal in frames of equal length and apply
     * MFCC calculation to each frame individually. Hence a few assumptions
     * were made here:
     *
     * - a single Mfcc instance can be used only to process signals of equal
     *   length, for example consecutive frames
     * - if you need to handle signals of various lengths, just create new
     *   Mfcc object per each signal source
     *
     * All intermediate buffers (the spectrum, the Mel filter bank outputs,
     * the DCT output) and the filter bank itself are reused across calls,
     * so processing a frame does not rebuild the filters or allocate
     * working storage. A file may mix sample rates: the filter bank is
     * (re)built only when the incoming sample frequency changes.
     *
     * The code below is a simplest possible example of how to calculate MFCC
     * for each frame of input signal.
     *
     * FramesCollection frames(data, FRAME_SIZE);
     * Mfcc mfcc(FRAME_SIZE);
     * for (Frame& frame : frames) {
     *    auto mfccValues = mfcc.calculate(frame);
     *    // do something with the calculated values
     * }
     *
     */
    class AQUILA_EXPORT Mfcc
    {
    public:
        /**
         * Constructor creates the FFT object to reuse between calculations.
         *
         * @param inputSize input length (common to all inputs)
         */
        Mfcc(std::size_t inputSize):
            m_inputSize(inputSize), m_fft(FftFactory::getFft(inputSize)),
            m_dct(), m_bank(), m_melMatrix(), m_filterRanges(),
            m_spectrum(), m_magnitude(), m_filterOutput(),
            m_cachedFrequency(-1.0)
        {
        }

        std::vector<double> calculate(const SignalSource& source,
                                      std::size_t numFeatures = 12);

        /**
         * Calculates MFCC features into an existing output vector.
         *
         * Apart from the first call (and a change of the feature count),
         * this overload performs no heap allocation. The computed values
         * are identical to those of the value-returning overload.
         *
         * @param source input signal
         * @param numFeatures how many MFCC features to calculate
         * @param output destination vector (resized only when its length
         *               differs from numFeatures)
         */
        void calculate(const SignalSource& source, std::size_t numFeatures,
                       std::vector<double>& output);

    private:
        /**
         * (Re)builds the Mel filter bank and its flat matrix representation
         * when the sample frequency of the incoming source changes.
         *
         * @param sampleFrequency sample frequency of the current source
         */
        void ensureFilterBank(FrequencyType sampleFrequency);

        /**
         * Number of samples in each processed input.
         */
        const std::size_t m_inputSize;

        /**
         * FFT calculator.
         */
        std::shared_ptr<Fft> m_fft;

        /**
         * DCT calculator with a persistent cosine table cache.
         */
        Dct m_dct;

        /**
         * Mel filter bank, rebuilt only when the sample frequency changes.
         */
        std::unique_ptr<MelFilterBank> m_bank;

        /**
         * Flat bankSize x N matrix holding all filter spectra contiguously.
         */
        std::vector<double> m_melMatrix;

        /**
         * Half-open nonzero coefficient ranges [first, last) of each
         * filter row in m_melMatrix. Entries outside a triangle are zero
         * and need never be touched.
         */
        std::vector<std::pair<std::size_t, std::size_t> > m_filterRanges;

        /**
         * Reusable frame spectrum and magnitude spectrum. The magnitude
         * spectrum is shared by every filter, so it is evaluated once
         * per frame instead of once per filter.
         */
        SpectrumType m_spectrum;
        std::vector<double> m_magnitude;

        /**
         * Reusable Mel filter outputs buffer.
         */
        std::vector<double> m_filterOutput;

        /**
         * Sample frequency for which the current filter bank was built.
         */
        FrequencyType m_cachedFrequency;
    };
}

#endif // MFCC_H

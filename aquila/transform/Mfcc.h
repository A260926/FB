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
#include "../filter/MelFilterBank.h"
#include "Dct.h"
#include "FftFactory.h"
#include <cstddef>
#include <memory>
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
     * All intermediate buffers (spectrum, Mel filter output, filter bank and
     * the DCT cosine cache) are owned by the Mfcc object and reused between
     * calculate() calls, so processing a stream of frames only pays for the
     * single allocation of the returned feature vector (or nothing at all
     * when using the array overload).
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
            m_spectrum(inputSize), m_bank(), m_sampleFrequency(0.0),
            m_filterOutput(), m_dct()
        {
        }

        std::vector<double> calculate(const SignalSource& source,
                                      std::size_t numFeatures = 12);

        /**
         * Calculates MFCC features into a caller-provided array.
         *
         * Behaves identically to the vector-returning overload, but reuses
         * all internal buffers and performs no heap allocation on repeated
         * calls. The output array must hold at least numFeatures elements.
         *
         * @param source input signal
         * @param output output array of at least numFeatures elements
         * @param numFeatures how many features to calculate
         */
        void calculate(const SignalSource& source, double output[],
                       std::size_t numFeatures);

    private:
        /**
         * Makes sure the Mel filter bank matches the source sample rate.
         *
         * The bank is rebuilt only when the sample frequency changes, so
         * processing files with mixed sample rates stays correct while
         * same-rate frames reuse the existing filters.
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
         * Reusable frame spectrum.
         */
        SpectrumType m_spectrum;

        /**
         * Reusable Mel filter bank, recreated only for a new sample rate.
         */
        std::unique_ptr<MelFilterBank> m_bank;

        /**
         * Sample frequency the current filter bank was designed for.
         */
        FrequencyType m_sampleFrequency;

        /**
         * Reusable Mel filter output vector.
         */
        std::vector<double> m_filterOutput;

        /**
         * DCT calculator with a persistent cosine cache.
         */
        Dct m_dct;
    };
}

#endif // MFCC_H

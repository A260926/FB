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
#include <cstddef>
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
     * The code below is a simplest possible example of how to calculate MFCC
     * for each frame of input signal.
     *
     * @verbatim
     * FramesCollection frames(data, FRAME_SIZE);
     * Mfcc mfcc(FRAME_SIZE);
     * for (Frame& frame : frames) {
     *    auto mfccValues = mfcc.calculate(frame);
     *    // do something with the calculated values
     * }
     * @endverbatim
     *
     * For batch processing of many frames the sample frequency can be
     * supplied to the constructor and the reusable @ref calculateInto()
     * method used: the Mel filter shapes and DCT cosine table are then
     * built once and all per-frame work buffers are reused, so the hot
     * loop performs no heap allocations.
     */
    class AQUILA_EXPORT Mfcc
    {
    public:
        /**
         * Constructor creates the FFT object to reuse between calculations.
         *
         * The Mel filter bank and DCT tables are built lazily on the first
         * calculate() call using the source sample frequency.
         *
         * @param inputSize input length (common to all inputs)
         */
        Mfcc(std::size_t inputSize):
            m_inputSize(inputSize), m_fft(FftFactory::getFft(inputSize)),
            m_modelFrequency(-1.0), m_dctFeatures(0)
        {
        }

        /**
         * Constructor with known sample frequency.
         *
         * Builds the cached Mel filter model immediately, so subsequent
         * calculateInto() calls for sources at this frequency are
         * allocation-free.
         *
         * @param inputSize input length (common to all inputs)
         * @param sampleFrequency sample frequency of the input in Hz
         */
        Mfcc(std::size_t inputSize, FrequencyType sampleFrequency):
            m_inputSize(inputSize), m_fft(FftFactory::getFft(inputSize)),
            m_modelFrequency(-1.0), m_dctFeatures(0)
        {
            ensureModel(sampleFrequency);
        }

        std::vector<double> calculate(const SignalSource& source,
                                      std::size_t numFeatures = 12);

        /**
         * Calculates MFCC features and writes them into a caller-owned vector.
         *
         * The output vector is resized to @p numFeatures. Its storage is
         * reused across calls with the same feature count, and all internal
         * scratch buffers and transform tables are cached by this Mfcc
         * instance, so after warm-up a per-frame call performs no heap
         * allocations. The numerical definition is identical to
         * calculate(): FFT magnitude, the same 24 Mel triangular filters
         * and the same scaled DCT-II.
         *
         * @param source input signal (typically one Frame)
         * @param numFeatures how many features to calculate
         * @param output vector receiving the features
         */
        void calculateInto(const SignalSource& source,
                           std::size_t numFeatures,
                           std::vector<double>& output);

    private:
        /**
         * One nonzero Mel filter coefficient: spectral bin and weight.
         */
        struct MelTerm
        {
            std::size_t bin;
            double coefficient;
        };

        /**
         * Builds (or rebuilds) the cached Mel filter model for a rate.
         */
        void ensureModel(FrequencyType sampleFrequency);

        /**
         * Core calculation over a raw sample pointer.
         */
        void calculateArray(const SampleType* samples,
                           FrequencyType sampleFrequency,
                           std::size_t numFeatures,
                           std::vector<double>& output);

        /**
         * Number of samples in each processed input.
         */
        const std::size_t m_inputSize;

        /**
         * FFT calculator.
         */
        std::shared_ptr<Fft> m_fft;

        /**
         * Sample frequency for which the cached Mel model was built.
         */
        FrequencyType m_modelFrequency;

        /**
         * Packed nonzero Mel filter terms, ordered by filter then bin.
         */
        std::vector<MelTerm> m_melTerms;

        /**
         * Start offset of each of the 24 filters in m_melTerms, plus
         * one sentinel with the total term count.
         */
        std::size_t m_melFilterStart[25];

        /**
         * Cached DCT cosine table, row-major [feature * 24 + melIndex].
         */
        std::vector<double> m_dctCosines;

        /**
         * Feature count the cached DCT table was built for.
         */
        std::size_t m_dctFeatures;

        /**
         * Reusable complex spectrum buffer.
         */
        std::vector<ComplexType> m_spectrum;

        /**
         * Reusable FFT magnitude buffer.
         */
        std::vector<double> m_magnitude;

        /**
         * Reusable Mel filter output buffer (24 values).
         */
        std::vector<double> m_melOutput;
    };
}

#endif // MFCC_H

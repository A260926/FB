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

namespace Aquila
{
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
        std::vector<double> output(numFeatures);
        calculate(source, output.empty() ? nullptr : &output[0], numFeatures);
        return output;
    }

    /**
     * Calculates MFCC features into an existing output array.
     *
     * The spectrum, Mel filter bank, filter output and DCT cosine tables
     * are all reused between calls, so processing consecutive frames does
     * not allocate any heap memory.
     *
     * @param source input signal
     * @param output array receiving the numFeatures MFCC values
     * @param numFeatures how many features to calculate
     */
    void Mfcc::calculate(const SignalSource& source, double output[],
                         std::size_t numFeatures)
    {
        m_fft->fft(source.toArray(), m_spectrum.empty() ? nullptr : &m_spectrum[0]);

        ensureFilterBank(source.getSampleFrequency());
        if (m_filterOutput.size() != m_bank->size())
        {
            m_filterOutput.resize(m_bank->size());
        }
        m_bank->applyAll(m_spectrum.empty() ? nullptr : &m_spectrum[0],
                         m_filterOutput.empty() ? nullptr : &m_filterOutput[0]);

        m_dct.dct(m_filterOutput.empty() ? nullptr : &m_filterOutput[0],
                  m_filterOutput.size(), output, numFeatures);
    }

    /**
     * Rebuilds the Mel filter bank when the sample frequency changes.
     *
     * @param sampleFrequency sample frequency of the incoming signal
     */
    void Mfcc::ensureFilterBank(FrequencyType sampleFrequency)
    {
        if (!m_bank || sampleFrequency != m_sampleFrequency)
        {
            m_bank.reset(new MelFilterBank(sampleFrequency, m_inputSize));
            m_sampleFrequency = sampleFrequency;
        }
    }
}

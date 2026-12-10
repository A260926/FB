/**
 * @file OouraFft.cpp
 *
 * A wrapper for the FFT algorithm found in Ooura mathematical packages.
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
 * @since 2.0.0
 */

#include "OouraFft.h"
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Aquila
{
    /**
     * Initializes the transform for a given input length.
     *
     * Prepares the work area for Ooura's algorithm.
     *
     * @param length input signal size (usually a power of 2)
     */
    OouraFft::OouraFft(std::size_t length):
        Fft(length),
        // according to the description: "length of ip >= 2+sqrt(n)"
        ip(new int[static_cast<std::size_t>(2 + std::sqrt(static_cast<double>(N)))]),
        w(new double[N / 2]),
        m_work(2 * N, 0.0)
    {
        ip[0] = 0;
    }

    /**
     * Destroys the transform object and cleans up working area.
     */
    OouraFft::~OouraFft()
    {
        delete [] w;
        delete [] ip;
    }

    /**
     * Applies the transformation to the signal.
     *
     * @param x input signal
     * @return calculated spectrum
     */
    SpectrumType OouraFft::fft(const SampleType x[])
    {
        SpectrumType spectrum(N);
        fft(x, &spectrum[0]);
        return spectrum;
    }

    /**
     * Applies the transformation to the signal, writing into an existing
     * spectrum array.
     *
     * The interleaved re/im array required by cdft() is a member work area,
     * so repeated calls on equal-length signals perform no heap allocation.
     *
     * @param x input signal
     * @param spectrum output array of at least N complex samples
     */
    void OouraFft::fft(const SampleType x[], ComplexType spectrum[])
    {
        static_assert(
            sizeof(ComplexType[2]) == sizeof(double[4]),
            "complex<double> has the same memory layout as two consecutive doubles"
        );
        // copy input to even elements of the work array (real values),
        // leaving imaginary components at 0
        for (std::size_t i = 0; i < N; ++i)
        {
            m_work[2 * i] = x[i];
            m_work[2 * i + 1] = 0.0;
        }

        // let's call the C function from Ooura's package
        cdft(2*N, -1, m_work.data(), ip, w);

        // the work array now holds N consecutive (re, im) pairs, which
        // have the same memory layout as complex<double>
        std::copy(m_work.begin(), m_work.end(),
                  reinterpret_cast<double*>(spectrum));
    }

    /**
     * Applies the inverse transform to the spectrum.
     *
     * @param spectrum input spectrum
     * @param x output signal
     */
    void OouraFft::ifft(SpectrumType spectrum, double x[])
    {
        static_assert(
            sizeof(ComplexType[2]) == sizeof(double[4]),
                "complex<double> has the same memory layout as two consecutive doubles"
        );
        // interpret the vector as consecutive pairs of doubles (re,im)
        // and copy to the reusable work array
        double* tmpPtr = reinterpret_cast<double*>(&spectrum[0]);
        std::copy(tmpPtr, tmpPtr + 2 * N, m_work.begin());

        // Ooura's function
        cdft(2*N, 1, m_work.data(), ip, w);

        // copy the data to the double array and scale it
        for (std::size_t i = 0; i < N; ++i)
        {
            x[i] = m_work[2 * i] / static_cast<double>(N);
        }
    }
}

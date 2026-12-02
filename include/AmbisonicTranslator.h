/*############################################################################*/
/*#                                                                          #*/
/*#  Ambisonic C++ Library                                                   #*/
/*#  AmbisonicTranslator - finite-order Ambisonics origin translation        #*/
/*#                                                                          #*/
/*#  Filename:      AmbisonicTranslator.h                                     #*/
/*#  Version:       0.1                                                      #*/
/*#  Date:          2026-12-03                                               #*/
/*#  Author(s):     Task environment                                         #*/
/*#  Licence:       MIT                                                      #*/
/*#                                                                          #*/
/*############################################################################*/


#ifndef SPATIALAUDIO_AMBISONIC_TRANSLATOR_H
#define SPATIALAUDIO_AMBISONIC_TRANSLATOR_H

#include "SpatialaudioAPI.h"
#include "AmbisonicBase.h"
#include "BFormat.h"

#include <vector>

namespace spaudio {

    /** A prepared, self-contained set of translation FIR coefficients.

        An `AmbisonicTranslationKernel` owns the full matrix of FIR taps
        `H_ab[k,d]` for one displacement vector `d` (in metres) in the library
        coordinate convention (x = front, y = left, z = up). It is produced by
        `AmbisonicTranslationKernel::Prepare()` during configuration time and
        handed to an `AmbisonicTranslator` between two `Process()` calls. The
        kernel does not reference any caller-owned audio arrays and can be
        copied or moved independently of the processor.

        The discrete definition fixed for this effect is (see
        `docs/AmbisonicTranslation.md`):

        - `D = ceil(sampleRate * R / speedOfSound) + 1`, with `R` the maximum
          displacement radius given at configuration time. The same `D` is used
          for every kernel prepared for a configuration and the FIR has
          `2D + 1` taps (`k = 0 .. 2D`).
        - `Y_a(u)` is the real ACN/SN3D coefficient of `AmbisonicSource` for
          channel `a = l(l+1) + m` at the unit direction `u`.
        - `H_ab[k,d] = (2*l_b + 1)/(4*pi) * integral over S^2 of
          Y_a(u) Y_b(u) max(1 - |k - D + sampleRate*dot(d,u)/c|, 0) dOmega`.

        For `d = 0` the kernel is exactly the identity matrix delayed by `D`
        frames: `H_ab[D,0] = delta_ab` and every other tap is zero, so there is
        no normalization gain.
    */
    class SPAUDIO_API AmbisonicTranslationKernel
    {
    public:
        AmbisonicTranslationKernel();
        ~AmbisonicTranslationKernel() = default;
        AmbisonicTranslationKernel(const AmbisonicTranslationKernel&) = default;
        AmbisonicTranslationKernel& operator=(const AmbisonicTranslationKernel&) = default;
        AmbisonicTranslationKernel(AmbisonicTranslationKernel&&) noexcept = default;
        AmbisonicTranslationKernel& operator=(AmbisonicTranslationKernel&&) noexcept = default;

        /** Prepare the FIR matrix for a displacement.

            Numerical spherical integration is performed at preparation time;
            no FFT or analytic closed form is required.

            @param nOrder         Ambisonic order, supported range 0..3 (3D ACN).
            @param sampleRate     Sample rate in Hz, supported range 8000..96000.
            @param maxRadiusR     Maximum displacement radius `R` in metres, > 0.
            @param displacement   Three-component vector `(d_x, d_y, d_z)` in
                                  metres using the library axes (front, left, up).
                                  All components must be finite and `|d| <= R`.
            @param kernel         Filled with the owned coefficients on success.
            @param speedOfSound   Speed of sound in m/s (default 343).
            @return               True if the kernel was prepared; false if any
                                  parameter is unsupported/invalid. On failure
                                  `kernel` is left empty and invalid.
        */
        static bool Prepare(unsigned nOrder,
                            unsigned sampleRate,
                            double maxRadiusR,
                            const double displacement[3],
                            AmbisonicTranslationKernel& kernel,
                            double speedOfSound = 343.0);

        /** True if this object holds a usable coefficient matrix. */
        bool IsValid() const;

        unsigned GetOrder() const;
        unsigned GetChannelCount() const;
        unsigned GetSampleRate() const;
        double GetMaxRadius() const;
        double GetSpeedOfSound() const;

        /** Common delay `D` in frames used by this kernel. */
        unsigned GetDelayFrames() const;

        /** Number of FIR taps per matrix entry, `2*D + 1`. */
        unsigned GetTapCount() const;

        /** Displacement vector in metres that was used to build this kernel. */
        double GetDisplacementAxis(unsigned axis) const;

        /** Raw coefficient storage. Layout is
            `coeff[(a * channelCount + b) * tapCount + k]` for output channel
            `a`, input channel `b` and tap `k`. The pointer remains valid for
            the lifetime of this kernel. */
        const double* GetCoefficients() const;

        /** Number of double coefficients (`channelCount^2 * tapCount`). */
        size_t GetCoefficientCount() const;

        /** Direct access to one coefficient. */
        double GetCoefficient(unsigned outChannel, unsigned inChannel, unsigned tap) const;

    private:
        unsigned m_nOrder = 0;
        unsigned m_nChannelCount = 0;
        unsigned m_sampleRate = 0;
        double m_maxRadiusR = 0.0;
        double m_speedOfSound = 343.0;
        double m_displacement[3] = { 0.0, 0.0, 0.0 };
        unsigned m_nDelay = 0;       // D
        unsigned m_nTapCount = 0;    // 2D + 1
        bool m_bValid = false;
        // Row-major [a][b][k]
        std::vector<double> m_coefficients;

        friend class AmbisonicTranslator;
    };

    /** Translate the listening origin of a 3D ACN/SN3D B-Format scene by a
        finite displacement.

        The effect is a finite-order angular-spectrum transposition: every
        direction represented by the truncated spherical-harmonic spectrum gets
        a direction-dependent linear fractional delay and is then projected
        back onto the same ACN/SN3D basis. It cannot recover spatial
        information that was not captured by the original recording at the
        configured order.

        The processor keeps the input history from configuration time onwards
        (zero padding for negative input indices per the discrete definition)
        and never retains pointers to caller arrays. Kernels are handed over
        with `ReplaceKernel()` between `Process()` calls. When a fade length
        `F > 0` is given, the next frame produced after the replacement is fade
        frame `j = 0`; frame `j` mixes the old and new kernel convolutions of
        the *same* retained history with new-kernel weight
        `min((j + 1) / F, 1)` (and old weight `1 - ` that). `F == 0` switches
        kernels immediately. A second replacement while a fade is running is
        rejected and the current sound and fade progress are preserved.

        `Process()` performs no heap allocation or deallocation; all working
        storage is sized at `Configure()`/`ReplaceKernel()` time from the order,
        `R`, sample rate and maximum block length, and the memory bound does not
        grow with track length or with the number of replacements.
    */
    class SPAUDIO_API AmbisonicTranslator : public AmbisonicBase
    {
    public:
        AmbisonicTranslator();
        ~AmbisonicTranslator();

        /** Configure the translator.

            @param nOrder          Ambisonic order 0..3 (3D ACN/SN3D).
            @param b3D             Must be true; only 3D B-Format is supported.
            @param nMaxBlockSize   Maximum number of frames per `Process()` call.
            @param sampleRate      Sample rate in Hz, 8000..96000.
            @param maxRadiusR      Maximum displacement radius `R` in metres
                                   (the supported displacement envelope is
                                   `|d| <= R`, with the task's physical bound of
                                   0.2 m).
            @param speedOfSound    Speed of sound in m/s (default 343).
            @return                True if the configuration is supported.

            After a successful configuration the processor holds an exact
            zero-displacement identity-delay kernel for the configured `D`, so
            `Process()` is usable before the first explicit kernel hand-over.
        */
        bool Configure(unsigned nOrder,
                       bool b3D,
                       unsigned nMaxBlockSize,
                       unsigned sampleRate,
                       double maxRadiusR,
                       double speedOfSound = 343.0);

        /** Clear the retained input history and finish any running fade. The
            final target kernel of an in-progress fade is kept as the active
            kernel; the configuration (order, sample rate, block size, `R`,
            `D`) is retained. */
        void Reset() override;

        /** Base-class requirement; the coefficient matrices are refreshed at
            preparation/replacement time, so this is a no-op. */
        void Refresh() override;

        /** Hand a prepared kernel to the processor between two `Process()`
            calls.

            @param kernel       Kernel prepared for the same order, sample rate
                                and common delay `D` as this configuration.
            @param fadeFrames   Fade length `F` in output frames. `0` switches
                                immediately; `> 0` cross-fades from the current
                                kernel to `kernel` over `F` frames starting with
                                the next `Process()` call.
            @return             False (state untouched) if `kernel` is invalid or
                                does not match the configuration, or if a fade
                                is already running. On success the replacement is
                                scheduled (or applied immediately for `F == 0`).
        */
        bool ReplaceKernel(const AmbisonicTranslationKernel& kernel, unsigned fadeFrames = 0);

        /** Convenience wrapper: prepare a kernel for `displacement` with this
            processor's configuration and hand it over with the given fade.
            Invalid/over-radius/non-finite displacements are rejected and the
            current processing state is left unchanged. */
        bool SetDisplacement(const double displacement[3], unsigned fadeFrames = 0);

        /** Process `nSamples` B-Format frames.

            @param pBFSrc    Input B-Format (same order/3D as configured).
            @param pBFDst    Output B-Format; may be the same object as
                             `pBFSrc` for in-place processing.
            @param nSamples  Number of valid frames, `1..nMaxBlockSize`. A call
                             with `nSamples == 0` is a no-op and does not advance
                             history or the fade clock.

            The input block is snapshotted before any output is written, so
            in-place use is safe.
        */
        void Process(BFormat* pBFSrc, BFormat* pBFDst, unsigned nSamples);

        /** In-place overload. */
        void Process(BFormat* pBFSrcDst, unsigned nSamples)
        {
            Process(pBFSrcDst, pBFSrcDst, nSamples);
        }

        /** True while a kernel cross-fade is in progress. */
        bool IsFading() const;

        /** Number of fade frames still to be rendered for the current fade
            (0 when no fade is running). */
        unsigned GetFadeFramesRemaining() const;

        /** Configured common delay `D` in frames. */
        unsigned GetDelayFrames() const;

        unsigned GetMaxBlockSize() const;
        unsigned GetSampleRate() const;
        double GetMaxRadius() const;
        double GetSpeedOfSound() const;
        bool HasKernel() const;

    private:
        using AmbisonicBase::Configure;

        // Fixed configuration
        unsigned m_sampleRate = 0;
        unsigned m_maxBlockSize = 0;
        double m_maxRadiusR = 0.0;
        double m_speedOfSound = 343.0;
        unsigned m_nDelay = 0;       // D
        unsigned m_nTapCount = 0;   // 2D + 1

        // Active (settled / old) kernel and the fade target (new) kernel.
        AmbisonicTranslationKernel m_kernel;
        AmbisonicTranslationKernel m_pendingKernel;
        bool m_bFadeActive = false;
        unsigned m_fadeTotalFrames = 0;
        unsigned m_fadePosition = 0; // fade frames already rendered

        // Per-channel circular history indexed by global frame modulo
        // m_nTapCount. Slot n mod T holds x[n] once frame n has been stored;
        // x[n-k] is read at slot (n-k) mod T.
        std::vector<float> m_history;

        // Snapshot of the current input block (channel-major, stride
        // m_maxBlockSize) so in-place aliasing is safe.
        std::vector<float> m_inputBlock;

        // Accumulation scratch for one output frame (C values), reused.
        std::vector<double> m_frameAccum;

        unsigned long long m_frameCount = 0; // frames processed since Reset

        bool ConfigurationMatches(const AmbisonicTranslationKernel& kernel) const;
        void convolveFrame(const AmbisonicTranslationKernel& kernel,
                           unsigned long long globalFrame,
                           unsigned outputChannel,
                           double& accum) const;
    };

} // namespace spaudio

#endif // SPATIALAUDIO_AMBISONIC_TRANSLATOR_H

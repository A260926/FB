#include <catch2/catch2.hpp>
#include <chowdsp_wdf/chowdsp_wdf.h>

#include <cmath>
#include <functional>
#include <vector>

using namespace chowdsp;
using wdft::ReconfigureComponentType;

namespace
{
    /**
     * Independent trapezoidal (bilinear-integrator) state-space model of a series
     * R-L-C circuit driven by an ideal voltage source. State x = [i_L, V_C].
     *
     * This is a plain discretization of the continuous ODEs, written independently of
     * the WDF wave machinery, so it acts as the reference for reconfiguration checks.
     */
    struct ReferenceRLC
    {
        double R, L, C, T;
        double i = 0.0;
        double vc = 0.0;
        double uPrev = 0.0;

        ReferenceRLC (double r, double l, double c, double fs)
            : R (r), L (l), C (c), T (1.0 / fs)
        {
        }

        /** One trapezoidal step from the previous input to the current input. */
        void step (double u)
        {
            const auto di = [&] (double ii, double vv, double uu) { return (uu - R * ii - vv) / L; };
            const auto dv = [&] (double ii) { return ii / C; };

            const double di1 = di (i, vc, uPrev);
            const double dv1 = dv (i);
            const double i2 = i + T * di1;
            const double v2 = vc + T * dv1;
            const double di2 = di (i2, v2, u);
            const double dv2 = dv (i2);

            i += (T * 0.5) * (di1 + di2);
            vc += (T * 0.5) * (dv1 + dv2);
            uPrev = u;
        }

        /**
         * Inter-sample switch: capacitor keeps charge q = C*V (so V scales by C/C'),
         * inductor keeps flux linkage lambda = L*I (so I scales by L/L'). A
         * sample-rate-only change leaves V and I untouched.
         */
        void switchParams (double newR, double newL, double newC, double newFs)
        {
            vc *= C / newC;
            i *= L / newL;
            R = newR;
            L = newL;
            C = newC;
            T = 1.0 / newFs;
        }
    };
} // namespace

TEST_CASE ("Reconfigure: independent RLC discrete-model cross-check")
{
    const double fs0 = 48000.0;
    const double R0 = 1000.0, C0 = 1.0e-6, L0 = 0.025;

    // New values: R, L, C and the sample rate all change at the same instant.
    const double nR = 1500.0, nC = 1.7e-6, nL = 0.04, nFs = 96000.0;

    SECTION ("Static (templated) WDF, synchronous C/L/fs switch")
    {
        wdft::ResistorT<double> r (R0);
        wdft::CapacitorT<double> c (C0, fs0);
        wdft::InductorT<double> l (L0, fs0);
        auto rc = wdft::makeSeries<double> (r, c);
        auto rlc = wdft::makeSeries<double> (rc, l);
        wdft::IdealVoltageSourceT<double, decltype (rlc)> src (rlc);

        ReferenceRLC ref (R0, L0, C0, fs0);

        const int preSamples = 400;
        const int postSamples = 3000;

        for (int n = 0; n < preSamples; ++n)
        {
            src.setVoltage (1.0);
            src.incident (rlc.reflected());
            rlc.incident (src.reflected());
            ref.step (1.0);
        }

        // The inter-sample switch preserves the physical state exactly.
        const double boundaryVc = wdft::voltage<double> (c);
        const double boundaryI = -wdft::current<double> (l);
        const double expectedVc = boundaryVc * (C0 / nC);
        const double expectedI = boundaryI * (L0 / nL);

        wdft::reconfigure ({
            { &r, ReconfigureComponentType::Resistance, nR },
            { &c, ReconfigureComponentType::Capacitance, nC },
            { &l, ReconfigureComponentType::Inductance, nL },
            { &c, ReconfigureComponentType::SampleRate, nFs },
            { &l, ReconfigureComponentType::SampleRate, nFs },
        });
        ref.switchParams (nR, nL, nC, nFs);

        // First post-switch sample: the stored state equals the conserved target.
        REQUIRE (wdft::voltage<double> (c) == Approx (expectedVc).margin (1.0e-15));
        REQUIRE (-wdft::current<double> (l) == Approx (expectedI).margin (1.0e-15));

        // Subsequent decay under a constant drive: both models relax to the same
        // steady state, with the WDF's inherent one-sample source scheduling producing
        // only a small, vanishing transient (it decays to machine precision).
        double maxErr = 0.0;
        for (int n = 0; n < postSamples; ++n)
        {
            src.setVoltage (1.0);
            src.incident (rlc.reflected());
            rlc.incident (src.reflected());
            ref.step (1.0);

            maxErr = std::max (maxErr, std::abs (wdft::voltage<double> (c) - ref.vc));
            maxErr = std::max (maxErr, std::abs (-wdft::current<double> (l) - ref.i));
        }

        REQUIRE (maxErr < 1.0e-3);
        REQUIRE (wdft::voltage<double> (c) == Approx (1.0).margin (1.0e-5));
    }

    SECTION ("Dynamic WDF, synchronous C/L/fs switch")
    {
        wdf::Resistor<double> r (R0);
        wdf::Capacitor<double> c (C0, fs0);
        wdf::Inductor<double> l (L0, fs0);
        wdf::WDFSeries<double> s1 (&r, &c);
        wdf::WDFSeries<double> s2 (&s1, &l);
        wdf::IdealVoltageSource<double> src (&s2);

        ReferenceRLC ref (R0, L0, C0, fs0);

        for (int n = 0; n < 400; ++n)
        {
            src.setVoltage (1.0);
            src.incident (s2.reflected());
            s2.incident (src.reflected());
            ref.step (1.0);
        }

        const double boundaryVc = c.voltage();
        const double expectedVc = boundaryVc * (C0 / nC);

        const auto result = wdf::tryReconfigure ({
            { &r, ReconfigureComponentType::Resistance, nR },
            { &c, ReconfigureComponentType::Capacitance, nC },
            { &l, ReconfigureComponentType::Inductance, nL },
            { &c, ReconfigureComponentType::SampleRate, nFs },
            { &l, ReconfigureComponentType::SampleRate, nFs },
        });
        ref.switchParams (nR, nL, nC, nFs);

        REQUIRE (result == wdft::ReconfigureResult::Success);
        REQUIRE (c.voltage() == Approx (expectedVc).margin (1.0e-15));

        for (int n = 0; n < 3000; ++n)
        {
            src.setVoltage (1.0);
            src.incident (s2.reflected());
            s2.incident (src.reflected());
            ref.step (1.0);
        }

        REQUIRE (c.voltage() == Approx (1.0).margin (1.0e-5));
    }

    SECTION ("Sample-rate-only switch keeps capacitor voltage and inductor current")
    {
        wdft::ResistorT<double> r (R0);
        wdft::CapacitorT<double> c (C0, fs0);
        wdft::InductorT<double> l (L0, fs0);
        auto rc = wdft::makeSeries<double> (r, c);
        auto rlc = wdft::makeSeries<double> (rc, l);
        wdft::IdealVoltageSourceT<double, decltype (rlc)> src (rlc);

        for (int n = 0; n < 400; ++n)
        {
            src.setVoltage (1.0);
            src.incident (rlc.reflected());
            rlc.incident (src.reflected());
        }

        const double vcBefore = wdft::voltage<double> (c);
        const double iBefore = wdft::current<double> (l);
        const double rcBefore = c.wdf.R;
        const double rlBefore = l.wdf.R;

        wdft::reconfigure ({
            { &c, ReconfigureComponentType::SampleRate, nFs },
            { &l, ReconfigureComponentType::SampleRate, nFs },
        });

        // V and I are unchanged ...
        REQUIRE (wdft::voltage<double> (c) == Approx (vcBefore).margin (1.0e-16));
        REQUIRE (wdft::current<double> (l) == Approx (iBefore).margin (1.0e-16));
        // ... while the port impedances track the new sample rate.
        REQUIRE (c.wdf.R != rcBefore);
        REQUIRE (l.wdf.R != rlBefore);
        REQUIRE (c.wdf.R == Approx (1.0 / (2.0 * C0 * nFs)).margin (1.0e-12));
        REQUIRE (l.wdf.R == Approx (2.0 * L0 * nFs).margin (1.0e-12));
    }

    SECTION ("Isolated C and L changes conserve charge and flux linkage")
    {
        wdft::CapacitorT<double> c (C0, fs0);
        wdft::InductorT<double> l (L0, fs0);
        wdft::ResistorT<double> r (R0);
        auto rc = wdft::makeSeries<double> (r, c);
        auto rlc = wdft::makeSeries<double> (rc, l);
        wdft::IdealVoltageSourceT<double, decltype (rlc)> src (rlc);

        for (int n = 0; n < 300; ++n)
        {
            src.setVoltage (1.0);
            src.incident (rlc.reflected());
            rlc.incident (src.reflected());
        }

        const double vc0 = wdft::voltage<double> (c);
        const double i0 = wdft::current<double> (l);

        // Capacitance only: Vc scales by C/C', inductor current is untouched.
        wdft::reconfigure ({ { &c, ReconfigureComponentType::Capacitance, nC } });
        REQUIRE (wdft::voltage<double> (c) == Approx (vc0 * (C0 / nC)).margin (1.0e-15));
        REQUIRE (wdft::current<double> (l) == Approx (i0).margin (1.0e-15));

        const double vcAfterC = wdft::voltage<double> (c);

        // Inductance only: I scales by L/L', capacitor voltage is untouched.
        wdft::reconfigure ({ { &l, ReconfigureComponentType::Inductance, nL } });
        REQUIRE (wdft::current<double> (l) == Approx (i0 * (L0 / nL)).margin (1.0e-15));
        REQUIRE (wdft::voltage<double> (c) == Approx (vcAfterC).margin (1.0e-15));
    }
}

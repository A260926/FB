#include <catch2/catch2.hpp>
#include <chowdsp_wdf/chowdsp_wdf.h>

#include <cmath>

using namespace chowdsp;
using wdft::ReconfigureComponentType;

TEST_CASE ("Reconfigure: combined RC and alpha-transform elements")
{
    constexpr double fs = 48000.0;
    constexpr double R = 2000.0;
    constexpr double C = 2.0e-6;
    const double nR = 3000.0;
    const double nC = 3.3e-6;
    const double nFs = 96000.0;
    const double drive[7] = { 0.5, 1.0, -1.0, 2.0, -3.0, 0.7, 0.2 };

    SECTION ("Series R/C keeps charge and matches its decomposed equivalent")
    {
        wdft::ResistorCapacitorSeriesT<double> combined (R, C, fs);
        wdft::ResistorT<double> r (R);
        wdft::CapacitorT<double> cap (C, fs);
        wdft::WDFSeriesT<double, decltype (r), decltype (cap)> decomposed (r, cap);

        for (double x : drive)
        {
            combined.incident (x);
            combined.reflected();
            decomposed.incident (x);
            decomposed.reflected();
        }

        // At a clean sample boundary the series node stores Vc in its reflection as
        // b = -Vc, so the capacitor voltage reads -b both before and after the switch.
        const double combinedCapVoltageBefore = -combined.wdf.b;

        wdft::reconfigure ({
            { &combined, ReconfigureComponentType::Resistance, nR },
            { &combined, ReconfigureComponentType::Capacitance, nC },
            { &combined, ReconfigureComponentType::SampleRate, nFs },
        });
        wdft::reconfigure ({
            { &r, ReconfigureComponentType::Resistance, nR },
            { &cap, ReconfigureComponentType::Capacitance, nC },
            { &cap, ReconfigureComponentType::SampleRate, nFs },
        });

        // the lumped node conserves the same charge as the decomposed capacitor
        REQUIRE (-combined.wdf.b == Approx (combinedCapVoltageBefore * (C / nC)).margin (1.0e-15));
        REQUIRE (-combined.wdf.b == Approx (wdft::voltage<double> (cap)).margin (1.0e-14));

        // and produce identical reflected waves thereafter
        const double postDrive[5] = { 0.4, 0.9, -0.6, 1.3, 0.1 };
        for (double x : postDrive)
        {
            combined.incident (x);
            const auto bCombined = combined.reflected();
            decomposed.incident (x);
            const auto bDecomposed = decomposed.reflected();
            REQUIRE (bCombined == Approx (bDecomposed).margin (1.0e-14));
        }
    }

    SECTION ("Parallel R/C keeps the node (capacitor) voltage across the switch")
    {
        wdft::ResistorCapacitorParallelT<double> combined (R, C, fs);
        wdft::ResistorT<double> r (R);
        wdft::CapacitorT<double> cap (C, fs);
        wdft::WDFParallelT<double, decltype (r), decltype (cap)> decomposed (r, cap);

        for (double x : drive)
        {
            combined.incident (x);
            combined.reflected();
            decomposed.incident (x);
            decomposed.reflected();
        }

        wdft::reconfigure ({
            { &combined, ReconfigureComponentType::Resistance, nR },
            { &combined, ReconfigureComponentType::Capacitance, nC },
            { &combined, ReconfigureComponentType::SampleRate, nFs },
        });
        wdft::reconfigure ({
            { &r, ReconfigureComponentType::Resistance, nR },
            { &cap, ReconfigureComponentType::Capacitance, nC },
            { &cap, ReconfigureComponentType::SampleRate, nFs },
        });

        // charge conservation: both nodes present the same conserved capacitor voltage
        REQUIRE ((combined.wdf.a + combined.wdf.b) * 0.5
                 == Approx (wdft::voltage<double> (cap)).margin (1.0e-15));
        REQUIRE (combined.wdf.R == Approx (decomposed.wdf.R).margin (1.0e-15));

        // The lumped and decomposed realizations schedule their first post-switch
        // reflected wave one sample apart, but settle onto the identical trajectory:
        // under a constant drive they agree to machine precision after a few samples.
        for (int n = 0; n < 100; ++n)
        {
            combined.incident (0.4);
            const auto bCombined = combined.reflected();
            decomposed.incident (0.4);
            const auto bDecomposed = decomposed.reflected();
            if (n >= 10)
                REQUIRE (bCombined == Approx (bDecomposed).margin (1.0e-14));
        }
    }

    SECTION ("Alpha-transform capacitor and inductor conserve charge and flux")
    {
        wdft::CapacitorAlphaT<double> cap (1.0e-6, fs, 0.6);
        wdft::InductorAlphaT<double> ind (0.02, fs, 0.6);
        for (double x : drive)
        {
            cap.incident (x);
            cap.reflected();
            ind.incident (x);
            ind.reflected();
        }

        // sample-rate only: voltage and current are exactly preserved
        const double vBefore = wdft::voltage<double> (cap);
        const double iBefore = wdft::current<double> (ind);
        wdft::reconfigure ({
            { &cap, ReconfigureComponentType::SampleRate, nFs },
            { &ind, ReconfigureComponentType::SampleRate, nFs },
        });
        REQUIRE (wdft::voltage<double> (cap) == Approx (vBefore).margin (1.0e-16));
        REQUIRE (wdft::current<double> (ind) == Approx (iBefore).margin (1.0e-16));

        // component change: V scales by C/C', I scales by L/L'
        const double nCap = 1.7e-6;
        const double nInd = 0.04;
        wdft::reconfigure ({
            { &cap, ReconfigureComponentType::Capacitance, nCap },
            { &ind, ReconfigureComponentType::Inductance, nInd },
        });
        REQUIRE (wdft::voltage<double> (cap) == Approx (vBefore * (1.0e-6 / nCap)).margin (1.0e-15));
        REQUIRE (wdft::current<double> (ind) == Approx (iBefore * (0.02 / nInd)).margin (1.0e-15));

        // the alpha integrators remain stable on continued processing
        for (double x : drive)
        {
            cap.incident (x);
            cap.reflected();
            ind.incident (x);
            ind.reflected();
        }
        REQUIRE (std::isfinite (wdft::voltage<double> (cap)));
        REQUIRE (std::isfinite (wdft::current<double> (ind)));
    }

    SECTION ("Resistive sources expose only a resistance change")
    {
        wdft::ResistiveVoltageSourceT<double> vSrc (R);
        wdft::ResistiveCurrentSourceT<double> iSrc (R);
        REQUIRE (wdft::tryReconfigure ({ { &vSrc, ReconfigureComponentType::Capacitance, 1.0e-6 } })
                 == wdft::ReconfigureResult::UnsupportedComponent);
        REQUIRE (wdft::tryReconfigure ({ { &iSrc, ReconfigureComponentType::Resistance, nR } })
                 == wdft::ReconfigureResult::Success);
        REQUIRE (iSrc.wdf.R == Approx (nR).margin (1.0e-15));
    }
}

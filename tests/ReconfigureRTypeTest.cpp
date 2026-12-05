#include <catch2/catch2.hpp>
#include <chowdsp_wdf/chowdsp_wdf.h>

#include <cmath>

using namespace chowdsp;
using wdft::ReconfigureComponentType;

namespace
{
    constexpr double kOldR0 = 1000.0;
    constexpr double kOldR2 = 2200.0;
    constexpr double kOldC = 1.0e-6;
    constexpr double kOldFs = 48000.0;

    constexpr double kNewR0 = 1500.0;
    constexpr double kNewR2 = 3300.0;
    constexpr double kNewC = 3.0e-6;
    constexpr double kNewFs = 96000.0;

    /**
     * Three-port parallel junction built as a dynamic R-type adaptor.
     * The scattering matrix S_ij = 2*G_j/G_sum - delta_ij must be rebuilt every
     * time a port impedance changes, so the result depends on getting every branch's
     * new value committed before the single matrix rebuild.
     */
    struct ParallelThreePort
    {
        wdf::ResistiveVoltageSource<double> src { kOldR0 }; // branch 0: drives the junction
        wdf::Capacitor<double> cap { kOldC, kOldFs };       // branch 1: stores charge
        wdf::Resistor<double> res { kOldR2 };               // branch 2
        wdf::RootRtypeAdaptor<double> root { { &src, &cap, &res } };
        int scatterRebuilds = 0;

        ParallelThreePort()
        {
            root.impedanceCalculator = [this] (wdf::RootRtypeAdaptor<double>& R) {
                ++scatterRebuilds;
                double conductance[3];
                double conductanceSum = 0.0;
                for (int j = 0; j < 3; ++j)
                {
                    conductance[j] = 1.0 / R.getPortImpedance (j);
                    conductanceSum += conductance[j];
                }

                double matrix[3][3];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        matrix[i][j] = 2.0 * conductance[j] / conductanceSum - (i == j ? 1.0 : 0.0);

                R.setSMatrixData (matrix);
            };
            root.calcImpedance();
            scatterRebuilds = 0;
        }

        void step (double voltage)
        {
            src.setVoltage (voltage);
            root.compute();
        }
    };

    /** Templated impedance calculator for the static R-type parallel junction. */
    struct StaticParallelCalc
    {
        template <typename RType>
        static void calcImpedance (RType& R)
        {
            double conductance[3];
            double conductanceSum = 0.0;
            for (int j = 0; j < 3; ++j)
            {
                conductance[j] = 1.0 / (double) R.getPortImpedances()[j];
                conductanceSum += conductance[j];
            }

            double matrix[3][3];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    matrix[i][j] = 2.0 * conductance[j] / conductanceSum - (i == j ? 1.0 : 0.0);

            R.setSMatrixData (matrix);
        }
    };
} // namespace

TEST_CASE ("Reconfigure: branch-order-dependent three-port R-type")
{
    const int preSamples = 400;
    const double conservedTargetFactor = kOldC / kNewC;

    SECTION ("One atomic commit rebuilds the scattering matrix once and keeps charge")
    {
        ParallelThreePort circuit;
        for (int n = 0; n < preSamples; ++n)
            circuit.step (1.0);

        const double oldCapVoltage = circuit.cap.voltage();

        const auto result = wdf::tryReconfigure ({
            { &circuit.src, ReconfigureComponentType::Resistance, kNewR0 },
            { &circuit.cap, ReconfigureComponentType::Capacitance, kNewC },
            { &circuit.cap, ReconfigureComponentType::SampleRate, kNewFs },
            { &circuit.res, ReconfigureComponentType::Resistance, kNewR2 },
        });

        REQUIRE (result == wdft::ReconfigureResult::Success);
        REQUIRE (circuit.scatterRebuilds == 1); // exactly one tree/S-matrix rebuild
        REQUIRE (circuit.cap.voltage() == Approx (oldCapVoltage * conservedTargetFactor).margin (1.0e-15));
        REQUIRE (circuit.root.getPortImpedance (0) == Approx (kNewR0).margin (1.0e-12));
        REQUIRE (circuit.root.getPortImpedance (2) == Approx (kNewR2).margin (1.0e-12));
    }

    SECTION ("Legacy piecemeal setters leave the R-type scattering matrix stale")
    {
        const double conservedTarget = [&] {
            ParallelThreePort energized;
            for (int n = 0; n < preSamples; ++n)
                energized.step (1.0);
            return energized.cap.voltage() * conservedTargetFactor;
        }();

        // Changing the leaves one at a time never reaches the dynamic R-type root:
        // its impedance calculator (and thus the scattering matrix) is not re-run.
        ParallelThreePort circuit;
        for (int n = 0; n < preSamples; ++n)
            circuit.step (1.0);

        circuit.src.setResistanceValue (kNewR0);
        circuit.res.setResistanceValue (kNewR2);
        circuit.cap.setCapacitanceValue (kNewC);
        REQUIRE (circuit.scatterRebuilds == 0); // matrix still describes the old circuit

        // The legacy prepare() additionally wipes the capacitor's stored state,
        // destroying the charge an inter-sample switch ought to preserve. After one
        // processing sample the freshly-resolved voltage therefore misses the
        // charge-conserved target by a wide margin.
        circuit.cap.prepare (kNewFs);
        circuit.step (1.0);
        REQUIRE (std::abs (circuit.cap.voltage() - conservedTarget) > 0.05);

        // A different branch order produces a different result, demonstrating that the
        // piecemeal approach depends on the order of the individual setter calls.
        ParallelThreePort reversed;
        for (int n = 0; n < preSamples; ++n)
            reversed.step (1.0);
        reversed.cap.prepare (kNewFs); // charge already gone after the first call
        reversed.cap.setCapacitanceValue (kNewC);
        reversed.res.setResistanceValue (kNewR2);
        reversed.src.setResistanceValue (kNewR0);
        REQUIRE (reversed.scatterRebuilds == 0);
        reversed.step (1.0);
        REQUIRE (std::abs (reversed.cap.voltage() - conservedTarget) > 0.05);
    }

    SECTION ("Keeping the old reflected wave violates charge conservation")
    {
        ParallelThreePort circuit;
        for (int n = 0; n < preSamples; ++n)
            circuit.step (1.0);

        const double oldCapVoltage = circuit.cap.voltage();
        const double oldReflection = circuit.cap.wdf.b;
        const double oldImpedance = circuit.cap.wdf.R;

        // A correct commit re-references the wave memory to the new impedance...
        REQUIRE (wdf::tryReconfigure ({
                     { &circuit.src, ReconfigureComponentType::Resistance, kNewR0 },
                     { &circuit.cap, ReconfigureComponentType::Capacitance, kNewC },
                     { &circuit.cap, ReconfigureComponentType::SampleRate, kNewFs },
                     { &circuit.res, ReconfigureComponentType::Resistance, kNewR2 },
                 }) == wdft::ReconfigureResult::Success);
        REQUIRE (circuit.cap.wdf.R != oldImpedance);

        // ... whereas consuming the reflection formed under the old impedance presents
        // the wrong physical state at the switching instant (the stale-wave hazard).
        circuit.cap.wdf.b = oldReflection;
        circuit.cap.wdf.a = oldReflection;
        const double staleVoltage = (circuit.cap.wdf.a + circuit.cap.wdf.b) * 0.5;
        REQUIRE (staleVoltage != Approx (oldCapVoltage * conservedTargetFactor).margin (1.0e-9));
    }

    SECTION ("Templated R-type supports the same atomic operation")
    {
        wdft::ResistiveVoltageSourceT<double> src (kOldR0);
        wdft::CapacitorT<double> cap (kOldC, kOldFs);
        wdft::ResistorT<double> res (kOldR2);
        wdft::RootRtypeAdaptor<double, StaticParallelCalc,
            decltype (src), decltype (cap), decltype (res)>
            root (src, cap, res);
        root.calcImpedance();

        for (int n = 0; n < preSamples; ++n)
        {
            src.setVoltage (1.0);
            root.compute();
        }

        const double oldCapVoltage = wdft::voltage<double> (cap);

        // Reconfigure while an impedance-deferral scope is active, the way the
        // production R-type circuits batch their leaf changes.
        {
            wdft::ScopedDeferImpedancePropagation<decltype (src), decltype (res)> defer (src, res);
            REQUIRE (wdft::tryReconfigure ({
                         { &src, ReconfigureComponentType::Resistance, kNewR0 },
                         { &cap, ReconfigureComponentType::Capacitance, kNewC },
                         { &cap, ReconfigureComponentType::SampleRate, kNewFs },
                         { &res, ReconfigureComponentType::Resistance, kNewR2 },
                     }) == wdft::ReconfigureResult::Success);
        }
        root.calcImpedance();

        REQUIRE (wdft::voltage<double> (cap) == Approx (oldCapVoltage * conservedTargetFactor).margin (1.0e-15));
    }
}

TEST_CASE ("Reconfigure: validation and atomic failure")
{
    const double fs = 48000.0;

    wdft::ResistorT<double> r (1000.0);
    wdft::CapacitorT<double> c (1.0e-6, fs);
    wdft::InductorT<double> l (0.025, fs);
    auto rc = wdft::makeSeries<double> (r, c);
    auto rlc = wdft::makeSeries<double> (rc, l);
    wdft::IdealVoltageSourceT<double, decltype (rlc)> src (rlc);

    for (int n = 0; n < 50; ++n)
    {
        src.setVoltage (1.0);
        src.incident (rlc.reflected());
        rlc.incident (src.reflected());
    }

    const double savedR = r.wdf.R;
    const double savedCapR = c.wdf.R;
    const double savedIndR = l.wdf.R;
    const double savedCapV = wdft::voltage<double> (c);
    const double savedIndI = wdft::current<double> (l);

    auto circuitUntouched = [&] {
        return r.wdf.R == savedR
            && c.wdf.R == savedCapR
            && l.wdf.R == savedIndR
            && wdft::voltage<double> (c) == savedCapV
            && wdft::current<double> (l) == savedIndI;
    };

    SECTION ("Invalid component values are rejected")
    {
        REQUIRE (wdft::tryReconfigure ({ { &r, ReconfigureComponentType::Resistance, -1.0 } }) == wdft::ReconfigureResult::InvalidValue);
        REQUIRE (wdft::tryReconfigure ({ { &r, ReconfigureComponentType::Resistance, 0.0 } }) == wdft::ReconfigureResult::InvalidValue);
        REQUIRE (wdft::tryReconfigure ({ { &c, ReconfigureComponentType::Capacitance, (double) NAN } }) == wdft::ReconfigureResult::InvalidValue);
        REQUIRE (wdft::tryReconfigure ({ { &c, ReconfigureComponentType::SampleRate, (double) INFINITY } }) == wdft::ReconfigureResult::InvalidValue);
        REQUIRE (circuitUntouched());
    }

    SECTION ("Unsupported component changes are rejected")
    {
        REQUIRE (wdft::tryReconfigure ({ { &r, ReconfigureComponentType::Capacitance, 1.0e-6 } }) == wdft::ReconfigureResult::UnsupportedComponent);
        REQUIRE (wdft::tryReconfigure ({ { &c, ReconfigureComponentType::Resistance, 100.0 } }) == wdft::ReconfigureResult::UnsupportedComponent);
        REQUIRE (circuitUntouched());
    }

    SECTION ("Listing the same element/type twice is rejected")
    {
        REQUIRE (wdft::tryReconfigure ({
                     { &c, ReconfigureComponentType::Capacitance, 2.0e-6 },
                     { &c, ReconfigureComponentType::Capacitance, 3.0e-6 },
                 }) == wdft::ReconfigureResult::DuplicateChange);
        REQUIRE (circuitUntouched());
    }

    SECTION ("One bad entry in a batch rolls back the whole commit")
    {
        REQUIRE (wdft::tryReconfigure ({
                     { &r, ReconfigureComponentType::Resistance, 2000.0 },
                     { &l, ReconfigureComponentType::Inductance, -1.0 },
                 }) == wdft::ReconfigureResult::InvalidValue);
        REQUIRE (circuitUntouched());
    }

    SECTION ("The throwing API reports each failure and never mutates the circuit")
    {
        REQUIRE_THROWS_AS (wdft::reconfigure ({ { &r, ReconfigureComponentType::Resistance, 0.0 } }), wdft::ReconfigurationError);
        REQUIRE_THROWS_AS (wdft::reconfigure ({ { &r, ReconfigureComponentType::Inductance, 1.0 } }), wdft::ReconfigurationError);
        REQUIRE_THROWS_AS (wdft::reconfigure ({
                               { &c, ReconfigureComponentType::Capacitance, 2.0e-6 },
                               { &c, ReconfigureComponentType::Capacitance, 4.0e-6 },
                           }),
            wdft::ReconfigurationError);
        REQUIRE (circuitUntouched());
    }

    SECTION ("A valid batch propagates the new impedance up the tree once")
    {
        const double newR = 2000.0;
        const double newC = 2.0e-6;
        REQUIRE (wdft::tryReconfigure ({
                     { &r, ReconfigureComponentType::Resistance, newR },
                     { &c, ReconfigureComponentType::Capacitance, newC },
                 }) == wdft::ReconfigureResult::Success);

        const double expectedSeriesR = newR + 1.0 / (2.0 * newC * fs);
        REQUIRE (rc.wdf.R == Approx (expectedSeriesR).margin (1.0e-12));
    }
}

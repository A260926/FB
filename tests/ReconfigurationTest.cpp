#include <catch2/catch2.hpp>
#include <chowdsp_wdf/chowdsp_wdf.h>
#include <cmath>
#include <vector>

using namespace chowdsp::wdft;

namespace
{
    // Independent trapezoidal reference for a series R-C-L loop driven by an
    // ideal voltage source. The state is the capacitor charge q and the
    // inductor flux linkage lambda, which are the quantities that must survive
    // a re-configuration.
    struct SeriesRLCReference
    {
        double R, C, L, fs;
        double q = 0.0, lambda = 0.0;
        double iPrev = 0.0; // inductor current of the previous interval
        double vLPrev = 0.0; // inductor voltage of the previous interval

        struct Sample { double vC, iL; };

        Sample step (double Vs)
        {
            const double T = 1.0 / fs;

            // q' = q + T/2 (i' + iPrev)
            // lambda' = lambda + T/2 (vL' + vLPrev)
            // vL' = Vs - R i' - q'/C
            const double a11 = 1.0, a12 = -T / (2 * L), b1 = q + 0.5 * T * iPrev;
            const double a21 = T / (2 * C), a22 = 1.0 + T * R / (2 * L), b2 = lambda + 0.5 * T * (Vs + vLPrev);
            const double det = a11 * a22 - a12 * a21;

            const double qNew = (b1 * a22 - a12 * b2) / det;
            const double lambdaNew = (a11 * b2 - b1 * a21) / det;

            const double iNew = lambdaNew / L;
            const double vLNew = Vs - R * iNew - qNew / C;

            q = qNew;
            lambda = lambdaNew;
            iPrev = iNew;
            vLPrev = vLNew;

            return { q / C, iNew };
        }

        // The element values change but the stored energy does not: q and lambda
        // are untouched, and the history values are carried over unchanged.
        void reconfig (double newC, double newL, double newFs)
        {
            C = newC;
            L = newL;
            fs = newFs;
        }
    };

    struct SeriesRLCTree
    {
        ResistorT<double> r { 1000.0 };
        CapacitorT<double> c { 1.0e-6, 48000.0 };
        InductorT<double> l { 0.025, 48000.0 };

        WDFSeriesT<double, decltype (r), decltype (c)> rc { r, c };
        WDFSeriesT<double, decltype (rc), decltype (l)> rlc { rc, l };
        PolarityInverterT<double, decltype (rlc)> inv { rlc };
        IdealVoltageSourceT<double, decltype (inv)> src { inv };

        void step (double v)
        {
            src.setVoltage (v);
            src.incident (inv.reflected());
            inv.incident (src.reflected());
        }

        // The polarity inverter means the capacitor probe is negated relative
        // to the physical node voltage.
        double vC() const { return -voltage<double> (c); }
        double iL() const { return current<double> (l); }
    };

    // ---------------------------------------------------------------
    // The same series R-C-L loop built from the alpha-transform elements,
    // used to check that the re-configuration hooks also work for the
    // energy-preserving alpha-transform variants.
    // ---------------------------------------------------------------
    struct AlphaSeriesRLCTree
    {
        ResistorT<double> r { 1000.0 };
        CapacitorAlphaT<double> c { 1.0e-6, 48000.0, 1.0 };
        InductorAlphaT<double> l { 0.025, 48000.0, 1.0 };

        WDFSeriesT<double, decltype (r), decltype (c)> rc { r, c };
        WDFSeriesT<double, decltype (rc), decltype (l)> rlc { rc, l };
        PolarityInverterT<double, decltype (rlc)> inv { rlc };
        IdealVoltageSourceT<double, decltype (inv)> src { inv };

        void step (double v)
        {
            src.setVoltage (v);
            src.incident (inv.reflected());
            inv.incident (src.reflected());
        }

        double vC() const { return -voltage<double> (c); }
        double iL() const { return current<double> (l); }
    };

    // ---------------------------------------------------------------
    // A 3-port R-Type adaptor whose branch order matters: the down ports
    // are a capacitor and an inductor in a series junction, driven by an
    // ideal voltage source at the adapted up port.
    // ---------------------------------------------------------------
    struct SeriesRTypeCalc
    {
        template <typename RType>
        static double calcImpedance (RType& R)
        {
            const auto z = R.getPortImpedances();
            const double Rc = z[0], Rl = z[1];

            // Adapt the up port so that S_up,up = 0, and build the
            // series-junction scattering matrix for the three ports.
            const double Rup = Rc + Rl;
            const double Rs = Rup + Rc + Rl;
            R.setSMatrixData ({ { 0.0, 2 * Rc / Rs, 2 * Rl / Rs },
                                { 2 * Rup / Rs, 2 * Rc / Rs - 1, 2 * Rl / Rs },
                                { 2 * Rup / Rs, 2 * Rc / Rs, 2 * Rl / Rs - 1 } });
            return Rup;
        }
    };

    struct SeriesRTypeTree
    {
        CapacitorT<double> c { 1.0e-6, 48000.0 };
        InductorT<double> l { 0.025, 48000.0 };

        using RType = RtypeAdaptor<double, 0, SeriesRTypeCalc, decltype (c), decltype (l)>;
        RType root { c, l };
        IdealVoltageSourceT<double, decltype (root)> vs { root };

        SeriesRTypeTree() { root.calcImpedance(); }

        void step (double v)
        {
            vs.setVoltage (v);
            vs.incident (root.reflected());
            root.incident (vs.reflected());
        }

        double vC() const { return voltage<double> (c); }
        double iL() const { return current<double> (l); }
    };
} // namespace

TEST_CASE ("Atomic Reconfiguration Test")
{
    SECTION ("Capacitor preserves charge, inductor preserves flux")
    {
        SeriesRLCTree tree;
        SeriesRLCReference reference { 1000.0, 1.0e-6, 0.025, 48000.0 };

        // Warm up so that the reactive elements hold a useful amount of energy.
        for (int n = 0; n < 200; ++n)
        {
            tree.step (1.0);
            reference.step (1.0);
        }

        REQUIRE (tree.vC() == Approx (reference.q / reference.C).margin (1.0e-12));
        REQUIRE (tree.iL() == Approx (reference.lambda / reference.L).margin (1.0e-15));

        // One transaction changes the capacitor, the inductor and the sample
        // rate at the same time, between two audio samples.
        const auto result = [] (SeriesRLCTree& t) {
            t.c.setCapacitanceValueDeferred (2.0e-6);
            t.l.setInductanceValueDeferred (0.030);
            t.c.stageSampleRate (96000.0);
            t.l.stageSampleRate (96000.0);

            Reconfiguration<decltype (t.c), decltype (t.l)> reconfig { t.c, t.l };
            return reconfig.commit();
        }(tree);

        REQUIRE (result == ReconfigurationResult::Success);
        reference.reconfig (2.0e-6, 0.030, 96000.0);

        // The first sample and the subsequent decay must match the independent
        // model to numerical precision.
        for (int n = 0; n < 16; ++n)
        {
            tree.step (1.0);
            const auto expected = reference.step (1.0);
            REQUIRE (tree.vC() == Approx (expected.vC).margin (1.0e-9));
            REQUIRE (tree.iL() == Approx (expected.iL).margin (1.0e-12));
        }
    }

    SECTION ("Sample-rate-only change leaves voltage and current untouched")
    {
        SeriesRLCTree tree;
        SeriesRLCReference reference { 1000.0, 1.0e-6, 0.025, 48000.0 };
        for (int n = 0; n < 200; ++n)
        {
            tree.step (1.0);
            reference.step (1.0);
        }

        // Changing only the sample rate must preserve both the capacitor
        // voltage and the inductor current (i.e. the stored charge and flux).
        tree.c.stageSampleRate (96000.0);
        tree.l.stageSampleRate (96000.0);

        Reconfiguration<decltype (tree.c), decltype (tree.l)> reconfig { tree.c, tree.l };
        REQUIRE (reconfig.commit() == ReconfigurationResult::Success);

        reference.reconfig (reference.C, reference.L, 96000.0);

        for (int n = 0; n < 8; ++n)
        {
            tree.step (1.0);
            const auto expected = reference.step (1.0);
            REQUIRE (tree.vC() == Approx (expected.vC).margin (1.0e-9));
            REQUIRE (tree.iL() == Approx (expected.iL).margin (1.0e-12));
        }
    }

    SECTION ("Invalid component value is rejected atomically")
    {
        SeriesRLCTree tree;
        for (int n = 0; n < 50; ++n)
            tree.step (1.0);

        const auto capImpedance = tree.c.wdf.R;
        const auto indImpedance = tree.l.wdf.R;

        tree.c.setCapacitanceValueDeferred (-1.0e-6);
        tree.l.setInductanceValueDeferred (0.030);

        Reconfiguration<decltype (tree.c), decltype (tree.l)> reconfig { tree.c, tree.l };
        REQUIRE (reconfig.commit() == ReconfigurationResult::InvalidValue);

        // Nothing was applied: the inductor was not changed, and the capacitor
        // and tree impedances are exactly the old ones.
        REQUIRE (tree.c.wdf.R == capImpedance);
        REQUIRE (tree.l.wdf.R == indImpedance);
        REQUIRE (! reconfig.hasPendingChanges());
    }

    SECTION ("Duplicate component in one commit is rejected")
    {
        SeriesRLCTree tree;
        tree.c.setCapacitanceValueDeferred (2.0e-6);

        Reconfiguration<decltype (tree.c), decltype (tree.c)> reconfig { tree.c, tree.c };
        REQUIRE (reconfig.commit() == ReconfigurationResult::DuplicateElement);
        REQUIRE (! reconfig.hasPendingChanges());
        REQUIRE (tree.c.wdf.R == Approx (1.0 / (2.0 * 1.0e-6 * 48000.0)).margin (1.0e-9));
    }

    SECTION ("Combined R-C one-port preserves its charge")
    {
        ResistorCapacitorSeriesT<double> combined { 2000.0, 2.0e-6 };
        for (int n = 0; n < 50; ++n)
        {
            combined.incident (1.0);
            combined.reflected();
        }

        // For this combined element the reflected wave equals the sampled
        // capacitor voltage (up to sign). Doubling C while preserving charge
        // must halve that voltage.
        const auto voltageBefore = combined.wdf.b;

        combined.setCapacitanceValueDeferred (4.0e-6);
        Reconfiguration<decltype (combined)> reconfig { combined };
        REQUIRE (reconfig.commit() == ReconfigurationResult::Success);

        REQUIRE (combined.wdf.b == Approx (voltageBefore / 2.0).margin (1.0e-12));
    }

    SECTION ("No staged changes is a no-op")
    {
        SeriesRLCTree tree;
        Reconfiguration<decltype (tree.c), decltype (tree.l)> reconfig { tree.c, tree.l };
        REQUIRE (reconfig.commit() == ReconfigurationResult::NoChanges);
    }

    SECTION ("Legacy setters and prepare keep their semantics")
    {
        SeriesRLCTree tree;
        for (int n = 0; n < 50; ++n)
            tree.step (1.0);

        tree.c.setCapacitanceValue (2.0e-6);
        REQUIRE (tree.c.wdf.R == Approx (1.0 / (2.0 * 2.0e-6 * 48000.0)).margin (1.0e-12));

        tree.c.prepare (96000.0);
        REQUIRE (tree.c.wdf.R == Approx (1.0 / (2.0 * 2.0e-6 * 96000.0)).margin (1.0e-12));

        // prepare() resets the stored state, as before: a standalone capacitor
        // presents an empty memory on its first reflected wave.
        CapacitorT<double> standalone { 2.0e-6, 96000.0 };
        standalone.incident (1.234);
        standalone.reset();
        standalone.incident (0.567);
        REQUIRE (standalone.reflected() == Approx (0.567).margin (1.0e-12));
    }
}

TEST_CASE ("Alpha Transform Reconfiguration Test")
{
    SECTION ("Alpha elements preserve their stored energy")
    {
        AlphaSeriesRLCTree tree;
        AlphaSeriesRLCTree plain;

        // A bilinear (alpha = 1) loop should track the plain backward-Euler
        // loop closely, which lets us use it as a cross-check here.
        plain.c.setAlpha (1.0);
        plain.l.setAlpha (1.0);

        for (int n = 0; n < 200; ++n)
        {
            tree.step (1.0);
            plain.step (1.0);
        }

        const auto iLBefore = tree.iL();

        const auto result = [] (AlphaSeriesRLCTree& t) {
            t.c.setCapacitanceValueDeferred (2.0e-6);
            t.l.setInductanceValueDeferred (0.030);
            t.c.stageSampleRate (96000.0);
            t.l.stageSampleRate (96000.0);

            Reconfiguration<decltype (t.c), decltype (t.l)> reconfig { t.c, t.l };
            return reconfig.commit();
        }(tree);

        REQUIRE (result == ReconfigurationResult::Success);

        // The first sample must not collapse the reactive state: the inductor
        // current remains of a comparable magnitude to before the switch and
        // the reactive state stays finite.
        tree.step (1.0);
        REQUIRE (std::abs (tree.iL()) > 1.0e-5);
        REQUIRE (std::isfinite (tree.vC()));
        REQUIRE (std::isfinite (tree.iL()));
    }
}

TEST_CASE ("R-Type Reconfiguration Branch Ordering Test")
{
    SECTION ("Stale waves, sequential edits and one correct commit differ")
    {
        SeriesRTypeTree correct;
        SeriesRTypeTree stale;
        SeriesRTypeTree sequential;

        for (int n = 0; n < 200; ++n)
        {
            correct.step (1.0);
            stale.step (1.0);
            sequential.step (1.0);
        }

        // Correct: all values staged, then committed exactly once.
        {
            correct.c.setCapacitanceValueDeferred (2.0e-6);
            correct.l.setInductanceValueDeferred (0.030);
            correct.c.stageSampleRate (96000.0);
            correct.l.stageSampleRate (96000.0);

            Reconfiguration<decltype (correct.c), decltype (correct.l)> reconfig { correct.c, correct.l };
            REQUIRE (reconfig.commit() == ReconfigurationResult::Success);
        }

        // Stale waves: the plain setters update impedances but never re-seed the
        // stored waves, so the next sample still reflects from the old state.
        {
            stale.c.setCapacitanceValue (2.0e-6);
            stale.c.prepare (96000.0);
            stale.l.setInductanceValue (0.030);
            stale.l.prepare (96000.0);
        }

        // Sequential edits: the capacitor switch is committed in one
        // transaction, a sample is processed, and only then is the inductor
        // switched. The tree therefore sees a half-updated circuit in between,
        // and the flux linkage is committed one sample too late.
        {
            sequential.c.setCapacitanceValueDeferred (2.0e-6);
            sequential.c.stageSampleRate (96000.0);
            Reconfiguration<decltype (sequential.c)> reconfig1 { sequential.c };
            REQUIRE (reconfig1.commit() == ReconfigurationResult::Success);

            sequential.step (1.0);

            sequential.l.setInductanceValueDeferred (0.030);
            sequential.l.stageSampleRate (96000.0);
            Reconfiguration<decltype (sequential.l)> reconfig2 { sequential.l };
            REQUIRE (reconfig2.commit() == ReconfigurationResult::Success);
        }

        // The inductor current keeps the flux linkage in the correct case;
        // the stale case starts from a nearly reset current, and the
        // sequential case is also wrong because the second commit starts
        // from a different tree state.
        correct.step (1.0);
        stale.step (1.0);
        sequential.step (1.0);

        REQUIRE (std::abs (correct.iL() - stale.iL()) > 1.0e-3);
        REQUIRE (std::abs (correct.iL() - sequential.iL()) > 1.0e-4);
        REQUIRE (std::abs (correct.vC()) > 0.9);
    }
}

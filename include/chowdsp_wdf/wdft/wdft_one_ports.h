#ifndef CHOWDSP_WDF_WDFT_ONE_PORTS_H
#define CHOWDSP_WDF_WDFT_ONE_PORTS_H

#include "wdft_base.h"

namespace chowdsp
{
namespace wdft
{
    /** WDF Resistor Node */
    template <typename T>
    class ResistorT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Resistor with a given resistance.
         * @param value: resistance in Ohms
         */
        explicit ResistorT (T value) : R_value (value)
        {
            calcImpedance();
        }

        /** Sets the resistance value of the WDF resistor, in Ohms. */
        void setResistanceValue (T newR)
        {
            if (all (newR == R_value))
                return;

            R_value = newR;
            propagateImpedanceChange();
        }

        /** Stages a new resistance value to be applied atomically by a Reconfiguration commit. */
        bool setResistanceValueDeferred (T newR)
        {
            stagedR = newR;
            pendingR = true;
            return isPositive (newR);
        }

        bool hasPendingReconfiguration() const override { return pendingR; }
        bool validatePendingReconfiguration() const override { return (! pendingR || isPositive (stagedR)); }

        void captureReconfigurationState() override
        {
            savedR = R_value;
            savedWdf = wdf;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingR)
                R_value = stagedR;

            pendingR = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            R_value = savedR;
            wdf = savedWdf;
            pendingR = false;
        }

        void discardPendingReconfiguration() override { pendingR = false; }

        /** Computes the impedance of the WDF resistor, Z_R = R. */
        inline void calcImpedance() override
        {
            wdf.R = R_value;
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Accepts an incident wave into a WDF resistor. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
        }

        /** Propogates a reflected wave from a WDF resistor. */
        inline T reflected() noexcept
        {
            wdf.b = 0.0;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T R_value = (T) 1.0e-9;

        T stagedR = (T) 1.0e-9;
        bool pendingR = false;

        T savedR = (T) 1.0e-9;
        WDFMembers<T> savedWdf {};
    };

    /** WDF Capacitor Node */
    template <typename T>
    class CapacitorT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Capacitor.
         * @param value: Capacitance value in Farads
         * @param _fs: WDF sample rate
         */
        explicit CapacitorT (T value, T _fs = (T) 48000.0) : C_value (value),
                                                             fs (_fs)
        {
            calcImpedance();
        }

        /** Prepares the capacitor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            fs = sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the capacitor state */
        void reset()
        {
            z = (T) 0.0;
        }

        /** Sets the capacitance value of the WDF capacitor, in Farads. */
        void setCapacitanceValue (T newC)
        {
            if (all (newC == C_value))
                return;

            C_value = newC;
            propagateImpedanceChange();
        }

        /** Stages a new capacitance value to be applied atomically by a Reconfiguration commit. */
        bool setCapacitanceValueDeferred (T newC)
        {
            // The value is recorded even if it looks invalid, so that the
            // Reconfiguration commit can report InvalidValue explicitly and
            // leave the circuit untouched.
            stagedC = newC;
            pendingC = true;
            return isPositive (newC);
        }

        /** Stages a new sample rate to be applied atomically by a Reconfiguration commit. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingC || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingC || isPositive (stagedC)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedC = C_value;
            savedFs = fs;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingC)
                C_value = stagedC;
            if (pendingFs)
                fs = stagedFs;

            pendingC = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            C_value = savedC;
            fs = savedFs;
            wdf = savedWdf;
            z = savedZ;
            pendingC = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // For this library's convention: a = v + R*i and b = v - R*i,
            // where (v, i) are recovered from the last completed wave pair and
            // the *old* port impedance.
            //
            // The capacitor stores charge: q = C*v, so after switching C the
            // voltage becomes v' = q/C' = v*C/C'. The terminal current is not a
            // state of the capacitor, so it is carried across the boundary
            // unchanged. The new reflected wave is then b' = v' - R'*i.
            const T v = (T) 0.5 * (savedWdf.a + savedWdf.b);
            const T i = (savedWdf.a - savedWdf.b) * ((T) 0.5 * savedWdf.G);
            const T vNew = v * savedC / C_value;
            z = vNew + wdf.R * i;
            wdf.b = z;
        }

        void discardPendingReconfiguration() override
        {
            pendingC = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF capacitor,
         *             1
         * Z_C = --------------
         *        2 * f_s * C
         */
        inline void calcImpedance() override
        {
            wdf.R = (T) 1.0 / ((T) 2.0 * C_value * fs);
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Accepts an incident wave into a WDF capacitor. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.a;
        }

        /** Propogates a reflected wave from a WDF capacitor. */
        inline T reflected() noexcept
        {
            wdf.b = z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T C_value = (T) 1.0e-6;
        T z = (T) 0.0;

        T fs;

        T stagedC = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingC = false;
        bool pendingFs = false;

        T savedC = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };

    /** WDF Capacitor Node with alpha transform parameter */
    template <typename T>
    class CapacitorAlphaT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Capacitor.
         * @param value: Capacitance value in Farads
         * @param fs: WDF sample rate
         * @param alpha: alpha value to be used for the alpha transform,
         *             use 0 for Backwards Euler, use 1 for Bilinear Transform.
         */
        explicit CapacitorAlphaT (T value, T fs = (T) 48000.0, T alpha = (T) 1.0) : C_value (value),
                                                                                    fs (fs),
                                                                                    alpha (alpha),
                                                                                    b_coef (((T) 1.0 - alpha) / (T) 2.0),
                                                                                    a_coef (((T) 1.0 + alpha) / (T) 2.0)
        {
            calcImpedance();
        }

        /** Prepares the capacitor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            fs = sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the capacitor state */
        void reset()
        {
            z = (T) 0.0;
        }

        /** Sets a new alpha value to use for the alpha transform */
        void setAlpha (T newAlpha)
        {
            alpha = newAlpha;
            b_coef = ((T) 1.0 - alpha) / (T) 2.0;
            a_coef = ((T) 1.0 + alpha) / (T) 2.0;

            propagateImpedanceChange();
        }

        /** Sets the capacitance value of the WDF capacitor, in Farads. */
        void setCapacitanceValue (T newC)
        {
            if (all (newC == C_value))
                return;

            C_value = newC;
            propagateImpedanceChange();
        }

        /** Stages a new capacitance value to be applied atomically by a Reconfiguration commit. */
        bool setCapacitanceValueDeferred (T newC)
        {
            // The value is recorded even if it looks invalid, so that the
            // Reconfiguration commit can report InvalidValue explicitly and
            // leave the circuit untouched.
            stagedC = newC;
            pendingC = true;
            return isPositive (newC);
        }

        /** Stages a new sample rate to be applied atomically by a Reconfiguration commit. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingC || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingC || isPositive (stagedC)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedC = C_value;
            savedFs = fs;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingC)
                C_value = stagedC;
            if (pendingFs)
                fs = stagedFs;

            pendingC = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            C_value = savedC;
            fs = savedFs;
            wdf = savedWdf;
            z = savedZ;
            pendingC = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // For this library's convention: a = v + R*i and b = v - R*i.
            //
            // The capacitor stores charge: q = C*v, so after switching C the
            // voltage becomes v' = q/C' = v*C/C'. The terminal current is carried
            // across the boundary unchanged. The alpha transform computes
            // b_new = b_coef * b_prev + a_coef * z, where b_prev is the reflected
            // wave of the last completed sample, so solve for z.
            const T v = (T) 0.5 * (savedWdf.a + savedWdf.b);
            const T i = (savedWdf.a - savedWdf.b) * ((T) 0.5 * savedWdf.G);
            const T vNew = v * savedC / C_value;
            // The alpha transform reflects b_new = b_coef * b_prev + a_coef * z.
            // Solve for the memory value that makes the first sample after the
            // switch reflect the preserved state.
            const T bTarget = vNew - wdf.R * i;
            wdf.b = savedWdf.b;
            z = (bTarget - b_coef * savedWdf.b) / a_coef;
        }

        void discardPendingReconfiguration() override
        {
            pendingC = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF capacitor,
         *                 1
         * Z_C = ---------------------
         *       (1 + alpha) * f_s * C
         */
        inline void calcImpedance() override
        {
            wdf.R = (T) 1.0 / (((T) 1.0 + alpha) * C_value * fs);
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Accepts an incident wave into a WDF capacitor. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.a;
        }

        /** Propogates a reflected wave from a WDF capacitor. */
        inline T reflected() noexcept
        {
            wdf.b = b_coef * wdf.b + a_coef * z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T C_value = (T) 1.0e-6;
        T z = (T) 0.0;

        T fs;

        T alpha;
        T b_coef;
        T a_coef;

        T stagedC = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingC = false;
        bool pendingFs = false;

        T savedC = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };

    /** WDF Inductor Node */
    template <typename T>
    class InductorT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Inductor.
         * @param value: Inductance value in Farads
         * @param fs: WDF sample rate
         */
        explicit InductorT (T value, T fs = (T) 48000.0) : L_value (value),
                                                           fs (fs)
        {
            calcImpedance();
        }

        /** Prepares the inductor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            fs = sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the inductor state */
        void reset()
        {
            z = (T) 0.0;
        }

        /** Sets the inductance value of the WDF inductor, in Henries. */
        void setInductanceValue (T newL)
        {
            if (all (newL == L_value))
                return;

            L_value = newL;
            propagateImpedanceChange();
        }

        /** Stages a new inductance value to be applied atomically by a Reconfiguration commit. */
        bool setInductanceValueDeferred (T newL)
        {
            stagedL = newL;
            pendingL = true;
            return isPositive (newL);
        }

        /** Stages a new sample rate to be applied atomically by a Reconfiguration commit. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingL || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingL || isPositive (stagedL)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedL = L_value;
            savedFs = fs;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingL)
                L_value = stagedL;
            if (pendingFs)
                fs = stagedFs;

            pendingL = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            L_value = savedL;
            fs = savedFs;
            wdf = savedWdf;
            z = savedZ;
            pendingL = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // For this library's convention: a = v + R*i and b = v - R*i.
            //
            // The inductor stores flux linkage: lambda = L*i, so after switching L
            // the current becomes i' = lambda/L' = i*L/L'. The terminal voltage
            // is not a state of the inductor, so it is carried across the
            // boundary unchanged. The new reflected wave is b' = v - R'*i', and
            // the plain inductor reflects b = -z, hence z = -b'.
            const T v = (T) 0.5 * (savedWdf.a + savedWdf.b);
            const T i = (savedWdf.a - savedWdf.b) * ((T) 0.5 * savedWdf.G);
            const T iNew = i * savedL / L_value;
            z = v + wdf.R * iNew;
            wdf.b = -z;
        }

        void discardPendingReconfiguration() override
        {
            pendingL = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF inductor,
         * Z_L = 2 * f_s * L
         */
        inline void calcImpedance() override
        {
            wdf.R = (T) 2.0 * L_value * fs;
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Accepts an incident wave into a WDF inductor. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.a;
        }

        /** Propogates a reflected wave from a WDF inductor. */
        inline T reflected() noexcept
        {
            wdf.b = -z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T L_value = (T) 1.0e-6;
        T z = (T) 0.0;

        T fs;

        T stagedL = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingL = false;
        bool pendingFs = false;

        T savedL = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };

    /** WDF Inductor Node with alpha transform parameter */
    template <typename T>
    class InductorAlphaT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Inductor.
         * @param value: Inductance value in Farads
         * @param fs: WDF sample rate
         * @param alpha: alpha value to be used for the alpha transform,
         *               use 0 for Backwards Euler, use 1 for Bilinear Transform.
         */
        explicit InductorAlphaT (T value, T fs = (T) 48000.0, T alpha = (T) 1.0) : L_value (value),
                                                                                   fs (fs),
                                                                                   alpha (alpha),
                                                                                   b_coef (((T) 1.0 - alpha) / (T) 2.0),
                                                                                   a_coef (((T) 1.0 + alpha) / (T) 2.0)
        {
            calcImpedance();
        }

        /** Prepares the inductor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            fs = sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the inductor state */
        void reset()
        {
            z = (T) 0.0;
        }

        /** Sets a new alpha value to use for the alpha transform */
        void setAlpha (T newAlpha)
        {
            alpha = newAlpha;
            b_coef = ((T) 1.0 - alpha) / (T) 2.0;
            a_coef = ((T) 1.0 + alpha) / (T) 2.0;

            propagateImpedanceChange();
        }

        /** Sets the inductance value of the WDF inductor, in Henries. */
        void setInductanceValue (T newL)
        {
            if (all (newL == L_value))
                return;

            L_value = newL;
            propagateImpedanceChange();
        }

        /** Stages a new inductance value to be applied atomically by a Reconfiguration commit. */
        bool setInductanceValueDeferred (T newL)
        {
            stagedL = newL;
            pendingL = true;
            return isPositive (newL);
        }

        /** Stages a new sample rate to be applied atomically by a Reconfiguration commit. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingL || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingL || isPositive (stagedL)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedL = L_value;
            savedFs = fs;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingL)
                L_value = stagedL;
            if (pendingFs)
                fs = stagedFs;

            pendingL = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            L_value = savedL;
            fs = savedFs;
            wdf = savedWdf;
            z = savedZ;
            pendingL = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // For this library's convention: a = v + R*i and b = v - R*i.
            //
            // The inductor stores flux linkage: lambda = L*i, so after switching L
            // the current becomes i' = lambda/L' = i*L/L'. The terminal voltage is
            // carried across the boundary unchanged. The alpha transform computes
            // b_new = b_coef * b_prev - a_coef * z, so solve for z.
            const T v = (T) 0.5 * (savedWdf.a + savedWdf.b);
            const T i = (savedWdf.a - savedWdf.b) * ((T) 0.5 * savedWdf.G);
            const T iNew = i * savedL / L_value;
            // The alpha transform reflects b_new = b_coef * b_prev - a_coef * z.
            const T bTarget = v - wdf.R * iNew;
            wdf.b = savedWdf.b;
            z = (b_coef * savedWdf.b - bTarget) / a_coef;
        }

        void discardPendingReconfiguration() override
        {
            pendingL = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF inductor,
         * Z_L = (1 + alpha) * f_s * L
         */
        inline void calcImpedance() override
        {
            wdf.R = ((T) 1.0 + alpha) * L_value * fs;
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Accepts an incident wave into a WDF inductor. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.a;
        }

        /** Propogates a reflected wave from a WDF inductor. */
        inline T reflected() noexcept
        {
            wdf.b = b_coef * wdf.b - a_coef * z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T L_value = (T) 1.0e-6;
        T z = (T) 0.0;

        T fs;

        T alpha;
        T b_coef;
        T a_coef;

        T stagedL = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingL = false;
        bool pendingFs = false;

        T savedL = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };

    /** WDF Resistor and Capacitor in Series */
    template <typename T>
    class ResistorCapacitorSeriesT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Resistor/Capacitor Series.
         * @param cap_value: Resistance value in Ohms
         * @param res_value: Capacitance value in Farads
         * @param fs: WDF sample rate
         */
        explicit ResistorCapacitorSeriesT (T res_value, T cap_value, T fs = (T) 48000.0)
            : R_value (res_value),
              C_value (cap_value),
              tt ((T) 1 / fs)
        {
            calcImpedance();
        }

        /** Prepares the capacitor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            tt = (T) 1 / sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the capacitor state */
        void reset()
        {
            z = (T) 0.0;
            wdf.a = (T) 0;
            wdf.b = (T) 0;
        }

        /** Sets the resistance value of the WDF resistor, in Ohms. */
        void setResistanceValue (T newR)
        {
            if (all (newR == R_value))
                return;

            R_value = newR;
            propagateImpedanceChange();
        }

        /** Sets the capacitance value of the WDF capacitor, in Farads. */
        void setCapacitanceValue (T newC)
        {
            if (all (newC == C_value))
                return;

            C_value = newC;
            propagateImpedanceChange();
        }

        /** Stages a new resistance value for the combined resistor. */
        bool setResistanceValueDeferred (T newR)
        {
            stagedR = newR;
            pendingR = true;
            return isPositive (newR);
        }

        /** Stages a new capacitance value for the combined capacitor. */
        bool setCapacitanceValueDeferred (T newC)
        {
            // The value is recorded even if it looks invalid, so that the
            // Reconfiguration commit can report InvalidValue explicitly and
            // leave the circuit untouched.
            stagedC = newC;
            pendingC = true;
            return isPositive (newC);
        }

        /** Stages a new sample rate for the combined one-port. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingR || pendingC || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingR || isPositive (stagedR)) && (! pendingC || isPositive (stagedC)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedR = R_value;
            savedC = C_value;
            savedFs = tt;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingR)
                R_value = stagedR;
            if (pendingC)
                C_value = stagedC;
            if (pendingFs)
                tt = (T) 1 / stagedFs;

            pendingR = false;
            pendingC = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            R_value = savedR;
            C_value = savedC;
            tt = savedFs;
            wdf = savedWdf;
            z = savedZ;
            pendingR = false;
            pendingC = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // The combined series R-C one-port's internal memory z is the
            // reflected wave of the previous sample, b = -z, and b equals the
            // sampled capacitor voltage (up to sign). Preserving the charge
            // q = C*v therefore rescales that memory by C_old / C_new.
            z = z * savedC / C_value;
            wdf.b = -z;
        }

        void discardPendingReconfiguration() override
        {
            pendingR = false;
            pendingC = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF resistor/capacitor combination */
        inline void calcImpedance() override
        {
            wdf.R = tt / ((T) 2.0 * C_value) + R_value;
            wdf.G = (T) 1.0 / wdf.R;
            T_over_T_plus_2RC = tt / ((T) 2 * C_value * R_value + tt);
        }

        /** Accepts an incident wave into the WDF. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z -= T_over_T_plus_2RC * (wdf.a + z);
        }

        /** Propogates a reflected wave from the WDF. */
        inline T reflected() noexcept
        {
            wdf.b = -z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T R_value = (T) 1.0e3;
        T C_value = (T) 1.0e-6;

        T T_over_T_plus_2RC = (T) 0.0;

        T z = (T) 0.0;

        T tt;

        T stagedR = (T) 1.0e3;
        T stagedC = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingR = false;
        bool pendingC = false;
        bool pendingFs = false;

        T savedR = (T) 1.0e3;
        T savedC = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };

    /** WDF Resistor and Capacitor in parallel */
    template <typename T>
    class ResistorCapacitorParallelT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Resistor/Capacitor Parallel.
         * @param res_value: Resistance value in Ohms
         * @param cap_value: Capacitance value in Farads
         * @param fs: WDF sample rate
         */
        explicit ResistorCapacitorParallelT (T res_value, T cap_value, T fs = (T) 48000.0)
            : R_value (res_value),
              C_value (cap_value),
              tt ((T) 1 / fs)
        {
            calcImpedance();
        }

        /** Prepares the capacitor to operate at a new sample rate */
        void prepare (T sampleRate)
        {
            tt = (T) 1 / sampleRate;
            propagateImpedanceChange();

            reset();
        }

        /** Resets the capacitor state */
        void reset()
        {
            z = (T) 0.0;
            wdf.a = (T) 0;
            wdf.b = (T) 0;
        }

        /** Sets the resistance value of the WDF resistor, in Ohms. */
        void setResistanceValue (T newR)
        {
            if (all (newR == R_value))
                return;

            R_value = newR;
            propagateImpedanceChange();
        }

        /** Sets the capacitance value of the WDF capacitor, in Farads. */
        void setCapacitanceValue (T newC)
        {
            if (all (newC == C_value))
                return;

            C_value = newC;
            propagateImpedanceChange();
        }

        /** Stages a new resistance value for the combined resistor. */
        bool setResistanceValueDeferred (T newR)
        {
            stagedR = newR;
            pendingR = true;
            return isPositive (newR);
        }

        /** Stages a new capacitance value for the combined capacitor. */
        bool setCapacitanceValueDeferred (T newC)
        {
            // The value is recorded even if it looks invalid, so that the
            // Reconfiguration commit can report InvalidValue explicitly and
            // leave the circuit untouched.
            stagedC = newC;
            pendingC = true;
            return isPositive (newC);
        }

        /** Stages a new sample rate for the combined one-port. */
        bool stageSampleRate (double newFs) override
        {
            stagedFs = fromDouble<T> (newFs);
            pendingFs = true;
            return isPositive (newFs);
        }

        bool hasPendingReconfiguration() const override { return pendingR || pendingC || pendingFs; }
        bool validatePendingReconfiguration() const override
        {
            return (! pendingR || isPositive (stagedR)) && (! pendingC || isPositive (stagedC)) && (! pendingFs || isPositive (stagedFs));
        }

        void captureReconfigurationState() override
        {
            savedR = R_value;
            savedC = C_value;
            savedTt = tt;
            savedWdf = wdf;
            savedZ = z;
        }

        bool applyPendingReconfiguration() override
        {
            if (pendingR)
                R_value = stagedR;
            if (pendingC)
                C_value = stagedC;
            if (pendingFs)
                tt = (T) 1 / stagedFs;

            pendingR = false;
            pendingC = false;
            pendingFs = false;
            return true;
        }

        void restoreReconfigurationState() override
        {
            R_value = savedR;
            C_value = savedC;
            tt = savedTt;
            wdf = savedWdf;
            z = savedZ;
            pendingR = false;
            pendingC = false;
            pendingFs = false;
        }

        void reseedReconfigurationWaves() override
        {
            // The combined parallel R-C one-port's internal memory is the
            // capacitor voltage of the previous sample. Preserving the charge
            // q = C*v rescales it by C_old / C_new.
            z = z * savedC / C_value;
        }

        void discardPendingReconfiguration() override
        {
            pendingR = false;
            pendingC = false;
            pendingFs = false;
        }

        /** Computes the impedance of the WDF resistor/capacitor combination */
        inline void calcImpedance() override
        {
            const auto twoRC = (T) 2.0 * C_value * R_value;
            wdf.R = R_value * tt / (twoRC + tt);
            wdf.G = (T) 1.0 / wdf.R;
            twoRC_over_twoRC_plus_T = twoRC / (twoRC + tt);
        }

        /** Accepts an incident wave into the WDF. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.b + wdf.a - z;
        }

        /** Propogates a reflected wave from the WDF. */
        inline T reflected() noexcept
        {
            wdf.b = twoRC_over_twoRC_plus_T * z;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T R_value = (T) 1.0e3;
        T C_value = (T) 1.0e-6;

        T twoRC_over_twoRC_plus_T = (T) 0.0;

        T z = (T) 0.0;

        T tt;

        T stagedR = (T) 1.0e3;
        T stagedC = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingR = false;
        bool pendingC = false;
        bool pendingFs = false;

        T savedR = (T) 1.0e3;
        T savedC = (T) 1.0e-6;
        T savedTt = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ = (T) 0.0;
    };
} // namespace wdft
} // namespace chowdsp

#endif //CHOWDSP_WDF_WDFT_ONE_PORTS_H

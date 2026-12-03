#ifndef CHOWDSP_WDF_WDFT_SOURCES_H
#define CHOWDSP_WDF_WDFT_SOURCES_H

#include "wdft_base.h"

namespace chowdsp
{
namespace wdft
{
    /** WDF Ideal Voltage source (non-adaptable) */
    template <typename T, typename Next>
    class IdealVoltageSourceT final : public RootWDF
    {
    public:
        explicit IdealVoltageSourceT (Next& next)
        {
            next.connectToParent (this);
            calcImpedance();
        }

        void calcImpedance() override {}

        /** Sets the voltage of the voltage source, in Volts */
        void setVoltage (T newV) { Vs = newV; }

        /** Accepts an incident wave into a WDF ideal voltage source. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
        }

        /** Propogates a reflected wave from a WDF ideal voltage source. */
        inline T reflected() noexcept
        {
            wdf.b = -wdf.a + (T) 2.0 * Vs;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T Vs = (T) 0.0;
    };

    /** WDF Voltage source with series resistance */
    template <typename T>
    class ResistiveVoltageSourceT final : public BaseWDF
    {
    public:
        /** Creates a new resistive voltage source.
         * @param value: initial resistance value, in Ohms
         */
        explicit ResistiveVoltageSourceT (T value = NumericType<T> (1.0e-9)) : R_value (value)
        {
            calcImpedance();
        }

        /** Sets the resistance value of the series resistor, in Ohms. */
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

        /** Computes the impedance for a WDF resistive voltage souce
         * Z_Vr = Z_R
         */
        inline void calcImpedance() override
        {
            wdf.R = R_value;
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Sets the voltage of the voltage source, in Volts */
        void setVoltage (T newV) { Vs = newV; }

        /** Accepts an incident wave into a WDF resistive voltage source. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
        }

        /** Propogates a reflected wave from a WDF resistive voltage source. */
        inline T reflected() noexcept
        {
            wdf.b = Vs;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T Vs = (T) 0.0;
        T R_value = (T) 1.0e-9;

        T stagedR = (T) 1.0e-9;
        bool pendingR = false;

        T savedR = (T) 1.0e-9;
        WDFMembers<T> savedWdf {};
    };

    /** WDF Voltage source with series capacitance */
    template <typename T>
    class CapacitiveVoltageSourceT final : public BaseWDF
    {
    public:
        /** Creates a new resistive voltage source.
         * @param value: initial resistance value, in Ohms
         */
        explicit CapacitiveVoltageSourceT (T value = NumericType<T> (1.0e-6), T fs = (T) 48000)
            : C_value (value),
              fs (fs)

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

        void reset()
        {
            z = (T) 0;
            v_1 = (T) 0;
        }

        /** Sets the capacitance value of the series resistor, in Farads. */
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
            savedV1 = v_1;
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
            v_1 = savedV1;
            pendingC = false;
            pendingFs = false;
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

        /** Sets the voltage of the voltage source, in Volts */
        void setVoltage (T newV)
        {
            v_0 = newV;
        }

        /** Accepts an incident wave into a WDF resistive voltage source. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z = wdf.a;
        }

        /** Propogates a reflected wave from a WDF resistive voltage source. */
        inline T reflected() noexcept
        {
            wdf.b = z + v_0 - v_1;
            v_1 = v_0;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T C_value = (T) 1.0e-6;

        T z {};
        T v_0 {};
        T v_1 {};

        T fs;

        T stagedC = (T) 1.0e-6;
        T stagedFs = (T) 48000.0;
        bool pendingC = false;
        bool pendingFs = false;

        T savedC = (T) 1.0e-6;
        T savedFs = (T) 48000.0;
        WDFMembers<T> savedWdf {};
        T savedZ {};
        T savedV1 {};
    };

    /** WDF Current source (non-adaptable) */
    template <typename T, typename Next>
    class IdealCurrentSourceT final : public RootWDF
    {
    public:
        explicit IdealCurrentSourceT (Next& n) : next (n)
        {
            n.connectToParent (this);
            calcImpedance();
        }

        inline void calcImpedance() override
        {
            twoR = (T) 2.0 * next.wdf.R;
            twoR_Is = twoR * Is;
        }

        /** Sets the current of the current source, in Amps */
        void setCurrent (T newI)
        {
            Is = newI;
            twoR_Is = twoR * Is;
        }

        /** Accepts an incident wave into a WDF ideal current source. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
        }

        /** Propogates a reflected wave from a WDF ideal current source. */
        inline T reflected() noexcept
        {
            wdf.b = twoR_Is + wdf.a;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        const Next& next;

        T Is = (T) 0.0;
        T twoR;
        T twoR_Is;
    };

    /** WDF Current source with parallel resistance */
    template <typename T>
    class ResistiveCurrentSourceT final : public BaseWDF
    {
    public:
        /** Creates a new resistive current source.
         * @param value: initial resistance value, in Ohms
         */
        explicit ResistiveCurrentSourceT (T value = NumericType<T> (1.0e9)) : R_value (value)
        {
            calcImpedance();
        }

        /** Sets the resistance value of the parallel resistor, in Ohms. */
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

        /** Computes the impedance for a WDF resistive current souce
         * Z_Ir = Z_R
         */
        inline void calcImpedance() override
        {
            wdf.R = R_value;
            wdf.G = (T) 1.0 / wdf.R;
        }

        /** Sets the current of the current source, in Amps */
        void setCurrent (T newI) { Is = newI; }

        /** Accepts an incident wave into a WDF resistive current source. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
        }

        /** Propogates a reflected wave from a WDF resistive current source. */
        inline T reflected() noexcept
        {
            wdf.b = wdf.R * Is;
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T Is = (T) 0.0;
        T R_value = (T) 1.0e9;

        T stagedR = (T) 1.0e9;
        bool pendingR = false;

        T savedR = (T) 1.0e9;
        WDFMembers<T> savedWdf {};
    };

    /** WDF Resistor and Capacitor and Voltage source in Series */
    template <typename T>
    class ResistiveCapacitiveVoltageSourceT final : public BaseWDF
    {
    public:
        /** Creates a new WDF Resistor/Capacitor Series.
         * @param cap_value: Resistance value in Ohms
         * @param res_value: Capacitance value in Farads
         * @param fs: WDF sample rate
         */
        explicit ResistiveCapacitiveVoltageSourceT (T res_value, T cap_value, T fs = (T) 48000.0)
            : R_value (res_value),
              C_value (cap_value),
              tt ((T) 1 / fs)
        {
            calcImpedance();
            reset();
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
            z = 0.0f;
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

        /** Stages a new resistance value to be applied atomically by a Reconfiguration commit. */
        bool setResistanceValueDeferred (T newR)
        {
            stagedR = newR;
            pendingR = true;
            return isPositive (newR);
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

        void discardPendingReconfiguration() override
        {
            pendingR = false;
            pendingC = false;
            pendingFs = false;
        }

        /** Sets the voltage of the voltage source, in Volts */
        void setVoltage (T newV) { Vs = newV; }

        /** Computes the impedance of the WDF resistor/capacitor combination */
        inline void calcImpedance() override
        {
            wdf.R = tt / ((T) 2.0 * C_value) + R_value;
            wdf.G = (T) 1.0 / wdf.R;
            T_over_2RC = tt / ((T) 2 * C_value * R_value);
        }

        /** Accepts an incident wave into the WDF. */
        inline void incident (T x) noexcept
        {
            wdf.a = x;
            z -= T_over_2RC * (wdf.a - wdf.b);
        }

        /** Propogates a reflected wave from the WDF. */
        inline T reflected() noexcept
        {
            wdf.b = -(z + Vs);
            return wdf.b;
        }

        WDFMembers<T> wdf;

    private:
        T Vs = (T) 0.0;
        T R_value = (T) 1.0e3;
        T C_value = (T) 1.0e-6;

        T T_over_2RC = (T) 0.0;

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

#endif //CHOWDSP_WDF_WDFT_SOURCES_H

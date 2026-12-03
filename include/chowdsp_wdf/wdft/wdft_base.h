#ifndef CHOWDSP_WDF_WDFT_BASE_H
#define CHOWDSP_WDF_WDFT_BASE_H

#include <type_traits>

#include "../math/sample_type.h"

namespace chowdsp
{
namespace wdft
{
    /** Base WDF class for propagating impedance changes between elements */
    class BaseWDF
    {
    public:
        virtual ~BaseWDF() = default;

        void connectToParent (BaseWDF* p) { parent = p; }

        virtual void calcImpedance() = 0;

        inline virtual void propagateImpedanceChange()
        {
            if (dontPropagateImpedance)
                return; // the impedance propagation is being deferred until later...

            calcImpedance();

            if (parent != nullptr)
                parent->propagateImpedanceChange();
        }

        // -------------------------------------------------------------------------
        // Atomic re-configuration hooks.
        //
        // A re-configuration is performed between two audio samples. Component
        // values are first "staged" on the individual elements, then a single
        // transaction (see Reconfiguration below) captures the old state, applies
        // all the new values, re-computes the impedances (and any R-Type
        // scattering matrices) and finally re-seeds the wave memories so that
        // the stored energy (capacitor charge / inductor flux linkage) is
        // preserved.
        // -------------------------------------------------------------------------

        /** Returns true if this element has one or more staged value changes. */
        virtual bool hasPendingReconfiguration() const { return false; }

        /** Returns true if the staged values are valid (finite and in range). */
        virtual bool validatePendingReconfiguration() const { return true; }

        /** Captures the currently active parameters and wave memory for rollback. */
        virtual void captureReconfigurationState() {}

        /** Applies the staged parameters (without propagating impedances). */
        virtual bool applyPendingReconfiguration() { return true; }

        /** Restores the parameters and wave memory captured by captureReconfigurationState(). */
        virtual void restoreReconfigurationState() {}

        /** Re-writes the element's wave memory after the new impedances are known. */
        virtual void reseedReconfigurationWaves() {}

        /** Re-freshes any pre-computed wave memory (e.g. R-Type scattering vectors)
         *  after the elements have been re-seeded. The default implementation simply
         *  walks towards the root of the tree.
         */
        virtual void refreshReconfigurationWaves()
        {
            if (parent != nullptr)
                parent->refreshReconfigurationWaves();
        }

        /** Propagates the (already applied) impedance change into the WDF tree. */
        virtual void propagateImpedanceAfterReconfiguration() { propagateImpedanceChange(); }

        /** Discards any staged value changes without applying them. */
        virtual void discardPendingReconfiguration() {}

        /** Stages a new sample rate, if this element has one. Returns false on an invalid rate.
         *  The rate is passed as a double (so that dynamic and SIMD elements share one
         *  interface); elements with a sample-rate parameter override this with their
         *  own sample type.
         */
        virtual bool stageSampleRate (double) { return true; }

    protected:
        BaseWDF* parent = nullptr;

    private:
        bool dontPropagateImpedance = false;

        template <typename... Elements>
        friend class ScopedDeferImpedancePropagation;

        template <typename... Elements>
        friend class Reconfiguration;
    };

    /** Base class for propagating impedance changes into root WDF elements */
    class RootWDF : public BaseWDF
    {
    public:
        inline void propagateImpedanceChange() override { calcImpedance(); }

    private:
        // don't try to connect root nodes!
        void connectToParent (BaseWDF*) {}
    };

    /** Helper struct for common WDF member variables */
    template <typename T>
    struct WDFMembers
    {
        T R = (NumericType<T>) 1.0e-9; /* impedance */
        T G = (T) 1.0 / R; /* admittance */
        T a = (T) 0.0; /* incident wave */
        T b = (T) 0.0; /* reflected wave */
    };

    /** Probe the voltage across this circuit element. */
    template <typename T, typename WDFType>
    inline T voltage (const WDFType& wdf) noexcept
    {
        return (wdf.wdf.a + wdf.wdf.b) * (T) 0.5;
    }

    /**Probe the current through this circuit element. */
    template <typename T, typename WDFType>
    inline T current (const WDFType& wdf) noexcept
    {
        return (wdf.wdf.a - wdf.wdf.b) * ((T) 0.5 * wdf.wdf.G);
    }
} // namespace wdft
} // namespace chowdsp

#endif // CHOWDSP_WDF_WDFT_BASE_H

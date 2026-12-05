#ifndef CHOWDSP_WDF_WDFT_BASE_H
#define CHOWDSP_WDF_WDFT_BASE_H

#include <algorithm>
#include <cmath>
#include <vector>

#include "../math/sample_type.h"

namespace chowdsp
{
namespace wdft
{
    /** Component types that may be changed by an explicit reconfiguration. */
    enum class ReconfigureComponentType
    {
        Resistance,
        Capacitance,
        Inductance,
        SampleRate,
    };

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

        /**
         * Returns true if this element can be reconfigured with the given component type.
         * Reconfigurable elements (R/L/C one-ports, combined RC nodes, resistive sources)
         * override this. The default is false: staging an unsupported change fails the commit.
         */
        virtual bool supportsReconfigureComponent (ReconfigureComponentType) const { return false; }

        /**
         * Returns true if a change of the given type would leave this element
         * with a valid (finite, strictly positive where required) configuration.
         */
        virtual bool isValidReconfigurationValue (ReconfigureComponentType, double) const { return false; }

        /**
         * Stores a pending reconfiguration value without touching the circuit.
         * All validation happens before commitReconfigure() is called, so staging
         * never leaves the tree in a partially updated state.
         */
        virtual void stageReconfiguration (ReconfigureComponentType type, double value)
        {
            auto& pending = reconfigurePending[(size_t) type];
            pending.active = true;
            pending.value = value;
        }

        /** True if a change of this type has been staged since the last commit. */
        bool hasPendingReconfiguration (ReconfigureComponentType type) const
        {
            return reconfigurePending[(size_t) type].active;
        }

        /** Discards every staged change without touching the circuit. */
        void clearPendingReconfigurations()
        {
            for (auto& pending : reconfigurePending)
                pending.active = false;
        }

        /**
         * Applies the staged component/sample-rate change in this element.
         *
         * Implementations must preserve the physical storage state of the element:
         * capacitors keep their charge q = C*V, inductors keep their flux linkage
         * lambda = L*I. A sample-rate-only change therefore leaves V and I unchanged.
         * The wave memory is rewritten against the new port impedance, so that the
         * next processed sample consumes the new memory.
         */
        virtual void commitReconfiguration()
        {
            clearPendingReconfigurations();
        }

        /**
         * Recomputes this node's impedance (and scattering matrix) and walks
         * toward the root. Nodes reached more than once (R-type down-ports whose
         * ancestry merges in a shared adaptor) are recomputed a single time, and
         * always after every child of theirs.
         */
        inline virtual void reconfigureImpedanceChange (std::vector<BaseWDF*>& visited)
        {
            if (std::find (visited.begin(), visited.end(), this) != visited.end())
                return;

            visited.push_back (this);
            calcImpedance();

            if (parent != nullptr)
                parent->reconfigureImpedanceChange (visited);
        }

        /** Recomputes this node and every ancestor exactly once. */
        inline void rebuildImpedanceTree()
        {
            std::vector<BaseWDF*> visited;
            reconfigureImpedanceChange (visited);
        }

    protected:
        /** Storage for a single staged change of one ReconfigureComponentType. */
        struct PendingReconfiguration
        {
            bool active = false;
            double value = 0.0;
        };

        /** Indexed by ReconfigureComponentType. */
        PendingReconfiguration reconfigurePending[4] {};

        BaseWDF* parent = nullptr;

    private:
        bool dontPropagateImpedance = false;

        template <typename... Elements>
        friend class ScopedDeferImpedancePropagation;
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

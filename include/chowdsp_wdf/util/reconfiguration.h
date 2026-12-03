#ifndef CHOWDSP_WDF_RECONFIGURATION_H
#define CHOWDSP_WDF_RECONFIGURATION_H

#include <array>
#include <cstddef>
#include <initializer_list>

#include "../wdft/wdft_base.h"

namespace chowdsp
{
namespace wdft
{
    /** Result of an atomic WDF re-configuration commit. */
    enum class ReconfigurationResult
    {
        Success, ///< The new configuration was applied.
        NoChanges, ///< There were no staged changes to apply.
        InvalidValue, ///< A staged component value was invalid; the circuit was left untouched.
        DuplicateElement, ///< The same component was listed more than once; nothing was applied.
    };

    /**
     * An atomic re-configuration of one or more WDF elements, performed between
     * two audio samples.
     *
     * Component parameters are first staged on the individual elements
     * (using the "...ValueDeferred()" setters), and then handed to this
     * transaction which commits all of them at once:
     *
     * ```cpp
     * chowdsp::wdft::CapacitorT<double> cap { 1.0e-6 };
     * chowdsp::wdft::InductorT<double>  ind { 25.0e-3 };
     * // ... build the tree ...
     *
     * chowdsp::wdft::Reconfiguration<decltype (cap), decltype (ind)> reconfig { cap, ind };
     * cap.setCapacitanceValueDeferred (2.0e-6);
     * ind.setInductanceValueDeferred  (30.0e-3);
     * if (reconfig.commit() == chowdsp::wdft::ReconfigurationResult::Success)
     * {
     *     // the first sample of the next audio callback uses the new circuit
     * }
     * ```
     *
     * The commit captures the physical state of the reactive elements using
     * the parameters that are still active and the last completed incident /
     * reflected waves. Capacitors keep their charge (q = C * v) and inductors
     * keep their flux linkage (lambda = L * i). The whole impedance tree
     * (series/parallel adaptors and R-Type adaptors, including their scattering
     * matrices) is updated before any wave memory is re-seeded, so a partially
     * updated circuit can never be observed by the next sample.
     *
     * A failed commit (invalid value or duplicate component) rolls back to the
     * old configuration and clears the staged values.
     */
    template <typename... Elements>
    class Reconfiguration
    {
    public:
        explicit Reconfiguration (Elements&... elems)
        {
            assignPointers (0, elems...);
        }

        /** Stages the given sample rate on every element that owns one.
         *  Returns false if any element rejects the value (nothing is changed
         *  in that case).
         */
        bool stageSampleRate (double sampleRate)
        {
            bool ok = true;
            for (size_t i = 0; i < numElements; ++i)
                ok = elementPtrs[i]->stageSampleRate (sampleRate) && ok;

            return ok;
        }

        /** Applies all staged changes atomically. */
        ReconfigurationResult commit()
        {
            if (numElements == 0)
                return ReconfigurationResult::NoChanges;

            if (hasDuplicateElements())
            {
                discardAll();
                return ReconfigurationResult::DuplicateElement;
            }

            bool hasPending = false;
            for (size_t i = 0; i < numElements; ++i)
                hasPending = elementPtrs[i]->hasPendingReconfiguration() || hasPending;

            if (! hasPending)
                return ReconfigurationResult::NoChanges;

            // Validate everything before touching any live parameter.
            for (size_t i = 0; i < numElements; ++i)
            {
                if (! elementPtrs[i]->validatePendingReconfiguration())
                {
                    discardAll();
                    return ReconfigurationResult::InvalidValue;
                }
            }

            // Snapshot live parameters and wave memory for rollback.
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->captureReconfigurationState();

            // Apply the new component values. No impedance is recomputed yet.
            for (size_t i = 0; i < numElements; ++i)
            {
                if (! elementPtrs[i]->applyPendingReconfiguration())
                {
                    restoreAll();
                    discardAll();
                    return ReconfigurationResult::InvalidValue;
                }
            }

            // Recompute the whole tree with all the new values in place.
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->calcImpedance();

            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->propagateImpedanceAfterReconfiguration();

            // Only once the tree (and any R-Type scattering matrices) are
            // complete do we re-seed the stored wave memories. The next sample
            // will then consume the new state.
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->reseedReconfigurationWaves();

            // Let parents (e.g. R-Type adaptors) refresh any cached port waves.
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->refreshReconfigurationWaves();

            return ReconfigurationResult::Success;
        }

        /** Discards all staged changes, leaving the circuit untouched. */
        void abort()
        {
            discardAll();
        }

        /** Returns true if any listed element has a staged change. */
        bool hasPendingChanges() const
        {
            for (size_t i = 0; i < numElements; ++i)
                if (elementPtrs[i]->hasPendingReconfiguration())
                    return true;

            return false;
        }

    private:
        static constexpr size_t numElements = sizeof...(Elements);

        void assignPointers (size_t) {}

        template <typename Element, typename... Rest>
        void assignPointers (size_t index, Element& element, Rest&... rest)
        {
            elementPtrs[index] = static_cast<BaseWDF*> (&element);
            assignPointers (index + 1, rest...);
        }

        bool hasDuplicateElements() const
        {
            for (size_t i = 0; i < numElements; ++i)
                for (size_t j = i + 1; j < numElements; ++j)
                    if (elementPtrs[i] == elementPtrs[j])
                        return true;

            return false;
        }

        void discardAll()
        {
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->discardPendingReconfiguration();
        }

        void restoreAll()
        {
            for (size_t i = 0; i < numElements; ++i)
                elementPtrs[i]->restoreReconfigurationState();
        }

        std::array<BaseWDF*, numElements> elementPtrs {};
    };

    /** Convenience factory for creating a re-configuration transaction. */
    template <typename... Elements>
    Reconfiguration<Elements...> makeReconfiguration (Elements&... elements)
    {
        return Reconfiguration<Elements...> { elements... };
    }
} // namespace wdft
} // namespace chowdsp

#endif // CHOWDSP_WDF_RECONFIGURATION_H

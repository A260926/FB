#ifndef CHOWDSP_WDF_RECONFIGURE_H
#define CHOWDSP_WDF_RECONFIGURE_H

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../wdft/wdft_base.h"

namespace chowdsp
{
namespace wdft
{
    /** Outcome of a non-throwing reconfiguration attempt. */
    enum class ReconfigureResult
    {
        Success,
        InvalidValue, /**< a component/sample-rate value was non-finite or non-positive */
        UnsupportedComponent, /**< the element cannot be changed in the requested way */
        DuplicateChange, /**< the same element received the same component type twice */
    };

    /** One component/sample-rate change targeted at a single element. */
    struct ReconfigureChange
    {
        BaseWDF* element = nullptr;
        ReconfigureComponentType type = ReconfigureComponentType::Resistance;
        double value = 0.0;
    };

    /** Thrown by the throwing reconfiguration entry points on invalid input. */
    class ReconfigurationError : public std::runtime_error
    {
    public:
        explicit ReconfigurationError (const std::string& message) : std::runtime_error (message) {}
    };

    namespace reconfigure_detail
    {
        inline ReconfigureResult validateChanges (const std::vector<ReconfigureChange>& changes)
        {
            std::vector<std::pair<BaseWDF*, ReconfigureComponentType>> seen;
            seen.reserve (changes.size());

            for (const auto& change : changes)
            {
                if (change.element == nullptr)
                    return ReconfigureResult::UnsupportedComponent;

                const std::pair<BaseWDF*, ReconfigureComponentType> key { change.element, change.type };
                for (const auto& existing : seen)
                {
                    if (existing == key)
                        return ReconfigureResult::DuplicateChange;
                }
                seen.push_back (key);

                if (! change.element->supportsReconfigureComponent (change.type))
                    return ReconfigureResult::UnsupportedComponent;

                if (! change.element->isValidReconfigurationValue (change.type, change.value))
                    return ReconfigureResult::InvalidValue;
            }

            return ReconfigureResult::Success;
        }

        /**
         * Applies already-validated changes: stage everything, commit every distinct
         * element once, then walk the impedance tree (and R-type scattering matrices)
         * so each ancestor is recomputed a single time, bottom-up.
         */
        inline void applyChanges (const std::vector<ReconfigureChange>& changes)
        {
            for (const auto& change : changes)
                change.element->stageReconfiguration (change.type, change.value);

            std::vector<BaseWDF*> changedElements;
            changedElements.reserve (changes.size());
            for (const auto& change : changes)
            {
                bool already = false;
                for (const auto* element : changedElements)
                {
                    if (element == change.element)
                    {
                        already = true;
                        break;
                    }
                }
                if (! already)
                    changedElements.push_back (change.element);
            }

            // commit the element-level parameter/state changes
            for (auto* element : changedElements)
                element->commitReconfiguration();

            // rebuild the impedance tree and scattering matrices, each node once
            std::vector<BaseWDF*> visited;
            visited.reserve (changedElements.size() * 2 + 1);
            for (auto* element : changedElements)
                element->reconfigureImpedanceChange (visited);
        }
    } // namespace reconfigure_detail

    /**
     * Attempts an atomic reconfiguration. On any validation failure the circuit is
     * left completely untouched and the failure reason is returned; otherwise every
     * change is committed together and the tree is rebuilt once.
     */
    inline ReconfigureResult tryReconfigure (std::initializer_list<ReconfigureChange> changes)
    {
        std::vector<ReconfigureChange> changeList (changes);
        const auto result = reconfigure_detail::validateChanges (changeList);
        if (result != ReconfigureResult::Success)
            return result;

        reconfigure_detail::applyChanges (changeList);
        return ReconfigureResult::Success;
    }

    /**
     * Performs an atomic reconfiguration, throwing ReconfigurationError on invalid
     * input (bad value, unsupported component, or a duplicated element/type pair).
     * A failed call never mutates the circuit.
     */
    inline void reconfigure (std::initializer_list<ReconfigureChange> changes)
    {
        std::vector<ReconfigureChange> changeList (changes);
        switch (reconfigure_detail::validateChanges (changeList))
        {
            case ReconfigureResult::Success:
                reconfigure_detail::applyChanges (changeList);
                return;
            case ReconfigureResult::InvalidValue:
                throw ReconfigurationError ("chowdsp_wdf reconfigure: component value must be finite and positive");
            case ReconfigureResult::UnsupportedComponent:
                throw ReconfigurationError ("chowdsp_wdf reconfigure: element does not support the requested component change");
            case ReconfigureResult::DuplicateChange:
                throw ReconfigurationError ("chowdsp_wdf reconfigure: the same element was listed more than once for one component type");
        }
    }
} // namespace wdft

/**
 * Run-time (dynamic) WDF nodes derive from the same BaseWDF, so the atomic
 * reconfiguration operation is shared. These aliases expose it under wdf:: as
 * well so the dynamic and template APIs read symmetrically.
 */
namespace wdf
{
    using wdft::ReconfigureChange;
    using wdft::ReconfigureComponentType;
    using wdft::ReconfigureResult;
    using wdft::ReconfigurationError;

    inline ReconfigureResult tryReconfigure (std::initializer_list<ReconfigureChange> changes)
    {
        return wdft::tryReconfigure (changes);
    }

    inline void reconfigure (std::initializer_list<ReconfigureChange> changes)
    {
        wdft::reconfigure (changes);
    }
} // namespace wdf
} // namespace chowdsp

#endif //CHOWDSP_WDF_RECONFIGURE_H

#ifndef CHOWDSP_WDF_WDF_BASE_H
#define CHOWDSP_WDF_WDF_BASE_H

#include <string>
#include <utility>

#include "../wdft/wdft.h"

namespace chowdsp
{
namespace wdf
{
    /** Wave digital filter base class */
    template <typename T>
    class WDF : public wdft::BaseWDF
    {
    public:
        explicit WDF (std::string type) : type (std::move (type)) {}
        ~WDF() override = default;

        void connectToNode (WDF<T>* p) { wdfParent = p; }

        /** Sub-classes override this function to propagate
     * an impedance change to the upstream elements in
     * the WDF tree.
     */
        virtual inline void propagateImpedance()
        {
            calcImpedance();

            if (wdfParent != nullptr)
                wdfParent->propagateImpedance();
        }

        /** Sub-classes override this function to accept an incident wave. */
        virtual void incident (T x) noexcept = 0;

        /** Sub-classes override this function to propogate a reflected wave. */
        virtual T reflected() noexcept = 0;

        /**
         * Reconfiguration tree walk for the dynamic API: dynamic nodes are linked
         * through wdfParent rather than the templated BaseWDF parent pointer, so the
         * visited-set walk must follow wdfParent to reach each adaptor exactly once.
         * Dynamic R-type adaptors connect their ports with connectToParent() instead,
         * in which case the BaseWDF parent points at another dynamic WDF node.
         */
        inline void reconfigureImpedanceChange (std::vector<wdft::BaseWDF*>& visited) override
        {
            if (std::find (visited.begin(), visited.end(), this) != visited.end())
                return;

            visited.push_back (this);
            calcImpedance();

            WDF<T>* next = wdfParent;
            if (next == nullptr && this->parent != nullptr)
                next = static_cast<WDF<T>*> (this->parent); // dynamic R-type down-port

            if (next != nullptr)
                next->reconfigureImpedanceChange (visited);
        }

        /** Probe the voltage across this circuit element. */
        inline T voltage() const noexcept
        {
            return (wdf.a + wdf.b) / (T) 2.0;
        }

        /**Probe the current through this circuit element. */
        inline T current() const noexcept
        {
            return (wdf.a - wdf.b) / ((T) 2.0 * wdf.R);
        }

        // These classes need access to a,b
        template <typename>
        friend class YParameter;

        template <typename>
        friend class WDFParallel;

        template <typename>
        friend class WDFSeries;

        wdft::WDFMembers<T> wdf;

    private:
        const std::string type;

        WDF<T>* wdfParent = nullptr;
    };

    template <typename T, typename WDFType>
    class WDFWrapper : public WDF<T>
    {
    public:
        template <typename... Args>
        explicit WDFWrapper (const std::string& name, Args&&... args) : WDF<T> (name),
                                                                        internalWDF (std::forward<Args> (args)...)
        {
            calcImpedance();
        }

        /** Computes the impedance of the WDF resistor, Z_R = R. */
        inline void calcImpedance() override
        {
            internalWDF.calcImpedance();
            this->wdf.R = internalWDF.wdf.R;
            this->wdf.G = internalWDF.wdf.G;
        }

        /** Accepts an incident wave into a WDF resistor. */
        inline void incident (T x) noexcept override
        {
            this->wdf.a = x;
            internalWDF.incident (x);
        }

        /** Propogates a reflected wave from a WDF resistor. */
        inline T reflected() noexcept override
        {
            this->wdf.b = internalWDF.reflected();
            return this->wdf.b;
        }

        inline bool supportsReconfigureComponent (wdft::ReconfigureComponentType type) const override
        {
            return internalWDF.supportsReconfigureComponent (type);
        }

        inline bool isValidReconfigurationValue (wdft::ReconfigureComponentType type, double value) const override
        {
            return internalWDF.isValidReconfigurationValue (type, value);
        }

        /** Forwards the staged changes to the templated element and commits there. */
        inline void commitReconfiguration() override
        {
            for (size_t i = 0; i < 4; ++i)
            {
                if (this->reconfigurePending[i].active)
                    internalWDF.stageReconfiguration ((wdft::ReconfigureComponentType) i, this->reconfigurePending[i].value);
            }

            internalWDF.commitReconfiguration();

            // the templated element re-referenced its own wave memory; mirror it
            // so the dynamic node presents the same new impedance and state
            this->wdf.R = internalWDF.wdf.R;
            this->wdf.G = internalWDF.wdf.G;
            this->wdf.a = internalWDF.wdf.a;
            this->wdf.b = internalWDF.wdf.b;

            wdft::BaseWDF::commitReconfiguration();
        }

    protected:
        WDFType internalWDF;
    };

    template <typename T, typename WDFType>
    class WDFRootWrapper : public WDFWrapper<T, WDFType>
    {
    public:
        template <typename Next, typename... Args>
        WDFRootWrapper (const std::string& name, Next& next, Args&&... args) : WDFWrapper<T, WDFType> (name, std::forward<Args> (args)...)
        {
            next.connectToNode (this);
            calcImpedance();
        }

        inline void propagateImpedance() override
        {
            this->calcImpedance();
        }

        inline void calcImpedance() override
        {
            this->internalWDF.calcImpedance();
        }
    };
} // namespace wdf
} // namespace chowdsp

#endif //CHOWDSP_WDF_WDF_BASE_H

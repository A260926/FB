//=============================================================================
//
// Render/InterpolationTarget.h
//
// Source-origin analysis for the HLSL explicit attribute re-interpolation
// intrinsics (EvaluateAttributeAtSample / EvaluateAttributeCentroid /
// EvaluateAttributeSnapped).
//
// The analysis never modifies the AST. It traces the first argument of each
// interpolation intrinsic back to the original fragment shader interface
// variable (the generated "frag_<semantic>" global), tracking component
// projections through local copies, swizzles / struct members, pure helper
// in-parameters and passthrough returns, with flow-sensitive handling of
// branches and loops.
//
// For a helper that is reached from more than one input origin the planner
// creates one specialized GLSL instance per distinct parameter binding; the
// GLSL generator emits a clone for every instance and rewrites call sites to
// the matching clone name.
//
//=============================================================================

#ifndef INTERPOLATION_TARGET_H
#define INTERPOLATION_TARGET_H

#include "HLSLTree.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace M4
{

enum InterpIntrinsicKind
{
    InterpKind_AtSample = 0,
    InterpKind_Centroid = 1,
    InterpKind_Snapped  = 2,
};

bool IsInterpolationIntrinsicName(const char* name);
InterpIntrinsicKind GetInterpolationIntrinsicKind(const char* name);

/**
 * The fully resolved original fragment input that an interpolation intrinsic
 * must evaluate. The GLSL interpolateAt* call always takes globalName (the
 * complete interface variable) as its first argument; the component projection
 * is emitted after the call using comps[], in the original component order.
 */
struct InterpOrigin
{
    bool                valid = false;
    std::string         globalName;     // e.g. "frag_TEXCOORD0"
    std::string         semantic;       // e.g. "TEXCOORD0"
    int                 rootBaseType = HLSLBaseType_Float2;
    int                 flags = 0;      // HLSLTypeFlag_* of the interface declaration
    int                 comps[4] = { 0, 1, 2, 3 };
    int                 numComps = 0;
    bool                flat = false;   // HLSLTypeFlag_NoInterpolation
    const HLSLNode*     interfaceNode = NULL; // entry argument or struct field (diagnostics)
    std::string         reason;         // why valid == false
    const HLSLNode*     lostNode = NULL;      // where the source was lost
};

/** One specialized emission of a user function. */
struct InterpInstance
{
    const HLSLFunction*                          definition = NULL; // node with a body
    std::string                                  glslName;          // emitted GLSL function name
    bool                                         isEntry = false;

    // Intrinsic call node (inside this function body) -> resolved origin for
    // this specialization.
    std::map<const HLSLFunctionCall*, InterpOrigin> sites;

    // User function call node (inside this body) -> GLSL name of the callee
    // specialization selected at this call site.
    std::map<const HLSLFunctionCall*, std::string> callNames;
};

struct InterpPlanError
{
    std::string         message;        // includes lost-source location/reason when relevant
    const char*         file = "";
    int                 line = 0;
};

//---- Relative (parameter-symbolic) analysis structures --------------------

struct InterpRelComp
{
    int         param = -1;   // formal parameter index, -1 when unknown
    int         field = -1;   // struct field index inside a struct parameter (-1 for scalar/vector)
    int         comp = 0;     // component index within the selected vector root
    std::string reason;
    const HLSLNode* lostNode = NULL;
};

struct InterpRelValue
{
    InterpRelComp c[4];
    int           n = 0;
};

struct InterpVarState
{
    HLSLBaseType base = HLSLBaseType_Unknown;
    InterpRelValue value;
};

struct InterpRelBody
{
    bool computed = false;
    // interpolation intrinsic call -> source of its value argument (relative to this function)
    std::map<const HLSLFunctionCall*, InterpRelValue> intrinsicValue;
    // user call -> per-argument symbolic sources
    std::map<const HLSLFunctionCall*, std::vector<InterpRelValue> > callArgs;
    // user call -> resolved function definition
    std::map<const HLSLFunctionCall*, const HLSLFunction*> callCallee;
    // all return expressions (for pure passthrough summary)
    std::vector<InterpRelValue> returns;
    InterpRelValue returnValue;
    bool           returnKnown = false;
};

struct InterpBoundBinding
{
    bool        valid = false;
    std::string globalName;
    int         rootBaseType = HLSLBaseType_Float2;
    int         flags = 0;
    int         mapComp[4] = { 0, 1, 2, 3 }; // parameter component k -> global component
    int         numComps = 0;
    std::string reason;
    const HLSLNode* lostNode = NULL;
};

typedef std::map<std::pair<int, int>, InterpBoundBinding> InterpContext;

class InterpolationPlanner
{
public:

    InterpolationPlanner();
    ~InterpolationPlanner();

    /**
     * Runs the reachability / origin analysis for one GLSL generation.
     *
     * When enabled is false the planner only checks whether any interpolation
     * intrinsic is reachable from the entry (the generator then fails with a
     * source location because the feature is gated). When enabled is true the
     * full origin resolution and specialization plan is built.
     *
     * Returns false and fills error (with a source location) when a reachable
     * intrinsic cannot be uniquely traced.
     */
    bool Build(HLSLTree* tree, const HLSLFunction* entry, const char* inPrefix,
               bool fragmentTarget, bool enabled, const char* entryGlslName,
               InterpPlanError& error);

    const std::vector<InterpInstance>& Instances() const { return m_instances; }

    /** All specialization indices emitted for the given function definition. */
    const std::vector<size_t>* InstanceIndicesForDef(const HLSLFunction* definition) const;

    const InterpOrigin* FindSiteOrigin(const InterpInstance& instance,
                                       const HLSLFunctionCall* call) const;
    const std::string* FindCallName(const InterpInstance& instance,
                                    const HLSLFunctionCall* call) const;

private:

    HLSLTree*   m_tree;
    const char* m_inPrefix;
    bool        m_fragment;

    std::vector<InterpInstance>             m_instances;
    std::map<const HLSLFunction*, std::vector<size_t> > m_byDef;
    std::set<std::string>                   m_usedNames;
    int                                     m_nameCounter;

    std::map<const HLSLFunction*, InterpRelBody*> m_relBodies;
    std::set<const HLSLFunction*>          m_bodyStack;
    std::set<const HLSLFunction*>          m_instStack;
    std::set<const HLSLFunction*>          m_userDefs;

    const HLSLFunction* ResolveDef(const HLSLFunction* function) const;
    bool IsUserFunctionCall(const HLSLFunctionCall* call) const;
    InterpRelBody& GetRelBody(const HLSLFunction* definition);

    std::string NewCloneName(const HLSLFunction* definition);

    bool BuildEntryContext(const HLSLFunction* entryDef, InterpContext& context,
                           InterpPlanError& error);
    bool ScanDisabled(const HLSLFunction* entryDef, InterpPlanError& error);

    size_t Instantiate(const HLSLFunction* definition, const InterpContext& context,
                       bool isEntry, const std::string& forcedName,
                       const HLSLNode* callSite, InterpPlanError& error);

    bool ComposeOrigin(const InterpRelValue& value, const InterpContext& context,
                       const HLSLFunctionCall* site, InterpOrigin& origin,
                       InterpPlanError& error) const;
    InterpBoundBinding BindArgument(const InterpRelValue& argument, const InterpContext& context,
                                     const HLSLType& parameterType) const;

    // Flow-sensitive relative analysis.
    class FlowWalker;
    friend class FlowWalker;
};

} // namespace M4

#endif // INTERPOLATION_TARGET_H

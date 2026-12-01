//=============================================================================
//
// Render/InterpolationTarget.cpp
//
// Flow-sensitive origin analysis and specialization planning for the HLSL
// attribute re-interpolation intrinsics. See InterpolationTarget.h.
//
//=============================================================================

#include "InterpolationTarget.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

namespace M4
{

bool IsInterpolationIntrinsicName(const char* name)
{
    return String_Equal(name, "EvaluateAttributeAtSample") ||
           String_Equal(name, "EvaluateAttributeCentroid") ||
           String_Equal(name, "EvaluateAttributeSnapped");
}

InterpIntrinsicKind GetInterpolationIntrinsicKind(const char* name)
{
    if (String_Equal(name, "EvaluateAttributeCentroid")) return InterpKind_Centroid;
    if (String_Equal(name, "EvaluateAttributeSnapped"))  return InterpKind_Snapped;
    return InterpKind_AtSample;
}

static int GetComponentCount(HLSLBaseType type)
{
    switch (type)
    {
    case HLSLBaseType_Float:
    case HLSLBaseType_Half:
    case HLSLBaseType_Bool:
    case HLSLBaseType_Int:
    case HLSLBaseType_Uint:
        return 1;
    case HLSLBaseType_Float2:
    case HLSLBaseType_Half2:
    case HLSLBaseType_Bool2:
    case HLSLBaseType_Int2:
    case HLSLBaseType_Uint2:
        return 2;
    case HLSLBaseType_Float3:
    case HLSLBaseType_Half3:
    case HLSLBaseType_Bool3:
    case HLSLBaseType_Int3:
    case HLSLBaseType_Uint3:
        return 3;
    case HLSLBaseType_Float4:
    case HLSLBaseType_Half4:
    case HLSLBaseType_Bool4:
    case HLSLBaseType_Int4:
    case HLSLBaseType_Uint4:
        return 4;
    default:
        return 0;
    }
}

static bool IsFloatFamily(HLSLBaseType type)
{
    return type == HLSLBaseType_Float || type == HLSLBaseType_Float2 ||
           type == HLSLBaseType_Float3 || type == HLSLBaseType_Float4 ||
           type == HLSLBaseType_Half  || type == HLSLBaseType_Half2  ||
           type == HLSLBaseType_Half3 || type == HLSLBaseType_Half4;
}

static int SwizzleComponentIndex(char c)
{
    switch (c)
    {
    case 'x': case 'r': return 0;
    case 'y': case 'g': return 1;
    case 'z': case 'b': return 2;
    case 'w': case 'a': return 3;
    default: return -1;
    }
}

static std::string NodeLocation(const HLSLNode* node)
{
    if (node == NULL) return "<unknown location>";
    char buffer[256];
    String_Printf(buffer, sizeof(buffer), "%s(%d)", node->fileName ? node->fileName : "<unknown>", node->line);
    return std::string(buffer);
}

static InterpRelComp MakeUnknownComp(const char* reason, const HLSLNode* lostNode)
{
    InterpRelComp c;
    c.param    = -1;
    c.field    = -1;
    c.comp     = 0;
    c.reason   = reason ? reason : "source cannot be tracked";
    c.lostNode = lostNode;
    return c;
}

static InterpRelValue MakeUnknownValue(const HLSLType& type, const char* reason,
                                      const HLSLNode* node)
{
    InterpRelValue rv;
    int n = GetComponentCount(type.baseType);
    if (n <= 0) n = 1;
    rv.n = n;
    for (int i = 0; i < n; ++i) rv.c[i] = MakeUnknownComp(reason, node);
    return rv;
}

static bool SameRelComp(const InterpRelComp& a, const InterpRelComp& b)
{
    return a.param == b.param && a.field == b.field && a.comp == b.comp &&
           a.reason.empty() && b.reason.empty();
}

static InterpRelComp MergeRelComp(const InterpRelComp& a, const InterpRelComp& b,
                                  const HLSLNode* mergeNode)
{
    if (a.reason.empty() && b.reason.empty() && SameRelComp(a, b))
        return a;
    InterpRelComp m;
    m.param = -1;
    m.reason = "control-flow merge may combine values from different fragment inputs";
    m.lostNode = a.lostNode ? a.lostNode : (b.lostNode ? b.lostNode : mergeNode);
    return m;
}

//=========================================================================
// Flow-sensitive relative analysis of one function body.
//=========================================================================

class InterpolationPlanner::FlowWalker
{
public:

    struct Env
    {
        std::vector< std::map<std::string, InterpVarState> > scopes;
        Env() { scopes.push_back(std::map<std::string, InterpVarState>()); }
        void pushScope() { scopes.push_back(std::map<std::string, InterpVarState>()); }
        void popScope() { scopes.pop_back(); }
        InterpVarState* find(const std::string& name)
        {
            for (std::vector< std::map<std::string, InterpVarState> >::reverse_iterator it = scopes.rbegin();
                 it != scopes.rend(); ++it)
            {
                std::map<std::string, InterpVarState>::iterator f = it->find(name);
                if (f != it->end()) return &f->second;
            }
            return NULL;
        }
        void declare(const std::string& name, const InterpVarState& state)
        {
            scopes.back()[name] = state;
        }
    };

    FlowWalker(InterpolationPlanner& planner, const HLSLFunction* function, InterpRelBody& body)
        : P(planner), F(function), RB(body) {}

    void Run()
    {
        Env env;
        int index = 0;
        for (const HLSLArgument* arg = F->argument; arg != NULL; arg = arg->nextArgument, ++index)
        {
            InterpVarState state;
            state.base = arg->type.baseType;
            state.value = ParamRelValue(index, arg->type);
            env.declare(arg->name ? arg->name : "", state);
        }
        WalkStatements(F->statement, env);
        BuildReturnSummary();
    }

private:

    InterpolationPlanner&   P;
    const HLSLFunction*     F;
    InterpRelBody&          RB;

    InterpRelValue ParamRelValue(int paramIndex, const HLSLType& type)
    {
        InterpRelValue rv;
        int n = GetComponentCount(type.baseType);
        if (n <= 0) { rv.n = 0; return rv; } // struct parameter: reached through members
        rv.n = n;
        for (int k = 0; k < n; ++k)
        {
            rv.c[k].param = paramIndex;
            rv.c[k].field = -1;
            rv.c[k].comp  = k;
        }
        return rv;
    }

    InterpRelValue FieldRelValue(int paramIndex, int fieldIndex, const HLSLType& type)
    {
        InterpRelValue rv;
        int n = GetComponentCount(type.baseType);
        if (n <= 0) { rv.n = 0; return rv; }
        rv.n = n;
        for (int k = 0; k < n; ++k)
        {
            rv.c[k].param = paramIndex;
            rv.c[k].field = fieldIndex;
            rv.c[k].comp  = k;
        }
        return rv;
    }

    int FindParameterIndex(const char* name) const
    {
        int index = 0;
        for (const HLSLArgument* arg = F->argument; arg != NULL; arg = arg->nextArgument, ++index)
        {
            if (arg->name && String_Equal(arg->name, name)) return index;
        }
        return -1;
    }

    const HLSLArgument* GetParameter(int index) const
    {
        int i = 0;
        for (const HLSLArgument* arg = F->argument; arg != NULL; arg = arg->nextArgument, ++i)
            if (i == index) return arg;
        return NULL;
    }

    InterpRelValue ApplySwizzle(const InterpRelValue& base, const char* field, const HLSLNode* node)
    {
        InterpRelValue out;
        size_t len = strlen(field);
        if (len > 4) len = 4;
        out.n = (int)len;
        for (size_t k = 0; k < len; ++k)
        {
            int idx = SwizzleComponentIndex(field[k]);
            if (base.n == 1)
            {
                // Swizzling a scalar repeats its single component (e.g. x.xx).
                out.c[k] = base.c[0];
            }
            else if (idx >= 0 && idx < base.n)
            {
                out.c[k] = base.c[idx];
            }
            else
            {
                out.c[k] = MakeUnknownComp("invalid swizzle component", node);
            }
        }
        return out;
    }

    void WalkStatements(HLSLStatement* statement, Env& env)
    {
        while (statement != NULL)
        {
            if (statement->hidden)
            {
                statement = statement->nextStatement;
                continue;
            }

            switch (statement->nodeType)
            {
            case HLSLNodeType_Declaration:
                WalkDeclaration(static_cast<HLSLDeclaration*>(statement), env);
                break;

            case HLSLNodeType_BlockStatement:
                {
                    HLSLBlockStatement* block = static_cast<HLSLBlockStatement*>(statement);
                    env.pushScope();
                    WalkStatements(block->statement, env);
                    env.popScope();
                }
                break;

            case HLSLNodeType_ExpressionStatement:
                {
                    HLSLExpressionStatement* exprStmt = static_cast<HLSLExpressionStatement*>(statement);
                    Resolve(exprStmt->expression, env);
                    ApplyExpressionSideEffects(exprStmt->expression, env);
                }
                break;

            case HLSLNodeType_ReturnStatement:
                {
                    HLSLReturnStatement* ret = static_cast<HLSLReturnStatement*>(statement);
                    if (ret->expression != NULL) RB.returns.push_back(Resolve(ret->expression, env));
                }
                break;

            case HLSLNodeType_IfStatement:
                WalkIf(static_cast<HLSLIfStatement*>(statement), env);
                break;

            case HLSLNodeType_ForStatement:
                WalkFor(static_cast<HLSLForStatement*>(statement), env);
                break;

            case HLSLNodeType_DiscardStatement:
            case HLSLNodeType_BreakStatement:
            case HLSLNodeType_ContinueStatement:
                break;

            case HLSLNodeType_Function:
                // Nested function definitions do not occur inside a body.
                break;

            default:
                // Unknown statement kinds carry no tracked source.
                break;
            }

            statement = statement->nextStatement;
        }
    }

    void WalkDeclaration(HLSLDeclaration* declaration, Env& env)
    {
        for (HLSLDeclaration* d = declaration; d != NULL; d = d->nextDeclaration)
        {
            InterpVarState state;
            state.base = d->type.baseType;
            if (d->assignment != NULL)
            {
                state.value = Resolve(d->assignment, env);
            }
            else
            {
                state.value.n = 0;
            }
            env.declare(d->name ? d->name : "", state);
        }
    }

    void WalkIf(HLSLIfStatement* ifStatement, Env& env)
    {
        if (ifStatement->condition != NULL) Resolve(ifStatement->condition, env);

        Env thenEnv = env;
        WalkStatements(ifStatement->statement, thenEnv);

        Env elseEnv = env;
        if (ifStatement->elseStatement != NULL)
        {
            WalkStatements(ifStatement->elseStatement, elseEnv);
        }

        MergeEnvs(env, thenEnv, elseEnv, ifStatement);
    }

    void WalkFor(HLSLForStatement* forStatement, Env& env)
    {
        Env loopEnv = env;
        loopEnv.pushScope();

        if (forStatement->initialization != NULL)
            WalkDeclaration(forStatement->initialization, loopEnv);
        if (forStatement->condition != NULL)
            Resolve(forStatement->condition, loopEnv);

        // Iterate the body with the loop state until the merge of the header
        // state and the back-edge state stops changing. This accounts for
        // variables modified inside the loop and for back edges.
        Env stable = loopEnv;
        for (int iteration = 0; iteration < 12; ++iteration)
        {
            Env bodyEnv = stable;
            WalkStatements(forStatement->statement, bodyEnv);
            if (forStatement->increment != NULL)
            {
                Resolve(forStatement->increment, bodyEnv);
                ApplyExpressionSideEffects(forStatement->increment, bodyEnv);
            }

            Env merged = stable;
            MergeEnvs(merged, stable, bodyEnv, forStatement);
            if (EnvsEqual(merged, stable))
            {
                stable = merged;
                break;
            }
            stable = merged;
        }

        // Final recording pass with the settled loop state so intrinsic sites
        // inside the body see the merged/back-edge source.
        Env finalBody = stable;
        WalkStatements(forStatement->statement, finalBody);

        // Carry conservative merge results back into the enclosing scopes
        // (the pushed loop scope itself is loop-local and discarded).
        MergeScopeStacks(env, stable, (int)env.scopes.size(), forStatement);
    }

    void ApplyExpressionSideEffects(HLSLExpression* expression, Env& env)
    {
        if (expression == NULL) return;
        if (expression->nodeType == HLSLNodeType_BinaryExpression)
        {
            HLSLBinaryExpression* binary = static_cast<HLSLBinaryExpression*>(expression);
            if (IsAssignOp(binary->binaryOp))
                ApplyStore(binary->expression1, binary->expression2, binary->binaryOp, env, binary);
        }
        else if (expression->nodeType == HLSLNodeType_UnaryExpression)
        {
            HLSLUnaryExpression* unary = static_cast<HLSLUnaryExpression*>(expression);
            switch (unary->unaryOp)
            {
            case HLSLUnaryOp_PreIncrement:
            case HLSLUnaryOp_PreDecrement:
            case HLSLUnaryOp_PostIncrement:
            case HLSLUnaryOp_PostDecrement:
                InvalidateLValue(unary->expression, env, unary);
                break;
            default:
                break;
            }
        }
    }

    void ApplyStore(HLSLExpression* lvalue, HLSLExpression* rhs, HLSLBinaryOp op,
                    Env& env, const HLSLNode* lostNode)
    {
        if (lvalue->nodeType == HLSLNodeType_IdentifierExpression)
        {
            HLSLIdentifierExpression* id = static_cast<HLSLIdentifierExpression*>(lvalue);
            InterpVarState* state = env.find(id->name ? id->name : "");
            if (state == NULL) return; // global variable / uniform
            if (op == HLSLBinaryOp_Assign)
            {
                InterpRelValue rhsValue = Resolve(rhs, env);
                if (rhsValue.n > 0)
                    state->value = rhsValue;
                else
                    state->value = MakeUnknownValue(lvalue->expressionType,
                                                    "assigned value is not a reinterpolatable source", lostNode);
                state->base = lvalue->expressionType.baseType;
            }
            else
            {
                InvalidateValue(state->value, "compound assignment modifies the source", lostNode);
            }
            return;
        }

        if (lvalue->nodeType == HLSLNodeType_MemberAccess)
        {
            HLSLMemberAccess* member = static_cast<HLSLMemberAccess*>(lvalue);
            if (member->object->nodeType == HLSLNodeType_IdentifierExpression)
            {
                HLSLIdentifierExpression* objectId = static_cast<HLSLIdentifierExpression*>(member->object);
                InterpVarState* state = env.find(objectId->name ? objectId->name : "");
                if (state != NULL)
                {
                    if (member->swizzle && member->field != NULL)
                    {
                        for (size_t k = 0; member->field[k] != 0; ++k)
                        {
                            int index = SwizzleComponentIndex(member->field[k]);
                            if (index >= 0 && index < state->value.n)
                                state->value.c[index] = MakeUnknownComp(
                                    "component was overwritten by an assignment", lostNode);
                        }
                    }
                    else
                    {
                        InvalidateValue(state->value, "structure member was written", lostNode);
                    }
                }
            }
            else
            {
                InvalidateLValue(member->object, env, lostNode);
            }
            return;
        }

        if (lvalue->nodeType == HLSLNodeType_ArrayAccess)
        {
            InvalidateLValue(static_cast<HLSLArrayAccess*>(lvalue)->array, env, lostNode);
        }
    }

    void InvalidateLValue(HLSLExpression* lvalue, Env& env, const HLSLNode* lostNode)
    {
        if (lvalue == NULL) return;
        if (lvalue->nodeType == HLSLNodeType_IdentifierExpression)
        {
            HLSLIdentifierExpression* id = static_cast<HLSLIdentifierExpression*>(lvalue);
            InterpVarState* state = env.find(id->name ? id->name : "");
            if (state != NULL)
                InvalidateValue(state->value, "variable was modified", lostNode);
        }
        else if (lvalue->nodeType == HLSLNodeType_MemberAccess)
        {
            ApplyStore(lvalue, NULL, HLSLBinaryOp_Assign, env, lostNode);
        }
    }

    static void InvalidateValue(InterpRelValue& value, const char* reason, const HLSLNode* lostNode)
    {
        for (int i = 0; i < value.n; ++i)
            value.c[i] = MakeUnknownComp(reason, lostNode);
    }

    //---------------------------------------------------------------------
    // Expression source resolution.
    //---------------------------------------------------------------------

    InterpRelValue Resolve(HLSLExpression* expression, Env& env)
    {
        if (expression == NULL) return InterpRelValue();

        switch (expression->nodeType)
        {
        case HLSLNodeType_CastingExpression:
            return Resolve(static_cast<HLSLCastingExpression*>(expression)->expression, env);

        case HLSLNodeType_LiteralExpression:
            return MakeUnknownValue(expression->expressionType, "literal constant", expression);

        case HLSLNodeType_IdentifierExpression:
            return ResolveIdentifier(static_cast<HLSLIdentifierExpression*>(expression), env);

        case HLSLNodeType_MemberAccess:
            return ResolveMember(static_cast<HLSLMemberAccess*>(expression), env);

        case HLSLNodeType_ArrayAccess:
            return ResolveArray(static_cast<HLSLArrayAccess*>(expression), env);

        case HLSLNodeType_ConstructorExpression:
            {
                HLSLConstructorExpression* ctor = static_cast<HLSLConstructorExpression*>(expression);
                for (HLSLExpression* arg = ctor->argument; arg != NULL; arg = arg->nextExpression)
                    Resolve(arg, env); // keep nested calls registered
                return MakeUnknownValue(expression->expressionType,
                                        "constructor-generated value is not an input origin", expression);
            }

        case HLSLNodeType_UnaryExpression:
            {
                HLSLUnaryExpression* unary = static_cast<HLSLUnaryExpression*>(expression);
                Resolve(unary->expression, env);
                return MakeUnknownValue(expression->expressionType,
                                        "unary/arithmetic result is not an input origin", expression);
            }

        case HLSLNodeType_BinaryExpression:
            {
                HLSLBinaryExpression* binary = static_cast<HLSLBinaryExpression*>(expression);
                Resolve(binary->expression1, env);
                Resolve(binary->expression2, env);
                return MakeUnknownValue(expression->expressionType,
                                         "arithmetic result is not an input origin", expression);
            }

        case HLSLNodeType_ConditionalExpression:
            {
                HLSLConditionalExpression* cond = static_cast<HLSLConditionalExpression*>(expression);
                Resolve(cond->condition, env);
                Resolve(cond->trueExpression, env);
                Resolve(cond->falseExpression, env);
                return MakeUnknownValue(expression->expressionType,
                                         "ternary/control-flow merge is not a unique input origin", expression);
            }

        case HLSLNodeType_FunctionCall:
            return ResolveCall(static_cast<HLSLFunctionCall*>(expression), env);

        default:
            return MakeUnknownValue(expression->expressionType, "unsupported expression", expression);
        }
    }

    InterpRelValue ResolveIdentifier(HLSLIdentifierExpression* id, Env& env)
    {
        std::string name = id->name ? id->name : "";
        InterpVarState* state = env.find(name);
        if (state != NULL)
            return state->value;

        // Global variable / uniform (entry inputs are function parameters).
        return MakeUnknownValue(id->expressionType,
                                id->global ? "global variable or uniform is not a reinterpolatable input"
                                           : "unresolved identifier",
                                id);
    }

    InterpRelValue ResolveMember(HLSLMemberAccess* member, Env& env)
    {
        // Struct field of a function parameter (the one-level input struct).
        if (member->object->nodeType == HLSLNodeType_IdentifierExpression)
        {
            HLSLIdentifierExpression* objectId = static_cast<HLSLIdentifierExpression*>(member->object);
            int paramIndex = FindParameterIndex(objectId->name ? objectId->name : "");
            if (paramIndex >= 0)
            {
                const HLSLArgument* parameter = GetParameter(paramIndex);
                if (parameter != NULL && parameter->type.baseType == HLSLBaseType_UserDefined)
                {
                    HLSLStruct* structure = P.m_tree->FindGlobalStruct(parameter->type.typeName);
                    if (structure != NULL)
                    {
                        int fieldIndex = 0;
                        for (HLSLStructField* field = structure->field; field != NULL;
                             field = field->nextField, ++fieldIndex)
                        {
                            if (field->name != NULL && String_Equal(field->name, member->field))
                            {
                                InterpRelValue fieldValue = FieldRelValue(paramIndex, fieldIndex, field->type);
                                if (!member->swizzle)
                                    return fieldValue;
                                return ApplySwizzle(fieldValue, member->field, member);
                            }
                        }
                    }
                }
            }
        }

        // Swizzle / member projection of an already tracked value.
        InterpRelValue base = Resolve(member->object, env);
        if (!member->swizzle)
            return MakeUnknownValue(member->expressionType, "structure member is not a tracked input", member);
        return ApplySwizzle(base, member->field ? member->field : "", member);
    }

    InterpRelValue ResolveArray(HLSLArrayAccess* arrayAccess, Env& env)
    {
        InterpRelValue base = Resolve(arrayAccess->array, env);
        int constantIndex = -1;
        if (arrayAccess->index != NULL &&
            arrayAccess->index->nodeType == HLSLNodeType_LiteralExpression)
        {
            constantIndex = static_cast<HLSLLiteralExpression*>(arrayAccess->index)->iValue;
        }
        if (constantIndex >= 0 && constantIndex < base.n)
        {
            InterpRelValue out;
            out.n = 1;
            out.c[0] = base.c[constantIndex];
            return out;
        }
        return MakeUnknownValue(arrayAccess->expressionType,
                                "array/index access is not a tracked input component", arrayAccess);
    }

    InterpRelValue ResolveCall(HLSLFunctionCall* call, Env& env)
    {
        const char* name = call->function ? call->function->name : "";

        if (IsInterpolationIntrinsicName(name) && IsBuiltinIntrinsicBinding(call))
        {
            // Record the intrinsic site with the symbolic source of its value arg.
            HLSLExpression* valueArg = call->argument;
            InterpRelValue valueSource = valueArg != NULL ? Resolve(valueArg, env)
                                                          : MakeUnknownValue(HLSLType(HLSLBaseType_Float),
                                                                             "missing value argument", call);
            RB.intrinsicValue[call] = valueSource;

            // Still resolve the position arguments so nested user calls get
            // registered for specialization renaming and evaluated once.
            for (HLSLExpression* arg = call->argument; arg != NULL; arg = arg->nextExpression)
                Resolve(arg, env);

            return MakeUnknownValue(call->expressionType,
                                    "result of an interpolation intrinsic is not an input origin", call);
        }

        if (P.IsUserFunctionCall(call))
        {
            std::vector<InterpRelValue> argumentSources;
            for (HLSLExpression* arg = call->argument; arg != NULL; arg = arg->nextExpression)
                argumentSources.push_back(Resolve(arg, env));

            const HLSLFunction* calleeDef = P.ResolveDef(call->function);
            RB.callArgs[call] = argumentSources;
            RB.callCallee[call] = calleeDef;

            // Pure passthrough return: propagate the callee's return projection
            // onto the actual arguments at this call site.
            InterpRelBody& calleeBody = P.GetRelBody(calleeDef);
            InterpRelValue result;
            if (calleeBody.returnKnown && calleeBody.returnValue.n > 0)
            {
                result.n = calleeBody.returnValue.n;
                for (int k = 0; k < calleeBody.returnValue.n; ++k)
                {
                    const InterpRelComp& rc = calleeBody.returnValue.c[k];
                    if (rc.param >= 0 && rc.field < 0 && rc.param < (int)argumentSources.size() &&
                        rc.comp < argumentSources[rc.param].n)
                    {
                        result.c[k] = argumentSources[rc.param].c[rc.comp];
                    }
                    else
                    {
                        result.c[k] = MakeUnknownComp("passthrough return does not select a tracked argument", call);
                    }
                }
            }
            else
            {
                result = MakeUnknownValue(call->expressionType,
                                          "helper return value is not a pure passthrough of an input", call);
            }
            return result;
        }

        // Other built-in intrinsics: visit arguments for nested user calls.
        for (HLSLExpression* arg = call->argument; arg != NULL; arg = arg->nextExpression)
            Resolve(arg, env);
        return MakeUnknownValue(call->expressionType, "builtin intrinsic result is not an input origin", call);
    }

    static bool IsBuiltinIntrinsicBinding(const HLSLFunctionCall* call)
    {
        const HLSLFunction* f = call->function;
        // The parser's intrinsic table entries are static HLSLFunction nodes
        // without a body or a forward link; user functions always have one.
        return f != NULL && f->statement == NULL && f->forward == NULL;
    }

    void BuildReturnSummary()
    {
        if (RB.returns.empty())
        {
            RB.returnKnown = false;
            return;
        }
        const InterpRelValue& first = RB.returns[0];
        for (size_t r = 1; r < RB.returns.size(); ++r)
        {
            const InterpRelValue& other = RB.returns[r];
            bool same = other.n == first.n;
            if (same)
            {
                for (int k = 0; k < first.n; ++k)
                    if (!SameRelComp(first.c[k], other.c[k])) same = false;
            }
            if (!same)
            {
                RB.returnKnown = false; // multiple return sources -> not a pure passthrough
                return;
            }
        }
        RB.returnValue = first;
        RB.returnKnown = first.n > 0;
    }

    //---------------------------------------------------------------------
    // Environment merging for branches and loops.
    //---------------------------------------------------------------------

    static void MergeStateInto(InterpVarState& target, const InterpVarState& other, const HLSLNode* node)
    {
        int n = target.value.n;
        if (other.value.n > n) n = other.value.n;
        for (int k = 0; k < n; ++k)
        {
            InterpRelComp a = k < target.value.n ? target.value.c[k]
                                                : MakeUnknownComp("component absent on one path", node);
            InterpRelComp b = k < other.value.n ? other.value.c[k]
                                               : MakeUnknownComp("component absent on one path", node);
            target.value.c[k] = MergeRelComp(a, b, node);
        }
        target.value.n = n;
    }

    static void MergeScopeMaps(std::map<std::string, InterpVarState>& target,
                               const std::map<std::string, InterpVarState>& a,
                               const std::map<std::string, InterpVarState>& b,
                               const HLSLNode* node)
    {
        for (std::map<std::string, InterpVarState>::iterator it = target.begin(); it != target.end(); ++it)
        {
            std::map<std::string, InterpVarState>::const_iterator ia = a.find(it->first);
            std::map<std::string, InterpVarState>::const_iterator ib = b.find(it->first);
            InterpVarState va = it->second;
            InterpVarState vb = it->second;
            if (ia != a.end()) va = ia->second;
            if (ib != b.end()) vb = ib->second;
            MergeStateInto(it->second, va, node);
            MergeStateInto(it->second, vb, node);
        }
    }

    static void MergeEnvs(Env& target, const Env& a, const Env& b, const HLSLNode* node)
    {
        size_t depth = std::min(target.scopes.size(), std::min(a.scopes.size(), b.scopes.size()));
        for (size_t s = 0; s < depth; ++s)
            MergeScopeMaps(target.scopes[s], a.scopes[s], b.scopes[s], node);
    }

    static void MergeScopeStacks(Env& target, const Env& other, int depth, const HLSLNode* node)
    {
        for (int s = 0; s < depth && s < (int)target.scopes.size() && s < (int)other.scopes.size(); ++s)
        {
            MergeScopeMaps(target.scopes[s], target.scopes[s], other.scopes[s], node);
        }
    }

    static bool EnvsEqual(const Env& a, const Env& b)
    {
        if (a.scopes.size() != b.scopes.size()) return false;
        for (size_t s = 0; s < a.scopes.size(); ++s)
        {
            if (a.scopes[s].size() != b.scopes[s].size()) return false;
            for (std::map<std::string, InterpVarState>::const_iterator it = a.scopes[s].begin();
                 it != a.scopes[s].end(); ++it)
            {
                std::map<std::string, InterpVarState>::const_iterator f = b.scopes[s].find(it->first);
                if (f == b.scopes[s].end()) return false;
                int n = std::max(it->second.value.n, f->second.value.n);
                for (int k = 0; k < n; ++k)
                {
                    InterpRelComp c1 = k < it->second.value.n ? it->second.value.c[k] : InterpRelComp();
                    InterpRelComp c2 = k < f->second.value.n ? f->second.value.c[k] : InterpRelComp();
                    if (!SameRelComp(c1, c2)) return false;
                }
            }
        }
        return true;
    }
};

//=========================================================================
// InterpolationPlanner
//=========================================================================

InterpolationPlanner::InterpolationPlanner()
    : m_tree(NULL), m_inPrefix("frag_"), m_fragment(true), m_nameCounter(0)
{
}

InterpolationPlanner::~InterpolationPlanner()
{
    for (std::map<const HLSLFunction*, InterpRelBody*>::iterator it = m_relBodies.begin();
         it != m_relBodies.end(); ++it)
    {
        delete it->second;
    }
    m_relBodies.clear();
}

const HLSLFunction* InterpolationPlanner::ResolveDef(const HLSLFunction* function) const
{
    if (function == NULL) return NULL;
    // A forward declaration node links to its definition; the definition node
    // itself has no forward link and carries the body.
    return function->forward != NULL ? function->forward : function;
}

bool InterpolationPlanner::IsUserFunctionCall(const HLSLFunctionCall* call) const
{
    if (call == NULL || call->function == NULL) return false;
    const HLSLFunction* f = call->function;
    if (m_userDefs.count(f) != 0) return true;
    const HLSLFunction* def = ResolveDef(f);
    return def != NULL && m_userDefs.count(def) != 0;
}

InterpRelBody& InterpolationPlanner::GetRelBody(const HLSLFunction* definition)
{
    std::map<const HLSLFunction*, InterpRelBody*>::iterator found = m_relBodies.find(definition);
    if (found != m_relBodies.end()) return *found->second;

    InterpRelBody* body = new InterpRelBody();
    m_relBodies[definition] = body;

    if (m_bodyStack.count(definition) == 0)
    {
        m_bodyStack.insert(definition);
        FlowWalker walker(*this, definition, *body);
        walker.Run();
        m_bodyStack.erase(definition);
        body->computed = true;
    }
    return *body;
}

std::string InterpolationPlanner::NewCloneName(const HLSLFunction* definition)
{
    std::string base = "fn";
    if (definition != NULL && definition->name != NULL)
    {
        base = definition->name;
        for (size_t i = 0; i < base.size(); ++i)
            if (!(isalnum((unsigned char)base[i]) || base[i] == '_')) base[i] = '_';
    }

    for (;;)
    {
        char counter[32];
        String_Printf(counter, sizeof(counter), "%d", m_nameCounter++);
        std::string candidate = std::string("ri_") + base + "_" + counter;
        if (m_usedNames.count(candidate) == 0 &&
            (m_tree == NULL || !m_tree->GetContainsString(candidate.c_str())))
        {
            m_usedNames.insert(candidate);
            return candidate;
        }
    }
}

static bool IsBuiltinInputSemantic(const char* semantic, bool fragmentTarget)
{
    if (semantic == NULL) return false;
    if (fragmentTarget && String_Equal(semantic, "SV_Position")) return true; // gl_FragCoord
    if (!fragmentTarget && String_Equal(semantic, "SV_InstanceID")) return true;
    return false;
}

static InterpBoundBinding MakeInterfaceBinding(const HLSLType& type, const char* semantic,
                                               const char* prefix, const HLSLNode* node)
{
    InterpBoundBinding b;
    int n = GetComponentCount(type.baseType);
    b.numComps = n;
    b.rootBaseType = type.baseType;
    b.flags = type.flags;
    for (int k = 0; k < 4; ++k) b.mapComp[k] = k;

    if (semantic == NULL)
    {
        b.valid = false;
        b.reason = "input parameter has no semantic";
        b.lostNode = node;
        return b;
    }
    if (IsBuiltinInputSemantic(semantic, true /*fragment*/))
    {
        b.valid = false;
        b.reason = "built-in input semantic (" + std::string(semantic) +
                   ") is not a reinterpolatable fragment attribute";
        b.lostNode = node;
        return b;
    }
    if (!IsFloatFamily(type.baseType) || n <= 0)
    {
        b.valid = false;
        b.reason = "only float/float2/float3/float4 inputs support attribute re-interpolation";
        b.lostNode = node;
        return b;
    }
    b.valid = true;
    b.globalName = std::string(prefix) + semantic;
    return b;
}

bool InterpolationPlanner::BuildEntryContext(const HLSLFunction* entryDef, InterpContext& context,
                                             InterpPlanError& error)
{
    (void)error;
    int index = 0;
    for (const HLSLArgument* arg = entryDef->argument; arg != NULL; arg = arg->nextArgument, ++index)
    {
        if (arg->modifier == HLSLArgumentModifier_Out || arg->modifier == HLSLArgumentModifier_Inout)
        {
            InterpBoundBinding b;
            b.valid = false;
            b.reason = "out/inout entry parameter cannot be a reinterpolated input";
            b.lostNode = arg;
            context[std::make_pair(index, -1)] = b;
            continue;
        }

        if (arg->type.baseType == HLSLBaseType_UserDefined)
        {
            HLSLStruct* structure = m_tree->FindGlobalStruct(arg->type.typeName);
            if (structure == NULL)
            {
                InterpBoundBinding b;
                b.valid = false;
                b.reason = std::string("unknown input structure ") + (arg->type.typeName ? arg->type.typeName : "?");
                b.lostNode = arg;
                context[std::make_pair(index, -1)] = b;
                continue;
            }
            int fieldIndex = 0;
            for (HLSLStructField* field = structure->field; field != NULL;
                 field = field->nextField, ++fieldIndex)
            {
                if (field->semantic == NULL)
                    continue; // fields without semantics are not fragment interfaces
                InterpBoundBinding b = MakeInterfaceBinding(field->type, field->semantic, m_inPrefix, field);
                context[std::make_pair(index, fieldIndex)] = b;
            }
        }
        else
        {
            InterpBoundBinding b = MakeInterfaceBinding(arg->type, arg->semantic, m_inPrefix, arg);
            context[std::make_pair(index, -1)] = b;
        }
    }
    return true;
}

bool InterpolationPlanner::ScanDisabled(const HLSLFunction* entryDef, InterpPlanError& error)
{
    std::set<const HLSLFunction*> seen;
    std::vector<const HLSLFunction*> queue;
    queue.push_back(entryDef);

    while (!queue.empty())
    {
        const HLSLFunction* def = queue.back();
        queue.pop_back();
        if (def == NULL || !seen.insert(def).second) continue;

        InterpRelBody& body = GetRelBody(def);
        for (std::map<const HLSLFunctionCall*, InterpRelValue>::const_iterator it = body.intrinsicValue.begin();
             it != body.intrinsicValue.end(); ++it)
        {
            const HLSLFunctionCall* call = it->first;
            error.message = std::string(call->function ? call->function->name : "EvaluateAttribute*") +
                " requires GLSL 4.00 with GLSLGenerator::Options::reinterpolateAttributes enabled "
                "for a fragment shader";
            error.file = call->fileName ? call->fileName : "";
            error.line = call->line;
            return false;
        }
        for (std::map<const HLSLFunctionCall*, const HLSLFunction*>::const_iterator it = body.callCallee.begin();
             it != body.callCallee.end(); ++it)
        {
            if (it->second != NULL) queue.push_back(it->second);
        }
    }
    return true;
}

InterpBoundBinding InterpolationPlanner::BindArgument(
    const InterpRelValue& argument, const InterpContext& context, const HLSLType& parameterType) const
{
    InterpBoundBinding binding;
    binding.numComps = GetComponentCount(parameterType.baseType);
    for (int k = 0; k < 4; ++k) binding.mapComp[k] = k;

    if (argument.n <= 0)
    {
        binding.valid = false;
        binding.reason = "argument does not provide a vector/scalar source";
        return binding;
    }

    std::string global;
    for (int k = 0; k < argument.n; ++k)
    {
        const InterpRelComp& rc = argument.c[k];
        if (rc.param < 0 || !rc.reason.empty())
        {
            binding.valid = false;
            binding.reason = rc.reason.empty() ? "argument source cannot be tracked" : rc.reason;
            binding.lostNode = rc.lostNode;
            return binding;
        }
        InterpContext::const_iterator found = context.find(std::make_pair(rc.param, rc.field));
        if (found == context.end() || !found->second.valid)
        {
            binding.valid = false;
            binding.reason = found == context.end() ? "parameter has no fragment input binding"
                                                    : found->second.reason;
            binding.lostNode = found == context.end() ? NULL : found->second.lostNode;
            return binding;
        }
        const InterpBoundBinding& root = found->second;
        if (rc.comp < 0 || rc.comp >= root.numComps)
        {
            binding.valid = false;
            binding.reason = "component projection out of range";
            return binding;
        }
        int globalComponent = root.mapComp[rc.comp];
        if (global.empty())
        {
            global = root.globalName;
            binding.globalName = root.globalName;
            binding.rootBaseType = root.rootBaseType;
            binding.flags = root.flags;
        }
        else if (global != root.globalName)
        {
            binding.valid = false;
            binding.reason = "helper argument combines components from different fragment inputs";
            return binding;
        }
        binding.mapComp[k] = globalComponent;
    }

    binding.valid = (binding.numComps <= 0 || argument.n == binding.numComps);
    if (!binding.valid && binding.reason.empty())
        binding.reason = "argument component count does not match helper parameter";
    return binding;
}

bool InterpolationPlanner::ComposeOrigin(const InterpRelValue& value, const InterpContext& context,
                                         const HLSLFunctionCall* site, InterpOrigin& origin,
                                         InterpPlanError& error) const
{
    const char* intrinsicName = site->function ? site->function->name : "EvaluateAttribute*";

    if (value.n < 1 || value.n > 4)
    {
        error.message = std::string(intrinsicName) +
            " value argument does not resolve to float/float2/float3/float4";
        error.file = site->fileName ? site->fileName : "";
        error.line = site->line;
        return false;
    }

    std::string global;
    int rootBaseType = HLSLBaseType_Float2;
    int flags = 0;

    for (int k = 0; k < value.n; ++k)
    {
        const InterpRelComp& rc = value.c[k];
        if (rc.param < 0 || !rc.reason.empty())
        {
            error.message = std::string(intrinsicName) +
                " cannot locate a unique original fragment input for its value argument: " + rc.reason;
            if (rc.lostNode != NULL)
                error.message += " (source lost at " + NodeLocation(rc.lostNode) + ")";
            error.file = site->fileName ? site->fileName : "";
            error.line = site->line;
            return false;
        }

        InterpContext::const_iterator found = context.find(std::make_pair(rc.param, rc.field));
        if (found == context.end() || !found->second.valid)
        {
            error.message = std::string(intrinsicName) +
                " cannot locate the original fragment input for its value argument: " +
                (found == context.end() ? "parameter has no input binding" : found->second.reason);
            if (found != context.end() && found->second.lostNode != NULL)
                error.message += " (source lost at " + NodeLocation(found->second.lostNode) + ")";
            error.file = site->fileName ? site->fileName : "";
            error.line = site->line;
            return false;
        }

        const InterpBoundBinding& binding = found->second;
        if (rc.comp < 0 || rc.comp >= binding.numComps)
        {
            error.message = std::string(intrinsicName) + " component projection is out of range";
            error.file = site->fileName ? site->fileName : "";
            error.line = site->line;
            return false;
        }

        int globalComponent = binding.mapComp[rc.comp];
        if (global.empty())
        {
            global = binding.globalName;
            rootBaseType = binding.rootBaseType;
            flags = binding.flags;
        }
        else if (global != binding.globalName)
        {
            error.message = std::string(intrinsicName) +
                " value combines components from different fragment inputs; a single interpolateAt* "
                "call requires one original input";
            error.file = site->fileName ? site->fileName : "";
            error.line = site->line;
            return false;
        }
        origin.comps[k] = globalComponent;
    }

    origin.valid = true;
    origin.globalName = global;
    origin.rootBaseType = rootBaseType;
    origin.flags = flags;
    origin.numComps = value.n;
    origin.flat = (flags & HLSLTypeFlag_NoInterpolation) != 0;
    return true;
}

size_t InterpolationPlanner::Instantiate(const HLSLFunction* definition, const InterpContext& context,
                                         bool isEntry, const std::string& forcedName,
                                         const HLSLNode* callSite, InterpPlanError& error)
{
    if (m_instStack.count(definition) != 0)
    {
        error.message = "recursive function call chain through '" +
                        std::string(definition->name ? definition->name : "?") +
                        "' is not supported for attribute re-interpolation";
        error.file = (callSite && callSite->fileName) ? callSite->fileName
                                                      : (definition->fileName ? definition->fileName : "");
        error.line = callSite ? callSite->line : definition->line;
        return (size_t)-1;
    }
    m_instStack.insert(definition);

    InterpRelBody& body = GetRelBody(definition);

    InterpInstance instance;
    instance.definition = definition;
    instance.isEntry = isEntry;
    instance.glslName = forcedName.empty() ? NewCloneName(definition) : forcedName;
    if (!forcedName.empty()) m_usedNames.insert(forcedName);

    for (std::map<const HLSLFunctionCall*, InterpRelValue>::const_iterator it = body.intrinsicValue.begin();
         it != body.intrinsicValue.end(); ++it)
    {
        InterpOrigin origin;
        if (!ComposeOrigin(it->second, context, it->first, origin, error))
        {
            m_instStack.erase(definition);
            return (size_t)-1;
        }
        instance.sites[it->first] = origin;
    }

    for (std::map<const HLSLFunctionCall*, std::vector<InterpRelValue> >::const_iterator it = body.callArgs.begin();
         it != body.callArgs.end(); ++it)
    {
        const HLSLFunctionCall* call = it->first;
        std::map<const HLSLFunctionCall*, const HLSLFunction*>::const_iterator calleeIt =
            body.callCallee.find(call);
        if (calleeIt == body.callCallee.end() || calleeIt->second == NULL)
            continue; // built-in intrinsic: emitted by the regular path

        const HLSLFunction* calleeDef = calleeIt->second;
        InterpContext calleeContext;
        const HLSLArgument* parameter = calleeDef->argument;
        for (size_t j = 0; j < it->second.size() && parameter != NULL; ++j, parameter = parameter->nextArgument)
        {
            calleeContext[std::make_pair((int)j, -1)] = BindArgument(it->second[j], context, parameter->type);
        }

        size_t calleeIndex = Instantiate(calleeDef, calleeContext, false, "", call, error);
        if (calleeIndex == (size_t)-1)
        {
            m_instStack.erase(definition);
            return (size_t)-1;
        }
        instance.callNames[call] = m_instances[calleeIndex].glslName;
    }

    m_instStack.erase(definition);

    size_t index = m_instances.size();
    m_instances.push_back(std::move(instance));
    m_byDef[definition].push_back(index);
    return index;
}

bool InterpolationPlanner::Build(HLSLTree* tree, const HLSLFunction* entry, const char* inPrefix,
                                 bool fragmentTarget, bool enabled, const char* entryGlslName,
                                 InterpPlanError& error)
{
    m_tree = tree;
    m_inPrefix = inPrefix ? inPrefix : "frag_";
    m_fragment = fragmentTarget;

    m_instances.clear();
    m_byDef.clear();
    m_usedNames.clear();
    m_nameCounter = 0;
    m_instStack.clear();
    m_userDefs.clear();
    for (std::map<const HLSLFunction*, InterpRelBody*>::iterator it = m_relBodies.begin();
         it != m_relBodies.end(); ++it)
    {
        delete it->second;
    }
    m_relBodies.clear();
    m_bodyStack.clear();

    HLSLRoot* root = tree->GetRoot();
    for (HLSLStatement* statement = root->statement; statement != NULL; statement = statement->nextStatement)
    {
        if (statement->nodeType == HLSLNodeType_Function)
        {
            HLSLFunction* function = static_cast<HLSLFunction*>(statement);
            m_userDefs.insert(function);
            m_userDefs.insert(ResolveDef(function));
        }
    }

    const HLSLFunction* entryDef = ResolveDef(entry);
    if (entryDef == NULL || entryDef->statement == NULL)
    {
        error.message = "entry point function has no body";
        error.file = entry && entry->fileName ? entry->fileName : "";
        error.line = entry ? entry->line : 0;
        return false;
    }

    if (!enabled)
        return ScanDisabled(entryDef, error);

    InterpContext entryContext;
    BuildEntryContext(entryDef, entryContext, error);

    std::string forcedName = entryGlslName ? entryGlslName : (entryDef->name ? entryDef->name : "main");
    size_t entryIndex = Instantiate(entryDef, entryContext, true, forcedName, NULL, error);
    if (entryIndex == (size_t)-1)
        return false;

    return true;
}

const std::vector<size_t>* InterpolationPlanner::InstanceIndicesForDef(const HLSLFunction* definition) const
{
    std::map<const HLSLFunction*, std::vector<size_t> >::const_iterator it = m_byDef.find(definition);
    return it == m_byDef.end() ? NULL : &it->second;
}

const InterpOrigin* InterpolationPlanner::FindSiteOrigin(const InterpInstance& instance,
                                                         const HLSLFunctionCall* call) const
{
    std::map<const HLSLFunctionCall*, InterpOrigin>::const_iterator it = instance.sites.find(call);
    return it == instance.sites.end() ? NULL : &it->second;
}

const std::string* InterpolationPlanner::FindCallName(const InterpInstance& instance,
                                                     const HLSLFunctionCall* call) const
{
    std::map<const HLSLFunctionCall*, std::string>::const_iterator it = instance.callNames.find(call);
    return it == instance.callNames.end() ? NULL : &it->second;
}

} // namespace M4

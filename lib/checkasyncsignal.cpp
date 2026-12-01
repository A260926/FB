/*
 * Cppcheck - A tool for static C/C++ code analysis
 * Copyright (C) 2007-2026 Cppcheck team.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

//---------------------------------------------------------------------------
// POSIX signal handler async-signal-safety
//---------------------------------------------------------------------------

#include "checkasyncsignal.h"

#include "astutils.h"
#include "library.h"
#include "mathlib.h"
#include "preprocessor.h"
#include "settings.h"
#include "symboldatabase.h"
#include "token.h"
#include "tokenize.h"
#include "vfvalue.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AsyncSignal {

// Possible call targets of an expression: precise local functions, callback
// parameters (by argument index) and an explicit unknown flag.
struct SymTargets {
    std::set<const Function*> funcs;
    std::set<int> params;
    bool unknown = false;

    bool empty() const {
        return funcs.empty() && params.empty() && !unknown;
    }
    void join(const SymTargets& o) {
        funcs.insert(o.funcs.begin(), o.funcs.end());
        params.insert(o.params.begin(), o.params.end());
        unknown = unknown || o.unknown;
    }
    void collapse() {
        funcs.clear();
        params.clear();
        unknown = true;
    }
    bool operator==(const SymTargets& o) const {
        return unknown == o.unknown && funcs == o.funcs && params == o.params;
    }
    bool operator<(const SymTargets& o) const {
        return std::tie(unknown, funcs, params) < std::tie(o.unknown, o.funcs, o.params);
    }
};

// Modelled state of one local struct sigaction object.
struct SigRecord {
    SymTargets handler;
    SymTargets sigaction;
    bool flagsKnown = false;
    MathLib::bigint flags = 0;

    void invalidate() {
        handler.collapse();
        sigaction.collapse();
        flagsKnown = false;
    }
    bool operator==(const SigRecord& o) const {
        return handler == o.handler && sigaction == o.sigaction &&
               flagsKnown == o.flagsKnown && (!flagsKnown || flags == o.flags);
    }
};

// One abstract path state. Whole states are split at branches, so handler and
// flag facts stay correlated and never merge into impossible combinations.
struct LocalState {
    std::unordered_map<int, SymTargets> fp;    // function pointer variable
    std::unordered_map<int, SigRecord> sig;    // sigaction object variable
    std::map<int, int> alias;                  // pointer varId -> object varId
    std::set<int> aliasUnknown;                // pointers with unknown target

    bool operator==(const LocalState& o) const {
        return fp == o.fp && sig == o.sig && alias == o.alias &&
               aliasUnknown == o.aliasUnknown;
    }
};

static const Token* stripCasts(const Token* tok)
{
    while (tok && tok->isCast() && tok->astOperand1())
        tok = tok->astOperand1();
    return tok;
}

static bool isNullPointerConstant(const Token* tok)
{
    tok = stripCasts(tok);
    if (!tok)
        return false;
    if (tok->isNumber() && tok->str() == "0")
        return true;
    return tok->str() == "NULL" || tok->str() == "nullptr";
}

static SymTargets joinSym(const SymTargets& a, const SymTargets& b)
{
    SymTargets r = a;
    r.join(b);
    return r;
}

static SigRecord joinSig(const SigRecord& a, const SigRecord& b)
{
    SigRecord r;
    r.handler = joinSym(a.handler, b.handler);
    r.sigaction = joinSym(a.sigaction, b.sigaction);
    if (a.flagsKnown && b.flagsKnown && a.flags == b.flags) {
        r.flagsKnown = true;
        r.flags = a.flags;
    }
    return r;
}

static LocalState joinState(const LocalState& a, const LocalState& b)
{
    LocalState r = a;
    for (const auto& kv : b.fp) {
        auto it = r.fp.find(kv.first);
        if (it == r.fp.end())
            r.fp[kv.first] = kv.second;
        else
            it->second = joinSym(it->second, kv.second);
    }
    for (const auto& kv : b.sig) {
        auto it = r.sig.find(kv.first);
        if (it == r.sig.end())
            r.sig[kv.first] = kv.second;
        else
            it->second = joinSig(it->second, kv.second);
    }
    for (const auto& kv : b.alias) {
        auto it = r.alias.find(kv.first);
        if (it == r.alias.end())
            r.alias[kv.first] = kv.second;
        else if (it->second != kv.second)
            r.alias.erase(it); // conflicting alias target -> unknown
    }
    r.aliasUnknown.insert(b.aliasUnknown.begin(), b.aliasUnknown.end());
    return r;
}

// Add a state, dropping it if an existing state already implies all its facts.
static void joinInto(std::vector<LocalState>& out, const LocalState& s)
{
    for (const LocalState& existing : out) {
        if (existing == s)
            return;
        if (joinState(existing, s) == existing)
            return;
    }
    out.push_back(s);
}

// Constant integer expression evaluator over preprocessing directive tokens.
class ConstExprEvaluator {
public:
    explicit ConstExprEvaluator(const std::map<std::string, std::vector<std::string>>& defines)
        : mDefines(defines) {}

    bool evaluate(const std::vector<std::string>& tokens, MathLib::bigint& out)
    {
        if (tokens.empty())
            return false;
        mTokens = &tokens;
        mPos = 0;
        try {
            MathLib::bigint value = 0;
            if (!parseExpr(value) || mPos != tokens.size())
                return false;
            out = value;
            return true;
        } catch (...) {
            return false;
        }
    }

private:
    const std::map<std::string, std::vector<std::string>>& mDefines;
    const std::vector<std::string>* mTokens = nullptr;
    std::size_t mPos = 0;
    std::set<std::string> mVisiting;

    const std::string& cur() const {
        return (*mTokens)[mPos];
    }
    bool accept(const char* s)
    {
        if (mPos < mTokens->size() && cur() == s) {
            ++mPos;
            return true;
        }
        return false;
    }

    bool parsePrimary(MathLib::bigint& value)
    {
        if (mPos >= mTokens->size())
            return false;
        const std::string tok = cur();
        if (tok == "(") {
            ++mPos;
            if (!parseExpr(value) || !accept(")"))
                return false;
            return true;
        }
        if (MathLib::isInt(tok)) {
            ++mPos;
            value = MathLib::toBigNumber(tok);
            return true;
        }
        auto it = mDefines.find(tok);
        if (it == mDefines.end() || mVisiting.count(tok))
            return false;
        mVisiting.insert(tok);
        ++mPos;
        ConstExprEvaluator sub(mDefines);
        const bool ok = sub.evaluate(it->second, value);
        mVisiting.erase(tok);
        return ok;
    }

    bool parseUnary(MathLib::bigint& value)
    {
        if (mPos < mTokens->size() && (cur() == "+" || cur() == "-" || cur() == "~")) {
            const std::string op = cur();
            ++mPos;
            MathLib::bigint operand = 0;
            if (!parseUnary(operand))
                return false;
            if (op == "-")
                value = -operand;
            else if (op == "~")
                value = ~operand;
            else
                value = operand;
            return true;
        }
        return parsePrimary(value);
    }

    static int precedence(const std::string& op)
    {
        if (op == "||") return 1;
        if (op == "&&") return 2;
        if (op == "|") return 3;
        if (op == "^") return 4;
        if (op == "&") return 5;
        if (op == "==" || op == "!=") return 6;
        if (op == "<" || op == ">" || op == "<=" || op == ">=") return 7;
        if (op == "<<" || op == ">>") return 8;
        if (op == "+" || op == "-") return 9;
        if (op == "*" || op == "/" || op == "%") return 10;
        return 0;
    }

    bool parseBinary(MathLib::bigint& value, int minPrec)
    {
        MathLib::bigint lhs = 0;
        if (!parseUnary(lhs))
            return false;
        while (mPos < mTokens->size()) {
            const std::string op = cur();
            const int prec = precedence(op);
            if (prec == 0 || prec < minPrec)
                break;
            ++mPos;
            MathLib::bigint rhs = 0;
            if (!parseBinary(rhs, prec + 1))
                return false;
            if (op == "+") lhs += rhs;
            else if (op == "-") lhs -= rhs;
            else if (op == "*") lhs *= rhs;
            else if (op == "/") { if (rhs == 0) return false; lhs /= rhs; }
            else if (op == "%") { if (rhs == 0) return false; lhs %= rhs; }
            else if (op == "<<") lhs = lhs << rhs;
            else if (op == ">>") lhs = lhs >> rhs;
            else if (op == "&") lhs &= rhs;
            else if (op == "|") lhs |= rhs;
            else if (op == "^") lhs ^= rhs;
            else if (op == "&&") lhs = (lhs && rhs) ? 1 : 0;
            else if (op == "||") lhs = (lhs || rhs) ? 1 : 0;
            else if (op == "==") lhs = (lhs == rhs) ? 1 : 0;
            else if (op == "!=") lhs = (lhs != rhs) ? 1 : 0;
            else if (op == "<") lhs = (lhs < rhs) ? 1 : 0;
            else if (op == ">") lhs = (lhs > rhs) ? 1 : 0;
            else if (op == "<=") lhs = (lhs <= rhs) ? 1 : 0;
            else if (op == ">=") lhs = (lhs >= rhs) ? 1 : 0;
        }
        value = lhs;
        return true;
    }

    bool parseExpr(MathLib::bigint& value)
    {
        return parseBinary(value, 1);
    }
};

// Part 2: Analysis::Engine declaration, setup and expression resolution.
#include "checkasyncsignal.h"


struct Site {
    const Token* tok = nullptr;            // call token (function name / '(')
    SymTargets callee;                     // targets in the current function's terms
    std::vector<SymTargets> args;          // positional argument targets
};

struct UnsafeHit {
    UnsafeHit() = default;
    UnsafeHit(const Token* t, std::string n) : tok(t), name(std::move(n)) {}
    const Token* tok = nullptr;
    std::string name;
};

class Engine {
public:
    Engine(const Tokenizer& tokenizer, const Settings& settings)
        : mTokenizer(tokenizer), mSettings(settings), mSymbolDB(tokenizer.getSymbolDatabase()) {}

    void run();
    const std::vector<Registration>& registrations() const;
    std::vector<DangerousPath> findDangerousPaths() const;
    std::set<struct GraphNode> reachableNodes() const;
    std::vector<Registration> concreteRegistrations(const std::set<struct GraphNode>& nodes) const;

private:
    friend struct Walker;

    const Tokenizer& mTokenizer;
    const Settings& mSettings;
    const SymbolDatabase* mSymbolDB;

    std::set<const Function*> mLocalFunctions;
    std::map<std::string, const Function*> mLocalByName;
    std::set<int> mFpVarIds;
    std::set<int> mSigObjectVarIds;

    MathLib::bigint mSaSiginfoMask = 0;
    bool mSaSiginfoKnown = false;

    mutable std::vector<Registration> mConcreteRegistrations;
    mutable bool mConcreteComputed = false;

    // Internal registration records that may still mention callback
    // parameters of the enclosing function; resolved at traversal time.
    struct PendingRegistration {
        const Token* regTok = nullptr;
        const Function* owner = nullptr;
        SymTargets handler;
        bool viaSigaction = false;
    };
    std::vector<PendingRegistration> mPending;
    std::map<const Function*, std::vector<Site>> mSites;
    std::map<const Function*, std::vector<UnsafeHit>> mUnsafe;

    void buildFunctionIndex();
    void findSaSiginfoMask();
    void walkAllFunctions();
    void walkFunction(const Function* f);

    // State machine.
    void buildClassDefIndex(const Function* f);
    std::vector<LocalState> walkScope(const Scope* scope, const std::vector<LocalState>& inputs);
    const Scope* findElseScope(const Scope* ifScope) const;
    std::vector<LocalState> handleIf(const Scope* ifScope, const std::vector<LocalState>& inputs);
    std::vector<LocalState> handleLoop(const Scope* loopScope, const std::vector<LocalState>& inputs);

    void processStatement(const Token* start, const Token* semi, LocalState& state,
                          const Function* f, bool& alive);
    void processExpression(const Token* root, LocalState& state, const Function* f);
    void processAssignment(const Token* assign, LocalState& state, const Function* f);
    void recordCall(const Token* callTok, LocalState& state, const Function* f);

    SymTargets resolveExpr(const Token* expr, const LocalState& state) const;
    SymTargets resolveName(const Token* name, const LocalState& state) const;
    int parameterIndex(const Variable* var, const Function* f) const;

    SigRecord* resolveSigObject(const Token* argExpr, LocalState& state);
    void invalidateAddress(const Token* addrExpr, LocalState& state);
    void handleFieldAssignment(const Token* assign, LocalState& state, const Function* f);

    bool isPosixSignal(const Token* callTok) const;
    bool isPosixSigaction(const Token* callTok) const;

    std::map<const Token*, const Scope*> mClassDefIndex;
};

int Engine::parameterIndex(const Variable* var, const Function* f) const
{
    if (!var || !f)
        return -1;
    return getArgumentPos(var, f);
}

bool Engine::isPosixSignal(const Token* callTok) const
{
    if (!callTok || callTok->str() != "signal")
        return false;
    const Function* fn = callTok->function();
    return !(fn && fn->hasBody()); // a local signal() with a body is not POSIX signal()
}

bool Engine::isPosixSigaction(const Token* callTok) const
{
    if (!callTok || callTok->str() != "sigaction")
        return false;
    const Function* fn = callTok->function();
    return !(fn && fn->hasBody());
}

SymTargets Engine::resolveExpr(const Token* expr, const LocalState& state) const
{
    SymTargets result;
    if (!expr) {
        result.unknown = true;
        return result;
    }
    expr = stripCasts(expr);

    if (expr->str() == "(" && expr->astOperand2())
        return resolveExpr(expr->astOperand2(), state);

    if (expr->isUnaryOp("&")) {
        const Token* inner = expr->astOperand1();
        if (inner && inner->isName() && !inner->varId()) {
            auto it = mLocalByName.find(inner->str());
            if (it != mLocalByName.end())
                result.funcs.insert(it->second);
            else
                result.unknown = true;
            return result;
        }
        if (inner && inner->varId())
            return resolveName(inner, state);
        result.unknown = true;
        return result;
    }

    if (expr->isName())
        return resolveName(expr, state);

    result.unknown = true;
    return result;
}

SymTargets Engine::resolveName(const Token* name, const LocalState& state) const
{
    SymTargets result;
    if (!name || !name->isName()) {
        result.unknown = true;
        return result;
    }

    if (name->varId()) {
        const Variable* var = name->variable();
        const bool fp = var && Tokenizer::isFunctionPointer(var->nameToken());
        if (fp || mFpVarIds.count(name->varId())) {
            if (var && var->isArgument()) {
                // Callback parameters stay symbolic (identified by their own
                // varId) and get bound to the real target at the call site.
                result.params.insert(var->nameToken()->varId());
                return result;
            }
            auto it = state.fp.find(name->varId());
            if (it != state.fp.end())
                return it->second;
            result.unknown = true;
            return result;
        }
        return result; // not callable
    }

    auto it = mLocalByName.find(name->str());
    if (it != mLocalByName.end())
        result.funcs.insert(it->second);
    else
        result.unknown = true;
    return result;
}

// Part 3: run entry, indexes, SA_SIGINFO mask, variable classification.

// A record type is treated as struct sigaction if it declares the three POSIX
// handler/flags members (its exact spelling is not required).
static bool scopeIsSigRecord(const Scope* rec)
{
    if (!rec || !rec->isClassOrStruct())
        return false;
    bool hasHandler = false, hasSigaction = false, hasFlags = false;
    for (const Variable& member : rec->varlist) {
        const std::string& n = member.name();
        if (n == "sa_handler")
            hasHandler = true;
        else if (n == "sa_sigaction")
            hasSigaction = true;
        else if (n == "sa_flags")
            hasFlags = true;
    }
    return hasHandler && hasSigaction && hasFlags;
}

void Engine::buildFunctionIndex()
{
    for (const Scope* scope : mSymbolDB->functionScopes) {
        const Function* f = scope->function;
        if (!f || !f->hasBody())
            continue;
        mLocalFunctions.insert(f);
        mLocalByName.emplace(f->name(), f);
    }

    std::set<std::string> sigRecordNames;
    for (const Scope* rec : mSymbolDB->classAndStructScopes) {
        if (scopeIsSigRecord(rec))
            sigRecordNames.insert(rec->className);
    }

    // Classify local function-pointer variables and detect sigaction objects.
    for (const Variable* var : mSymbolDB->variableList()) {
        if (!var || !var->nameToken())
            continue;
        if (Tokenizer::isFunctionPointer(var->nameToken()))
            mFpVarIds.insert(var->declarationId());
        const Token* typeEnd = var->typeEndToken();
        if (!var->isPointer() && typeEnd && sigRecordNames.count(typeEnd->str()))
            mSigObjectVarIds.insert(var->declarationId());
    }
}

void Engine::findSaSiginfoMask()
{
    std::map<std::string, std::vector<std::string>> defines;
    for (const Directive& dir : mTokenizer.getDirectives()) {
        const auto& toks = dir.strTokens;
        if (toks.size() < 3 || toks[0].tokStr != "#" || toks[1].tokStr != "define")
            continue;
        const std::string& name = toks[2].tokStr;
        std::vector<std::string> body;
        for (std::size_t i = 3; i < toks.size(); ++i)
            body.push_back(toks[i].tokStr);
        defines.emplace(name, std::move(body));
    }

    const auto it = defines.find("SA_SIGINFO");
    if (it == defines.end())
        return;
    MathLib::bigint mask = 0;
    ConstExprEvaluator evaluator(defines);
    // Function-like/parameterised or non-constant bodies simply fail to
    // evaluate, leaving the mask unknown rather than guessing.
    if (evaluator.evaluate(it->second, mask)) {
        mSaSiginfoMask = mask;
        mSaSiginfoKnown = true;
    }
}

void Engine::run()
{
    buildFunctionIndex();
    findSaSiginfoMask();
    walkAllFunctions();
}

const std::vector<Registration>& Engine::registrations() const
{
    if (!mConcreteComputed) {
        mConcreteRegistrations = concreteRegistrations(reachableNodes());
        mConcreteComputed = true;
    }
    return mConcreteRegistrations;
}

// Part 4: scope/control-flow walking (if/else, loops, return, state joins).
#include "checkasyncsignal.h"


static const Token* statementSemicolon(const Token* start, const Token* scopeEnd)
{
    for (const Token* t = start; t && t != scopeEnd; t = t->next()) {
        if (t->str() == ";")
            return t;
        if ((t->str() == "(" || t->str() == "[" || t->str() == "{") && t->link())
            t = t->link();
    }
    return scopeEnd;
}

static bool literalConditionValue(const Token* cond, int& truth)
{
    cond = stripCasts(cond);
    if (cond && cond->hasKnownIntValue()) {
        truth = cond->getKnownIntValue() != 0 ? 1 : 0;
        return true;
    }
    truth = 0;
    return false;
}


void Engine::buildClassDefIndex(const Function* f)
{
    mClassDefIndex.clear();
    if (!f || !f->functionScope)
        return;
    std::list<const Scope*> work{ f->functionScope };
    while (!work.empty()) {
        const Scope* scope = work.front();
        work.pop_front();
        if (scope->classDef)
            mClassDefIndex.emplace(scope->classDef, scope);
        for (const Scope* nested : scope->nestedList)
            work.push_back(nested);
    }
}

const Scope* Engine::findElseScope(const Scope* ifScope) const
{
    if (!ifScope->bodyEnd)
        return nullptr;
    const Token* after = ifScope->bodyEnd->next();
    if (after && after->str() == "else") {
        auto it = mClassDefIndex.find(after);
        if (it != mClassDefIndex.end())
            return it->second;
    }
    return nullptr;
}

std::vector<LocalState> Engine::walkScope(const Scope* scope,
                                        const std::vector<LocalState>& inputs)
{
    std::vector<LocalState> states = inputs;
    if (!scope || !scope->bodyStart)
        return states;

    const Token* end = scope->bodyEnd;
    const Token* t = scope->bodyStart->next();
    while (t && t != end) {
        auto nested = mClassDefIndex.find(t);
        if (nested != mClassDefIndex.end() && nested->second->nestedIn == scope) {
            const Scope* nscope = nested->second;
            if (nscope->type == ScopeType::eIf)
                states = handleIf(nscope, states);
            else if (nscope->type == ScopeType::eElse)
                ; // handled together with its matching if
            else if (nscope->isLoopScope())
                states = handleLoop(nscope, states);
            else
                states = walkScope(nscope, states);
            t = nscope->bodyEnd ? nscope->bodyEnd->next() : t->next();
            continue;
        }

        const Token* semi = statementSemicolon(t, end);
        std::vector<LocalState> next;
        for (LocalState s : states) {
            bool alive = true;
            processStatement(t, semi, s, scope->function, alive);
            if (alive)
                joinInto(next, s);
        }
        states = next;
        if (states.empty())
            break;
        t = semi->next();
    }
    return states;
}

std::vector<LocalState> Engine::handleIf(const Scope* ifScope,
                                       const std::vector<LocalState>& inputs)
{
    const Token* cond = getCondTok(ifScope->classDef);
    int truth = 0;
    const bool literal = literalConditionValue(cond, truth);

    std::vector<LocalState> out;
    if (!literal || truth == 1) {
        const std::vector<LocalState> thenStates = walkScope(ifScope, inputs);
        for (const LocalState& s : thenStates)
            joinInto(out, s);
    }

    const Scope* elseScope = findElseScope(ifScope);
    if (!literal || truth == 0) {
        if (elseScope) {
            const std::vector<LocalState> elseStates = walkScope(elseScope, inputs);
            for (const LocalState& s : elseStates)
                joinInto(out, s);
        } else {
            for (const LocalState& s : inputs)
                joinInto(out, s);
        }
    }
    return out;
}

std::vector<LocalState> Engine::handleLoop(const Scope* loopScope,
                                         const std::vector<LocalState>& inputs)
{
    // 0..N iterations: keep entry states (the loop may run zero times) and
    // iterate the body to a fixpoint. The state domain is finite and every
    // step only joins facts, so this always converges; there is no fixed
    // depth cutoff.
    std::vector<LocalState> out = inputs;
    std::vector<LocalState> current = inputs;
    for (int guard = 0; guard < 100000; ++guard) {
        const std::vector<LocalState> after = walkScope(loopScope, current);
        const std::vector<LocalState> previous = out;
        for (const LocalState& s : after)
            joinInto(out, s);
        if (out == previous)
            break; // no new facts: fixpoint reached
        current = after;
    }
    return out;
}

void Engine::walkFunction(const Function* f)
{
    if (!f || !f->functionScope || !f->hasBody())
        return;
    buildClassDefIndex(f);
    LocalState initial;
    std::vector<LocalState> inputs{ initial };
    walkScope(f->functionScope, inputs);
}

void Engine::walkAllFunctions()
{
    for (const Function* f : mLocalFunctions)
        walkFunction(f);
}

// Part 5: statement processing, assignments, call recording, invalidation.
#include "checkasyncsignal.h"


// All call '(' nodes inside an expression subtree (callee is astOperand1).
// Casts such as '(void)sigaction(...)' are also '(' nodes and must be skipped.
static void collectCallNodes(const Token* tok, std::vector<const Token*>& out)
{
    if (!tok)
        return;
    if (tok->str() == "(" && !tok->isCast() && tok->astOperand1())
        out.push_back(tok);
    collectCallNodes(tok->astOperand1(), out);
    collectCallNodes(tok->astOperand2(), out);
}

static const Token* topExpression(const Token* start, const Token* semi)
{
    for (const Token* t = start; t && t != semi; t = t->next()) {
        if (t->astParent() == nullptr && (t->isAssignmentOp() || t->str() == "(" ||
            t->isUnaryOp("&") || t->isName()))
            return t;
    }
    return nullptr;
}


void Engine::processExpression(const Token* root, LocalState& state, const Function* f)
{
    if (!root)
        return;

    if (root->isAssignmentOp() && root->str() == "=") {
        processAssignment(root, state, f);
        return;
    }

    // Plain expression (typically a call): record every call in it.
    std::vector<const Token*> calls;
    collectCallNodes(root, calls);
    for (const Token* callParen : calls)
        recordCall(callParen, state, f);
}

void Engine::processStatement(const Token* start, const Token* semi, LocalState& state,
                            const Function* f, bool& alive)
{
    if (start->str() == "return") {
        alive = false;
        return;
    }

    const Token* root = topExpression(start, semi);
    if (root)
        processExpression(root, state, f);
}

void Engine::invalidateAddress(const Token* addrExpr, LocalState& state)
{
    if (!addrExpr)
        return;
    const Token* inner = stripCasts(addrExpr);
    if (inner && inner->isUnaryOp("&"))
        inner = inner->astOperand1();
    if (!inner || !inner->varId()) {
        // Unknown address: every modelled local object may be affected.
        state.sig.clear();
        return;
    }
    const int id = inner->varId();
    state.sig.erase(id);
    for (auto it = state.alias.begin(); it != state.alias.end();) {
        if (it->second == id)
            it = state.alias.erase(it);
        else
            ++it;
    }
}

SigRecord* Engine::resolveSigObject(const Token* argExpr, LocalState& state)
{
    const Token* inner = stripCasts(argExpr);
    if (inner && inner->isUnaryOp("&"))
        inner = inner->astOperand1();
    if (!inner)
        return nullptr;

    int varId = inner->varId();
    if (!varId)
        return nullptr;

    if (mSigObjectVarIds.count(varId)) {
        auto it = state.sig.find(varId);
        return it == state.sig.end() ? nullptr : &it->second;
    }

    // Pointer alias to a sig object.
    auto aliasIt = state.alias.find(varId);
    if (aliasIt == state.alias.end())
        return nullptr;
    auto it = state.sig.find(aliasIt->second);
    return it == state.sig.end() ? nullptr : &it->second;
}

void Engine::processAssignment(const Token* assign, LocalState& state, const Function* f)
{
    const Token* lhs = assign->astOperand1();
    const Token* rhs = assign->astOperand2();
    if (!lhs)
        return;

    // Calls inside the RHS happen before the write and see the old state.
    if (rhs) {
        std::vector<const Token*> calls;
        collectCallNodes(rhs, calls);
        for (const Token* callParen : calls)
            recordCall(callParen, state, f);
    }

    // Function pointer variable (re)binding.
    if (lhs->varId() && (mFpVarIds.count(lhs->varId()))) {
        SymTargets targets = rhs ? resolveExpr(rhs, state) : SymTargets{};
        if (targets.empty())
            targets.unknown = true; // unmodelled source: unknown target
        state.fp[lhs->varId()] = targets;
        return;
    }

    // Pointer alias variable.
    if (lhs->varId() && lhs->variable() && lhs->variable()->isPointer()) {
        const int id = lhs->varId();
        state.aliasUnknown.erase(id);
        if (!rhs) {
            state.alias.erase(id);
            state.aliasUnknown.insert(id);
            return;
        }
        const Token* target = stripCasts(rhs);
        if (target && target->isUnaryOp("&") && target->astOperand1() &&
            target->astOperand1()->varId()) {
            state.alias[id] = target->astOperand1()->varId();
        } else if (target && target->varId()) {
            auto it = state.alias.find(target->varId());
            if (it != state.alias.end())
                state.alias[id] = it->second;
            else {
                state.alias.erase(id);
                state.aliasUnknown.insert(id);
            }
        } else {
            state.alias.erase(id);
            state.aliasUnknown.insert(id);
        }
        return;
    }

    // Member write obj.field = ... (possibly through a pointer alias).
    if (lhs->str() == ".") {
        handleFieldAssignment(assign, state, f);
        return;
    }

    // Whole struct assignment b = a.
    if (lhs->varId() && mSigObjectVarIds.count(lhs->varId())) {
        const int dst = lhs->varId();
        if (rhs && rhs->varId() && mSigObjectVarIds.count(rhs->varId())) {
            auto src = state.sig.find(rhs->varId());
            if (src != state.sig.end())
                state.sig[dst] = src->second;
            else
                state.sig[dst].invalidate();
        } else if (rhs && rhs->str() == "{") {
            SigRecord rec; // zero/aggregate initializer: null handlers, flags 0
            rec.flagsKnown = true;
            state.sig[dst] = rec;
        } else {
            state.sig[dst].invalidate();
        }
    }
}

// Part 6: field writes, call recording and POSIX registration handling.
#include "checkasyncsignal.h"


// Resolve a member-access lvalue to its sig object varId and field name.
static bool fieldLvalue(const Token* dot, int& objectVarId, std::string& field)
{
    if (!dot || dot->str() != ".")
        return false;
    const Token* object = dot->astOperand1();
    const Token* fieldTok = dot->astOperand2();
    if (!object || !fieldTok)
        return false;
    field = fieldTok->str();
    if (object->varId()) {
        objectVarId = object->varId();
        return true;
    }
    return false;
}


void Engine::handleFieldAssignment(const Token* assign, LocalState& state, const Function* f)
{
    (void)f;
    const Token* dot = assign->astOperand1();
    const Token* rhs = assign->astOperand2();
    int objectVarId = 0;
    std::string field;
    if (!fieldLvalue(dot, objectVarId, field)) {
        return;
    }

    // Through a pointer alias?
    auto aliasIt = state.alias.find(objectVarId);
    if (aliasIt != state.alias.end())
        objectVarId = aliasIt->second;

    if (!mSigObjectVarIds.count(objectVarId))
        return;

    SigRecord& rec = state.sig[objectVarId];
    SymTargets targets = rhs ? resolveExpr(rhs, state) : SymTargets{};
    if (targets.empty())
        targets.unknown = true;

    if (field == "sa_handler")
        rec.handler = targets;
    else if (field == "sa_sigaction")
        rec.sigaction = targets;
    else if (field == "sa_flags") {
        if (rhs && rhs->hasKnownIntValue()) {
            rec.flagsKnown = true;
            rec.flags = rhs->getKnownIntValue();
        } else {
            rec.flagsKnown = false;
        }
    }
}

void Engine::recordCall(const Token* callParen, LocalState& state, const Function* f)
{
    // The callee name/expression is astOperand1 of the call '('.
    const Token* calleeExpr = callParen->astOperand1();
    if (!calleeExpr)
        return;

    const std::vector<const Token*> rawArgs = getArguments(calleeExpr);
    Site site;
    site.tok = calleeExpr;
    site.callee = resolveExpr(calleeExpr, state);
    for (const Token* arg : rawArgs)
        site.args.push_back(resolveExpr(arg, state));

    // Confirm an async-signal-unsafe library call (a local function with a
    // body is always analysed from its real calls, never from the model).
    if (calleeExpr->isName() && !calleeExpr->varId()) {
        const Function* local = calleeExpr->function();
        if (!(local && local->hasBody())) {
            if (const bool* safe = mSettings.library.getAsyncSignalSafe(calleeExpr)) {
                if (!*safe)
                    mUnsafe[f].push_back(UnsafeHit{ calleeExpr, calleeExpr->str() });
            }
        }
    }

    if (isPosixSignal(calleeExpr)) {
        // signal(sig, handler): ignore SIG_DFL/SIG_IGN/null handlers.
        if (rawArgs.size() >= 2 && !isNullPointerConstant(rawArgs[1]) &&
            rawArgs[1]->str() != "SIG_DFL" && rawArgs[1]->str() != "SIG_IGN") {
            PendingRegistration pending;
            pending.regTok = calleeExpr;
            pending.owner = f;
            pending.handler = site.args[1];
            pending.viaSigaction = false;
            mPending.push_back(pending);
        }
        mSites[f].push_back(site);
        return;
    }

    if (isPosixSigaction(calleeExpr)) {
        if (rawArgs.size() >= 3) {
            const Token* act = rawArgs[1];
            const Token* oldact = rawArgs[2];
            // act == NULL: query only, no registration.
            if (!isNullPointerConstant(act)) {
                if (SigRecord* rec = resolveSigObject(act, state)) {
                    const auto addPending = [&](const SymTargets& targets) {
                        PendingRegistration pending;
                        pending.regTok = calleeExpr;
                        pending.owner = f;
                        pending.handler = targets;
                        pending.viaSigaction = true;
                        mPending.push_back(pending);
                    };
                    const bool saSiginfo =
                        mSaSiginfoKnown && rec->flagsKnown &&
                        ((rec->flags & mSaSiginfoMask) != 0);
                    if (mSaSiginfoKnown && rec->flagsKnown)
                        addPending(saSiginfo ? rec->sigaction : rec->handler);
                    else {
                        // Unknown flags: either member could be the active one.
                        addPending(rec->handler);
                        addPending(rec->sigaction);
                    }
                }
            }
            // oldact local object becomes unknown after the call.
            if (oldact && !isNullPointerConstant(oldact))
                invalidateAddress(oldact, state);
        }
        mSites[f].push_back(site);
        return;
    }

    // Any other call: passing a modifiable address to an unmodelled function
    // invalidates the precise facts about the pointed-to object.
    const Function* localCallee = calleeExpr->function();
    const bool unmodelled = !(localCallee && localCallee->hasBody());
    if (unmodelled) {
        for (const Token* arg : rawArgs) {
            const Token* e = stripCasts(arg);
            if (e && e->isUnaryOp("&") && e->astOperand1() && e->astOperand1()->varId())
                invalidateAddress(e, state);
        }
    }

    mSites[f].push_back(site);
}

// Part 7: call-graph traversal, callback binding, shortest-path selection.
#include "checkasyncsignal.h"


// Concrete (ground) targets: only local functions and an unknown flag.
struct Ground {
    std::set<const Function*> funcs;
    bool unknown = false;

    bool operator<(const Ground& o) const {
        if (unknown != o.unknown)
            return unknown < o.unknown;
        return funcs < o.funcs;
    }
    bool operator==(const Ground& o) const {
        return unknown == o.unknown && funcs == o.funcs;
    }
};

using Binding = std::map<int, Ground>; // callee parameter varId -> targets

struct GraphNode {
    GraphNode() = default;
    GraphNode(const Function* fn, Binding b) : function(fn), binding(std::move(b)) {}
    const Function* function = nullptr;
    Binding binding;

    bool operator<(const GraphNode& o) const {
        if (function != o.function)
            return function < o.function;
        return binding < o.binding;
    }
};

// Replace free callback parameters with their bound ground targets.
static Ground substitute(const SymTargets& t, const Binding& bind)
{
    Ground g;
    g.unknown = t.unknown;
    g.funcs.insert(t.funcs.begin(), t.funcs.end());
    for (int paramVarId : t.params) {
        auto it = bind.find(paramVarId);
        if (it == bind.end())
            g.unknown = true; // unbound callback parameter
        else {
            g.funcs.insert(it->second.funcs.begin(), it->second.funcs.end());
            g.unknown = g.unknown || it->second.unknown;
        }
    }
    return g;
}

// Deterministic source-order comparison, independent of pointer addresses.
static bool locationLess(const Token* a, const Token* b)
{
    if (!a || !b)
        return a < b;
    if (a->linenr() != b->linenr())
        return a->linenr() < b->linenr();
    if (a->column() != b->column())
        return a->column() < b->column();
    return a->str() < b->str();
}

static bool pathLess(const std::vector<const Token*>& a, const std::vector<const Token*>& b)
{
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (a[i] == b[i])
            continue;
        return locationLess(a[i], b[i]);
    }
    return a.size() < b.size();
}

// Phase A: reachable (function, binding) nodes over the whole translation unit.
std::set<GraphNode> Engine::reachableNodes() const
{
    std::deque<GraphNode> work;
    std::set<GraphNode> seen;
    for (const Function* f : mLocalFunctions) {
        GraphNode root{ f, {} };
        if (seen.insert(root).second)
            work.push_back(root);
    }

    while (!work.empty()) {
        const GraphNode node = work.front();
        work.pop_front();
        const Function* f = node.function;
        auto siteIt = mSites.find(f);
        if (siteIt == mSites.end())
            continue;
        for (const Site& site : siteIt->second) {
            const Ground calleeGround = substitute(site.callee, node.binding);
            for (const Function* g : calleeGround.funcs) {
                Binding nextBind;
                std::size_t pos = 0;
                for (const Variable& param : g->argumentList) {
                    if (pos < site.args.size()) {
                        const int pid = param.nameToken() ? param.nameToken()->varId() : 0;
                        if (pid)
                            nextBind[pid] = substitute(site.args[pos], node.binding);
                    }
                    ++pos;
                }
                GraphNode next{ g, std::move(nextBind) };
                if (seen.insert(next).second)
                    work.push_back(next);
            }
        }
    }
    return seen;
}

// Phase B: ground the symbolic pending registrations using the reachable nodes.
std::vector<Registration>
Engine::concreteRegistrations(const std::set<GraphNode>& nodes) const
{
    std::set<std::pair<const Token*, const Function*>> unique;
    std::vector<Registration> result;
    for (const PendingRegistration& pending : mPending) {
        for (const GraphNode& node : nodes) {
            if (node.function != pending.owner)
                continue;
            const Ground handlers = substitute(pending.handler, node.binding);
            for (const Function* h : handlers.funcs) {
                if (unique.emplace(pending.regTok, h).second)
                    result.emplace_back(pending.regTok, h, pending.viaSigaction);
            }
        }
    }
    return result;
}

std::vector<DangerousPath> Engine::findDangerousPaths() const
{
    const std::set<GraphNode> nodes = reachableNodes();
    const std::vector<Registration> registrations = concreteRegistrations(nodes);
    std::map<std::pair<const Token*, const Token*>, DangerousPath> best;

    for (const Registration& reg : registrations) {
        if (!reg.handler)
            continue;

        // BFS state: node plus the diagnostic token path so far.
        struct Frame {
            GraphNode node;
            std::vector<const Token*> path;
        };

        const Function* entry = reg.handler;
        std::vector<const Token*> prefix{ reg.regTok, entry->tokenDef };

        std::deque<Frame> queue;
        std::set<GraphNode> visited;
        GraphNode startNode{ entry, {} };
        queue.push_back(Frame{ startNode, prefix });
        visited.insert(startNode);

        while (!queue.empty()) {
            Frame frame = queue.front();
            queue.pop_front();
            const Function* f = frame.node.function;
            const Binding& bind = frame.node.binding;

            // Confirmed unsafe calls in this function are concrete endpoints.
            auto unsafeIt = mUnsafe.find(f);
            if (unsafeIt != mUnsafe.end()) {
                for (const UnsafeHit& hit : unsafeIt->second) {
                    DangerousPath dp;
                    dp.path = frame.path;
                    dp.path.push_back(hit.tok);
                    dp.unsafeTok = hit.tok;
                    dp.unsafeName = hit.name;
                    auto key = std::make_pair(reg.regTok, hit.tok);
                    auto existing = best.find(key);
                    if (existing == best.end() || pathLess(dp.path, existing->second.path))
                        best[key] = dp;
                }
            }

            // Expand local call sites in source order.
            auto siteIt = mSites.find(f);
            if (siteIt == mSites.end())
                continue;
            for (const Site& site : siteIt->second) {
                const Ground calleeGround = substitute(site.callee, bind);

                // Build the callee binding from positional arguments.
                for (const Function* g : calleeGround.funcs) {
                    Binding nextBind;
                    std::size_t pos = 0;
                    for (const Variable& param : g->argumentList) {
                        if (pos < site.args.size()) {
                            const int pid = param.nameToken() ? param.nameToken()->varId() : 0;
                            if (pid)
                                nextBind[pid] = substitute(site.args[pos], bind);
                        }
                        ++pos;
                    }
                    GraphNode next{ g, std::move(nextBind) };
                    if (visited.insert(next).second) {
                        Frame nf;
                        nf.node = next;
                        nf.path = frame.path;
                        nf.path.push_back(site.tok);
                        queue.push_back(std::move(nf));
                    }
                }
            }
        }
    }

    std::vector<DangerousPath> result;
    result.reserve(best.size());
    for (auto& kv : best)
        result.push_back(std::move(kv.second));
    std::sort(result.begin(), result.end(), [](const DangerousPath& a, const DangerousPath& b) {
        return pathLess(a.path, b.path);
    });
    return result;
}

// ---------------------------------------------------------------------------
// Public Analysis wrapper
// ---------------------------------------------------------------------------

Analysis::Analysis(const Tokenizer& tokenizer, const Settings& settings)
    : mImpl(new Engine(tokenizer, settings))
{
    mImpl->run();
}

Analysis::~Analysis() = default;

const std::vector<Registration>& Analysis::registrations() const
{
    return mImpl->registrations();
}

std::vector<DangerousPath> Analysis::findDangerousPaths() const
{
    return mImpl->findDangerousPaths();
}

} // namespace AsyncSignal

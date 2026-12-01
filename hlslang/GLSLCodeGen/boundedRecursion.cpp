// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

// Bounded-recursion lowering. See boundedRecursion.h for the high level
// description.
//
// Pipeline:
//   1. Analyze(): collect typed function definitions, build the resolved
//      overload call graph, compute strongly connected components, decide
//      which components are reachable recursive components, and validate the
//      reachable recursive subset.
//   2. The ordinary GLSL producer emits all non-recursive functions (and, for
//      now, the recursive ones too).
//   3. Finalize(): symbolically execute each function of each lowered
//      component into a flat state machine, emit one iterative dispatcher per
//      component, and rewrite the recursive functions' bodies into thin entry
//      wrappers around their dispatcher.
//
// Recursion edges never become GLSL calls, so the generated function call
// graph is acyclic. Every frame owns its parameters and locals, so recursion
// has ordinary by-value semantics.

#include "boundedRecursion.h"

#include "hlslCrossCompiler.h"
#include "glslFunction.h"
#include "glslSymbol.h"

#include "../Include/intermediate.h"
#include "../MachineIndependent/localintermediate.h"
#include "../MachineIndependent/SymbolTable.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Small type and formatting helpers
// ---------------------------------------------------------------------------

namespace {

struct ValueType
{
	TBasicType basic;
	int rows;
	bool isVoid;

	ValueType() : basic(EbtVoid), rows(1), isVoid(true) { }
	ValueType(TBasicType b, int r) : basic(b), rows(r), isVoid(false) { }

	bool operator==(const ValueType& o) const
	{
		if (isVoid != o.isVoid) return false;
		if (isVoid) return true;
		return basic == o.basic && rows == o.rows;
	}
	bool operator!=(const ValueType& o) const { return !(*this == o); }
};

std::string ToStd(const TString& s)
{
	return std::string(s.c_str());
}

bool IsValueBasic(TBasicType b)
{
	return b == EbtFloat || b == EbtInt || b == EbtBool;
}

bool IsSupportedValueType(const TType& t)
{
	if (t.isMatrix() || t.isArray())
		return false;
	if (!IsValueBasic(t.getBasicType()))
		return false;
	return t.getRowsCount() >= 1 && t.getRowsCount() <= 4;
}

ValueType TypeOf(const TType& t)
{
	if (t.getBasicType() == EbtVoid)
		return ValueType();
	return ValueType(t.getBasicType(), t.getRowsCount());
}

const char* TypeName(const ValueType& t)
{
	static const char* kFloat[5] = { "", "float", "vec2", "vec3", "vec4" };
	static const char* kInt[5] = { "", "int", "ivec2", "ivec3", "ivec4" };
	static const char* kBool[5] = { "", "bool", "bvec2", "bvec3", "bvec4" };
	if (t.isVoid) return "void";
	if (t.rows < 1 || t.rows > 4) return "float";
	switch (t.basic) {
	case EbtFloat: return kFloat[t.rows];
	case EbtInt:   return kInt[t.rows];
	case EbtBool:  return kBool[t.rows];
	default:       return "float";
	}
}

std::string ZeroLiteral(const ValueType& t)
{
	if (t.isVoid) return "";
	if (t.rows == 1) {
		switch (t.basic) {
		case EbtFloat: return "0.0";
		case EbtInt:   return "0";
		case EbtBool:  return "false";
		default:       return "0.0";
		}
	}
	if (t.basic == EbtFloat) return std::string(TypeName(t)) + "(0.0)";
	if (t.basic == EbtInt) return std::string(TypeName(t)) + "(0)";
	return std::string(TypeName(t)) + "(false)";
}

std::string OneLiteral(const ValueType& t)
{
	if (t.isVoid) return "1.0";
	if (t.basic == EbtInt) return "1";
	if (t.basic == EbtBool) return "true";
	if (t.rows > 1) return std::string(TypeName(t)) + "(1.0)";
	return "1.0";
}

std::string FormatFloat(float f)
{
	char buf[64];
	snprintf(buf, sizeof(buf), "%.7g", f);
	std::string s(buf);
	if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos)
		s += ".0";
	return s;
}

std::string IntStr(int v)
{
	char b[32];
	snprintf(b, sizeof(b), "%d", v);
	return std::string(b);
}

std::string JoinStrings(const std::vector<std::string>& v, const char* sep)
{
	std::string r;
	for (size_t i = 0; i < v.size(); ++i) {
		if (i) r += sep;
		r += v[i];
	}
	return r;
}

bool IsAssignmentOp(TOperator op)
{
	switch (op) {
	case EOpAssign: case EOpAddAssign: case EOpSubAssign: case EOpMulAssign:
	case EOpVectorTimesMatrixAssign: case EOpVectorTimesScalarAssign:
	case EOpMatrixTimesScalarAssign: case EOpMatrixTimesMatrixAssign:
	case EOpDivAssign: case EOpModAssign: case EOpAndAssign:
	case EOpInclusiveOrAssign: case EOpExclusiveOrAssign:
	case EOpLeftShiftAssign: case EOpRightShiftAssign:
		return true;
	default:
		return false;
	}
}

TOperator BaseAssignmentOp(TOperator op)
{
	switch (op) {
	case EOpAddAssign: return EOpAdd;
	case EOpSubAssign: return EOpSub;
	case EOpMulAssign: case EOpVectorTimesMatrixAssign:
	case EOpVectorTimesScalarAssign: case EOpMatrixTimesScalarAssign:
	case EOpMatrixTimesMatrixAssign: return EOpMul;
	case EOpDivAssign: return EOpDiv;
	case EOpModAssign: return EOpMod;
	case EOpAndAssign: return EOpAnd;
	case EOpInclusiveOrAssign: return EOpInclusiveOr;
	case EOpExclusiveOrAssign: return EOpExclusiveOr;
	case EOpLeftShiftAssign: return EOpLeftShift;
	case EOpRightShiftAssign: return EOpRightShift;
	default: return EOpAssign;
	}
}

bool IsIncrementOp(TOperator op)
{
	return op == EOpPreIncrement || op == EOpPostIncrement ||
	       op == EOpPreDecrement || op == EOpPostDecrement;
}

bool IsSupportedBinaryOp(TOperator op)
{
	switch (op) {
	case EOpAdd: case EOpSub: case EOpMul: case EOpDiv: case EOpMod:
	case EOpEqual: case EOpNotEqual: case EOpVectorEqual: case EOpVectorNotEqual:
	case EOpLessThan: case EOpGreaterThan: case EOpLessThanEqual: case EOpGreaterThanEqual:
	case EOpVectorTimesScalar: case EOpVectorTimesMatrix: case EOpMatrixTimesVector:
	case EOpMatrixTimesScalar: case EOpMatrixTimesMatrix:
	case EOpLogicalOr: case EOpLogicalAnd: case EOpLogicalXor:
		return true;
	default:
		return false;
	}
}

bool IsSupportedUnaryOp(TOperator op)
{
	switch (op) {
	case EOpNegative: case EOpLogicalNot: case EOpVectorLogicalNot:
	case EOpConvIntToBool: case EOpConvFloatToBool:
	case EOpConvBoolToFloat: case EOpConvIntToFloat:
	case EOpConvFloatToInt: case EOpConvBoolToInt:
	case EOpRadians: case EOpDegrees: case EOpSin: case EOpCos: case EOpTan:
	case EOpAsin: case EOpAcos: case EOpAtan:
	case EOpExp: case EOpLog: case EOpExp2: case EOpLog2: case EOpLog10:
	case EOpSqrt: case EOpInverseSqrt:
	case EOpAbs: case EOpSign: case EOpFloor: case EOpCeil: case EOpFract:
	case EOpLength: case EOpNormalize: case EOpSaturate:
	case EOpRound: case EOpTrunc:
	case EOpAny: case EOpAll:
	case EOpPreIncrement: case EOpPostIncrement:
	case EOpPreDecrement: case EOpPostDecrement:
		return true;
	default:
		return false;
	}
}

bool IsSupportedAggregateBuiltin(TOperator op)
{
	switch (op) {
	case EOpPow: case EOpAtan2:
	case EOpMin: case EOpMax: case EOpClamp: case EOpMix:
	case EOpStep: case EOpSmoothStep:
	case EOpDistance: case EOpDot: case EOpCross:
	case EOpFaceForward: case EOpReflect: case EOpRefract:
	case EOpLdexp:
		return true;
	default:
		return false;
	}
}

bool IsConstructorOp(TOperator op)
{
	switch (op) {
	case EOpConstructFloat: case EOpConstructBool:
	case EOpConstructVec2: case EOpConstructVec3: case EOpConstructVec4:
	case EOpConstructBVec2: case EOpConstructBVec3: case EOpConstructBVec4:
	case EOpConstructInt:
	case EOpConstructIVec2: case EOpConstructIVec3: case EOpConstructIVec4:
		return true;
	default:
		return false;
	}
}

// Reads a direct vector swizzle (aggregate of integer constants).
bool ReadSwizzle(TIntermNode* n, std::vector<int>& out)
{
	if (!n)
		return false;
	if (TIntermAggregate* a = n->getAsAggregate()) {
		TNodeArray& nodes = a->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i) {
			TIntermConstant* c = nodes[i]->getAsConstant();
			if (!c)
				return false;
			out.push_back(c->toInt(0));
		}
		return !out.empty();
	}
	return false;
}

bool SubtreeHasEffect(TIntermNode* n)
{
	if (!n)
		return false;
	if (TIntermAggregate* a = n->getAsAggregate()) {
		if (a->getOp() == EOpFunctionCall)
			return true;
		TNodeArray& nodes = a->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			if (SubtreeHasEffect(nodes[i]))
				return true;
		return false;
	}
	if (TIntermBinary* b = n->getAsBinaryNode()) {
		if (IsAssignmentOp(b->getOp()))
			return true;
		return SubtreeHasEffect(b->getLeft()) || SubtreeHasEffect(b->getRight());
	}
	if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n))
		return IsIncrementOp(u->getOp()) || SubtreeHasEffect(u->getOperand());
	if (TIntermSelection* s = n->getAsSelectionNode())
		return SubtreeHasEffect(s->getCondition()) || SubtreeHasEffect(s->getTrueBlock()) || SubtreeHasEffect(s->getFalseBlock());
	if (dynamic_cast<TIntermLoop*>(n) != 0)
		return true; // loops are statements; never treat as pure
	if (TIntermBranch* br = dynamic_cast<TIntermBranch*>(n))
		return SubtreeHasEffect(br->getExpression());
	if (TIntermDeclaration* d = n->getAsDeclaration())
		return SubtreeHasEffect(d->getDeclaration());
	return false;
}


} // namespace

// ---------------------------------------------------------------------------
// Collected definition data (declared in the header)
// ---------------------------------------------------------------------------

namespace BoundedRecursionDetail {

struct ParamRec
{
	int id;
	std::string name;
	ValueType type;
	TQualifier qualifier;

	ParamRec() : id(-1), qualifier(EvqIn) { }
};

struct FuncRec
{
	std::string mangled;
	std::string plain;
	std::string emitName;
	ValueType ret;
	std::vector<ParamRec> params;
	std::vector<TIntermNode*> body;
	TIntermAggregate* node;

	std::vector<int> callees;
	int comp;
	bool reachable;
	bool lowered;
	GlslFunction* glsl;

	FuncRec()
	: node(0), comp(-1), reachable(false), lowered(false), glsl(0)
	{ }
};

} // namespace BoundedRecursionDetail

using namespace BoundedRecursionDetail;

// ---------------------------------------------------------------------------
// Analysis and validation
// ---------------------------------------------------------------------------

void BoundedRecursionState::error(const TSourceLoc& line, const std::string& msg)
{
	failed = true;
	if (infoSink)
		infoSink->info.message(EPrefixError, msg.c_str(), line);
}

void BoundedRecursionState::errorNode(const TIntermNode* n, const std::string& msg)
{
	error(n ? n->getLine() : gNullSourceLoc, msg);
}

void BoundedRecursionState::collectFunctions(TIntermNode* root)
{
	TIntermAggregate* seq = root ? root->getAsAggregate() : 0;
	if (!seq)
		return;

	TNodeArray& nodes = seq->getNodes();
	for (size_t i = 0; i < nodes.size(); ++i) {
		TIntermAggregate* a = nodes[i]->getAsAggregate();
		if (!a || a->getOp() != EOpFunction)
			continue;

		FuncRec f;
		f.node = a;
		f.mangled = ToStd(a->getName());
		f.plain = ToStd(a->getPlainName());
		if (f.plain.empty())
			f.plain = ToStd(a->getName());
		f.ret = TypeOf(a->getType());

		TNodeArray& fnodes = a->getNodes();
		for (size_t j = 0; j < fnodes.size(); ++j) {
			TIntermAggregate* sub = fnodes[j]->getAsAggregate();
			if (sub && sub->getOp() == EOpParameters) {
				TNodeArray& pnodes = sub->getNodes();
				for (size_t k = 0; k < pnodes.size(); ++k) {
					TIntermSymbol* sym = pnodes[k]->getAsSymbolNode();
					if (!sym)
						continue;
					ParamRec p;
					p.id = sym->getId();
					p.name = ToStd(sym->getSymbol());
					p.type = TypeOf(sym->getType());
					p.qualifier = sym->getQualifier();
					f.params.push_back(p);
				}
			} else if (sub && sub->getOp() == EOpSequence) {
				TNodeArray& bnodes = sub->getNodes();
				for (size_t k = 0; k < bnodes.size(); ++k)
					f.body.push_back(bnodes[k]);
			} else if (j > 0 && fnodes[j] != 0) {
				f.body.push_back(fnodes[j]);
			}
		}

		if (funcIndex.find(f.mangled) != funcIndex.end()) {
			errorNode(a, "bounded recursion: duplicate resolved function identity '" + f.mangled + "'");
			continue;
		}
		int idx = (int)funcs.size();
		funcs.push_back(f);
		funcIndex[f.mangled] = idx;
	}

	for (size_t i = 0; i < funcs.size(); ++i) {
		if (funcs[i].plain == "xlat_main")
			entryIndex = (int)i;
	}
}

namespace {

void CollectCallNodes(TIntermNode* n, std::vector<TIntermAggregate*>& out)
{
	if (!n)
		return;
	if (TIntermAggregate* a = n->getAsAggregate()) {
		if (a->getOp() == EOpFunctionCall)
			out.push_back(a);
		TNodeArray& nodes = a->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			CollectCallNodes(nodes[i], out);
		return;
	}
	if (TIntermBinary* b = n->getAsBinaryNode()) {
		CollectCallNodes(b->getLeft(), out);
		CollectCallNodes(b->getRight(), out);
		return;
	}
	if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n)) {
		CollectCallNodes(u->getOperand(), out);
		return;
	}
	if (TIntermSelection* s = n->getAsSelectionNode()) {
		CollectCallNodes(s->getCondition(), out);
		CollectCallNodes(s->getTrueBlock(), out);
		CollectCallNodes(s->getFalseBlock(), out);
		return;
	}
	if (TIntermLoop* l = dynamic_cast<TIntermLoop*>(n)) {
		CollectCallNodes(l->getCondition(), out);
		CollectCallNodes(l->getBody(), out);
		CollectCallNodes(l->getExpression(), out);
		return;
	}
	if (TIntermBranch* br = dynamic_cast<TIntermBranch*>(n)) {
		CollectCallNodes(br->getExpression(), out);
		return;
	}
	if (TIntermDeclaration* d = n->getAsDeclaration()) {
		CollectCallNodes(d->getDeclaration(), out);
		return;
	}
}

} // namespace

void BoundedRecursionState::buildCallGraph()
{
	for (size_t i = 0; i < funcs.size(); ++i) {
		std::vector<TIntermAggregate*> calls;
		for (size_t k = 0; k < funcs[i].body.size(); ++k)
			CollectCallNodes(funcs[i].body[k], calls);
		for (size_t c = 0; c < calls.size(); ++c) {
			std::map<std::string, int>::iterator it = funcIndex.find(ToStd(calls[c]->getName()));
			if (it != funcIndex.end())
				funcs[i].callees.push_back(it->second);
		}
	}
}

void BoundedRecursionState::computeSCC()
{
	int n = (int)funcs.size();
	compOfFunc.assign(n, -1);
	std::vector<int> index(n, -1), low(n, 0), stack;
	std::vector<bool> onStack(n, false);
	std::vector<int> compSizes;
	int nextIndex = 0;
	int nextComp = 0;

	struct Frame { int v; size_t child; };
	for (int root = 0; root < n; ++root) {
		if (index[root] != -1)
			continue;
		std::vector<Frame> st;
		Frame f0 = { root, 0 };
		st.push_back(f0);
		index[root] = low[root] = nextIndex++;
		stack.push_back(root);
		onStack[root] = true;

		while (!st.empty()) {
			Frame& fr = st.back();
			int v = fr.v;
			if (fr.child < funcs[v].callees.size()) {
				int w = funcs[v].callees[fr.child++];
				if (index[w] == -1) {
					index[w] = low[w] = nextIndex++;
					stack.push_back(w);
					onStack[w] = true;
					Frame fw = { w, 0 };
					st.push_back(fw);
				} else if (onStack[w]) {
					low[v] = std::min(low[v], index[w]);
				}
			} else {
				if (low[v] == index[v]) {
					int comp = nextComp++;
					int size = 0;
					for (;;) {
						int w = stack.back();
						stack.pop_back();
						onStack[w] = false;
						compOfFunc[w] = comp;
						++size;
						if (w == v)
							break;
					}
					compSizes.push_back(size);
				}
				st.pop_back();
				if (!st.empty()) {
					int pv = st.back().v;
					low[pv] = std::min(low[pv], low[v]);
				}
			}
		}
	}

	compRecursive.assign(nextComp, false);
	for (int c = 0; c < nextComp; ++c)
		compRecursive[c] = compSizes[c] > 1;
	for (int v = 0; v < n; ++v) {
		for (size_t k = 0; k < funcs[v].callees.size(); ++k) {
			if (funcs[v].callees[k] == v)
				compRecursive[compOfFunc[v]] = true;
		}
	}
}

void BoundedRecursionState::computeReachability()
{
	if (entryIndex < 0)
		return;
	std::vector<int> queue;
	queue.push_back(entryIndex);
	funcs[entryIndex].reachable = true;
	for (size_t qi = 0; qi < queue.size(); ++qi) {
		int v = queue[qi];
		for (size_t k = 0; k < funcs[v].callees.size(); ++k) {
			int w = funcs[v].callees[k];
			if (!funcs[w].reachable) {
				funcs[w].reachable = true;
				queue.push_back(w);
			}
		}
	}
}

bool BoundedRecursionState::isLoweredFunc(int fi) const
{
	return funcs[fi].reachable && compRecursive[compOfFunc[fi]];
}

std::vector<int> BoundedRecursionState::loweredComponents() const
{
	std::set<int> comps;
	for (size_t i = 0; i < funcs.size(); ++i) {
		if (isLoweredFunc((int)i))
			comps.insert(compOfFunc[i]);
	}
	return std::vector<int>(comps.begin(), comps.end());
}

// --- validation ------------------------------------------------------------

void BoundedRecursionState::validateFunc(int fi, bool& ok)
{
	FuncRec& f = funcs[fi];
	if (f.ret.isVoid) {
		errorNode(f.node, "bounded recursion: recursive function '" + f.plain + "' must return a value");
		ok = false;
		return;
	}
	if (!IsValueBasic(f.ret.basic)) {
		errorNode(f.node, "bounded recursion: unsupported return type of recursive function '" + f.plain + "'");
		ok = false;
	}
	for (size_t i = 0; i < f.params.size(); ++i) {
		if (f.params[i].qualifier != EvqIn && f.params[i].qualifier != EvqConst) {
			errorNode(f.node, "bounded recursion: out/inout parameters are not supported in recursive components");
			ok = false;
		}
		if (!IsValueBasic(f.params[i].type.basic)) {
			errorNode(f.node, "bounded recursion: unsupported parameter type in recursive function '" + f.plain + "'");
			ok = false;
		}
	}
	for (size_t i = 0; i < f.body.size(); ++i)
		validateStmt(f.body[i], fi, ok);
}

void BoundedRecursionState::validateStmt(TIntermNode* n, int fi, bool& ok)
{
	if (!n)
		return;
	if (n->getAsSymbolNode())
		return;
	if (TIntermDeclaration* d = n->getAsDeclaration()) {
		if (d->isArray()) {
			errorNode(d, "bounded recursion: arrays are not supported in reachable recursive code");
			ok = false;
		}
		if (!d->isArray() && !IsSupportedValueType(*d->getTypePointer())) {
			errorNode(d, "bounded recursion: unsupported local variable type in reachable recursive code");
			ok = false;
		}
		validateExpr(d->getDeclaration(), fi, ok);
		return;
	}
	if (TIntermSelection* s = n->getAsSelectionNode()) {
		if (s->getBasicType() == EbtVoid) {
			validateExpr(s->getCondition()->getAsTyped(), fi, ok);
			validateStmt(s->getTrueBlock(), fi, ok);
			validateStmt(s->getFalseBlock(), fi, ok);
			return;
		}
		validateExpr(n->getAsTyped(), fi, ok);
		return;
	}
	if (TIntermLoop* l = dynamic_cast<TIntermLoop*>(n)) {
		validateExpr(l->getCondition(), fi, ok);
		validateExpr(l->getExpression(), fi, ok);
		validateStmt(l->getBody(), fi, ok);
		return;
	}
	if (TIntermBranch* b = dynamic_cast<TIntermBranch*>(n)) {
		if (b->getFlowOp() == EOpKill) {
			errorNode(b, "bounded recursion: discard is not supported in reachable recursive code");
			ok = false;
		}
		validateExpr(b->getExpression(), fi, ok);
		return;
	}
	if (TIntermAggregate* a = n->getAsAggregate()) {
		if (a->getOp() == EOpSequence) {
			TNodeArray& nodes = a->getNodes();
			for (size_t i = 0; i < nodes.size(); ++i)
				validateStmt(nodes[i], fi, ok);
			return;
		}
	}
	if (TIntermBinary* bin = n->getAsBinaryNode()) {
		if (IsAssignmentOp(bin->getOp())) {
			validateAssignment(bin, fi, ok);
			return;
		}
	}
	if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n)) {
		if (IsIncrementOp(u->getOp())) {
			validateLValue(u->getOperand(), fi, ok);
			return;
		}
	}
	validateExpr(n->getAsTyped(), fi, ok);
}

void BoundedRecursionState::validateAssignment(TIntermBinary* b, int fi, bool& ok)
{
	if (!validateLValue(b->getLeft(), fi, ok))
		return;
	validateExpr(b->getRight(), fi, ok);
	TOperator op = b->getOp();
	if (op != EOpAssign && !IsSupportedBinaryOp(BaseAssignmentOp(op))) {
		errorNode(b, "bounded recursion: unsupported compound assignment in reachable recursive code");
		ok = false;
	}
	if (op == EOpModAssign && b->getLeft()->getBasicType() == EbtInt) {
		errorNode(b, "bounded recursion: integer modulo is not supported in reachable recursive code");
		ok = false;
	}
}

bool BoundedRecursionState::validateLValue(TIntermTyped* e, int fi, bool& ok)
{
	if (!e) {
		ok = false;
		return false;
	}
	if (TIntermSymbol* s = e->getAsSymbolNode()) {
		if (s->isGlobal()) {
			errorNode(s, "bounded recursion: writes to globals are not supported in reachable recursive code");
			ok = false;
			return false;
		}
		return true;
	}
	if (TIntermBinary* b = e->getAsBinaryNode()) {
		if (b->getOp() == EOpVectorSwizzle) {
			validateExpr(b->getLeft(), fi, ok);
			return ok;
		}
		if (b->getOp() == EOpIndexDirect || b->getOp() == EOpIndexIndirect) {
			validateExpr(b->getLeft(), fi, ok);
			validateExpr(b->getRight(), fi, ok);
			return ok;
		}
	}
	errorNode(e, "bounded recursion: unsupported assignment target in reachable recursive code");
	ok = false;
	return false;
}

void BoundedRecursionState::validateExpr(TIntermTyped* e, int fi, bool& ok)
{
	if (!e)
		return;
	if (e->isArray()) {
		errorNode(e, "bounded recursion: arrays are not supported in reachable recursive code");
		ok = false;
		return;
	}
	if (e->isMatrix()) {
		errorNode(e, "bounded recursion: matrices are not supported in reachable recursive code");
		ok = false;
		return;
	}
	if (e->getBasicType() != EbtVoid && !IsSupportedValueType(e->getType())) {
		errorNode(e, "bounded recursion: unsupported expression type (structs and samplers are not supported in recursive code)");
		ok = false;
		return;
	}

	if (TIntermSymbol* s = e->getAsSymbolNode()) {
		TQualifier q = s->getQualifier();
		if (s->isGlobal() && q != EvqUniform && q != EvqConst) {
			errorNode(s, "bounded recursion: mutable globals are not supported in reachable recursive code");
			ok = false;
		}
		return;
	}
	if (e->getAsConstant())
		return;
	if (TIntermBinary* b = e->getAsBinaryNode()) {
		if (IsAssignmentOp(b->getOp())) {
			validateAssignment(b, fi, ok);
			return;
		}
		if (b->getOp() == EOpVectorSwizzle) {
			validateExpr(b->getLeft(), fi, ok);
			return;
		}
		if (b->getOp() == EOpIndexDirect || b->getOp() == EOpIndexIndirect) {
			validateExpr(b->getLeft(), fi, ok);
			validateExpr(b->getRight(), fi, ok);
			return;
		}
		if (!IsSupportedBinaryOp(b->getOp())) {
			errorNode(b, "bounded recursion: unsupported operator in reachable recursive code");
			ok = false;
			return;
		}
		if (b->getOp() == EOpMod && b->getBasicType() == EbtInt) {
			errorNode(b, "bounded recursion: integer modulo is not supported in reachable recursive code");
			ok = false;
		}
		validateExpr(b->getLeft(), fi, ok);
		validateExpr(b->getRight(), fi, ok);
		return;
	}
	if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(e)) {
		if (!IsSupportedUnaryOp(u->getOp())) {
			errorNode(u, "bounded recursion: unsupported unary operator in reachable recursive code");
			ok = false;
			return;
		}
		if (IsIncrementOp(u->getOp()))
			validateLValue(u->getOperand(), fi, ok);
		else
			validateExpr(u->getOperand(), fi, ok);
		return;
	}
	if (TIntermSelection* s = e->getAsSelectionNode()) {
		if (s->getCondition()->getAsTyped() && s->getCondition()->getAsTyped()->isVector()) {
			errorNode(s, "bounded recursion: vector conditional expressions are not supported in reachable recursive code");
			ok = false;
			return;
		}
		validateExpr(s->getCondition()->getAsTyped(), fi, ok);
		validateExpr(s->getTrueBlock() ? s->getTrueBlock()->getAsTyped() : 0, fi, ok);
		validateExpr(s->getFalseBlock() ? s->getFalseBlock()->getAsTyped() : 0, fi, ok);
		return;
	}
	if (TIntermAggregate* a = e->getAsAggregate()) {
		TOperator op = a->getOp();
		if (op == EOpFunctionCall) {
			validateCall(a, fi, ok);
			return;
		}
		if (op == EOpComma) {
			TNodeArray& nodes = a->getNodes();
			for (size_t i = 0; i < nodes.size(); ++i)
				validateExpr(nodes[i]->getAsTyped(), fi, ok);
			return;
		}
		if (IsConstructorOp(op) || IsSupportedAggregateBuiltin(op)) {
			TNodeArray& nodes = a->getNodes();
			for (size_t i = 0; i < nodes.size(); ++i)
				validateExpr(nodes[i]->getAsTyped(), fi, ok);
			return;
		}
		errorNode(a, "bounded recursion: unsupported call or construct in reachable recursive code");
		ok = false;
		return;
	}
	errorNode(e, "bounded recursion: unsupported expression in reachable recursive code");
	ok = false;
}

void BoundedRecursionState::validateCall(TIntermAggregate* call, int fi, bool& ok)
{
	std::string target = ToStd(call->getName());
	std::map<std::string, int>::iterator it = funcIndex.find(target);
	if (it == funcIndex.end()) {
		errorNode(call, "bounded recursion: unresolved function call '" + ToStd(call->getPlainName()) + "'");
		ok = false;
		return;
	}
	FuncRec& callee = funcs[it->second];
	if (callee.ret.isVoid) {
		errorNode(call, "bounded recursion: call to void function '" + callee.plain + "' is not supported in reachable recursive code");
		ok = false;
		return;
	}
	if (!IsValueBasic(callee.ret.basic)) {
		errorNode(call, "bounded recursion: call with unsupported return type in reachable recursive code");
		ok = false;
	}
	for (size_t i = 0; i < call->getNodes().size(); ++i)
		validateExpr(call->getNodes()[i]->getAsTyped(), fi, ok);
}

void BoundedRecursionState::checkCalleeInterfaces(bool& ok)
{
	std::set<int> checked;
	for (size_t i = 0; i < funcs.size(); ++i) {
		if (!isLoweredFunc((int)i))
			continue;
		for (size_t c = 0; c < funcs[i].callees.size(); ++c) {
			int ci = funcs[i].callees[c];
			if (!checked.insert(ci).second)
				continue;
			FuncRec& callee = funcs[ci];
			for (size_t p = 0; p < callee.params.size(); ++p) {
				if (callee.params[p].qualifier != EvqIn && callee.params[p].qualifier != EvqConst) {
					errorNode(callee.node, "bounded recursion: out/inout parameters are not supported in recursive components");
					ok = false;
				}
				if (!IsValueBasic(callee.params[p].type.basic)) {
					errorNode(callee.node, "bounded recursion: unsupported parameter type of a function called from a recursive component");
					ok = false;
				}
			}
			if (!callee.ret.isVoid && !IsValueBasic(callee.ret.basic)) {
				errorNode(callee.node, "bounded recursion: unsupported return type of a function called from a recursive component");
				ok = false;
			}
		}
	}
}

bool BoundedRecursionState::validateAll()
{
	bool ok = true;
	for (size_t i = 0; i < funcs.size(); ++i) {
		if (isLoweredFunc((int)i)) {
			funcs[i].lowered = true;
			hasLowered = true;
			validateFunc((int)i, ok);
		}
	}
	checkCalleeInterfaces(ok);
	return ok && !failed;
}

bool BoundedRecursionState::Analyze(TIntermNode* root, EShLanguage language, const char* entryPoint,
                                    ETargetVersion targetVersion, TInfoSink& sink)
{
	(void)entryPoint;
	infoSink = &sink;
	if (language != EShLangFragment) {
		error(gNullSourceLoc, "bounded recursion: only fragment shaders are supported");
		return false;
	}
	if (targetVersion != ETargetGLSL_120) {
		error(gNullSourceLoc, "bounded recursion: only ETargetGLSL_120 is supported");
		return false;
	}
	if (maxDepth < 1 || maxDepth > 64) {
		error(gNullSourceLoc, "bounded recursion: maxDepth must be in [1,64]");
		return false;
	}

	collectFunctions(root);
	if (entryIndex < 0) {
		error(gNullSourceLoc, "bounded recursion: failed to find fragment entry point 'main'");
		return false;
	}

	buildCallGraph();
	computeSCC();
	computeReachability();

	if (isLoweredFunc(entryIndex)) {
		errorNode(funcs[entryIndex].node, "bounded recursion: the fragment entry point is recursive, which is not supported");
		return false;
	}
	if (!validateAll())
		return false;

	// Same-named overloads of recursive functions would collide in GLSL, so
	// give every lowered function a unique GLSL name before the ordinary
	// producer runs. Mutating the AST here keeps prototypes, the entry body and
	// every call site consistent; resolution still uses the mangled name.
	for (size_t i = 0; i < funcs.size(); ++i) {
		if (!funcs[i].lowered)
			continue;
		std::stringstream n;
		n << "xlr_" << funcs[i].plain << "_" << i;
		funcs[i].emitName = n.str();
		if (funcs[i].node)
			funcs[i].node->setPlainName(TString(funcs[i].emitName.c_str()));
	}
	// Rewrite all call sites that target a lowered function.
	for (size_t i = 0; i < funcs.size(); ++i) {
		std::vector<TIntermAggregate*> calls;
		for (size_t k = 0; k < funcs[i].body.size(); ++k)
			CollectCallNodes(funcs[i].body[k], calls);
		for (size_t c = 0; c < calls.size(); ++c) {
			std::map<std::string, int>::iterator it = funcIndex.find(ToStd(calls[c]->getName()));
			if (it != funcIndex.end() && funcs[it->second].lowered)
				calls[c]->setPlainName(TString(funcs[it->second].emitName.c_str()));
		}
	}
	return true;
}

// ---------------------------------------------------------------------------
// ComponentLowerer: flatten one recursive component into a state machine.
// ---------------------------------------------------------------------------

namespace BoundedRecursionDetail {

struct ComponentLowerer
{
	BoundedRecursionState* state;
	int comp;
	int maxDepth;
	TInfoSink* sink;
	GlslFunction* globalFunc;

	std::vector<std::string> blocks;
	std::stringstream decls;
	std::set<std::string> runCallees;

	struct FnCtx
	{
		int fi;
		FuncRec* func;
		GlslFunction* glsl;
		std::map<int, std::string> slotBase;
		std::map<int, ValueType> slotType;
		std::map<int, std::string> paramName;
		int tempCounter;
		int entryState;
		int endState;
		std::vector<int> breakStack;
		std::vector<int> continueStack;
		std::string retName;

		FnCtx() : fi(-1), func(0), glsl(0), tempCounter(0), entryState(-1), endState(-1) { }
	};

	FnCtx* cur;

	ComponentLowerer(BoundedRecursionState* s, int c)
	: state(s), comp(c), maxDepth(s->maxDepth), sink(s->infoSink), globalFunc(0), cur(0)
	{
	}

	// --- naming -------------------------------------------------------
	std::string prefix() const { return "xlr_c" + IntStr(comp); }
	std::string stName() const { return prefix() + "_st"; }
	std::string depName() const { return prefix() + "_dep"; }
	std::string slotBaseName(int fi, int symId) const
	{
		return prefix() + "_f" + IntStr(fi) + "_v" + IntStr(symId);
	}
	std::string tempBaseName(int fi, int k) const
	{
		return prefix() + "_f" + IntStr(fi) + "_t" + IntStr(k);
	}
	std::string retNameFor(int fi) const { return prefix() + "_f" + IntStr(fi) + "_ret"; }
	std::string runName() const { return prefix() + "_run"; }
	std::string emitNameFor(int fi) const
	{
		std::stringstream s;
		s << "xlr_" << state->funcs[fi].plain << "_" << fi;
		return s.str();
	}

	// --- blocks -------------------------------------------------------
	int newBlock()
	{
		blocks.push_back(std::string());
		return (int)blocks.size() - 1;
	}
	void emit(int blk, const std::string& line)
	{
		blocks[blk] += "            " + line + "\n";
	}
	void emitGoto(int blk, int target)
	{
		emit(blk, stName() + "[d] = " + IntStr(target) + ";");
	}
	void emitBranch(int blk, const std::string& cond, int t, int f)
	{
		emit(blk, "if (" + cond + ") { " + stName() + "[d] = " + IntStr(t) + "; } else { " + stName() + "[d] = " + IntStr(f) + "; }");
	}
	void emitPop(int blk)
	{
		emit(blk, depName() + " = " + depName() + " - 1;");
		emit(blk, "xlr_bounded_frames = xlr_bounded_frames - 1;");
	}

	// --- helpers ------------------------------------------------------
	void declareArray(const std::string& name, const ValueType& t)
	{
		decls << TypeName(t) << " " << name << "[" << maxDepth << "];\n";
	}
	std::string newTemp(const ValueType& t)
	{
		int k = cur->tempCounter++;
		std::string base = tempBaseName(cur->fi, k);
		declareArray(base, t);
		return base + "[d]";
	}
	std::string slotAccess(int symId)
	{
		std::map<int, std::string>::iterator it = cur->slotBase.find(symId);
		if (it == cur->slotBase.end())
			return "";
		return it->second + "[d]";
	}
	std::string slotWrite(int fi, int symId, const std::string& index)
	{
		return slotBaseName(fi, symId) + "[" + index + "]";
	}

	bool fail(const TIntermNode* n, const std::string& msg)
	{
		if (sink)
			sink->info.message(EPrefixError, msg.c_str(), n ? n->getLine() : gNullSourceLoc);
		return false;
	}

	std::string globalSymbol(int symId, const std::string& fallback)
	{
		if (globalFunc && globalFunc->hasSymbol(symId))
			return globalFunc->getSymbol(symId).getName(false);
		for (size_t i = 0; i < state->funcs.size(); ++i) {
			if (state->funcs[i].glsl && state->funcs[i].glsl->hasSymbol(symId))
				return state->funcs[i].glsl->getSymbol(symId).getName(true);
		}
		return fallback;
	}

	// --- preparation --------------------------------------------------
	bool prepare(int fi)
	{
		FuncRec& f = state->funcs[fi];
		if (!f.glsl)
			return fail(f.node, "bounded recursion: internal error: missing GLSL function for '" + f.plain + "'");

		FnCtx ctx;
		ctx.fi = fi;
		ctx.func = &f;
		ctx.glsl = f.glsl;
		ctx.tempCounter = 0;
		ctx.retName = retNameFor(fi);

		for (size_t i = 0; i < f.params.size(); ++i) {
			const ParamRec& p = f.params[i];
			std::string base = slotBaseName(fi, p.id);
			ctx.slotBase[p.id] = base;
			ctx.slotType[p.id] = p.type;
			declareArray(base, p.type);
			std::string pname = p.name;
			if (f.glsl->hasSymbol(p.id))
				pname = f.glsl->getSymbol(p.id).getName(true);
			ctx.paramName[p.id] = pname;
		}

		collectLocals(f.body, ctx);
		decls << TypeName(f.ret) << " " << ctx.retName << ";\n";

		ctx.entryState = newBlock();
		ctx.endState = newBlock();
		entryStates[fi] = ctx.entryState;
		ctxs[fi] = ctx;
		return true;
	}

	void collectLocals(const std::vector<TIntermNode*>& body, FnCtx& ctx)
	{
		struct Walker {
			static void walk(TIntermNode* n, std::set<int>& seen, std::vector<TIntermSymbol*>& out)
			{
				if (!n)
					return;
				if (TIntermSymbol* s = n->getAsSymbolNode()) {
					if (!s->isGlobal() && seen.insert(s->getId()).second)
						out.push_back(s);
					return;
				}
				if (TIntermAggregate* a = n->getAsAggregate()) {
					TNodeArray& nodes = a->getNodes();
					for (size_t i = 0; i < nodes.size(); ++i)
						walk(nodes[i], seen, out);
					return;
				}
				if (TIntermBinary* b = n->getAsBinaryNode()) {
					walk(b->getLeft(), seen, out);
					walk(b->getRight(), seen, out);
					return;
				}
				if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n)) {
					walk(u->getOperand(), seen, out);
					return;
				}
				if (TIntermSelection* s = n->getAsSelectionNode()) {
					walk(s->getCondition(), seen, out);
					walk(s->getTrueBlock(), seen, out);
					walk(s->getFalseBlock(), seen, out);
					return;
				}
				if (TIntermLoop* l = dynamic_cast<TIntermLoop*>(n)) {
					walk(l->getCondition(), seen, out);
					walk(l->getBody(), seen, out);
					walk(l->getExpression(), seen, out);
					return;
				}
				if (TIntermBranch* br = dynamic_cast<TIntermBranch*>(n)) {
					walk(br->getExpression(), seen, out);
					return;
				}
				if (TIntermDeclaration* d = n->getAsDeclaration()) {
					walk(d->getDeclaration(), seen, out);
					return;
				}
			}
		};

		std::set<int> seen;
		for (size_t i = 0; i < ctx.func->params.size(); ++i)
			seen.insert(ctx.func->params[i].id);
		std::vector<TIntermSymbol*> syms;
		for (size_t i = 0; i < body.size(); ++i)
			Walker::walk(body[i], seen, syms);

		for (size_t i = 0; i < syms.size(); ++i) {
			TIntermSymbol* s = syms[i];
			if (ctx.slotBase.find(s->getId()) != ctx.slotBase.end())
				continue;
			ValueType t = TypeOf(s->getType());
			if (!IsValueBasic(t.basic))
				continue;
			std::string base = slotBaseName(ctx.fi, s->getId());
			ctx.slotBase[s->getId()] = base;
			ctx.slotType[s->getId()] = t;
			declareArray(base, t);
		}
	}

	// --- run ----------------------------------------------------------
	bool run()
	{
		std::vector<int> members;
		for (size_t i = 0; i < state->funcs.size(); ++i) {
			if (state->funcs[i].lowered && state->compOfFunc[i] == comp)
				members.push_back((int)i);
		}
		for (size_t i = 0; i < members.size(); ++i) {
			if (!prepare(members[i]))
				return false;
		}
		for (size_t i = 0; i < members.size(); ++i) {
			if (!lowerBody(members[i]))
				return false;
		}
		return true;
	}

	bool lowerBody(int fi)
	{
		cur = &ctxs[fi];
		FuncRec& f = state->funcs[fi];
		lowerStmtList(f.body, ctxs[fi].entryState, ctxs[fi].endState);
		emit(ctxs[fi].endState, cur->retName + " = " + ZeroLiteral(f.ret) + ";");
		emitPop(ctxs[fi].endState);
		cur = 0;
		return true;
	}

	std::map<int, int> entryStates;
	std::map<int, FnCtx> ctxs;

	// --- statements ---------------------------------------------------
	void lowerStmtList(const std::vector<TIntermNode*>& list, int start, int cont)
	{
		int b = start;
		for (size_t i = 0; i < list.size(); ++i) {
			int next = (i + 1 < list.size()) ? newBlock() : cont;
			lowerStmt(list[i], b, next);
			b = next;
		}
		if (list.empty())
			emitGoto(start, cont);
	}

	void lowerStmt(TIntermNode* n, int blk, int cont)
	{
		if (!n) {
			emitGoto(blk, cont);
			return;
		}
		if (n->getAsSymbolNode()) {
			emitGoto(blk, cont);
			return;
		}
		if (TIntermDeclaration* d = n->getAsDeclaration()) {
			TIntermTyped* decl = d->getDeclaration();
			if (!decl) {
				emitGoto(blk, cont);
				return;
			}
			if (TIntermBinary* assign = decl->getAsBinaryNode()) {
				lowerAssignment(assign, blk, cont);
			} else if (TIntermSymbol* sym = decl->getAsSymbolNode()) {
				std::string access = slotAccess(sym->getId());
				if (!access.empty())
					emit(blk, access + " = " + ZeroLiteral(TypeOf(sym->getType())) + ";");
				emitGoto(blk, cont);
			} else {
				emitGoto(blk, cont);
			}
			return;
		}
		if (TIntermSelection* s = n->getAsSelectionNode()) {
			if (s->getBasicType() == EbtVoid) {
				lowerIf(s, blk, cont);
				return;
			}
			lowerExprAsStatement(n->getAsTyped(), blk, cont);
			return;
		}
		if (TIntermLoop* l = dynamic_cast<TIntermLoop*>(n)) {
			lowerLoop(l, blk, cont);
			return;
		}
		if (TIntermBranch* b = dynamic_cast<TIntermBranch*>(n)) {
			lowerBranch(b, blk, cont);
			return;
		}
		if (TIntermAggregate* a = n->getAsAggregate()) {
			if (a->getOp() == EOpSequence) {
				std::vector<TIntermNode*> body(a->getNodes().begin(), a->getNodes().end());
				lowerStmtList(body, blk, cont);
				return;
			}
		}
		if (TIntermBinary* bin = n->getAsBinaryNode()) {
			if (IsAssignmentOp(bin->getOp())) {
				lowerAssignment(bin, blk, cont);
				return;
			}
		}
		if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(n)) {
			if (IsIncrementOp(u->getOp())) {
				std::string lv = lvalueAccess(u->getOperand());
				if (lv.empty())
					return;
				ValueType t = TypeOf(u->getOperand()->getType());
				bool inc = (u->getOp() == EOpPreIncrement || u->getOp() == EOpPostIncrement);
				emit(blk, lv + " = " + lv + (inc ? " + " : " - ") + OneLiteral(t) + ";");
				emitGoto(blk, cont);
				return;
			}
		}
		lowerExprAsStatement(n->getAsTyped(), blk, cont);
	}

	void lowerExprAsStatement(TIntermTyped* e, int blk, int cont)
	{
		if (!e) {
			emitGoto(blk, cont);
			return;
		}
		if (e->getBasicType() == EbtVoid) {
			ValueType vt;
			lowerExpr(e, std::string(), vt, blk, cont);
			return;
		}
		ValueType t = TypeOf(e->getType());
		std::string tmp = newTemp(t);
		lowerExpr(e, tmp, t, blk, cont);
	}

	void lowerIf(TIntermSelection* s, int blk, int cont)
	{
		ValueType ct = TypeOf(s->getCondition()->getAsTyped()->getType());
		std::string cond = newTemp(ct);
		int condReady = newBlock();
		lowerExpr(s->getCondition()->getAsTyped(), cond, ct, blk, condReady);

		int thenEntry = newBlock();
		int elseEntry = s->getFalseBlock() ? newBlock() : cont;
		emitBranch(condReady, cond, thenEntry, elseEntry);
		lowerStmt(s->getTrueBlock(), thenEntry, cont);
		if (s->getFalseBlock())
			lowerStmt(s->getFalseBlock(), elseEntry, cont);
	}

	void lowerLoop(TIntermLoop* l, int blk, int cont)
	{
		if (l->getType() == ELoopFor) {
			int condBlk = newBlock();
			int bodyBlk = newBlock();
			int incrBlk = newBlock();
			emitGoto(blk, condBlk);
			if (l->getCondition()) {
				ValueType ct = TypeOf(l->getCondition()->getAsTyped()->getType());
				std::string cond = newTemp(ct);
				int cReady = newBlock();
				lowerExpr(l->getCondition()->getAsTyped(), cond, ct, condBlk, cReady);
				emitBranch(cReady, cond, bodyBlk, cont);
			} else {
				emitGoto(condBlk, bodyBlk);
			}
			cur->breakStack.push_back(cont);
			cur->continueStack.push_back(incrBlk);
			lowerStmt(l->getBody(), bodyBlk, incrBlk);
			cur->breakStack.pop_back();
			cur->continueStack.pop_back();
			if (l->getExpression())
				lowerExprAsStatement(l->getExpression()->getAsTyped(), incrBlk, condBlk);
			else
				emitGoto(incrBlk, condBlk);
			return;
		}
		if (l->getType() == ELoopWhile) {
			int condBlk = newBlock();
			int bodyBlk = newBlock();
			emitGoto(blk, condBlk);
			ValueType ct = TypeOf(l->getCondition()->getAsTyped()->getType());
			std::string cond = newTemp(ct);
			int cReady = newBlock();
			lowerExpr(l->getCondition()->getAsTyped(), cond, ct, condBlk, cReady);
			emitBranch(cReady, cond, bodyBlk, cont);
			cur->breakStack.push_back(cont);
			cur->continueStack.push_back(condBlk);
			lowerStmt(l->getBody(), bodyBlk, condBlk);
			cur->breakStack.pop_back();
			cur->continueStack.pop_back();
			return;
		}
		int bodyBlk = newBlock();
		int condBlk = newBlock();
		emitGoto(blk, bodyBlk);
		cur->breakStack.push_back(cont);
		cur->continueStack.push_back(condBlk);
		lowerStmt(l->getBody(), bodyBlk, condBlk);
		cur->breakStack.pop_back();
		cur->continueStack.pop_back();
		ValueType ct = TypeOf(l->getCondition()->getAsTyped()->getType());
		std::string cond = newTemp(ct);
		int cReady = newBlock();
		lowerExpr(l->getCondition()->getAsTyped(), cond, ct, condBlk, cReady);
		emitBranch(cReady, cond, bodyBlk, cont);
	}

	void lowerBranch(TIntermBranch* b, int blk, int cont)
	{
		switch (b->getFlowOp()) {
		case EOpReturn:
			if (b->getExpression()) {
				ValueType rt = TypeOf(b->getExpression()->getAsTyped()->getType());
				std::string t = newTemp(rt);
				int ready = newBlock();
				lowerExpr(b->getExpression()->getAsTyped(), t, rt, blk, ready);
				emit(ready, cur->retName + " = " + t + ";");
				emitPop(ready);
			} else {
				emit(blk, cur->retName + " = " + ZeroLiteral(cur->func->ret) + ";");
				emitPop(blk);
			}
			return;
		case EOpBreak:
			if (!cur->breakStack.empty())
				emitGoto(blk, cur->breakStack.back());
			else
				fail(b, "bounded recursion: break outside a loop");
			return;
		case EOpContinue:
			if (!cur->continueStack.empty())
				emitGoto(blk, cur->continueStack.back());
			else
				fail(b, "bounded recursion: continue outside a loop");
			return;
		case EOpKill:
			fail(b, "bounded recursion: discard is not supported in reachable recursive code");
			return;
		default:
			emitGoto(blk, cont);
			return;
		}
	}

	// --- lvalues ------------------------------------------------------
	std::string lvalueAccess(TIntermTyped* e)
	{
		if (TIntermSymbol* s = e->getAsSymbolNode()) {
			if (s->isGlobal()) {
				fail(s, "bounded recursion: writes to globals are not supported in reachable recursive code");
				return "";
			}
			std::string a = slotAccess(s->getId());
			if (a.empty())
				fail(s, "bounded recursion: unknown local variable in assignment");
			return a;
		}
		if (TIntermBinary* b = e->getAsBinaryNode()) {
			if (b->getOp() == EOpVectorSwizzle) {
				std::string base = lvalueAccess(b->getLeft());
				if (base.empty())
					return "";
				std::vector<int> swz;
				if (!ReadSwizzle(b->getRight(), swz) || swz.empty())
					return base;
				base += ".";
				for (size_t i = 0; i < swz.size(); ++i)
					base += "xyzw"[swz[i] & 3];
				return base;
			}
			if (b->getOp() == EOpIndexDirect || b->getOp() == EOpIndexIndirect) {
				std::string base = lvalueAccess(b->getLeft());
				if (base.empty())
					return "";
				return base + "[" + pureExpr(b->getRight()) + "]";
			}
		}
		fail(e, "bounded recursion: unsupported assignment target in reachable recursive code");
		return "";
	}

	void lowerAssignment(TIntermBinary* b, int blk, int cont)
	{
		std::string lv = lvalueAccess(b->getLeft());
		if (lv.empty())
			return;
		ValueType lt = TypeOf(b->getLeft()->getType());
		ValueType rt = TypeOf(b->getRight()->getType());
		TOperator op = b->getOp();
		std::string t = newTemp(rt);
		int ready = newBlock();
		lowerExpr(b->getRight(), t, rt, blk, ready);
		if (op == EOpAssign) {
			emit(ready, lv + " = " + t + ";");
		} else {
			std::string combined = composeBinary(BaseAssignmentOp(op), lt, rt, lv, t);
			std::string result = newTemp(lt);
			emit(ready, result + " = " + combined + ";");
			emit(ready, lv + " = " + result + ";");
		}
		emitGoto(ready, cont);
	}

	// --- expressions (CPS) -------------------------------------------
	void lowerExpr(TIntermTyped* e, const std::string& dest, const ValueType& destType, int blk, int cont)
	{
		(void)destType;
		if (!e) {
			emitGoto(blk, cont);
			return;
		}
		// Assignments and increments mutate state even without nested calls.
		if (TIntermBinary* ab = e->getAsBinaryNode()) {
			if (IsAssignmentOp(ab->getOp())) {
				lowerAssignmentExpr(ab, dest, blk, cont);
				return;
			}
		}
		if (TIntermUnary* iu = dynamic_cast<TIntermUnary*>(e)) {
			if (IsIncrementOp(iu->getOp())) {
				lowerUnaryExpr(iu, dest, blk, cont);
				return;
			}
		}
		if (!SubtreeHasEffect(e)) {
			std::string s = pureExpr(e);
			if (dest.empty())
				emit(blk, s + ";");
			else
				emit(blk, dest + " = " + s + ";");
			emitGoto(blk, cont);
			return;
		}
		if (TIntermBinary* b = e->getAsBinaryNode()) {
			if (IsAssignmentOp(b->getOp())) {
				lowerAssignmentExpr(b, dest, blk, cont);
				return;
			}
			if (b->getOp() == EOpLogicalAnd || b->getOp() == EOpLogicalOr) {
				lowerShortCircuit(b, dest, blk, cont);
				return;
			}
			lowerBinaryExpr(b, dest, blk, cont);
			return;
		}
		if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(e)) {
			lowerUnaryExpr(u, dest, blk, cont);
			return;
		}
		if (TIntermSelection* s = e->getAsSelectionNode()) {
			lowerSelectionExpr(s, dest, blk, cont);
			return;
		}
		if (TIntermAggregate* a = e->getAsAggregate()) {
			if (a->getOp() == EOpFunctionCall) {
				lowerCallExpr(a, dest, blk, cont);
				return;
			}
			if (a->getOp() == EOpComma) {
				lowerCommaExpr(a, dest, blk, cont);
				return;
			}
			if (IsConstructorOp(a->getOp()) || IsSupportedAggregateBuiltin(a->getOp())) {
				lowerAggregateExpr(a, dest, blk, cont);
				return;
			}
			fail(a, "bounded recursion: unsupported call or construct in reachable recursive code");
			return;
		}
		std::string s = pureExpr(e);
		if (!dest.empty())
			emit(blk, dest + " = " + s + ";");
		emitGoto(blk, cont);
	}

	void lowerCommaExpr(TIntermAggregate* a, const std::string& dest, int blk, int cont)
	{
		TNodeArray& nodes = a->getNodes();
		if (nodes.empty()) {
			emitGoto(blk, cont);
			return;
		}
		int b = blk;
		for (size_t i = 0; i + 1 < nodes.size(); ++i) {
			ValueType t = TypeOf(nodes[i]->getAsTyped()->getType());
			std::string tmp = newTemp(t);
			int next = newBlock();
			lowerExpr(nodes[i]->getAsTyped(), tmp, t, b, next);
			b = next;
		}
		lowerExpr(nodes[nodes.size() - 1]->getAsTyped(), dest, ValueType(), b, cont);
	}

	void lowerBinaryExpr(TIntermBinary* b, const std::string& dest, int blk, int cont)
	{
		TIntermTyped* l = b->getLeft();
		TIntermTyped* r = b->getRight();
		ValueType lt = TypeOf(l->getType());
		ValueType rt = TypeOf(r->getType());
		std::string tl = newTemp(lt);
		std::string tr = newTemp(rt);
		int lReady = newBlock();
		int rReady = newBlock();
		lowerExpr(l, tl, lt, blk, lReady);
		lowerExpr(r, tr, rt, lReady, rReady);
		emit(rReady, dest + " = " + composeBinary(b->getOp(), lt, rt, tl, tr) + ";");
		emitGoto(rReady, cont);
	}

	void lowerUnaryExpr(TIntermUnary* u, const std::string& dest, int blk, int cont)
	{
		TOperator op = u->getOp();
		if (IsIncrementOp(op)) {
			std::string lv = lvalueAccess(u->getOperand());
			if (lv.empty())
				return;
			ValueType t = TypeOf(u->getOperand()->getType());
			bool inc = (op == EOpPreIncrement || op == EOpPostIncrement);
			bool prefix = (op == EOpPreIncrement || op == EOpPreDecrement);
			if (prefix) {
				emit(blk, lv + " = " + lv + (inc ? " + " : " - ") + OneLiteral(t) + ";");
				emit(blk, dest + " = " + lv + ";");
			} else {
				emit(blk, dest + " = " + lv + ";");
				emit(blk, lv + " = " + lv + (inc ? " + " : " - ") + OneLiteral(t) + ";");
			}
			emitGoto(blk, cont);
			return;
		}
		ValueType ot = TypeOf(u->getOperand()->getType());
		std::string t = newTemp(ot);
		int ready = newBlock();
		lowerExpr(u->getOperand(), t, ot, blk, ready);
		emit(ready, dest + " = " + composeUnary(op, u->getType(), t) + ";");
		emitGoto(ready, cont);
	}

	void lowerSelectionExpr(TIntermSelection* s, const std::string& dest, int blk, int cont)
	{
		ValueType ct = TypeOf(s->getCondition()->getAsTyped()->getType());
		std::string cond = newTemp(ct);
		int condReady = newBlock();
		lowerExpr(s->getCondition()->getAsTyped(), cond, ct, blk, condReady);
		int thenEntry = newBlock();
		int elseEntry = newBlock();
		emitBranch(condReady, cond, thenEntry, elseEntry);
		if (s->getTrueBlock())
			lowerExpr(s->getTrueBlock()->getAsTyped(), dest, ValueType(), thenEntry, cont);
		else
			emitGoto(thenEntry, cont);
		if (s->getFalseBlock())
			lowerExpr(s->getFalseBlock()->getAsTyped(), dest, ValueType(), elseEntry, cont);
		else
			emitGoto(elseEntry, cont);
	}

	void lowerShortCircuit(TIntermBinary* b, const std::string& dest, int blk, int cont)
	{
		bool isAnd = (b->getOp() == EOpLogicalAnd);
		ValueType lt = TypeOf(b->getLeft()->getType());
		std::string tl = newTemp(lt);
		int lReady = newBlock();
		lowerExpr(b->getLeft(), tl, lt, blk, lReady);

		int rhsEntry = newBlock();
		int shortEntry = newBlock();
		if (isAnd)
			emitBranch(lReady, tl, rhsEntry, shortEntry);
		else
			emitBranch(lReady, tl, shortEntry, rhsEntry);

		emit(shortEntry, dest + " = " + (isAnd ? "false" : "true") + ";");
		emitGoto(shortEntry, cont);

		lowerExpr(b->getRight(), dest, ValueType(), rhsEntry, cont);
	}

	void lowerAggregateExpr(TIntermAggregate* a, const std::string& dest, int blk, int cont)
	{
		TNodeArray& nodes = a->getNodes();
		std::vector<std::string> temps;
		int b = blk;
		for (size_t i = 0; i < nodes.size(); ++i) {
			TIntermTyped* arg = nodes[i]->getAsTyped();
			ValueType at = TypeOf(arg->getType());
			std::string t = newTemp(at);
			int next = newBlock();
			lowerExpr(arg, t, at, b, next);
			b = next;
			temps.push_back(t);
		}
		std::string value = IsConstructorOp(a->getOp())
			? composeConstructor(TypeOf(a->getType()), temps)
			: composeAggregateBuiltin(a->getOp(), temps);
		emit(b, dest + " = " + value + ";");
		emitGoto(b, cont);
	}

	void lowerCallExpr(TIntermAggregate* a, const std::string& dest, int blk, int cont)
	{
		std::string target = ToStd(a->getName());
		std::map<std::string, int>::iterator it = state->funcIndex.find(target);
		if (it == state->funcIndex.end()) {
			fail(a, "bounded recursion: unresolved function call '" + ToStd(a->getPlainName()) + "'");
			return;
		}
		int calleeIdx = it->second;
		FuncRec& callee = state->funcs[calleeIdx];
		bool sameComp = callee.lowered && state->compOfFunc[calleeIdx] == comp;

		TNodeArray& args = a->getNodes();
		std::vector<std::string> temps;
		int b = blk;
		for (size_t i = 0; i < args.size(); ++i) {
			TIntermTyped* arg = args[i]->getAsTyped();
			ValueType at = TypeOf(arg->getType());
			std::string t = newTemp(at);
			int next = newBlock();
			lowerExpr(arg, t, at, b, next);
			b = next;
			temps.push_back(t);
		}

		if (sameComp) {
			emitPush(b, calleeIdx, temps, dest, cont);
			return;
		}

		std::string calleeName = callee.lowered ? callee.emitName : callee.plain;
		std::string callText = calleeName + "( " + JoinStrings(temps, ", ") + " )";
		if (dest.empty())
			emit(b, callText + ";");
		else
			emit(b, dest + " = " + callText + ";");
		emitGoto(b, cont);
		runCallees.insert(callee.mangled);
	}

	void emitPush(int blk, int calleeIdx, const std::vector<std::string>& argTemps,
	              const std::string& dest, int cont)
	{
		FuncRec& callee = state->funcs[calleeIdx];
		int resume = newBlock();
		if (!dest.empty())
			emit(resume, dest + " = " + retNameFor(calleeIdx) + ";");
		emitGoto(resume, cont);

		emit(blk, "if (xlr_bounded_frames >= " + IntStr(maxDepth) + ") { xlr_bounded_overflow = true; " + depName() + " = 0; return; }");
		emit(blk, stName() + "[d] = " + IntStr(resume) + ";");
		emit(blk, "nd = " + depName() + ";");
		for (size_t i = 0; i < callee.params.size() && i < argTemps.size(); ++i)
			emit(blk, slotWrite(calleeIdx, callee.params[i].id, "nd") + " = " + argTemps[i] + ";");
		emit(blk, stName() + "[nd] = " + IntStr(entryStates[calleeIdx]) + ";");
		emit(blk, depName() + " = nd + 1;");
		emit(blk, "xlr_bounded_frames = xlr_bounded_frames + 1;");
	}

	void lowerAssignmentExpr(TIntermBinary* b, const std::string& dest, int blk, int cont)
	{
		std::string lv = lvalueAccess(b->getLeft());
		if (lv.empty())
			return;
		ValueType lt = TypeOf(b->getLeft()->getType());
		ValueType rt = TypeOf(b->getRight()->getType());
		TOperator op = b->getOp();
		std::string t = newTemp(rt);
		int ready = newBlock();
		lowerExpr(b->getRight(), t, rt, blk, ready);
		if (op == EOpAssign) {
			emit(ready, lv + " = " + t + ";");
			if (!dest.empty())
				emit(ready, dest + " = " + t + ";");
		} else {
			std::string result = newTemp(lt);
			emit(ready, result + " = " + composeBinary(BaseAssignmentOp(op), lt, rt, lv, t) + ";");
			emit(ready, lv + " = " + result + ";");
			if (!dest.empty())
				emit(ready, dest + " = " + result + ";");
		}
		emitGoto(ready, cont);
	}

	// --- pure expressions (no nested calls) ---------------------------
	std::string pureExpr(TIntermTyped* e)
	{
		if (!e)
			return "0.0";
		if (TIntermSymbol* s = e->getAsSymbolNode()) {
			std::string a = slotAccess(s->getId());
			if (!a.empty())
				return a;
			return globalSymbol(s->getId(), ToStd(s->getSymbol()));
		}
		if (TIntermConstant* c = e->getAsConstant())
			return pureConstant(c);
		if (TIntermBinary* b = e->getAsBinaryNode()) {
			if (b->getOp() == EOpVectorSwizzle) {
				std::string base = pureExpr(b->getLeft());
				std::vector<int> swz;
				if (!ReadSwizzle(b->getRight(), swz) || swz.empty())
					return base;
				base += ".";
				for (size_t i = 0; i < swz.size(); ++i)
					base += "xyzw"[swz[i] & 3];
				return base;
			}
			if (b->getOp() == EOpIndexDirect || b->getOp() == EOpIndexIndirect)
				return pureExpr(b->getLeft()) + "[" + pureExpr(b->getRight()) + "]";
			if (IsAssignmentOp(b->getOp())) {
				fail(b, "bounded recursion: internal error: assignment handled as a pure expression");
				return "0.0";
			}
			return composeBinary(b->getOp(), TypeOf(b->getLeft()->getType()), TypeOf(b->getRight()->getType()),
			                     pureExpr(b->getLeft()), pureExpr(b->getRight()));
		}
		if (TIntermUnary* u = dynamic_cast<TIntermUnary*>(e)) {
			if (IsIncrementOp(u->getOp())) {
				fail(u, "bounded recursion: internal error: increment handled as a pure expression");
				return "0.0";
			}
			return composeUnary(u->getOp(), u->getType(), pureExpr(u->getOperand()));
		}
		if (TIntermSelection* s = e->getAsSelectionNode()) {
			std::string c = pureExpr(s->getCondition()->getAsTyped());
			std::string t = s->getTrueBlock() ? pureExpr(s->getTrueBlock()->getAsTyped()) : "0.0";
			std::string f = s->getFalseBlock() ? pureExpr(s->getFalseBlock()->getAsTyped()) : "0.0";
			return "(( " + c + " ) ? ( " + t + " ) : ( " + f + " ))";
		}
		if (TIntermAggregate* a = e->getAsAggregate()) {
			std::vector<std::string> args;
			TNodeArray& nodes = a->getNodes();
			for (size_t i = 0; i < nodes.size(); ++i)
				args.push_back(pureExpr(nodes[i]->getAsTyped()));
			TOperator op = a->getOp();
			if (op == EOpFunctionCall)
				return ToStd(a->getPlainName()) + "( " + JoinStrings(args, ", ") + " )";
			if (op == EOpComma)
				return "( " + JoinStrings(args, ", ") + " )";
			if (IsConstructorOp(op))
				return composeConstructor(TypeOf(a->getType()), args);
			if (IsSupportedAggregateBuiltin(op))
				return composeAggregateBuiltin(op, args);
		}
		fail(e, "bounded recursion: unsupported expression while generating recursive code");
		return "0.0";
	}

	std::string pureConstant(TIntermConstant* c)
	{
		ValueType t = TypeOf(c->getType());
		unsigned count = c->getCount();
		if (count == 0)
			return ZeroLiteral(t);
		if (t.rows <= 1) {
			const TIntermConstant::Value& v = c->getValue(0);
			switch (v.type) {
			case EbtFloat: return FormatFloat(v.asFloat);
			case EbtInt:   return std::string(String(v.asInt).c_str());
			case EbtBool:  return v.asBool ? "true" : "false";
			default:       return "0.0";
			}
		}
		std::vector<std::string> parts;
		for (int i = 0; i < t.rows; ++i) {
			unsigned v = (unsigned)std::min<int>(i, (int)count - 1);
			const TIntermConstant::Value& val = c->getValue(v);
			switch (val.type) {
			case EbtFloat: parts.push_back(FormatFloat(val.asFloat)); break;
			case EbtInt:   parts.push_back(std::string(String(val.asInt).c_str())); break;
			case EbtBool:  parts.push_back(val.asBool ? "true" : "false"); break;
			default:       parts.push_back("0.0"); break;
			}
		}
		return std::string(TypeName(t)) + "( " + JoinStrings(parts, ", ") + " )";
	}

	// --- GLSL composition --------------------------------------------
	std::string composeBinary(TOperator op, const ValueType& lt, const ValueType& rt,
	                          const std::string& a, const std::string& b)
	{
		switch (op) {
		case EOpAdd: return "(" + a + " + " + b + ")";
		case EOpSub: return "(" + a + " - " + b + ")";
		case EOpMul: case EOpVectorTimesScalar: case EOpVectorTimesMatrix:
		case EOpMatrixTimesVector: case EOpMatrixTimesScalar: case EOpMatrixTimesMatrix:
			return "(" + a + " * " + b + ")";
		case EOpDiv: return "(" + a + " / " + b + ")";
		case EOpMod:
			if (lt.basic == EbtInt || rt.basic == EbtInt)
				return "(" + a + " - " + b + " * int(float(" + a + ")/float(" + b + ")))";
			return "mod(" + a + ", " + b + ")";
		case EOpEqual: case EOpVectorEqual: return compareExpr("==", "equal", lt, rt, a, b);
		case EOpNotEqual: case EOpVectorNotEqual: return compareExpr("!=", "notEqual", lt, rt, a, b);
		case EOpLessThan: return compareExpr("<", "lessThan", lt, rt, a, b);
		case EOpGreaterThan: return compareExpr(">", "greaterThan", lt, rt, a, b);
		case EOpLessThanEqual: return compareExpr("<=", "lessThanEqual", lt, rt, a, b);
		case EOpGreaterThanEqual: return compareExpr(">=", "greaterThanEqual", lt, rt, a, b);
		case EOpLogicalAnd: return "(" + a + " && " + b + ")";
		case EOpLogicalOr: return "(" + a + " || " + b + ")";
		case EOpLogicalXor: return "(" + a + " != " + b + ")";
		default: return "(" + a + " + " + b + ")";
		}
	}

	std::string compareExpr(const char* infix, const char* func, const ValueType& lt, const ValueType& rt,
	                        const std::string& a, const std::string& b)
	{
		if (lt.rows == 1 && rt.rows == 1)
			return "(" + a + " " + infix + " " + b + ")";
		int rows = std::max(lt.rows, rt.rows);
		std::string aa = a;
		std::string bb = b;
		if (lt.rows == 1)
			aa = std::string(TypeName(ValueType(lt.basic, rows))) + "(" + a + ")";
		if (rt.rows == 1)
			bb = std::string(TypeName(ValueType(rt.basic, rows))) + "(" + b + ")";
		return std::string(func) + "(" + aa + ", " + bb + ")";
	}

	std::string composeUnary(TOperator op, const TType& resultType, const std::string& a)
	{
		ValueType rt = TypeOf(resultType);
		switch (op) {
		case EOpNegative: return "(-" + a + ")";
		case EOpLogicalNot: return rt.rows > 1 ? ("not(" + a + ")") : ("(!" + a + ")");
		case EOpVectorLogicalNot: return "not(" + a + ")";
		case EOpConvIntToBool: case EOpConvFloatToBool:
		case EOpConvBoolToFloat: case EOpConvIntToFloat:
		case EOpConvFloatToInt: case EOpConvBoolToInt:
			return std::string(TypeName(rt)) + "(" + a + ")";
		case EOpRadians: return "radians(" + a + ")";
		case EOpDegrees: return "degrees(" + a + ")";
		case EOpSin: return "sin(" + a + ")";
		case EOpCos: return "cos(" + a + ")";
		case EOpTan: return "tan(" + a + ")";
		case EOpAsin: return "asin(" + a + ")";
		case EOpAcos: return "acos(" + a + ")";
		case EOpAtan: return "atan(" + a + ")";
		case EOpExp: return "exp(" + a + ")";
		case EOpLog: return "log(" + a + ")";
		case EOpExp2: return "exp2(" + a + ")";
		case EOpLog2: return "log2(" + a + ")";
		case EOpLog10: return "(log(" + a + ") * 0.4342944819)";
		case EOpSqrt: return "sqrt(" + a + ")";
		case EOpInverseSqrt: return "inversesqrt(" + a + ")";
		case EOpAbs: return "abs(" + a + ")";
		case EOpSign: return "sign(" + a + ")";
		case EOpFloor: return "floor(" + a + ")";
		case EOpCeil: return "ceil(" + a + ")";
		case EOpFract: return "fract(" + a + ")";
		case EOpRound: return "floor((" + a + ") + 0.5)";
		case EOpTrunc: return "sign(" + a + ") * floor(abs(" + a + "))";
		case EOpLength: return "length(" + a + ")";
		case EOpNormalize: return "normalize(" + a + ")";
		case EOpSaturate: return "clamp(" + a + ", 0.0, 1.0)";
		case EOpAny: return "any(" + a + ")";
		case EOpAll: return "all(" + a + ")";
		default: return "(" + a + ")";
		}
	}

	std::string composeConstructor(const ValueType& dt, const std::vector<std::string>& args)
	{
		return std::string(TypeName(dt)) + "( " + JoinStrings(args, ", ") + " )";
	}

	std::string composeAggregateBuiltin(TOperator op, const std::vector<std::string>& args)
	{
		std::string a = args.size() > 0 ? args[0] : "0.0";
		std::string b = args.size() > 1 ? args[1] : "0.0";
		std::string c = args.size() > 2 ? args[2] : "0.0";
		switch (op) {
		case EOpPow: return "pow(" + a + ", " + b + ")";
		case EOpAtan2: return "atan(" + a + ", " + b + ")";
		case EOpMin: return "min(" + a + ", " + b + ")";
		case EOpMax: return "max(" + a + ", " + b + ")";
		case EOpClamp: return "clamp(" + a + ", " + b + ", " + c + ")";
		case EOpMix: return "mix(" + a + ", " + b + ", " + c + ")";
		case EOpStep: return "step(" + a + ", " + b + ")";
		case EOpSmoothStep: return "smoothstep(" + a + ", " + b + ", " + c + ")";
		case EOpDistance: return "distance(" + a + ", " + b + ")";
		case EOpDot: return "dot(" + a + ", " + b + ")";
		case EOpCross: return "cross(" + a + ", " + b + ")";
		case EOpFaceForward: return "faceforward(" + a + ", " + b + ", " + c + ")";
		case EOpReflect: return "reflect(" + a + ", " + b + ")";
		case EOpRefract: return "refract(" + a + ", " + b + ", " + c + ")";
		case EOpLdexp: return "ldexp(" + a + ", " + b + ")";
		default: return a;
		}
	}

	// --- emission -----------------------------------------------------
	std::string globalDeclarations() const
	{
		std::stringstream s;
		s << "int " << stName() << "[" << maxDepth << "];\n";
		s << "int " << depName() << ";\n";
		s << decls.str();
		return s.str();
	}

	std::string runFunctionBody() const
	{
		std::stringstream s;
		s << "    for (;;) {\n";
		s << "        int d;\n";
		s << "        int nd;\n";
		s << "        if (xlr_bounded_overflow) { return; }\n";
		s << "        if (" << depName() << " == 0) { return; }\n";
		s << "        d = " << depName() << " - 1;\n";
		for (size_t i = 0; i < blocks.size(); ++i) {
			s << (i == 0 ? "        if (" : "        else if (") << stName() << "[d] == " << i << ") {\n";
			s << blocks[i];
			s << "        }\n";
		}
		s << "        else { return; }\n";
		s << "    }\n";
		s << "}\n";
		return s.str();
	}

	void addRunCalls(GlslFunction* runFn)
	{
		for (std::set<std::string>::const_iterator it = runCallees.begin(); it != runCallees.end(); ++it)
			runFn->addCalledFunction(*it);
	}

	bool writeEntryFunction(int fi)
	{
		FuncRec& f = state->funcs[fi];
		GlslFunction* fn = f.glsl;
		if (!fn)
			return fail(f.node, "bounded recursion: internal error: missing GLSL entry function");

		std::map<int, FnCtx>::iterator cit = ctxs.find(fi);
		if (cit == ctxs.end())
			return fail(f.node, "bounded recursion: internal error: function was not lowered");
		FnCtx& ctx = cit->second;

		std::stringstream s;
		s << "    int d;\n";
		s << "    if (xlr_bounded_overflow) { return " << ZeroLiteral(f.ret) << "; }\n";
		s << "    if (xlr_bounded_frames >= " << maxDepth << ") { xlr_bounded_overflow = true; return " << ZeroLiteral(f.ret) << "; }\n";
		s << "    d = " << depName() << ";\n";
		for (size_t i = 0; i < f.params.size(); ++i) {
			std::string pname = f.params[i].name;
			std::map<int, std::string>::iterator pit = ctx.paramName.find(f.params[i].id);
			if (pit != ctx.paramName.end())
				pname = pit->second;
			s << "    " << slotBaseName(fi, f.params[i].id) << "[d] = " << pname << ";\n";
		}
		s << "    " << stName() << "[d] = " << ctx.entryState << ";\n";
		s << "    " << depName() << " = d + 1;\n";
		s << "    xlr_bounded_frames = xlr_bounded_frames + 1;\n";
		s << "    " << runName() << "();\n";
		s << "    if (xlr_bounded_overflow) { return " << ZeroLiteral(f.ret) << "; }\n";
		s << "    return " << ctx.retName << ";\n";
		s << "}\n";

		fn->replaceBody(s.str());
		fn->clearCalledFunctions();
		fn->addCalledFunction(runName());
		return true;
	}
};

} // namespace BoundedRecursionDetail

// ---------------------------------------------------------------------------
// Finalize
// ---------------------------------------------------------------------------

bool BoundedRecursionState::Finalize(HlslCrossCompiler* compiler, TInfoSink& sink)
{
	infoSink = &sink;
	if (!hasLowered)
		return true;

	std::vector<GlslFunction*>& fl = compiler->functionList;
	GlslFunction* globalFn = 0;
	for (size_t i = 0; i < fl.size(); ++i) {
		if (fl[i]->isGlobalScopeFunction()) {
			globalFn = fl[i];
			break;
		}
	}
	for (size_t i = 0; i < funcs.size(); ++i) {
		funcs[i].glsl = 0;
		for (size_t k = 0; k < fl.size(); ++k) {
			if (fl[k]->getMangledName() == funcs[i].mangled) {
				funcs[i].glsl = fl[k];
				break;
			}
		}
	}

	std::vector<int> comps = loweredComponents();
	std::stringstream compGlobals;

	for (size_t c = 0; c < comps.size(); ++c) {
		ComponentLowerer lowerer(this, comps[c]);
		lowerer.globalFunc = globalFn;
		if (!lowerer.run()) {
			failed = true;
			return false;
		}

		compGlobals << lowerer.globalDeclarations();

		std::string runName = lowerer.runName();
		TSourceLoc runLine;
		runLine.file = 0;
		runLine.line = 1;
		GlslFunction* runFn = new GlslFunction(runName, runName, EgstVoid, EbpUndefined, "", runLine);
		runFn->replaceBody(lowerer.runFunctionBody());
		lowerer.addRunCalls(runFn);
		compiler->functionList.push_back(runFn);

		for (size_t i = 0; i < funcs.size(); ++i) {
			if (funcs[i].lowered && compOfFunc[i] == comps[c]) {
				if (!lowerer.writeEntryFunction((int)i)) {
					failed = true;
					return false;
				}
			}
		}
	}

	std::stringstream g;
	g << compGlobals.str();
	g << "bool xlr_bounded_overflow;\n";
	g << "int xlr_bounded_frames;\n";
	g << "void xlr_bounded_begin_fragment() {\n";
	g << "    xlr_bounded_overflow = false;\n";
	g << "    xlr_bounded_frames = 0;\n";
	for (size_t c = 0; c < comps.size(); ++c)
		g << "    xlr_c" << comps[c] << "_dep = 0;\n";
	g << "}\n";
	compiler->m_BoundedGlobals << g.str();
	return !failed;
}

BoundedRecursionState::BoundedRecursionState(int maxDepth)
: maxDepth(maxDepth)
, infoSink(0)
, entryIndex(-1)
, hasLowered(false)
, failed(false)
{
}

BoundedRecursionState::~BoundedRecursionState()
{
}

int BoundedRecursionState::getMaxDepth() const
{
	return maxDepth;
}

bool BoundedRecursionState::HasLoweredComponents() const
{
	return hasLowered;
}

int BoundedRecursionState::GetComponentCount() const
{
	return (int)loweredComponents().size();
}

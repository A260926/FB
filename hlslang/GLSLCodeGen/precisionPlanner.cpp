// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.
//
// Optional precision planning for GLSL ES 100. See precisionPlanner.h and
// task_support/precision_contract.md for the audit model.

#include "precisionPlanner.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>

#include "../Include/intermediate.h"

namespace h2gprec
{

namespace
{

const double kHalfQuantumScale = 1.0 / 1024.0;     // Q = 2^-10 * (M + E) + 2^-24
const double kHalfQuantumBias = 1.0 / 16777216.0;  // 2^-24
const double kHalfMax = 65504.0;

inline double outwardDown(double x) { return std::nextafter(x, -std::numeric_limits<double>::infinity()); }
inline double outwardUp(double x) { return std::nextafter(x, std::numeric_limits<double>::infinity()); }

inline double magnitude(const Comp& c)
{
	double m = std::fabs(c.lo);
	double h = std::fabs(c.hi);
	return h > m ? h : m;
}

inline bool finite(double x) { return std::isfinite(x); }

bool makeComp(Comp& out, double lo, double hi, double err, int line)
{
	if (!finite(lo) || !finite(hi) || !finite(err) || lo > hi || err < 0.0)
		return false;
	out.lo = outwardDown(lo);
	out.hi = outwardUp(hi);
	// An exactly-zero error is representable exactly; rounding it up would turn
	// every exact certificate into a denormal positive number.
	out.err = (err == 0.0) ? 0.0 : outwardUp(err);
	out.line = line;
	return true;
}

// Storage quantization for one unpromoted half write, per contract:
// Q = 2^-10 * (M(I) + E) + 2^-24, E' = E + Q. Fails on half range overflow.
bool quantizeHalf(Comp& c, int line)
{
	double m = magnitude(c);
	double q = kHalfQuantumScale * (m + c.err) + kHalfQuantumBias;
	double e = c.err + q;
	if (!finite(e) || !finite(m + e) || m + e > kHalfMax)
	{
		c.line = line;
		return false;
	}
	c.err = outwardUp(e);
	c.line = line;
	return true;
}

bool multiplyComp(const Comp& a, const Comp& b, Comp& out, int line)
{
	double p1 = a.lo * b.lo, p2 = a.lo * b.hi, p3 = a.hi * b.lo, p4 = a.hi * b.hi;
	double lo = std::min(std::min(p1, p2), std::min(p3, p4));
	double hi = std::max(std::max(p1, p2), std::max(p3, p4));
	double err = magnitude(a) * b.err + magnitude(b) * a.err + a.err * b.err;
	return makeComp(out, lo, hi, err, line);
}

bool addComp(const Comp& a, const Comp& b, Comp& out, int line)
{
	return makeComp(out, a.lo + b.lo, a.hi + b.hi, a.err + b.err, line);
}

bool subComp(const Comp& a, const Comp& b, Comp& out, int line)
{
	return makeComp(out, a.lo - b.hi, a.hi - b.lo, a.err + b.err, line);
}

bool divComp(const Comp& a, double d, Comp& out, int line)
{
	if (d == 0.0)
		return false;
	return makeComp(out, std::min(a.lo / d, a.hi / d), std::max(a.lo / d, a.hi / d), a.err / std::fabs(d), line);
}

void hullComp(Comp& out, const Comp& a, const Comp& b)
{
	out.lo = outwardDown(std::min(a.lo, b.lo));
	out.hi = outwardUp(std::max(a.hi, b.hi));
	out.err = std::max(a.err, b.err);
	out.line = a.line ? a.line : b.line;
}

void hullValue(Value& out, const Value& a, const Value& b)
{
	int width = std::max(a.width, b.width);
	out = Value(width);
	out.line = a.line ? a.line : b.line;
	for (int i = 0; i < width; ++i)
		hullComp(out.c[i], a.c[i], b.c[i]);
}

// ---------------------------------------------------------------------------
// Model construction helpers
// ---------------------------------------------------------------------------

int typeWidth(const TType& t)
{
	if (t.isMatrix() || t.isArray())
		return -1;
	if (t.getBasicType() != EbtFloat && t.getBasicType() != EbtInt && t.getBasicType() != EbtBool)
		return -1;
	int w = t.getRowsCount();
	return (w >= 1 && w <= 4) ? w : -1;
}

bool literal(TIntermTyped* node, double& value)
{
	TIntermConstant* c = node ? node->getAsConstant() : 0;
	if (!c)
		return false;
	switch (c->getBasicType())
	{
	case EbtFloat: value = (double)c->toFloat(0); return finite(value);
	case EbtInt:   value = (double)c->toInt(0); return true;
	case EbtBool:  value = c->toBool(0) ? 1.0 : 0.0; return true;
	default: return false;
	}
}

struct Builder
{
	Model& model;
	const Request* request;
	std::string error;
	int errorLine;
	Hlsl2Glsl_PrecisionStatus errorStatus;

	std::map<int, int> symbolFunction;
	std::map<int, int> symbolSlot;
	std::map<int, int> symbolUniform;
	std::map<std::string, TIntermAggregate*> defs;
	std::set<std::string> building;

	Builder(Model& m) : model(m), request(0), errorLine(0), errorStatus(Hlsl2Glsl_PrecisionStatusUnsupported) {}

	bool fail(Hlsl2Glsl_PrecisionStatus status, int line, const std::string& why)
	{
		if (error.empty())
		{
			error = why;
			errorLine = line;
			errorStatus = status;
		}
		return false;
	}
};

Expr* newExpr(Expr::Kind k, int width, int line)
{
	Expr* e = new Expr();
	e->kind = k;
	e->width = width;
	e->line = line;
	return e;
}

Stmt* newStmt(Stmt::Kind k, int line)
{
	Stmt* s = new Stmt();
	s->kind = k;
	s->line = line;
	return s;
}

Expr* trackExpr(Builder& b, Expr* e)
{
	b.model.exprs.push_back(e);
	return e;
}

Stmt* trackStmt(Builder& b, Stmt* s)
{
	b.model.stmts.push_back(s);
	return s;
}

bool isSwizzleAggregate(TIntermAggregate* agg)
{
	if (!agg || agg->getOp() != EOpSequence)
		return false;
	TNodeArray& nodes = agg->getNodes();
	if (nodes.empty() || nodes.size() > 4)
		return false;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermConstant* c = nodes[i]->getAsConstant();
		if (!c || c->getBasicType() != EbtInt)
			return false;
	}
	return true;
}

int ensureFunction(Builder& b, const std::string& mangled);
Expr* convertExpr(Builder& b, int functionIndex, TIntermTyped* node);
Stmt* convertSequence(Builder& b, int functionIndex, TIntermAggregate* agg);
Stmt* convertStmt(Builder& b, int functionIndex, TIntermNode* node);
Stmt* convertList(Builder& b, int functionIndex, TIntermNode* node);

void convertChildren(Builder& b, int functionIndex, Expr* out, TIntermAggregate* agg)
{
	TNodeArray& nodes = agg->getNodes();
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermTyped* child = nodes[i]->getAsTyped();
		if (!child)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, agg->getLine().line, "unsupported expression child");
			return;
		}
		Expr* e = convertExpr(b, functionIndex, child);
		if (!e)
			return;
		out->args.push_back(e);
	}
}

Expr* convertCall(Builder& b, int functionIndex, TIntermAggregate* agg)
{
	std::string mangled = agg->getName().c_str();
	int calleeIndex = ensureFunction(b, mangled);
	if (calleeIndex < 0)
		return 0;
	Function& callee = *b.model.functions[calleeIndex];
	if (callee.unsupported)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, callee.unsupportedLine, callee.unsupportedMessage);
		return 0;
	}
	int width = typeWidth(agg->getType());
	if (width < 0 || callee.returnWidth == 0)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, agg->getLine().line, "unsupported helper return type");
		return 0;
	}
	Expr* e = newExpr(Expr::KCall, width, agg->getLine().line);
	e->callee = calleeIndex;
	convertChildren(b, functionIndex, e, agg);
	if (!b.error.empty())
		return 0;
	if (e->args.size() != callee.params.size())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, agg->getLine().line, "helper call arity mismatch");
		return 0;
	}
	return trackExpr(b, e);
}

Expr* convertExpr(Builder& b, int functionIndex, TIntermTyped* node)
{
	if (!node)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, 0, "null expression");
		return 0;
	}
	int line = node->getLine().line;

	if (TIntermConstant* c = node->getAsConstant())
	{
		int width = typeWidth(c->getType());
		if (width < 0)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported constant type");
			return 0;
		}
		Expr* e = newExpr(Expr::KConst, width, line);
		e->basicType = c->getBasicType();
		e->constCount = (int)std::min<unsigned>(c->getCount(), 4);
		if (e->constCount == 0)
			e->constCount = 1;
		for (int i = 0; i < e->constCount; ++i)
		{
			switch (c->getBasicType())
			{
			case EbtFloat: e->consts[i] = (double)c->toFloat(i); break;
			case EbtInt:   e->consts[i] = (double)c->toInt(i); break;
			case EbtBool:  e->consts[i] = c->toBool(i) ? 1.0 : 0.0; break;
			default: break;
			}
		}
		return trackExpr(b, e);
	}

	if (TIntermSymbol* sym = node->getAsSymbolNode())
	{
		std::map<int, int>::iterator fit = b.symbolFunction.find(sym->getId());
		if (fit != b.symbolFunction.end() && fit->second == functionIndex)
		{
			int slot = b.symbolSlot[sym->getId()];
			Function& fn = *b.model.functions[functionIndex];
			if (fn.slots[slot].isInt)
			{
				b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
					"integer values are only supported as loop counters");
				return 0;
			}
			Expr* e = newExpr(Expr::KSlot, fn.slots[slot].width, line);
			e->slot = slot;
			return trackExpr(b, e);
		}
		std::map<int, int>::iterator uit = b.symbolUniform.find(sym->getId());
		if (uit != b.symbolUniform.end())
		{
			int width = typeWidth(sym->getType());
			if (width < 0)
			{
				b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported uniform type");
				return 0;
			}
			Expr* e = newExpr(Expr::KUniform, width, line);
			e->rangeIndex = uit->second;
			return trackExpr(b, e);
		}
		if (sym->getQualifier() == EvqUniform || sym->getQualifier() == EvqMutableUniform)
		{
			std::string name = sym->getSymbol().c_str();
			int width = typeWidth(sym->getType());
			int range = -1;
			for (size_t r = 0; r < b.request->uniforms.size(); ++r)
			{
				if (b.request->uniforms[r].name == name)
				{
					range = (int)r;
					break;
				}
			}
			if (range < 0)
			{
				b.fail(Hlsl2Glsl_PrecisionStatusMissingRange, line, "missing uniform range for '" + name + "'");
				return 0;
			}
			if (width < 0 || b.request->uniforms[range].components != width)
			{
				b.fail(Hlsl2Glsl_PrecisionStatusInvalidConfig, line,
					"uniform '" + name + "' range component count does not match its declaration");
				return 0;
			}
			b.symbolUniform[sym->getId()] = range;
			Expr* e = newExpr(Expr::KUniform, width, line);
			e->rangeIndex = range;
			return trackExpr(b, e);
		}
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
			"reference to a global or unknown symbol '" + std::string(sym->getSymbol().c_str()) + "'");
		return 0;
	}

	if (TIntermBinary* bin = node->getAsBinaryNode())
	{
		switch (bin->getOp())
		{
		case EOpAdd:
		case EOpSub:
		case EOpMul:
		case EOpVectorTimesScalar:
		case EOpDiv:
			{
				int width = typeWidth(bin->getType());
				if (width < 0)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
						"matrix or unsupported arithmetic is not part of the precision model");
					return 0;
				}
				Expr::Kind k = Expr::KAdd;
				if (bin->getOp() == EOpSub) k = Expr::KSub;
				else if (bin->getOp() == EOpMul || bin->getOp() == EOpVectorTimesScalar) k = Expr::KMul;
				else if (bin->getOp() == EOpDiv) k = Expr::KDiv;
				Expr* left = convertExpr(b, functionIndex, bin->getLeft());
				if (!left) return 0;
				Expr* right = convertExpr(b, functionIndex, bin->getRight());
				if (!right) return 0;
				Expr* e = newExpr(k, width, line);
				e->args.push_back(left);
				e->args.push_back(right);
				if (k == Expr::KDiv)
				{
					double divisor;
					if (!literal(bin->getRight(), divisor) || divisor == 0.0)
					{
						b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
							"division is only supported by a non-zero literal constant");
						return 0;
					}
					e->divisor = divisor;
				}
				return trackExpr(b, e);
			}
		case EOpVectorSwizzle:
			{
				int width = bin->getType().getRowsCount();
				TIntermAggregate* idx = bin->getRight() ? bin->getRight()->getAsAggregate() : 0;
				if (width < 1 || width > 4 || !isSwizzleAggregate(idx))
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported swizzle");
					return 0;
				}
				Expr* base = convertExpr(b, functionIndex, bin->getLeft());
				if (!base) return 0;
				Expr* e = newExpr(Expr::KSwizzle, width, line);
				e->args.push_back(base);
				TNodeArray& nodes = idx->getNodes();
				e->swizCount = (int)std::min<size_t>(nodes.size(), 4);
				for (int i = 0; i < e->swizCount; ++i)
					e->swiz[i] = nodes[i]->getAsConstant()->toInt(0);
				return trackExpr(b, e);
			}
		case EOpIndexDirect:
			{
				TIntermTyped* base = bin->getLeft();
				if (!base || base->isMatrix() || base->isArray() || base->getBasicType() == EbtStruct)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
						"matrix, array or struct indexing is not part of the precision model");
					return 0;
				}
				Expr* src = convertExpr(b, functionIndex, base);
				if (!src) return 0;
				int index = -1;
				if (bin->getRight() && bin->getRight()->getAsConstant())
					index = bin->getRight()->getAsConstant()->toInt(0);
				if (index < 0 || index >= src->width)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported component index");
					return 0;
				}
				Expr* e = newExpr(Expr::KSwizzle, 1, line);
				e->args.push_back(src);
				e->swiz[0] = index;
				e->swizCount = 1;
				return trackExpr(b, e);
			}
		default:
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"unsupported binary operator in this precision model");
			return 0;
		}
	}

	if (TIntermUnary* un = node->getAsUnaryNode())
	{
		switch (un->getOp())
		{
		case EOpNegative:
			{
				int width = typeWidth(un->getType());
				Expr* operand = convertExpr(b, functionIndex, un->getOperand());
				if (width < 0 || !operand)
				{
					if (width < 0)
						b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported negation");
					return 0;
				}
				Expr* e = newExpr(Expr::KNeg, width, line);
				e->args.push_back(operand);
				return trackExpr(b, e);
			}
		case EOpConstructFloat:
			return convertExpr(b, functionIndex, un->getOperand());
		default:
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"unsupported unary operator in this precision model");
			return 0;
		}
	}

	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		switch (agg->getOp())
		{
		case EOpConstructFloat:
		case EOpConstructVec2:
		case EOpConstructVec3:
		case EOpConstructVec4:
			{
				int width = typeWidth(agg->getType());
				if (width < 0)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported constructor");
					return 0;
				}
				Expr* e = newExpr(Expr::KConstruct, width, line);
				convertChildren(b, functionIndex, e, agg);
				if (!b.error.empty()) return 0;
				int total = 0;
				for (size_t i = 0; i < e->args.size(); ++i)
					total += e->args[i]->width;
				if (e->args.empty() || (total != width && e->args.size() != 1))
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported constructor argument widths");
					return 0;
				}
				return trackExpr(b, e);
			}
		case EOpFunctionCall:
			return convertCall(b, functionIndex, agg);
		case EOpDot:
			{
				if (agg->getNodes().size() != 2)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "malformed dot");
					return 0;
				}
				Expr* left = convertExpr(b, functionIndex, agg->getNodes()[0]->getAsTyped());
				if (!left) return 0;
				Expr* right = convertExpr(b, functionIndex, agg->getNodes()[1]->getAsTyped());
				if (!right) return 0;
				if (left->width != right->width || left->width < 1 || left->width > 4)
				{
					b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported dot operand widths");
					return 0;
				}
				Expr* e = newExpr(Expr::KDot, 1, line);
				e->args.push_back(left);
				e->args.push_back(right);
				return trackExpr(b, e);
			}
		default:
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"unsupported call or constructor in this precision model");
			return 0;
		}
	}

	b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported expression in this precision model");
	return 0;
}

// ---------------------------------------------------------------------------
// Statement conversion
// ---------------------------------------------------------------------------

Stmt* wrapSingle(Builder& b, Stmt* s, int line)
{
	Stmt* block = newStmt(Stmt::KBlock, line);
	if (s)
		block->stmts.push_back(s);
	return trackStmt(b, block);
}

Stmt* convertList(Builder& b, int functionIndex, TIntermNode* node)
{
	if (!node)
		return 0;
	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		if (agg->getOp() == EOpSequence)
			return convertSequence(b, functionIndex, agg);
	}
	Stmt* s = convertStmt(b, functionIndex, node);
	if (!s)
		return 0;
	return wrapSingle(b, s, node->getLine().line);
}

int localSlot(Builder& b, int functionIndex, TIntermSymbol* sym, int line)
{
	std::map<int, int>::iterator it = b.symbolFunction.find(sym->getId());
	if (it == b.symbolFunction.end() || it->second != functionIndex)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "reference to a symbol outside the modelled function");
		return -1;
	}
	return b.symbolSlot[sym->getId()];
}

Stmt* convertDeclaration(Builder& b, int functionIndex, TIntermDeclaration* decl)
{
	TIntermTyped* inner = decl->getDeclaration();
	if (!inner)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, decl->getLine().line, "malformed declaration");
		return 0;
	}
	Stmt* s = newStmt(Stmt::KDecl, decl->getLine().line);
	if (TIntermSymbol* sym = inner->getAsSymbolNode())
	{
		s->slot = localSlot(b, functionIndex, sym, decl->getLine().line);
		if (s->slot < 0) return 0;
		s->hasInit = false;
		return trackStmt(b, s);
	}
	TIntermBinary* assign = inner->getAsBinaryNode();
	if (!assign || assign->getOp() != EOpAssign || !assign->getLeft() || !assign->getLeft()->getAsSymbolNode())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, decl->getLine().line, "unsupported declaration initializer");
		return 0;
	}
	s->slot = localSlot(b, functionIndex, assign->getLeft()->getAsSymbolNode(), decl->getLine().line);
	if (s->slot < 0) return 0;
	s->hasInit = true;
	s->expr = convertExpr(b, functionIndex, assign->getRight());
	if (!s->expr) return 0;
	return trackStmt(b, s);
}

Stmt* convertAssignStmt(Builder& b, int functionIndex, TIntermBinary* bin)
{
	TIntermTyped* left = bin->getLeft();
	int slot = -1;
	if (left && left->getAsSymbolNode())
		slot = localSlot(b, functionIndex, left->getAsSymbolNode(), bin->getLine().line);
	if (slot < 0)
	{
		if (b.error.empty())
		{
			bool componentTarget = left && (left->getAsBinaryNode() != 0);
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, bin->getLine().line,
				componentTarget ? "component or swizzle assignment is outside the precision model"
				                : "unsupported assignment target");
		}
		return 0;
	}
	if (b.model.functions[functionIndex]->slots[slot].isInt)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, bin->getLine().line,
			"integer counters cannot be reassigned in the precision model");
		return 0;
	}
	Stmt::AssignOp aop = Stmt::AAdd;
	bool compound = true;
	switch (bin->getOp())
	{
	case EOpAssign:    compound = false; break;
	case EOpAddAssign: aop = Stmt::AAdd; break;
	case EOpSubAssign: aop = Stmt::ASub; break;
	case EOpMulAssign:
	case EOpVectorTimesScalarAssign: aop = Stmt::AMul; break;
	case EOpDivAssign: aop = Stmt::ADiv; break;
	default:
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, bin->getLine().line, "unsupported assignment operator");
		return 0;
	}
	Expr* rhs = convertExpr(b, functionIndex, bin->getRight());
	if (!rhs) return 0;
	Stmt* s = newStmt(Stmt::KAssign, bin->getLine().line);
	s->slot = slot;
	s->expr = rhs;
	s->compound = compound;
	s->aop = aop;
	if (compound && aop == Stmt::ADiv)
	{
		double d;
		if (!literal(bin->getRight(), d) || d == 0.0)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, bin->getLine().line,
				"division is only supported by a non-zero literal constant");
			return 0;
		}
		s->threshold = d;
	}
	return trackStmt(b, s);
}

Stmt* convertIf(Builder& b, int functionIndex, TIntermSelection* sel)
{
	TIntermTyped* cond = sel->getCondition() ? sel->getCondition()->getAsTyped() : 0;
	TIntermBinary* cmp = cond ? cond->getAsBinaryNode() : 0;
	if (!cmp || (cmp->getOp() != EOpGreaterThan && cmp->getOp() != EOpLessThan))
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, sel->getLine().line,
			"if conditions must compare a scalar value against a real literal constant");
		return 0;
	}
	double leftValue = 0.0, rightValue = 0.0;
	bool leftLiteral = literal(cmp->getLeft(), leftValue);
	bool rightLiteral = literal(cmp->getRight(), rightValue);
	if (leftLiteral == rightLiteral)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, sel->getLine().line,
			"if conditions must compare a scalar value against a real literal constant");
		return 0;
	}
	int op = cmp->getOp();
	double threshold;
	Expr* condExpr;
	if (!leftLiteral)
	{
		condExpr = convertExpr(b, functionIndex, cmp->getLeft());
		threshold = rightValue;
	}
	else
	{
		condExpr = convertExpr(b, functionIndex, cmp->getRight());
		threshold = leftValue;
		op = (cmp->getOp() == EOpGreaterThan) ? EOpLessThan : EOpGreaterThan;
	}
	if (!condExpr) return 0;
	if (condExpr->width != 1)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, sel->getLine().line,
			"if conditions must compare a scalar value against a real literal constant");
		return 0;
	}
	Stmt* s = newStmt(Stmt::KIf, sel->getLine().line);
	s->cond = condExpr;
	s->threshold = threshold;
	s->condOp = op;
	s->thenB = convertList(b, functionIndex, sel->getTrueBlock());
	if (!s->thenB) return 0;
	if (sel->getFalseBlock())
	{
		s->elseB = convertList(b, functionIndex, sel->getFalseBlock());
		if (!s->elseB) return 0;
	}
	return trackStmt(b, s);
}

Stmt* convertReturn(Builder& b, int functionIndex, TIntermBranch* br)
{
	Function& fn = *b.model.functions[functionIndex];
	Stmt* s = newStmt(Stmt::KReturn, br->getLine().line);
	if (fn.returnWidth == 0)
	{
		if (br->getExpression())
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, br->getLine().line, "void helper returned a value");
			return 0;
		}
		return trackStmt(b, s);
	}
	if (!br->getExpression())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, br->getLine().line, "missing return value");
		return 0;
	}
	s->expr = convertExpr(b, functionIndex, br->getExpression());
	if (!s->expr) return 0;
	if (s->expr->width != fn.returnWidth)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, br->getLine().line, "return value width mismatch");
		return 0;
	}
	return trackStmt(b, s);
}

// Returns the slot of the int loop counter declared by the loop initializer,
// or -1 when the initializer has an unsupported shape. Accepts the shapes the
// parser produces for `for (int i = 0; ...)` and `int i = 0; for (; ...)`.
int counterFromInitializer(Builder& b, int functionIndex, TIntermNode* initNode, double& start)
{
	std::vector<TIntermNode*> initNodes;
	if (initNode && initNode->getAsAggregate() && initNode->getAsAggregate()->getOp() == EOpSequence)
	{
		TNodeArray& nodes = initNode->getAsAggregate()->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			initNodes.push_back(nodes[i]);
	}
	else if (initNode)
		initNodes.push_back(initNode);
	int counter = -1;
	for (size_t i = 0; i < initNodes.size(); ++i)
	{
		TIntermTyped* init = initNodes[i]->getAsTyped();
		if (TIntermDeclaration* decl = initNodes[i]->getAsDeclaration())
			init = decl->getDeclaration();
		TIntermBinary* assign = init ? init->getAsBinaryNode() : 0;
		TIntermSymbol* target = assign && assign->getLeft() ? assign->getLeft()->getAsSymbolNode() : 0;
		double value;
		if (!target || !assign || assign->getOp() != EOpAssign ||
			!assign->getRight() || !literal(assign->getRight(), value))
			continue;
		int slot = localSlot(b, functionIndex, target, initNodes[i]->getLine().line);
		if (slot < 0)
			return -1;
		if (!b.model.functions[functionIndex]->slots[slot].isInt)
			continue;
		counter = slot;
		start = value;
	}
	return counter;
}

// Supported for shape:
//   int i = <literal>; i <op> <literal>; ++i / i += <literal> / i = i + <literal>
bool analyseFor(Builder& b, int functionIndex, TIntermNode* initNode, TIntermLoop* loop, int& count)
{
	count = 0;
	if (loop->getType() != ELoopFor)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"only for loops with compile-time iteration counts are supported");
		return false;
	}

	TIntermBinary* cmp = loop->getCondition() ? loop->getCondition()->getAsBinaryNode() : 0;
	if (!cmp || !(cmp->getOp() == EOpLessThan || cmp->getOp() == EOpLessThanEqual ||
		cmp->getOp() == EOpGreaterThan || cmp->getOp() == EOpGreaterThanEqual) ||
		!cmp->getLeft() || !cmp->getLeft()->getAsSymbolNode())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop condition must compare the counter against an integer literal");
		return false;
	}
	int counter = localSlot(b, functionIndex, cmp->getLeft()->getAsSymbolNode(), loop->getLine().line);
	if (counter < 0) return false;
	if (!b.model.functions[functionIndex]->slots[counter].isInt)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line, "for loop counter must be an int");
		return false;
	}
	double bound;
	if (!literal(cmp->getRight(), bound))
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop condition must compare the counter against an integer literal");
		return false;
	}

	double start = 0.0;
	int initCounter = counterFromInitializer(b, functionIndex, initNode, start);
	if (!b.error.empty())
		return false;
	if (initCounter < 0)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop must initialize its int counter from a literal");
		return false;
	}
	if (initCounter != counter)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop must initialize the counter used by its condition");
		return false;
	}

	double step = 0.0;
	TIntermTyped* expr = loop->getExpression();
	if (expr)
	{
		if (TIntermUnary* un = expr->getAsUnaryNode())
		{
			TIntermSymbol* s = un->getOperand() ? un->getOperand()->getAsSymbolNode() : 0;
			if ((un->getOp() == EOpPreIncrement || un->getOp() == EOpPostIncrement) && s &&
				localSlot(b, functionIndex, s, loop->getLine().line) == counter)
				step = 1.0;
		}
		else if (TIntermBinary* bin = expr->getAsBinaryNode())
		{
			TIntermSymbol* s = bin->getLeft() ? bin->getLeft()->getAsSymbolNode() : 0;
			double v;
			if ((bin->getOp() == EOpAddAssign || bin->getOp() == EOpSubAssign) && s &&
				localSlot(b, functionIndex, s, loop->getLine().line) == counter && literal(bin->getRight(), v))
				step = bin->getOp() == EOpSubAssign ? -v : v;
			else if (bin->getOp() == EOpAssign && s &&
				localSlot(b, functionIndex, s, loop->getLine().line) == counter)
			{
				TIntermBinary* rhs = bin->getRight() ? bin->getRight()->getAsBinaryNode() : 0;
				if (rhs && rhs->getOp() == EOpAdd && rhs->getLeft() && rhs->getLeft()->getAsSymbolNode() &&
					localSlot(b, functionIndex, rhs->getLeft()->getAsSymbolNode(), loop->getLine().line) == counter &&
					literal(rhs->getRight(), v))
					step = v;
			}
		}
	}
	if (step == 0.0)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop step must be a constant integer increment");
		return false;
	}

	double iterations = 0.0;
	switch (cmp->getOp())
	{
	case EOpLessThan:         iterations = std::ceil((bound - start) / step); break;
	case EOpLessThanEqual:    iterations = std::floor((bound - start) / step) + 1.0; break;
	case EOpGreaterThan:      iterations = std::ceil((start - bound) / (-step)); break;
	case EOpGreaterThanEqual: iterations = std::floor((start - bound) / (-step)) + 1.0; break;
	default: break;
	}
	if (iterations < 0.0)
		iterations = 0.0;
	if (!finite(iterations) || iterations > 16.0)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, loop->getLine().line,
			"for loop must have a compile-time iteration count between 0 and 16");
		return false;
	}
	count = (int)iterations;

	if (loop->getBody())
	{
		struct Scanner : public TIntermTraverser
		{
			static bool onBranch(bool, TIntermBranch* br, TIntermTraverser* it)
			{
				if (br->getFlowOp() == EOpBreak || br->getFlowOp() == EOpContinue)
				{
					Scanner* self = static_cast<Scanner*>(it);
					self->bad = true;
					self->line = br->getLine().line;
				}
				return true;
			}
			bool bad;
			int line;
			Scanner() : bad(false), line(0) { visitBranch = onBranch; }
		} scanner;
		loop->getBody()->traverse(&scanner);
		if (scanner.bad)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, scanner.line,
				"break and continue are not part of the precision model");
			return false;
		}
	}
	return true;
}

Stmt* convertStmt(Builder& b, int functionIndex, TIntermNode* node)
{
	if (!node)
		return 0;
	int line = node->getLine().line;
	if (TIntermDeclaration* decl = node->getAsDeclaration())
		return convertDeclaration(b, functionIndex, decl);
	if (TIntermBinary* bin = node->getAsBinaryNode())
	{
		switch (bin->getOp())
		{
		case EOpAssign:
		case EOpAddAssign:
		case EOpSubAssign:
		case EOpMulAssign:
		case EOpVectorTimesScalarAssign:
		case EOpDivAssign:
			return convertAssignStmt(b, functionIndex, bin);
		default:
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"unsupported expression statement in this precision model");
			return 0;
		}
	}
	if (TIntermSelection* sel = node->getAsSelectionNode())
	{
		if (sel->getBasicType() != EbtVoid)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"ternary selection is not part of the precision model");
			return 0;
		}
		return convertIf(b, functionIndex, sel);
	}
	if (TIntermBranch* br = node->getAsBranchNode())
	{
		if (br->getFlowOp() != EOpReturn)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
				"break, continue and discard are not part of the precision model");
			return 0;
		}
		return convertReturn(b, functionIndex, br);
	}
	if (node->getAsLoopNode())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line,
			"for loop is missing its compile-time initializer");
		return 0;
	}
	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		if (agg->getOp() == EOpSequence)
			return convertSequence(b, functionIndex, agg);
	}
	b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "unsupported statement in this precision model");
	return 0;
}

Stmt* convertSequence(Builder& b, int functionIndex, TIntermAggregate* agg)
{
	Stmt* block = newStmt(Stmt::KBlock, agg->getLine().line);
	TNodeArray& nodes = agg->getNodes();
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		// A for statement is either the loop node itself or a sequence wrapper
		// holding just the loop. The initializer is the preceding statement.
		TIntermLoop* loop = nodes[i]->getAsLoopNode();
		if (!loop)
		{
			TIntermAggregate* wrapper = nodes[i]->getAsAggregate();
			if (wrapper && wrapper->getOp() == EOpSequence && wrapper->getNodes().size() == 1)
				loop = wrapper->getNodes()[0]->getAsLoopNode();
		}
		if (loop)
		{
			TIntermNode* init = i > 0 ? nodes[i - 1] : 0;
			int iterations;
			if (!analyseFor(b, functionIndex, init, loop, iterations))
				return 0;
			// The loop initializer was already converted as the preceding
			// statement; fold it into the loop and drop the standalone copy.
			if (!block->stmts.empty())
				block->stmts.pop_back();
			Stmt* s = newStmt(Stmt::KFor, nodes[i]->getLine().line);
			s->iterations = iterations;
			s->body = convertList(b, functionIndex, loop->getBody());
			if (!s->body) return 0;
			block->stmts.push_back(trackStmt(b, s));
			continue;
		}
		Stmt* s = convertStmt(b, functionIndex, nodes[i]);
		if (!s) return 0;
		block->stmts.push_back(s);
	}
	return trackStmt(b, block);
}

// Registers the local declarations of a function body as slots. Parameters
// have already been registered. Ordinals follow AST declaration order.
bool registerLocals(Builder& b, int functionIndex, TIntermNode* body)
{
	struct Walker : public TIntermTraverser
	{
		static bool onDecl(bool pre, TIntermDeclaration* decl, TIntermTraverser* it)
		{
			if (!pre)
				return true;
			Walker* self = static_cast<Walker*>(it);
			TIntermTyped* inner = decl->getDeclaration();
			TIntermSymbol* sym = 0;
			if (inner && inner->getAsSymbolNode())
				sym = inner->getAsSymbolNode();
			else if (inner && inner->getAsBinaryNode() && inner->getAsBinaryNode()->getLeft())
				sym = inner->getAsBinaryNode()->getLeft()->getAsSymbolNode();
			if (!sym)
				return true;
			Function& fn = *self->builder->model.functions[self->functionIndex];
			if (self->builder->symbolFunction.count(sym->getId()))
				return true;
			// Matrices, arrays, structs and other non-float/int declarations are
			// outside the precision model.
			if (sym->isMatrix() || sym->isArray() || sym->getBasicType() == EbtStruct ||
				(sym->getBasicType() != EbtFloat && sym->getBasicType() != EbtInt &&
				 sym->getBasicType() != EbtBool))
			{
				self->builder->fail(Hlsl2Glsl_PrecisionStatusUnsupported, decl->getLine().line,
					"only float/half and int/bool locals are part of the precision model");
				return true;
			}
			if (!sym->isScalar() && !sym->isVector())
			{
				self->builder->fail(Hlsl2Glsl_PrecisionStatusUnsupported, decl->getLine().line,
					"only scalar and vector locals are part of the precision model");
				return true;
			}
			Slot slot;
			slot.name = sym->getSymbol().c_str();
			slot.width = sym->isVector() ? sym->getRowsCount() : 1;
			slot.half = sym->getBasicType() == EbtFloat && sym->getPrecision() == EbpMedium;
			slot.isInt = sym->getBasicType() == EbtInt;
			slot.isParam = false;
			slot.line = decl->getLine().line;
			slot.astId = sym->getId();
			slot.astSymbol = sym;
			slot.astDecl = decl;
			int index = (int)fn.slots.size();
			fn.slots.push_back(slot);
			self->builder->symbolFunction[slot.astId] = self->functionIndex;
			self->builder->symbolSlot[slot.astId] = index;
			return true;
		}
		Builder* builder;
		int functionIndex;
		Walker(Builder* b, int f) : builder(b), functionIndex(f) { visitDeclaration = onDecl; }
	} walker(&b, functionIndex);
	if (body)
		body->traverse(&walker);
	return b.error.empty();
}

int ensureFunction(Builder& b, const std::string& mangled)
{
	// A function currently on the construction stack is recursive, whether or
	// not it has been registered in byMangled yet (it is registered before its
	// body is converted, so self- and mutual recursion both hit this).
	if (b.building.count(mangled))
	{
		std::map<std::string, TIntermAggregate*>::iterator def = b.defs.find(mangled);
		int line = def != b.defs.end() ? def->second->getLine().line : 0;
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "recursive helpers are not supported");
		return -1;
	}
	std::map<std::string, int>::iterator existing = b.model.byMangled.find(mangled);
	if (existing != b.model.byMangled.end())
	{
		Function& fn = *b.model.functions[existing->second];
		if (fn.unsupported)
		{
			b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, fn.unsupportedLine, fn.unsupportedMessage);
			return -1;
		}
		return existing->second;
	}
	std::map<std::string, TIntermAggregate*>::iterator def = b.defs.find(mangled);
	if (def == b.defs.end())
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, 0,
			"call to an undefined or built-in function '" + mangled + "'");
		return -1;
	}
	b.building.insert(mangled);

	TIntermAggregate* node = def->second;
	Function* fn = new Function();
	fn->plainName = node->getPlainName().c_str();
	fn->mangledName = mangled;
	fn->line = node->getLine().line;
	fn->astNode = node;
	bool returnVoid = node->getBasicType() == EbtVoid;
	fn->returnWidth = returnVoid ? 0 : typeWidth(node->getType());
	fn->returnHalf = node->getBasicType() == EbtFloat && node->getPrecision() == EbpMedium;
	if (!returnVoid && fn->returnWidth < 0)
	{
		delete fn;
		b.building.erase(mangled);
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, node->getLine().line, "unsupported helper return type");
		return -1;
	}

	int index = (int)b.model.functions.size();
	b.model.functions.push_back(fn);
	b.model.byMangled[mangled] = index;

	std::stringstream sig;
	sig << fn->plainName << "(";
	bool first = true;
	TNodeArray& nodes = node->getNodes();
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermAggregate* params = nodes[i] ? nodes[i]->getAsAggregate() : 0;
		if (!params || params->getOp() != EOpParameters)
			continue;
		TNodeArray& pnodes = params->getNodes();
		for (size_t p = 0; p < pnodes.size(); ++p)
		{
			TIntermTyped* pt = pnodes[p]->getAsTyped();
			TIntermSymbol* psym = pnodes[p]->getAsSymbolNode();
			if (!pt || !psym)
			{
				fn->unsupported = true;
				fn->unsupportedLine = node->getLine().line;
				fn->unsupportedMessage = "unsupported helper parameter";
				b.building.erase(mangled);
				return index;
			}
			if (pt->getQualifier() == EvqOut || pt->getQualifier() == EvqInOut)
			{
				fn->unsupported = true;
				fn->unsupportedLine = pt->getLine().line;
				fn->unsupportedMessage = "out and inout parameters are not part of the precision model";
				b.building.erase(mangled);
				return index;
			}
			if (pt->isMatrix() || pt->isArray() || pt->getBasicType() == EbtStruct ||
				(pt->getBasicType() != EbtFloat && pt->getBasicType() != EbtInt &&
				 pt->getBasicType() != EbtBool))
			{
				fn->unsupported = true;
				fn->unsupportedLine = pt->getLine().line;
				fn->unsupportedMessage = "only float/half and int/bool parameters are part of the precision model";
				b.building.erase(mangled);
				return index;
			}
			Slot slot;
			slot.width = pt->isVector() ? pt->getRowsCount() : 1;
			slot.half = pt->getBasicType() == EbtFloat && pt->getPrecision() == EbpMedium;
			slot.isInt = pt->getBasicType() == EbtInt;
			slot.isParam = true;
			slot.line = pt->getLine().line;
			slot.astId = psym->getId();
			slot.astSymbol = psym;
			slot.name = psym->getSymbol().c_str();
			if (slot.width < 1 || slot.width > 4)
			{
				fn->unsupported = true;
				fn->unsupportedLine = pt->getLine().line;
				fn->unsupportedMessage = "unsupported helper parameter width";
				b.building.erase(mangled);
				return index;
			}
			int slotIndex = (int)fn->slots.size();
			fn->slots.push_back(slot);
			fn->params.push_back(slotIndex);
			b.symbolFunction[slot.astId] = index;
			b.symbolSlot[slot.astId] = slotIndex;
			if (!first)
				sig << ",";
			first = false;
			sig << pt->getBasicString() << slot.width;
		}
	}
	sig << ")";
	fn->signature = sig.str();

	// Register locals first so declarations can refer to their slots in any
	// order during conversion.
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermAggregate* agg = nodes[i] ? nodes[i]->getAsAggregate() : 0;
		if (agg && agg->getOp() == EOpParameters)
			continue;
		registerLocals(b, index, nodes[i]);
		if (!b.error.empty())
		{
			fn->unsupported = true;
			fn->unsupportedLine = b.errorLine;
			fn->unsupportedMessage = b.error;
			b.building.erase(mangled);
			return index;
		}
	}

	Stmt* body = newStmt(Stmt::KBlock, node->getLine().line);
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		TIntermAggregate* agg = nodes[i] ? nodes[i]->getAsAggregate() : 0;
		if (agg && agg->getOp() == EOpParameters)
			continue;
		Stmt* s = convertStmt(b, index, nodes[i]);
		if (!s)
		{
			fn->unsupported = true;
			fn->unsupportedLine = b.errorLine;
			fn->unsupportedMessage = b.error;
			b.building.erase(mangled);
			return index;
		}
		body->stmts.push_back(s);
	}
	trackStmt(b, body);
	fn->body = body;
	b.building.erase(mangled);
	return index;
}

bool collectCandidates(Builder& b)
{
	// Sort candidates by stable ID and rewrite slot candidate indices.
	struct Pending
	{
		std::string id;
		int functionIndex;
		int slot;
		int width;
		int line;
	};
	std::vector<Pending> pending;
	for (size_t f = 0; f < b.model.functions.size(); ++f)
	{
		Function& fn = *b.model.functions[f];
		if (fn.unsupported || (!fn.isEntry && fn.body == 0))
			continue;
		for (size_t i = 0; i < fn.slots.size(); ++i)
		{
			if (!fn.slots[i].half)
				continue;
			Pending p;
			std::stringstream s;
			if (fn.slots[i].isParam)
			{
				int ordinal = 0;
				for (size_t q = 0; q < fn.params.size(); ++q)
					if (fn.params[q] == (int)i)
						ordinal = (int)q;
				s << fn.signature << "|param" << ordinal;
			}
			else
				s << fn.signature << "|local" << (int)i - (int)fn.params.size();
			p.id = s.str();
			p.functionIndex = (int)f;
			p.slot = (int)i;
			p.width = fn.slots[i].width;
			p.line = fn.slots[i].line;
			pending.push_back(p);
		}
		if (fn.returnHalf && fn.returnWidth > 0)
		{
			Pending p;
			p.id = fn.signature + "|ret";
			p.functionIndex = (int)f;
			p.slot = -1;
			p.width = fn.returnWidth;
			p.line = fn.line;
			pending.push_back(p);
		}
	}
	if (pending.size() > 12)
	{
		b.fail(Hlsl2Glsl_PrecisionStatusUnsupported, 0, "more than 12 promotion candidates are reachable");
		return false;
	}
	std::sort(pending.begin(), pending.end(), [](const Pending& a, const Pending& c) { return a.id < c.id; });
	for (size_t i = 0; i < pending.size(); ++i)
	{
		CandidateInfo info;
		info.id = pending[i].id;
		info.line = pending[i].line;
		info.width = pending[i].width;
		info.promoted = false;
		info.functionIndex = pending[i].functionIndex;
		info.slot = pending[i].slot;
		Function& fn = *b.model.functions[info.functionIndex];
		if (info.slot < 0)
			fn.returnCandidate = (int)i;
		else
			fn.slots[info.slot].candidate = (int)i;
		b.model.candidates.push_back(info);
	}
	return true;
}

// ---------------------------------------------------------------------------
// Evaluation
// ---------------------------------------------------------------------------

struct Frame
{
	const Function* fn;
	std::vector<Value> slots;
	std::vector<char> initialized;
	explicit Frame(const Function* f) : fn(f), slots(f->slots.size()), initialized(f->slots.size(), 0) {}
};

struct Ctx
{
	Frame* frame;
	Value output;
	bool hasOutput;
	explicit Ctx(Frame* f) : frame(f), hasOutput(false) {}
};

struct Evaluator
{
	const Model& model;
	const Request& request;
	const std::vector<char>& promoted;
	EvalResult& result;
	int depth;

	Evaluator(const Model& m, const Request& r, const std::vector<char>& p, EvalResult& out)
	: model(m), request(r), promoted(p), result(out), depth(0) {}

	bool fail(Hlsl2Glsl_PrecisionStatus status, int line, const std::string& message)
	{
		if (result.status == Hlsl2Glsl_PrecisionStatusOk)
		{
			result.status = status;
			result.reason = status;
			result.line = line;
			result.message = message;
		}
		return false;
	}

	bool isPromoted(int candidate) const
	{
		return candidate >= 0 && candidate < (int)promoted.size() && promoted[candidate] != 0;
	}

	bool mergeOutput(Ctx& ctx, const Value& v)
	{
		if (!ctx.hasOutput)
		{
			ctx.output = v;
			ctx.hasOutput = true;
		}
		else
		{
			Value merged;
			hullValue(merged, ctx.output, v);
			ctx.output = merged;
		}
		return true;
	}

	bool store(Ctx& ctx, int slot, const Value& v)
	{
		const Slot& s = ctx.frame->fn->slots[slot];
		if (v.width != s.width)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, v.line, "value width does not match its declaration");
		for (int i = 0; i < v.width; ++i)
		{
			if (!finite(v.c[i].lo) || !finite(v.c[i].hi) || !finite(v.c[i].err) || v.c[i].lo > v.c[i].hi)
				return fail(Hlsl2Glsl_PrecisionStatusUnsupported, v.line, "internal interval failure");
		}
		Value stored = v;
		if (s.half && !isPromoted(s.candidate))
		{
			for (int i = 0; i < v.width; ++i)
			{
				if (!quantizeHalf(stored.c[i], v.line))
					return fail(Hlsl2Glsl_PrecisionStatusHalfRangeOverflow, v.line,
						"half storage overflows the range of '" + s.name + "'");
			}
		}
		ctx.frame->slots[slot] = stored;
		ctx.frame->initialized[slot] = 1;
		return true;
	}

	// Binds an entry input with no storage quantization (E=0 by contract), even
	// when the entry parameter itself is declared half.
	bool bindEntryInput(Ctx& ctx, int slot, const Value& v)
	{
		if (v.width != ctx.frame->fn->slots[slot].width)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, v.line, "entry input width mismatch");
		ctx.frame->slots[slot] = v;
		ctx.frame->initialized[slot] = 1;
		return true;
	}

	bool load(Ctx& ctx, int slot, int line, Value& out)
	{
		if (!ctx.frame->initialized[slot])
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, line, "read of an uninitialized local");
		out = ctx.frame->slots[slot];
		out.line = line;
		return true;
	}

	bool eval(const Ctx& ctx, const Expr* e, Value& out)
	{
		if (!e)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, 0, "missing expression");
		switch (e->kind)
		{
		case Expr::KConst:
			out = Value(e->width);
			out.line = e->line;
			for (int i = 0; i < e->width; ++i)
			{
				double v = e->consts[std::min(i, e->constCount - 1)];
				out.c[i].lo = outwardDown(v);
				out.c[i].hi = outwardUp(v);
				out.c[i].err = 0.0;
				out.c[i].line = e->line;
			}
			return true;
		case Expr::KSlot:
			return load(const_cast<Ctx&>(ctx), e->slot, e->line, out);
		case Expr::KUniform:
			{
				if (e->rangeIndex < 0 || e->rangeIndex >= (int)request.uniforms.size())
					return fail(Hlsl2Glsl_PrecisionStatusMissingRange, e->line, "missing uniform range");
				const RequestRange& r = request.uniforms[e->rangeIndex];
				out = Value(e->width);
				out.line = e->line;
				for (int i = 0; i < e->width; ++i)
				{
					out.c[i].lo = outwardDown(r.low[i]);
					out.c[i].hi = outwardUp(r.high[i]);
					out.c[i].err = 0.0;
					out.c[i].line = e->line;
				}
				return true;
			}
		case Expr::KAdd:
		case Expr::KSub:
		case Expr::KMul:
		case Expr::KDiv:
			return evalArith(ctx, e, out);
		case Expr::KNeg:
			{
				Value a;
				if (!eval(ctx, e->args[0], a)) return false;
				out = Value(a.width);
				out.line = e->line;
				for (int i = 0; i < a.width; ++i)
				{
					if (!makeComp(out.c[i], -a.c[i].hi, -a.c[i].lo, a.c[i].err, e->line))
						return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "arithmetic overflow");
				}
				return true;
			}
		case Expr::KConstruct:
			return evalConstruct(ctx, e, out);
		case Expr::KSwizzle:
			{
				Value a;
				if (!eval(ctx, e->args[0], a)) return false;
				out = Value(e->width);
				out.line = e->line;
				for (int i = 0; i < e->width; ++i)
				{
					int idx = e->swiz[i];
					if (idx < 0 || idx >= a.width)
						return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "swizzle component out of range");
					out.c[i] = a.c[idx];
					out.c[i].line = e->line;
				}
				return true;
			}
		case Expr::KDot:
			return evalDot(ctx, e, out);
		case Expr::KCall:
			return evalCall(ctx, e, out);
		}
		return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "unsupported expression at evaluation time");
	}

	bool evalArith(const Ctx& ctx, const Expr* e, Value& out)
	{
		Value a, b;
		if (!eval(ctx, e->args[0], a) || !eval(ctx, e->args[1], b))
			return false;
		int width = std::max(a.width, b.width);
		if ((a.width != width && a.width != 1) || (b.width != width && b.width != 1))
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "arithmetic operand width mismatch");
		out = Value(width);
		out.line = e->line;
		for (int i = 0; i < width; ++i)
		{
			const Comp& ca = a.c[a.width == 1 ? 0 : i];
			const Comp& cb = b.c[b.width == 1 ? 0 : i];
			bool ok;
			if (e->kind == Expr::KAdd) ok = addComp(ca, cb, out.c[i], e->line);
			else if (e->kind == Expr::KSub) ok = subComp(ca, cb, out.c[i], e->line);
			else if (e->kind == Expr::KMul) ok = multiplyComp(ca, cb, out.c[i], e->line);
			else ok = divComp(ca, e->divisor, out.c[i], e->line);
			if (!ok)
				return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "arithmetic overflow or invalid division");
		}
		return true;
	}

	bool evalConstruct(const Ctx& ctx, const Expr* e, Value& out)
	{
		std::vector<Value> args;
		for (size_t i = 0; i < e->args.size(); ++i)
		{
			Value v;
			if (!eval(ctx, e->args[i], v)) return false;
			args.push_back(v);
		}
		out = Value(e->width);
		out.line = e->line;
		if (args.size() == 1 && args[0].width == 1)
		{
			for (int i = 0; i < e->width; ++i)
				out.c[i] = args[0].c[0];
			return true;
		}
		int pos = 0;
		for (size_t i = 0; i < args.size(); ++i)
			for (int j = 0; j < args[i].width; ++j)
				if (pos < e->width)
					out.c[pos++] = args[i].c[j];
		if (pos < e->width)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "constructor does not fill all components");
		return true;
	}

	bool evalDot(const Ctx& ctx, const Expr* e, Value& out)
	{
		Value a, b;
		if (!eval(ctx, e->args[0], a) || !eval(ctx, e->args[1], b))
			return false;
		if (a.width != b.width)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "dot operand width mismatch");
		Comp acc;
		acc.lo = acc.hi = acc.err = 0.0;
		acc.line = e->line;
		for (int i = 0; i < a.width; ++i)
		{
			Comp prod, sum;
			if (!multiplyComp(a.c[i], b.c[i], prod, e->line) || !addComp(acc, prod, sum, e->line))
				return fail(Hlsl2Glsl_PrecisionStatusUnsupported, e->line, "arithmetic overflow in dot");
			acc = sum;
		}
		out = Value(1);
		out.line = e->line;
		out.c[0] = acc;
		return true;
	}

	bool evalCall(const Ctx& ctx, const Expr* call, Value& out)
	{
		if (call->callee < 0 || call->callee >= (int)model.functions.size())
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line, "unknown helper");
		if (depth > 64)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line, "call depth limit exceeded");
		const Function& callee = *model.functions[call->callee];
		if (callee.isEntry)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line, "the entry function cannot be called");
		std::vector<Value> args;
		for (size_t i = 0; i < call->args.size(); ++i)
		{
			Value v;
			if (!eval(ctx, call->args[i], v)) return false;
			args.push_back(v);
		}
		if (args.size() != callee.params.size())
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line, "helper call arity mismatch");

		++depth;
		Frame frame(&callee);
		Ctx inner(&frame);
		bool ok = true;
		for (size_t i = 0; i < args.size() && ok; ++i)
		{
			// Parameter copy-in quantization.
			const Slot& p = callee.slots[callee.params[i]];
			if (args[i].width != p.width)
				ok = fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line, "helper argument width mismatch");
			else
				ok = store(inner, callee.params[i], args[i]);
		}
		bool terminated = false;
		if (ok)
			ok = execBlock(inner, callee.body, terminated);
		--depth;
		if (!ok) return false;
		if (!terminated || !inner.hasOutput)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, call->line,
				"helper '" + callee.plainName + "' does not return on every analyzed path");

		Value ret = inner.output;
		if (callee.returnHalf && !isPromoted(callee.returnCandidate))
		{
			for (int i = 0; i < ret.width; ++i)
			{
				if (!quantizeHalf(ret.c[i], call->line))
					return fail(Hlsl2Glsl_PrecisionStatusHalfRangeOverflow, call->line,
						"half return slot overflows in '" + callee.plainName + "'");
			}
		}
		out = ret;
		return true;
	}

	bool execBlock(Ctx& ctx, Stmt* block, bool& terminated)
	{
		terminated = false;
		if (!block)
			return true;
		for (size_t i = 0; i < block->stmts.size(); ++i)
		{
			if (!execStmt(ctx, block->stmts[i], terminated))
				return false;
			if (terminated)
				return true;
		}
		return true;
	}

	bool execStmt(Ctx& ctx, Stmt* s, bool& terminated)
	{
		terminated = false;
		switch (s->kind)
		{
		case Stmt::KBlock:
			return execBlock(ctx, s, terminated);
		case Stmt::KDecl:
			{
				if (!s->hasInit)
					return true;
				Value v;
				if (!eval(ctx, s->expr, v)) return false;
				return store(ctx, s->slot, v);
			}
		case Stmt::KAssign:
			return execAssign(ctx, s);
		case Stmt::KIf:
			return execIf(ctx, s, terminated);
		case Stmt::KReturn:
			{
				terminated = true;
				if (ctx.frame->fn->returnWidth == 0)
					return true;
				Value v;
				if (!eval(ctx, s->expr, v)) return false;
				return mergeOutput(ctx, v);
			}
		case Stmt::KFor:
			return execFor(ctx, s, terminated);
		}
		return fail(Hlsl2Glsl_PrecisionStatusUnsupported, s->line, "unsupported statement at evaluation time");
	}

	bool execAssign(Ctx& ctx, Stmt* s)
	{
		Value v;
		if (!eval(ctx, s->expr, v)) return false;
		if (!s->compound)
			return store(ctx, s->slot, v);
		Value cur;
		if (!load(ctx, s->slot, s->line, cur)) return false;
		Value res(cur.width);
		res.line = s->line;
		for (int i = 0; i < cur.width; ++i)
		{
			const Comp& a = cur.c[i];
			const Comp& b = v.c[v.width == 1 ? 0 : i];
			bool ok;
			if (s->aop == Stmt::AAdd) ok = addComp(a, b, res.c[i], s->line);
			else if (s->aop == Stmt::ASub) ok = subComp(a, b, res.c[i], s->line);
			else if (s->aop == Stmt::AMul) ok = multiplyComp(a, b, res.c[i], s->line);
			else ok = divComp(a, s->threshold, res.c[i], s->line);
			if (!ok)
				return fail(Hlsl2Glsl_PrecisionStatusUnsupported, s->line, "arithmetic overflow");
		}
		return store(ctx, s->slot, res);
	}

	bool execIf(Ctx& ctx, Stmt* s, bool& terminated)
	{
		Value cond;
		if (!eval(ctx, s->cond, cond)) return false;
		if (cond.width != 1)
			return fail(Hlsl2Glsl_PrecisionStatusUnsupported, s->line, "non-scalar if condition");
		const Comp& c = cond.c[0];
		const double threshold = s->threshold;
		const bool greater = s->condOp == EOpGreaterThan;

		// Decide on which side of the comparison the ideal interval lies. The
		// comparison is "value > threshold" or "value < threshold".
		terminated = false;
		if (threshold < c.lo)
		{
			// The ideal value is strictly above the threshold. It is only stable
			// if the stored half value cannot fall to (or below) the threshold.
			if (c.err > 0.0 && c.lo - threshold <= c.err)
				return fail(Hlsl2Glsl_PrecisionStatusUnstableBranch, s->line,
					"branch is unstable: the half-rounded condition can cross its threshold");
			return greater ? execBlockOrEmpty(ctx, s->thenB, terminated)
			               : execBlockOrEmpty(ctx, s->elseB, terminated);
		}
		if (threshold > c.hi)
		{
			// The ideal value is strictly below the threshold.
			if (c.err > 0.0 && threshold - c.hi <= c.err)
				return fail(Hlsl2Glsl_PrecisionStatusUnstableBranch, s->line,
					"branch is unstable: the half-rounded condition can cross its threshold");
			return greater ? execBlockOrEmpty(ctx, s->elseB, terminated)
			               : execBlockOrEmpty(ctx, s->thenB, terminated);
		}
		// The ideal interval straddles the threshold. With exactly zero error the
		// value is known precisely but the reference selects per point, so both
		// sides are analyzed. With any positive error the branch is unstable.
		if (c.err != 0.0)
			return fail(Hlsl2Glsl_PrecisionStatusUnstableBranch, s->line,
				"branch is unstable: the ideal interval straddles its threshold");
		return execBothBranches(ctx, s, terminated);
	}

	bool execBlockOrEmpty(Ctx& ctx, Stmt* block, bool& terminated)
	{
		terminated = false;
		if (!block)
			return true;
		return execBlock(ctx, block, terminated);
	}

	// E==0 with an interval straddling the threshold: analyze both branches on
	// copies of the incoming state, merge the states and hull the outputs.
	bool execBothBranches(Ctx& ctx, Stmt* s, bool& terminated)
	{
		Frame thenFrame = *ctx.frame;
		Frame elseFrame = *ctx.frame;
		Ctx thenCtx(&thenFrame);
		thenCtx.output = ctx.output;
		thenCtx.hasOutput = ctx.hasOutput;
		Ctx elseCtx(&elseFrame);
		elseCtx.output = ctx.output;
		elseCtx.hasOutput = ctx.hasOutput;

		bool thenTerm = false, elseTerm = false;
		if (!execBlockOrEmpty(thenCtx, s->thenB, thenTerm)) return false;
		if (!execBlockOrEmpty(elseCtx, s->elseB, elseTerm)) return false;

		// Merge return alternatives.
		Value out;
		bool hasOut = false;
		if (thenCtx.hasOutput) { out = thenCtx.output; hasOut = true; }
		if (elseCtx.hasOutput)
		{
			if (hasOut) { Value h; hullValue(h, out, elseCtx.output); out = h; }
			else { out = elseCtx.output; hasOut = true; }
		}
		ctx.hasOutput = hasOut;
		if (hasOut) ctx.output = out;

		if (thenTerm && elseTerm)
		{
			terminated = true;
			return true;
		}
		if (thenTerm)
		{
			*ctx.frame = elseFrame;
			terminated = false;
			return true;
		}
		if (elseTerm)
		{
			*ctx.frame = thenFrame;
			terminated = false;
			return true;
		}
		// Merge states: hull intervals and take the maximum error.
		for (size_t i = 0; i < ctx.frame->slots.size(); ++i)
		{
			if (!thenFrame.initialized[i] || !elseFrame.initialized[i])
			{
				ctx.frame->initialized[i] = thenFrame.initialized[i] && elseFrame.initialized[i];
				continue;
			}
			Value merged;
			hullValue(merged, thenFrame.slots[i], elseFrame.slots[i]);
			ctx.frame->slots[i] = merged;
			ctx.frame->initialized[i] = 1;
		}
		terminated = false;
		return true;
	}

	bool execFor(Ctx& ctx, Stmt* s, bool& terminated)
	{
		terminated = false;
		for (int i = 0; i < s->iterations; ++i)
		{
			bool term = false;
			if (!execBlockOrEmpty(ctx, s->body, term)) return false;
			if (term)
			{
				terminated = true;
				return true;
			}
		}
		return true;
	}
};

} // namespace

Model::~Model()
{
	for (size_t i = 0; i < functions.size(); ++i)
		delete functions[i];
	for (size_t i = 0; i < exprs.size(); ++i)
		delete exprs[i];
	for (size_t i = 0; i < stmts.size(); ++i)
		delete stmts[i];
}

// ---------------------------------------------------------------------------
// Public entry for model construction
// ---------------------------------------------------------------------------

Model* buildModel(void* treeRoot, const Request& request, EvalResult& failure)
{
	Model* model = new Model();
	Builder b(*model);
	b.request = &request;

	TIntermNode* root = static_cast<TIntermNode*>(treeRoot);
	TIntermAggregate* rootAgg = root ? root->getAsAggregate() : 0;
	if (!rootAgg)
	{
		failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		failure.message = "unexpected or missing typed AST root";
		delete model;
		return 0;
	}

	// The root is a sequence when the shader declares globals, otherwise it can
	// be the single function definition aggregate itself.
	std::vector<TIntermAggregate*> defs;
	if (rootAgg->getOp() == EOpSequence)
	{
		TNodeArray& nodes = rootAgg->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			TIntermAggregate* def = nodes[i] ? nodes[i]->getAsAggregate() : 0;
			if (def && def->getOp() == EOpFunction)
				defs.push_back(def);
		}
	}
	else if (rootAgg->getOp() == EOpFunction)
		defs.push_back(rootAgg);
	else
	{
		failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		failure.message = "unexpected typed AST root";
		delete model;
		return 0;
	}
	for (size_t i = 0; i < defs.size(); ++i)
		b.defs[defs[i]->getName().c_str()] = defs[i];

	// Resolve the entry definition. The compiler renames the HLSL "main" to
	// the mangled name "xlat_main(...)"; the plain name stays "main".
	TIntermAggregate* entryDef = 0;
	const std::string entryWanted = request.entry;
	for (std::map<std::string, TIntermAggregate*>::iterator it = b.defs.begin(); it != b.defs.end(); ++it)
	{
		std::string plain = it->second->getPlainName().c_str();
		bool matches = (plain == entryWanted);
		if (!matches && entryWanted == "main" && it->first.compare(0, 9, "xlat_main") == 0)
			matches = true;
		if (!matches)
			continue;
		if (entryDef)
		{
			failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
			failure.message = "entry function name is ambiguous";
			delete model;
			return 0;
		}
		entryDef = it->second;
	}
	if (!entryDef)
	{
		failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		failure.message = "entry function '" + request.entry + "' not found";
		delete model;
		return 0;
	}

	int entryIndex = ensureFunction(b, entryDef->getName().c_str());
	if (entryIndex < 0 || !b.error.empty())
	{
		failure.status = failure.reason = b.errorStatus;
		failure.line = b.errorLine;
		failure.message = b.error;
		delete model;
		return 0;
	}
	if (model->functions[entryIndex]->unsupported)
	{
		failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		failure.line = model->functions[entryIndex]->unsupportedLine;
		failure.message = model->functions[entryIndex]->unsupportedMessage;
		delete model;
		return 0;
	}
	model->entry = entryIndex;
	model->functions[entryIndex]->isEntry = true;

	Function& entry = *model->functions[entryIndex];
	if (entry.returnWidth != 4)
	{
		failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		failure.line = entry.line;
		failure.message = "the entry function must return four float components";
		delete model;
		return 0;
	}

	// Validate entry input ranges by name and component count.
	for (size_t i = 0; i < entry.params.size(); ++i)
	{
		const Slot& slot = entry.slots[entry.params[i]];
		const RequestRange* found = 0;
		for (size_t r = 0; r < request.inputs.size(); ++r)
			if (request.inputs[r].name == slot.name)
				found = &request.inputs[r];
		if (!found)
		{
			failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusMissingRange;
			failure.line = slot.line;
			failure.message = "missing entry input range for '" + slot.name + "'";
			delete model;
			return 0;
		}
		if (found->components != slot.width)
		{
			failure.status = failure.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
			failure.line = slot.line;
			failure.message = "entry input '" + slot.name + "' range component count does not match its declaration";
			delete model;
			return 0;
		}
	}

	if (!collectCandidates(b))
	{
		failure.status = failure.reason = b.errorStatus;
		failure.line = b.errorLine;
		failure.message = b.error;
		delete model;
		return 0;
	}
	model->built = true;
	return model;
}

void evaluateModel(const Model& model, const Request& request, const std::vector<char>& promoted, EvalResult& result)
{
	result = EvalResult();
	if (model.entry < 0 || model.entry >= (int)model.functions.size())
	{
		result.status = result.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		result.message = "no entry function in the precision model";
		return;
	}
	const Function& entry = *model.functions[model.entry];
	Evaluator engine(model, request, promoted, result);

	Frame frame(&entry);
	Ctx ctx(&frame);
	for (size_t i = 0; i < entry.params.size(); ++i)
	{
		const Slot& slot = entry.slots[entry.params[i]];
		const RequestRange* range = 0;
		for (size_t r = 0; r < request.inputs.size(); ++r)
			if (request.inputs[r].name == slot.name)
				range = &request.inputs[r];
		if (!range)
		{
			result.status = result.reason = Hlsl2Glsl_PrecisionStatusMissingRange;
			result.line = slot.line;
			result.message = "missing entry input range for '" + slot.name + "'";
			return;
		}
		Value v(slot.width);
		v.line = slot.line;
		for (int c = 0; c < slot.width; ++c)
		{
			v.c[c].lo = outwardDown(range->low[c]);
			v.c[c].hi = outwardUp(range->high[c]);
			v.c[c].err = 0.0;
			v.c[c].line = slot.line;
		}
		// Entry inputs start with E=0 per the contract; the storage copy-in
		// quantization applies to helper parameters, not to the entry's own
		// interface.
		if (!engine.bindEntryInput(ctx, (int)entry.params[i], v))
			return;
	}

	bool terminated = false;
	if (!engine.execBlock(ctx, entry.body, terminated))
		return;
	if (!terminated || !ctx.hasOutput)
	{
		result.status = result.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		result.line = entry.line;
		result.message = "the entry function does not return on every analyzed path";
		return;
	}

	Value out = ctx.output;
	if (entry.returnHalf && !engine.isPromoted(entry.returnCandidate))
	{
		for (int i = 0; i < out.width; ++i)
		{
			if (!quantizeHalf(out.c[i], entry.line))
			{
				result.status = result.reason = Hlsl2Glsl_PrecisionStatusHalfRangeOverflow;
				result.line = entry.line;
				result.message = "half entry return slot overflows";
				return;
			}
		}
	}

	if (out.width != 4)
	{
		result.status = result.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		result.line = entry.line;
		result.message = "the entry function must return four components";
		return;
	}
	result.output = out;
	result.hasOutput = true;
	for (int i = 0; i < 4; ++i)
	{
		if (out.c[i].err > request.budget[i])
		{
			result.status = result.reason = Hlsl2Glsl_PrecisionStatusOutputOverBudget;
			result.line = out.c[i].line;
			char buf[256];
			snprintf(buf, sizeof(buf), "output component %d error %.17g exceeds budget %.17g",
				i, out.c[i].err, request.budget[i]);
			result.message = buf;
			return;
		}
	}
}


// ---------------------------------------------------------------------------
// Applying precisions to the AST and verifying consistency
// ---------------------------------------------------------------------------

namespace
{

TPrecision precisionFor(bool promoted)
{
	return promoted ? EbpHigh : EbpMedium;
}

// Rewrites every symbol/parameter use of a slot to the chosen precision. The
// declaration node itself is rewritten by the declaration walker.
void applyToExpression(TIntermTyped* node, const std::map<int, TPrecision>& byId)
{
	if (!node)
		return;
	if (TIntermSymbol* sym = node->getAsSymbolNode())
	{
		std::map<int, TPrecision>::const_iterator it = byId.find(sym->getId());
		if (it != byId.end())
			sym->getTypePointer()->setPrecision(it->second);
		return;
	}
	if (TIntermBinary* bin = node->getAsBinaryNode())
	{
		applyToExpression(bin->getLeft(), byId);
		applyToExpression(bin->getRight(), byId);
		return;
	}
	if (TIntermUnary* un = node->getAsUnaryNode())
	{
		applyToExpression(un->getOperand(), byId);
		return;
	}
	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		TNodeArray& nodes = agg->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			applyToExpression(nodes[i]->getAsTyped(), byId);
	}
}

void applyToStatement(TIntermNode* node, const std::map<int, TPrecision>& byId)
{
	if (!node)
		return;
	if (TIntermDeclaration* decl = node->getAsDeclaration())
	{
		TIntermTyped* inner = decl->getDeclaration();
		TIntermSymbol* sym = 0;
		if (inner && inner->getAsSymbolNode())
			sym = inner->getAsSymbolNode();
		else if (inner && inner->getAsBinaryNode() && inner->getAsBinaryNode()->getLeft())
			sym = inner->getAsBinaryNode()->getLeft()->getAsSymbolNode();
		if (sym)
		{
			std::map<int, TPrecision>::const_iterator it = byId.find(sym->getId());
			if (it != byId.end())
			{
				sym->getTypePointer()->setPrecision(it->second);
				decl->getTypePointer()->setPrecision(it->second);
			}
		}
		if (inner && inner->getAsBinaryNode())
			applyToExpression(inner->getAsBinaryNode()->getRight(), byId);
		return;
	}
	if (TIntermBinary* bin = node->getAsBinaryNode())
	{
		applyToExpression(bin->getLeft(), byId);
		applyToExpression(bin->getRight(), byId);
		return;
	}
	if (TIntermSelection* sel = node->getAsSelectionNode())
	{
		applyToExpression(sel->getCondition() ? sel->getCondition()->getAsTyped() : 0, byId);
		applyToStatement(sel->getTrueBlock(), byId);
		applyToStatement(sel->getFalseBlock(), byId);
		return;
	}
	if (TIntermLoop* loop = node->getAsLoopNode())
	{
		applyToExpression(loop->getCondition(), byId);
		applyToExpression(loop->getExpression(), byId);
		applyToStatement(loop->getBody(), byId);
		return;
	}
	if (TIntermBranch* br = node->getAsBranchNode())
	{
		applyToExpression(br->getExpression(), byId);
		return;
	}
	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		TNodeArray& nodes = agg->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			applyToStatement(nodes[i], byId);
	}
}

} // namespace

// Rewrites the result type of helper calls to the callee's chosen return
// precision, so call expressions and the prototype agree.
static void applyCallReturnTypes(TIntermNode* node, const Model& model, const std::vector<char>& promoted)
{
	if (!node)
		return;
	if (TIntermAggregate* agg = node->getAsAggregate())
	{
		if (agg->getOp() == EOpFunctionCall)
		{
			std::map<std::string, int>::const_iterator it = model.byMangled.find(agg->getName().c_str());
			if (it != model.byMangled.end())
			{
				const Function& callee = *model.functions[it->second];
				if (callee.returnHalf && callee.returnCandidate >= 0)
				{
					bool promote = callee.returnCandidate < (int)promoted.size() && promoted[callee.returnCandidate];
					agg->getTypePointer()->setPrecision(precisionFor(promote));
				}
			}
		}
		TNodeArray& nodes = agg->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			applyCallReturnTypes(nodes[i], model, promoted);
		return;
	}
	if (TIntermBinary* bin = node->getAsBinaryNode())
	{
		applyCallReturnTypes(bin->getLeft(), model, promoted);
		applyCallReturnTypes(bin->getRight(), model, promoted);
		return;
	}
	if (TIntermUnary* un = node->getAsUnaryNode())
	{
		applyCallReturnTypes(un->getOperand(), model, promoted);
		return;
	}
	if (TIntermSelection* sel = node->getAsSelectionNode())
	{
		applyCallReturnTypes(sel->getCondition(), model, promoted);
		// Branches are nodes; descend through their aggregates/branches.
		if (sel->getTrueBlock())
			applyCallReturnTypes(sel->getTrueBlock(), model, promoted);
		if (sel->getFalseBlock())
			applyCallReturnTypes(sel->getFalseBlock(), model, promoted);
		return;
	}
	if (TIntermLoop* loop = node->getAsLoopNode())
	{
		applyCallReturnTypes(loop->getCondition(), model, promoted);
		applyCallReturnTypes(loop->getExpression(), model, promoted);
		applyCallReturnTypes(loop->getBody(), model, promoted);
		return;
	}
	if (TIntermBranch* br = node->getAsBranchNode())
	{
		applyCallReturnTypes(br->getExpression(), model, promoted);
		return;
	}
	if (TIntermDeclaration* decl = node->getAsDeclaration())
	{
		applyCallReturnTypes(decl->getDeclaration(), model, promoted);
		return;
	}
}

// Verifies that every helper call result type and parameter use matches the
// applied plan. Also checks that arguments and formals agree.
struct CallVerifier : public TIntermTraverser
{
	const Model& model;
	const std::vector<char>& promoted;
	std::string error;

	CallVerifier(const Model& m, const std::vector<char>& p) : model(m), promoted(p) {}

	static bool onAggregate(bool, TIntermAggregate* agg, TIntermTraverser* it)
	{
		CallVerifier* self = static_cast<CallVerifier*>(it);
		if (agg->getOp() != EOpFunctionCall || !self->error.empty())
			return true;
		std::map<std::string, int>::const_iterator found = self->model.byMangled.find(agg->getName().c_str());
		if (found == self->model.byMangled.end())
			return true;
		const Function& callee = *self->model.functions[found->second];
		if (callee.returnHalf && callee.returnCandidate >= 0)
		{
			TPrecision want = precisionFor(callee.returnCandidate < (int)self->promoted.size() && self->promoted[callee.returnCandidate]);
			if (agg->getPrecision() != want)
				self->error = "call result precision does not match '" + callee.plainName + "' return slot";
		}
		TNodeArray& nodes = agg->getNodes();
		for (size_t i = 0; i < nodes.size() && i < callee.params.size(); ++i)
		{
			const Slot& formal = callee.slots[callee.params[i]];
			TIntermTyped* arg = nodes[i]->getAsTyped();
			if (!formal.half || formal.candidate < 0 || !arg)
				continue;
			TPrecision want = precisionFor(formal.candidate < (int)self->promoted.size() && self->promoted[formal.candidate]);
			TPrecision have = arg->getAsSymbolNode() ? arg->getPrecision() : want;
			if (arg->getAsSymbolNode() && have != want)
				self->error = "call argument precision does not match parameter '" + formal.name + "'";
		}
		return true;
	}
};

bool verifyCallSites(Model& model, const std::vector<char>& promoted, std::string& error)
{
	for (size_t f = 0; f < model.functions.size(); ++f)
	{
		Function& fn = *model.functions[f];
		if (!fn.astNode)
			continue;
		CallVerifier verifier(model, promoted);
		verifier.visitAggregate = CallVerifier::onAggregate;
		TNodeArray& nodes = fn.astNode->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			verifier.preVisit = true;
			verifier.postVisit = false;
			nodes[i]->traverse(&verifier);
			if (!verifier.error.empty())
			{
				error = verifier.error;
				return false;
			}
		}
	}
	return true;
}

bool applyPrecisions(Model& model, const std::vector<char>& promoted, std::string& error)
{
	// Build the per-symbol precision map from the model slots.
	std::map<int, TPrecision> byId;
	for (size_t f = 0; f < model.functions.size(); ++f)
	{
		Function& fn = *model.functions[f];
		for (size_t i = 0; i < fn.slots.size(); ++i)
		{
			Slot& slot = fn.slots[i];
			if (!slot.half || slot.candidate < 0)
				continue;
			bool promote = slot.candidate < (int)promoted.size() && promoted[slot.candidate];
			byId[slot.astId] = precisionFor(promote);
		}
	}
	// Rewrite declarations/symbol uses.
	for (size_t f = 0; f < model.functions.size(); ++f)
	{
		Function& fn = *model.functions[f];
		if (!fn.astNode)
			continue;
		// Parameter symbols.
		TNodeArray& nodes = fn.astNode->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			TIntermAggregate* params = nodes[i] ? nodes[i]->getAsAggregate() : 0;
			if (!params || params->getOp() != EOpParameters)
				continue;
			TNodeArray& pnodes = params->getNodes();
			for (size_t p = 0; p < pnodes.size(); ++p)
			{
				TIntermSymbol* psym = pnodes[p]->getAsSymbolNode();
				if (!psym) continue;
				std::map<int, TPrecision>::iterator it = byId.find(psym->getId());
				if (it != byId.end())
					psym->getTypePointer()->setPrecision(it->second);
			}
		}
		// Statements.
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			TIntermAggregate* params = nodes[i] ? nodes[i]->getAsAggregate() : 0;
			if (params && params->getOp() == EOpParameters)
				continue;
			applyToStatement(nodes[i], byId);
		}
		// Function return type.
		if (fn.returnHalf && fn.returnCandidate >= 0)
		{
			bool promote = fn.returnCandidate < (int)promoted.size() && promoted[fn.returnCandidate];
			fn.astNode->getTypePointer()->setPrecision(precisionFor(promote));
		}
	}

	// Rewrite call results to the callee's chosen return precision so call
	// expressions agree with the prototype.
	for (size_t f = 0; f < model.functions.size(); ++f)
	{
		Function& fn = *model.functions[f];
		if (!fn.astNode)
			continue;
		TNodeArray& nodes = fn.astNode->getNodes();
		for (size_t i = 0; i < nodes.size(); ++i)
			applyCallReturnTypes(nodes[i], model, promoted);
	}

	// Verify declarations, parameter uses and function return types agree with
	// the report. This must fail rather than emit a mismatched shader.
	for (size_t f = 0; f < model.functions.size(); ++f)
	{
		Function& fn = *model.functions[f];
		if (!fn.astNode)
			continue;
		for (size_t i = 0; i < fn.slots.size(); ++i)
		{
			Slot& slot = fn.slots[i];
			if (!slot.half || slot.candidate < 0)
				continue;
			TPrecision want = precisionFor(slot.candidate < (int)promoted.size() && promoted[slot.candidate]);
			if (slot.astSymbol && slot.astSymbol->getPrecision() != want)
			{
				error = "declaration precision does not match the applied plan for '" + slot.name + "'";
				return false;
			}
		}
		if (fn.returnHalf && fn.returnCandidate >= 0)
		{
			TPrecision want = precisionFor(fn.returnCandidate < (int)promoted.size() && promoted[fn.returnCandidate]);
			if (fn.astNode->getPrecision() != want)
			{
				error = "function return precision does not match the applied plan for '" + fn.plainName + "'";
				return false;
			}
		}
	}

	// Verify that every helper call's result type matches the callee's return
	// slot precision, and that every parameter use matches its declaration.
	if (!verifyCallSites(model, promoted, error))
		return false;
	error.clear();
	return true;
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

namespace
{

bool pickBestPlan(const Model& model, const Request& request, std::vector<char>& best, int& cost, EvalResult& bestResult)
{
	const int n = (int)model.candidates.size();
	if (n > 12)
		return false;
	cost = -1;
	EvalResult firstFailure;
	bool haveFailure = false;
	for (unsigned mask = 0; mask < (1u << n); ++mask)
	{
		std::vector<char> promoted(n, 0);
		int thisCost = 0;
		for (int i = 0; i < n; ++i)
		{
			if (mask & (1u << i))
			{
				promoted[i] = 1;
				thisCost += model.candidates[i].width;
			}
		}
		// The contract tie-breaks by the 0/1 promotion vector in stable-ID
		// order: lexicographically smallest (promote later IDs first). Since
		// enumerating masks in ascending order already visits the vector with
		// fewer high bits first, explicitly compare.
		EvalResult result;
		evaluateModel(model, request, promoted, result);
		if (result.status != Hlsl2Glsl_PrecisionStatusOk)
		{
			if (!haveFailure)
			{
				firstFailure = result;
				haveFailure = true;
			}
			continue;
		}
		bool better = false;
		if (cost < 0)
			better = true;
		else if (thisCost < cost)
			better = true;
		else if (thisCost == cost)
		{
			for (int i = 0; i < n; ++i)
			{
				if (promoted[i] != best[i])
				{
					better = promoted[i] < best[i];
					break;
				}
			}
		}
		if (better)
		{
			cost = thisCost;
			best = promoted;
			bestResult = result;
		}
	}
	if (cost < 0 && haveFailure)
	{
		// Report the concrete first failure of the all-unpromoted submission
		// (the lowest-cost starting point) as the reason for infeasibility.
		bestResult = firstFailure;
	}
	return cost >= 0;
}

} // namespace

PrecisionEngine::PrecisionEngine()
: m_hasConfig(false), m_hasReport(false)
{
}

PrecisionEngine::~PrecisionEngine()
{
}

bool PrecisionEngine::setConfig(const Hlsl2Glsl_PrecisionConfig* config, std::string& error)
{
	error.clear();
	if (!config)
		return false;
	Request request;
	if (!config->entryName || !config->entryName[0])
	{
		error = "precision config requires a non-empty entry name";
		return false;
	}
	request.entry = config->entryName;
	if (config->entryInputCount < 0 || (config->entryInputCount > 0 && !config->entryInputs))
	{
		error = "precision config entry input array is invalid";
		return false;
	}
	if (config->uniformCount < 0 || (config->uniformCount > 0 && !config->uniforms))
	{
		error = "precision config uniform array is invalid";
		return false;
	}
	for (int i = 0; i < 4; ++i)
	{
		double b = config->outputBudget[i];
		if (!std::isfinite(b) || b < 0.0)
		{
			error = "precision config output budgets must be finite and non-negative";
			return false;
		}
		request.budget[i] = b;
	}
	for (int pass = 0; pass < 2; ++pass)
	{
		const Hlsl2Glsl_PrecisionRange* ranges = pass == 0 ? config->entryInputs : config->uniforms;
		int count = pass == 0 ? config->entryInputCount : config->uniformCount;
		std::set<std::string> seen;
		for (int i = 0; i < count; ++i)
		{
			const Hlsl2Glsl_PrecisionRange& r = ranges[i];
			if (!r.name || !r.name[0])
			{
				error = "precision range is missing a variable name";
				return false;
			}
			if (r.components < 1 || r.components > 4)
			{
				error = std::string("precision range '") + r.name + "' must have 1..4 components";
				return false;
			}
			if (!seen.insert(r.name).second)
			{
				error = std::string("duplicate precision range for '") + r.name + "'";
				return false;
			}
			RequestRange out;
			out.name = r.name;
			out.components = r.components;
			for (int c = 0; c < r.components; ++c)
			{
				if (!std::isfinite(r.low[c]) || !std::isfinite(r.high[c]))
				{
					error = std::string("precision range '") + r.name + "' contains a non-finite value";
					return false;
				}
				if (r.low[c] > r.high[c])
				{
					error = std::string("precision range '") + r.name + "' has a reversed interval";
					return false;
				}
				out.low[c] = r.low[c];
				out.high[c] = r.high[c];
			}
			for (int c = r.components; c < 4; ++c)
			{
				out.low[c] = out.high[c] = 0.0;
			}
			(pass == 0 ? request.inputs : request.uniforms).push_back(out);
		}
	}
	m_request = request;
	m_hasConfig = true;
	return true;
}

void PrecisionEngine::clear()
{
	m_hasConfig = false;
	m_request = Request();
	m_model.reset();
	m_report = ReportData();
	m_hasReport = false;
}

bool PrecisionEngine::planAndApply(void* treeRoot, std::string& error)
{
	error.clear();
	m_hasReport = false;
	m_model.reset();
	if (!m_hasConfig)
		return true; // planning disabled

	EvalResult failure;
	std::shared_ptr<Model> model(buildModel(treeRoot, m_request, failure));
	if (!model)
	{
		m_report = ReportData();
		m_report.status = failure.status;
		m_report.reason = failure.reason;
		m_report.failureLine = failure.line;
		m_report.message = failure.message;
		m_hasReport = true;
		error = failure.message;
		return false;
	}
	m_model = model;

	std::vector<char> best;
	int cost = -1;
	EvalResult bestResult;
	if (!pickBestPlan(*m_model, m_request, best, cost, bestResult))
	{
		m_report = ReportData();
		m_report.status = Hlsl2Glsl_PrecisionStatusNoFeasiblePlan;
		m_report.reason = bestResult.reason;
		m_report.failureLine = bestResult.line;
		m_report.message = "no promotion set satisfies the precision contract: " + bestResult.message;
		m_report.candidates = m_model->candidates;
		m_report.hasOutput = bestResult.hasOutput;
		m_report.output = bestResult.output;
		m_hasReport = true;
		error = m_report.message;
		return false;
	}

	std::string applyError;
	if (!applyPrecisions(*m_model, best, applyError))
	{
		m_report = ReportData();
		m_report.status = Hlsl2Glsl_PrecisionStatusUnsupported;
		m_report.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		m_report.message = applyError;
		m_hasReport = true;
		error = applyError;
		return false;
	}

	m_report = ReportData();
	m_report.status = Hlsl2Glsl_PrecisionStatusOk;
	m_report.reason = Hlsl2Glsl_PrecisionStatusOk;
	m_report.totalCost = cost;
	m_report.candidates = m_model->candidates;
	for (size_t i = 0; i < m_report.candidates.size(); ++i)
		m_report.candidates[i].promoted = i < best.size() && best[i] != 0;
	m_report.output = bestResult.output;
	m_report.hasOutput = bestResult.hasOutput;
	m_hasReport = true;
	return true;
}

void PrecisionEngine::audit(const char* const* ids, int count, ReportData& out)
{
	out = ReportData();
	out.audit = true;
	if (!m_model)
	{
		out.status = out.reason = Hlsl2Glsl_PrecisionStatusUnsupported;
		out.message = "no precision model is available; call Hlsl2Glsl_Parse with a precision config first";
		return;
	}
	if (count < 0 || (count > 0 && !ids))
	{
		out.status = out.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
		out.message = "invalid promotion ID array";
		return;
	}
	std::vector<char> promoted(m_model->candidates.size(), 0);
	int cost = 0;
	std::set<std::string> known;
	for (size_t i = 0; i < m_model->candidates.size(); ++i)
		known.insert(m_model->candidates[i].id);
	std::set<std::string> chosen;
	for (int i = 0; i < count; ++i)
	{
		if (!ids[i] || !ids[i][0])
		{
			out.status = out.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
			out.message = "empty promotion ID";
			return;
		}
		std::string id = ids[i];
		if (!known.count(id))
		{
			out.status = out.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
			out.message = "unknown promotion ID '" + id + "'";
			return;
		}
		if (!chosen.insert(id).second)
		{
			out.status = out.reason = Hlsl2Glsl_PrecisionStatusInvalidConfig;
			out.message = "duplicate promotion ID '" + id + "'";
			return;
		}
	}
	for (size_t i = 0; i < m_model->candidates.size(); ++i)
	{
		if (chosen.count(m_model->candidates[i].id))
		{
			promoted[i] = 1;
			cost += m_model->candidates[i].width;
		}
	}
	EvalResult result;
	evaluateModel(*m_model, m_request, promoted, result);
	out.candidates = m_model->candidates;
	for (size_t i = 0; i < out.candidates.size(); ++i)
		out.candidates[i].promoted = promoted[i] != 0;
	out.totalCost = cost;
	out.output = result.output;
	out.hasOutput = result.hasOutput;
	out.failureLine = result.line;
	if (result.status == Hlsl2Glsl_PrecisionStatusOk)
	{
		out.status = out.reason = Hlsl2Glsl_PrecisionStatusOk;
		out.message = "explicit promotion set satisfies the precision contract";
	}
	else
	{
		out.status = Hlsl2Glsl_PrecisionStatusAuditRejected;
		out.reason = result.status;
		out.message = result.message;
	}
}

} // namespace h2gprec

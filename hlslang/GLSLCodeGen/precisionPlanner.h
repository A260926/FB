// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.
//
// Optional precision planning for GLSL ES 100.
//
// This module implements the fixed audit model documented in
// task_support/precision_contract.md. It builds an independent, compact model
// of the reachable HLSL subset while the typed AST is still alive, then:
//   * enumerates every promotion subset of the (at most 12) candidates and
//     picks the minimum-cost feasible one,
//   * applies the selected promotions to the AST type precisions so the normal
//     GLSL code generator emits them, and
//   * audits caller-supplied promotion sets against the retained model.

#ifndef PRECISION_PLANNER_H
#define PRECISION_PLANNER_H

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../../include/hlsl2glsl.h"

class TIntermAggregate;
class TIntermDeclaration;
class TIntermSymbol;
class TIntermNode;

namespace h2gprec
{

// One component of the value model: ideal closed interval + absolute error.
struct Comp
{
	double lo;
	double hi;
	double err;
	int line;   // provenance for diagnostics
	Comp() : lo(0.0), hi(0.0), err(0.0), line(0) {}
};

struct Value
{
	int width;
	Comp c[4];
	int line;
	Value() : width(0), line(0) {}
	explicit Value(int w) : width(w), line(0) {}
};

struct RequestRange
{
	std::string name;
	int components;
	double low[4];
	double high[4];
};

struct Request
{
	std::string entry;
	std::vector<RequestRange> inputs;
	std::vector<RequestRange> uniforms;
	double budget[4];
	Request() { for (int i = 0; i < 4; ++i) budget[i] = 0.0; }
};

// Candidate/result description mirrored into the public report.
struct CandidateInfo
{
	std::string id;
	int line;
	int width;
	bool promoted;
	int functionIndex;   // index into Model::functions
	int slot;            // >= 0 slot index, -1 function return slot
	CandidateInfo() : line(0), width(0), promoted(false), functionIndex(-1), slot(-2) {}
};

struct Expr
{
	enum Kind
	{
		KConst,
		KSlot,
		KUniform,
		KCall,
		KAdd,
		KSub,
		KMul,
		KDiv,
		KNeg,
		KConstruct,
		KSwizzle,
		KDot
	};

	Kind kind;
	int width;
	int line;
	int basicType;
	double consts[4];
	int constCount;
	int slot;
	int rangeIndex;
	double divisor;
	int callee;
	std::vector<Expr*> args;
	int swiz[4];
	int swizCount;

	Expr() : kind(KConst), width(0), line(0), basicType(0), constCount(0), slot(-1), rangeIndex(-1),
		divisor(1.0), callee(-1), swizCount(0) {}
};

struct Stmt
{
	enum Kind
	{
		KBlock,
		KDecl,
		KAssign,
		KIf,
		KReturn,
		KFor
	};

	enum AssignOp
	{
		AAdd,
		ASub,
		AMul,
		ADiv
	};

	Kind kind;
	int line;
	std::vector<Stmt*> stmts;   // KBlock
	int slot;
	Expr* expr;
	bool hasInit;
	AssignOp aop;
	bool compound;
	Expr* cond;
	double threshold;
	int condOp;                 // EOpGreaterThan or EOpLessThan
	Stmt* thenB;
	Stmt* elseB;
	Stmt* body;                 // KFor body block
	int iterations;             // KFor compile-time iteration count

	Stmt() : kind(KBlock), line(0), slot(-1), expr(0), hasInit(false), aop(AAdd), compound(false),
		cond(0), threshold(0.0), condOp(0), thenB(0), elseB(0), body(0), iterations(0) {}
};

struct Slot
{
	std::string name;
	int width;
	bool half;
	bool isInt;
	bool isParam;
	int candidate;
	int line;
	int astId;
	TIntermSymbol* astSymbol;
	TIntermDeclaration* astDecl;

	Slot() : width(1), half(false), isInt(false), isParam(false), candidate(-1), line(0), astId(-1),
		astSymbol(0), astDecl(0) {}
};

struct Function
{
	std::string plainName;
	std::string mangledName;
	std::string signature;
	int returnWidth;
	bool returnHalf;
	int returnCandidate;
	bool isEntry;
	int line;
	std::vector<Slot> slots;
	std::vector<int> params;
	Stmt* body;
	TIntermAggregate* astNode;
	bool unsupported;
	int unsupportedLine;
	std::string unsupportedMessage;

	Function() : returnWidth(0), returnHalf(false), returnCandidate(-1), isEntry(false), line(0),
		body(0), astNode(0), unsupported(false), unsupportedLine(0) {}
};

struct Model
{
	std::vector<Function*> functions;
	std::map<std::string, int> byMangled;
	std::vector<CandidateInfo> candidates;
	std::vector<Expr*> exprs;
	std::vector<Stmt*> stmts;
	int entry;
	bool built;

	Model() : entry(-1), built(false) {}
	~Model();
};

// Result of one model evaluation.
struct EvalResult
{
	Hlsl2Glsl_PrecisionStatus status;
	Hlsl2Glsl_PrecisionStatus reason;
	int line;
	std::string message;
	Value output;
	bool hasOutput;

	EvalResult() : status(Hlsl2Glsl_PrecisionStatusOk), reason(Hlsl2Glsl_PrecisionStatusOk), line(0), hasOutput(false) {}
};

// Builds the model for the requested entry. On failure returns NULL and fills
// the failure status/line/message.
Model* buildModel(void* treeRoot, const Request& request, EvalResult& failure);

// Evaluates the retained model with an explicit promotion mask (one entry per
// candidate, in report order).
void evaluateModel(const Model& model, const Request& request, const std::vector<char>& promoted, EvalResult& result);

// Applies the promotion mask to the AST type precisions, then verifies that
// declarations, parameter uses, function returns and call results agree.
bool applyPrecisions(Model& model, const std::vector<char>& promoted, std::string& error);

// Deep-copied report payload; the C API wraps this type.
struct ReportData
{
	Hlsl2Glsl_PrecisionStatus status;
	Hlsl2Glsl_PrecisionStatus reason;
	int failureLine;
	std::string message;
	bool audit;
	int totalCost;
	std::vector<CandidateInfo> candidates;
	Value output;
	bool hasOutput;

	ReportData() : status(Hlsl2Glsl_PrecisionStatusInvalidConfig), reason(Hlsl2Glsl_PrecisionStatusInvalidConfig),
		failureLine(0), audit(false), totalCost(0), hasOutput(false) {}
};

} // namespace h2gprec

// Opaque report payload used by the public C API. It owns no AST pointers and
// can be copied independently of any compiler handle.
struct Hlsl2Glsl_PrecisionReport
{
	h2gprec::ReportData data;
};

namespace h2gprec
{

// Engine held by HlslCrossCompiler.
class PrecisionEngine
{
public:
	PrecisionEngine();
	~PrecisionEngine();

	bool setConfig(const Hlsl2Glsl_PrecisionConfig* config, std::string& error);
	void clear();
	bool hasConfig() const { return m_hasConfig; }

	// Builds the model, auto-plans, applies and verifies precisions.
	bool planAndApply(void* treeRoot, std::string& error);

	// Audits an explicit promotion set against the retained model.
	void audit(const char* const* ids, int count, ReportData& out);

	const ReportData* report() const { return m_hasReport ? &m_report : 0; }
	const Hlsl2Glsl_PrecisionReport* reportWrapper() const
	{
		if (!m_hasReport)
			return 0;
		m_reportWrapper.data = m_report;
		return &m_reportWrapper;
	}

private:
	bool m_hasConfig;
	Request m_request;
	std::shared_ptr<Model> m_model;
	ReportData m_report;
	mutable Hlsl2Glsl_PrecisionReport m_reportWrapper;
	bool m_hasReport;
};

} // namespace h2gprec

#endif // PRECISION_PLANNER_H

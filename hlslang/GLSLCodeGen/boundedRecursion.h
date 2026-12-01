// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#ifndef HLSL_BOUNDED_RECURSION_H
#define HLSL_BOUNDED_RECURSION_H

#include "../Include/Common.h"
#include "../MachineIndependent/localintermediate.h"
#include "../../include/hlsl2glsl.h"

#include <map>
#include <string>
#include <vector>

class TIntermNode;
class TIntermAggregate;
class TIntermTyped;
class TIntermBinary;
class GlslFunction;
class HlslCrossCompiler;

namespace BoundedRecursionDetail {
struct FuncRec;
struct ComponentLowerer;
}

/// State for the bounded-recursion lowering mode (Hlsl2Glsl_ParseBoundedRecursion).
///
/// The typed AST is analysed before it is destroyed: every reachable strongly
/// connected call component is rewritten into an explicit frame stack that is
/// executed by a single iterative GLSL dispatcher per component. Recursive
/// call sites inside a component become explicit frame pushes; calls between
/// distinct components become ordinary (acyclic) GLSL calls.
class BoundedRecursionState
{
public:
	explicit BoundedRecursionState(int maxDepth);
	~BoundedRecursionState();

	int getMaxDepth() const;

	/// Analyse the typed AST, validate the reachable recursive components and
	/// remember the resolved call graph. Returns false (with a diagnostic in
	/// infoSink) on invalid or unsupported input.
	bool Analyze(TIntermNode* root, EShLanguage language, const char* entryPoint,
	             ETargetVersion targetVersion, TInfoSink& infoSink);

	/// Called after HlslCrossCompiler::ProduceGLSL has emitted the ordinary
	/// functions. Generates the dispatchers, appends the internal global state
	/// declarations and rewrites the recursive functions. Returns false (with a
	/// diagnostic) on failure.
	bool Finalize(HlslCrossCompiler* compiler, TInfoSink& infoSink);

	bool HasLoweredComponents() const;
	int GetComponentCount() const;

private:
	BoundedRecursionState(const BoundedRecursionState&);
	BoundedRecursionState& operator=(const BoundedRecursionState&);

	friend struct BoundedRecursionDetail::ComponentLowerer;

	int maxDepth;
	TInfoSink* infoSink;
	std::vector<BoundedRecursionDetail::FuncRec> funcs;
	std::map<std::string, int> funcIndex;
	int entryIndex;
	std::vector<int> compOfFunc;
	std::vector<bool> compRecursive;
	bool hasLowered;
	bool failed;

	void error(const TSourceLoc& line, const std::string& msg);
	void errorNode(const TIntermNode* n, const std::string& msg);

	void collectFunctions(TIntermNode* root);
	void buildCallGraph();
	void computeSCC();
	void computeReachability();
	bool isLoweredFunc(int fi) const;
	std::vector<int> loweredComponents() const;

	bool validateAll();
	void validateFunc(int fi, bool& ok);
	void validateStmt(TIntermNode* n, int fi, bool& ok);
	void validateExpr(TIntermTyped* e, int fi, bool& ok);
	void validateAssignment(TIntermBinary* b, int fi, bool& ok);
	bool validateLValue(TIntermTyped* e, int fi, bool& ok);
	void validateCall(TIntermAggregate* call, int fi, bool& ok);
	void checkCalleeInterfaces(bool& ok);
};

#endif // HLSL_BOUNDED_RECURSION_H


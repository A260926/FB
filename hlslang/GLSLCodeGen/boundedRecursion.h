// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#ifndef BOUNDED_RECURSION_H
#define BOUNDED_RECURSION_H

#include <set>
#include <string>
#include <vector>

class HlslCrossCompiler;
class TIntermNode;
class TIntermSymbol;
struct TInfoSink;

//
// Bounded-recursion lowering (implementation of Hlsl2Glsl_ParseBoundedRecursion).
//
// Converts every strongly connected call component reachable from the fragment entry point
// into an iterative, bounded frame machine before the AST is destroyed, so the generated
// GLSL function-call graph is acyclic and works on GLSL 1.20 class hardware.
//
// Returns true when the AST has been lowered, or when the shader contains no reachable
// recursion (nothing changes then). On failure a positioned error is written to infoSink and
// the AST must not be translated.
//
struct BoundedRecursionResult
{
	BoundedRecursionResult() : lowered(false) {}

	bool lowered;
	std::set<std::string> loweredFunctions;   // mangled names of lowered recursive functions
	std::vector<TIntermSymbol*> usedUniforms; // uniforms referenced from generated machine code
};

bool LowerBoundedRecursion(HlslCrossCompiler* compiler, TIntermNode*& root, int maxDepth,
                           TInfoSink& infoSink, BoundedRecursionResult& result);

#endif // BOUNDED_RECURSION_H

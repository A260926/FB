// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.


#ifndef HLSL_CROSS_COMPILER_H
#define HLSL_CROSS_COMPILER_H


#include "../Include/Common.h"

#include "glslFunction.h"
#include "glslStruct.h"

#include <string>
#include <vector>

class HlslLinker;

class HlslCrossCompiler
{
public:
   HlslCrossCompiler(EShLanguage l);
   ~HlslCrossCompiler();

   EShLanguage getLanguage() const { return language; }
   TInfoSink& getInfoSink() { return infoSink; }

   void TransformAST (TIntermNode* root);
   void ProduceGLSL (TIntermNode* root, ETargetVersion version, unsigned options);
   bool IsASTTransformed() const { return m_ASTTransformed; }
   bool IsGlslProduced() const { return m_GlslProduced; }

   HlslLinker* GetLinker() { return linker; }

private:
	EShLanguage language;
	bool m_ASTTransformed;
	bool m_GlslProduced;

public:
	HlslLinker* linker;
	TInfoSink infoSink;
	std::vector<GlslFunction*> functionList;
	std::vector<GlslStruct*> structList;
	std::stringstream m_DeferredArrayInit;
	std::stringstream m_DeferredMatrixInit;

	// Bounded recursion lowering (see boundedRecursion.h).  When active,
	// boundedPreamble is raw GLSL (frame stacks + iterative dispatchers)
	// emitted verbatim by the linker before the called functions, and
	// boundedUniformSymbolIds lists AST symbol ids of read-only uniforms
	// referenced by lowered components for reflection sharing.
	bool boundedRecursionActive;
	std::string boundedPreamble;
	std::vector<int> boundedUniformSymbolIds;
};

#endif //HLSL_CROSS_COMPILER_H

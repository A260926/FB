// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.


#ifndef HLSL_CROSS_COMPILER_H
#define HLSL_CROSS_COMPILER_H


#include "../Include/Common.h"

#include "glslFunction.h"
#include "glslStruct.h"
#include "precisionPlanner.h"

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
   bool PrecisionPlanningFailed() const { return m_PrecisionPlanningFailed; }
   void ClearPrecisionPlanningFailed() { m_PrecisionPlanningFailed = false; }

   HlslLinker* GetLinker() { return linker; }

   h2gprec::PrecisionEngine& GetPrecisionEngine() { return precisionEngine; }

private:
	EShLanguage language;
	bool m_ASTTransformed;
	bool m_GlslProduced;
	bool m_PrecisionPlanningFailed;

public:
	HlslLinker* linker;
	TInfoSink infoSink;
	std::vector<GlslFunction*> functionList;
	std::vector<GlslStruct*> structList;
	std::stringstream m_DeferredArrayInit;
	std::stringstream m_DeferredMatrixInit;
	h2gprec::PrecisionEngine precisionEngine;
};

#endif //HLSL_CROSS_COMPILER_H

// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

// Bounded recursive material lowering.
//
// The ordinary HLSL->GLSL pipeline cannot link a shader whose user functions
// form a call cycle: the linker's topological sort rejects it and its cycle
// walk can recurse forever.  This module implements the opt-in
// Hlsl2Glsl_ParseBoundedRecursion mode:
//
//   * the typed AST (with resolved overload identity) is analyzed while it is
//     still alive;
//   * reachable recursive strongly-connected components are lowered into a
//     bounded per-component frame stack plus a single iterative state-machine
//     dispatcher each;
//   * recursive calls become explicit frame pushes and return continuations,
//     so the emitted GLSL call graph is acyclic and the recursion tree is
//     never copied or unrolled by depth;
//   * a shared frame budget (maxDepth) and overflow flag force the fragment
//     color to (1,0,1,1) when a push would exceed the bound;
//   * the lowered dispatchers are injected as ordinary GlslFunction objects
//     (tiny per-member entry trampolines) while the runtime/state-machine
//     chunk is emitted verbatim through HlslCrossCompiler::boundedPreamble,
//     so the existing Translate/GetShader/ reflection path is reused.
//
// All of the analysis and code generation happens here; the C API entry point
// lives in MachineIndependent/HLSL2GLSL.cpp next to Hlsl2Glsl_Parse.

#ifndef HLSLANG_GLSLCODEGEN_BOUNDEDRECURSION_H
#define HLSLANG_GLSLCODEGEN_BOUNDEDRECURSION_H

#include <string>
#include <vector>

class HlslCrossCompiler;
class TIntermNode;
class TInfoSink;

namespace BoundedRecursion
{

// Analyze the typed AST rooted at `root`.  When the fragment entry
// ("xlat_main", i.e. HLSL main with a COLOR0 return) reaches one or more
// recursive call components and maxDepth is in [1,64], lower them:
//   - generate the frame/state-machine GLSL chunk into
//     compiler->boundedPreamble;
//   - rewrite resolved recursive call sites in the AST to the generated
//     entry trampolines (must run before TGlslOutputTraverser);
//   - inject the trampoline GlslFunction objects into compiler->functionList;
//   - record uniform symbol ids used by the lowered code for reflection.
// Returns false (with a positioned diagnostic in infoSink) when the input is
// outside the supported subset or cannot be bound.  On failure the compiler
// is left without a partial bounded program (the caller aborts the parse).
bool Lower(HlslCrossCompiler* compiler, TIntermNode* root, int maxDepth);

// After the ordinary GLSL traversal has run, share the global GlslSymbol
// instances of read-only uniforms referenced by lowered components with the
// injected trampolines so Hlsl2Glsl_GetUniformInfo reflects them.
void AttachUniformReflection(HlslCrossCompiler* compiler);

// Plain-mode cycle detection for Hlsl2Glsl_Parse.  Returns a non-empty human
// readable description of a reachable call cycle (with source names) when the
// entry reaches a recursive call; returns "" for an acyclic shader.
std::string FindReachableCycle(TIntermNode* root);

// Validation helper used by the API layer for the maxDepth contract.
bool ValidMaxDepth(int maxDepth);

} // namespace BoundedRecursion

#endif // HLSLANG_GLSLCODEGEN_BOUNDEDRECURSION_H

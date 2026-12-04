// bounded_material.cpp
//
// Example for Hlsl2Glsl_ParseBoundedRecursion: generates a small procedural
// recursive scalar/vector material that contains a loop, lowers its reachable
// recursion into a bounded frame-stack state machine (maxDepth = 8), translates
// it to GLSL 120 through the ordinary Translate/GetShader pipeline, and writes
// the produced GLSL to the output file given on the command line.
//
// Build (as task_support/run.sh target does):
//   c++ -std=c++11 -Iinclude examples/bounded_material.cpp \
//       .task-build/libhlsl2glsl.a -pthread -o .task-build/example
// Run:
//   .task-build/example .task-build/bounded-material.glsl
//
// Semantics: the lowered dispatcher evaluates the material exactly like
// by-value HLSL recursion while the number of simultaneously active lowered
// frames stays within maxDepth.  If a call would push frame maxDepth+1 the
// fragment is marked overflowed and the generated wrapper emits the fixed
// color vec4(1.0, 0.0, 1.0, 1.0) (magenta).  All frame storage is
// invocation-local GLSL globals (arrays), never host uniforms.

#include "hlsl2glsl.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

static const int kMaxDepth = 8;

// A recursive vector "branch" material with a numeric loop inside the recursive
// component and a read-only uniform scaling the accumulated recursion.
static const char* kMaterialSource =
   "uniform float uScale;\n"
   "\n"
   "float2 branch(float2 p, int depth)\n"
   "{\n"
   "    if (depth <= 0)\n"
   "        return p;\n"
   "\n"
   "    float2 q = p * 1.65 + float2(0.13, 0.07);\n"
   "\n"
   // The source numeric loop always terminates; it is lowered into the same
   // continuation state machine so recursion suspended around it resumes at
   // the real block.
   "    for (int i = 0; i < 3; i = i + 1)\n"
   "    {\n"
   "        q = q + float2(float(i) * 0.03, 0.017);\n"
   "    }\n"
   "\n"
   "    float2 child = branch(q, depth - 1);\n"
   "    return child * uScale + p;\n"
   "}\n"
   "\n"
   "float4 main():COLOR0\n"
   "{\n"
   "    float2 p = float2(0.5, 0.5);\n"
   "    float2 c = branch(p, 5);\n"
   "    float r = clamp(c.x, 0.0, 1.0);\n"
   "    float g = clamp(c.y, 0.0, 1.0);\n"
   "    float b = 0.35 + 0.25 * c.x;\n"
   "    return float4(r, g, b, 1.0);\n"
   "}\n";

int main(int argc, char** argv)
{
   if (argc != 2 || !argv[1] || !*argv[1])
   {
      std::fprintf(stderr, "usage: %s <output-glsl-path>\n", argv[0] ? argv[0] : "bounded_material");
      return 2;
   }
   const char* outputPath = argv[1];

   if (!Hlsl2Glsl_Initialize())
   {
      std::fprintf(stderr, "Hlsl2Glsl_Initialize failed\n");
      return 1;
   }

   ShHandle handle = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
   if (!handle)
   {
      std::fprintf(stderr, "Hlsl2Glsl_ConstructCompiler failed\n");
      Hlsl2Glsl_Shutdown();
      return 1;
   }

   int parsed = Hlsl2Glsl_ParseBoundedRecursion(
      handle, kMaterialSource, kMaxDepth, ETargetGLSL_120, 0, 0);
   if (!parsed)
   {
      std::fprintf(stderr, "bounded parse/lowering failed:\n%s\n",
                   Hlsl2Glsl_GetInfoLog(handle) ? Hlsl2Glsl_GetInfoLog(handle) : "(no log)");
      Hlsl2Glsl_DestructCompiler(handle);
      Hlsl2Glsl_Shutdown();
      return 1;
   }

   int translated = Hlsl2Glsl_Translate(handle, "main", ETargetGLSL_120, 0);
   if (!translated)
   {
      std::fprintf(stderr, "GLSL translate/link failed:\n%s\n",
                   Hlsl2Glsl_GetInfoLog(handle) ? Hlsl2Glsl_GetInfoLog(handle) : "(no log)");
      Hlsl2Glsl_DestructCompiler(handle);
      Hlsl2Glsl_Shutdown();
      return 1;
   }

   const char* glsl = Hlsl2Glsl_GetShader(handle);
   if (!glsl || !*glsl)
   {
      std::fprintf(stderr, "empty GLSL shader text\n");
      Hlsl2Glsl_DestructCompiler(handle);
      Hlsl2Glsl_Shutdown();
      return 1;
   }

   std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
   if (!out)
   {
      std::fprintf(stderr, "cannot open output file '%s' for writing\n", outputPath);
      Hlsl2Glsl_DestructCompiler(handle);
      Hlsl2Glsl_Shutdown();
      return 1;
   }
   out << glsl;
   out.close();
   if (!out)
   {
      std::fprintf(stderr, "failed writing output file '%s'\n", outputPath);
      Hlsl2Glsl_DestructCompiler(handle);
      Hlsl2Glsl_Shutdown();
      return 1;
   }

   int uniformCount = Hlsl2Glsl_GetUniformCount(handle);
   std::printf("bounded material translated: depth=%d uniforms=%d glsl=%s bytes=%zu\n",
               kMaxDepth, uniformCount, outputPath, std::strlen(glsl));

   Hlsl2Glsl_DestructCompiler(handle);
   Hlsl2Glsl_Shutdown();
   return 0;
}

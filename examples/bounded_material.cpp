// Bounded recursion example: a procedural recursive material with a loop.
//
// Generates a scalar/vector recursive fragment material, lowers it with
// Hlsl2Glsl_ParseBoundedRecursion at maxDepth 8, translates it to GLSL 120 and
// writes the real generated source to the file given on the command line.
//
//   ./bounded_material out.glsl

#include "hlsl2glsl.h"

#include <cstdio>
#include <fstream>
#include <string>

static const char* kMaterialSource =
	"uniform float u_time;\n"
	"uniform float4 u_tint;\n"
	"\n"
	"// A non-recursive helper used from the recursive component.\n"
	"float softness(float x) { return x * 0.5 + 0.125; }\n"
	"\n"
	"// Recursive scalar/vector procedural pattern: each level folds four\n"
	"// neighbourhood samples of the previous level, then applies a loop.\n"
	"float4 pattern(float4 seed, int level, float scale)\n"
	"{\n"
	"    if (level <= 0)\n"
	"        return seed * u_tint + softness(u_time) * 0.01;\n"
	"\n"
	"    float4 acc = 0.0;\n"
	"    for (int i = 0; i < 3; ++i)\n"
	"    {\n"
	"        if (i == 1)\n"
	"            continue;\n"
	"        float4 child = pattern(seed * 0.75 + float(i) * 0.125, level - 1, scale * 0.5);\n"
	"        acc = acc * 0.5 + child;\n"
	"    }\n"
	"\n"
	"    acc.xy = acc.zx + scale * 0.25;\n"
	"    return acc + seed * 0.125;\n"
	"}\n"
	"\n"
	"float4 main() : COLOR0\n"
	"{\n"
	"    float4 p = pattern(float4(0.5, 0.25, 0.75, 1.0), 4, 1.0);\n"
	"    return float4(p.xyz, 1.0);\n"
	"}\n";

int main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s <output.glsl>\n", argv[0]);
		return 2;
	}
	const char* outputPath = argv[1];

	if (!Hlsl2Glsl_Initialize()) {
		fprintf(stderr, "failed to initialize hlsl2glsl\n");
		return 1;
	}

	ShHandle compiler = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	if (!compiler) {
		fprintf(stderr, "failed to construct fragment compiler\n");
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	const int maxDepth = 8;
	if (!Hlsl2Glsl_ParseBoundedRecursion(compiler, kMaterialSource, maxDepth,
	                                     ETargetGLSL_120, 0, 0)) {
		fprintf(stderr, "parse failed:\n%s\n", Hlsl2Glsl_GetInfoLog(compiler));
		Hlsl2Glsl_DestructCompiler(compiler);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	if (!Hlsl2Glsl_Translate(compiler, "main", ETargetGLSL_120, 0)) {
		fprintf(stderr, "translate failed:\n%s\n", Hlsl2Glsl_GetInfoLog(compiler));
		Hlsl2Glsl_DestructCompiler(compiler);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	const char* glsl = Hlsl2Glsl_GetShader(compiler);
	if (!glsl) {
		fprintf(stderr, "no shader source produced\n");
		Hlsl2Glsl_DestructCompiler(compiler);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	std::ofstream out(outputPath);
	if (!out) {
		fprintf(stderr, "cannot open '%s' for writing\n", outputPath);
		Hlsl2Glsl_DestructCompiler(compiler);
		Hlsl2Glsl_Shutdown();
		return 1;
	}
	out << glsl;
	out.close();
	if (!out) {
		fprintf(stderr, "failed writing '%s'\n", outputPath);
		Hlsl2Glsl_DestructCompiler(compiler);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	fprintf(stdout, "wrote %s (%d uniform(s), bounded recursion depth %d)\n",
	        outputPath, Hlsl2Glsl_GetUniformCount(compiler), maxDepth);

	Hlsl2Glsl_DestructCompiler(compiler);
	Hlsl2Glsl_Shutdown();
	return 0;
}

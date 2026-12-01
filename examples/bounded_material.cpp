// Example: build a recursive procedural material with a bounded-recursion lowerer.
//
// Usage: bounded_material <output.glsl>
//
// The material computes a scalar/vector procedural value with a recursive helper that also
// contains a numeric loop, translates it to GLSL 1.20 through
// Hlsl2Glsl_ParseBoundedRecursion at depth 8, and writes the real generated GLSL.

#include "hlsl2glsl.h"

#include <cstdio>
#include <cstring>
#include <fstream>

static const char* kMaterial =
	"// Procedural recursive material: a loop inside a recursive helper.\n"
	"uniform float gain;\n"
	"uniform float2 scale;\n"
	"float ripple(float level, float2 p)\n"
	"{\n"
	"    float acc = 0.0;\n"
	"    for (int i = 0; i < 3; ++i)\n"
	"    {\n"
	"        acc += dot(p, scale) * (float(i) + 1.0);\n"
	"    }\n"
	"    if (level <= 0.0)\n"
	"        return acc;\n"
	"    return 0.5 * acc + ripple(level - 1.0, p * 0.5);\n"
	"}\n"
	"float4 main() : COLOR0\n"
	"{\n"
	"    float2 p = float2(gain, 1.0 - gain);\n"
	"    float v = ripple(3.0, p);\n"
	"    return float4(v, p.x, p.y, 1.0);\n"
	"}\n";

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::fprintf(stderr, "usage: %s <output.glsl>\n", argv[0]);
		return 2;
	}

	if (!Hlsl2Glsl_Initialize())
	{
		std::fprintf(stderr, "failed to initialise translator\n");
		return 1;
	}

	ShHandle handle = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
	if (!handle)
	{
		std::fprintf(stderr, "failed to construct compiler\n");
		return 1;
	}

	const int maxDepth = 8;
	if (!Hlsl2Glsl_ParseBoundedRecursion(handle, kMaterial, maxDepth, ETargetGLSL_120, 0, 0))
	{
		std::fprintf(stderr, "parse failed:\n%s\n", Hlsl2Glsl_GetInfoLog(handle));
		Hlsl2Glsl_DestructCompiler(handle);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	if (!Hlsl2Glsl_Translate(handle, "main", ETargetGLSL_120, 0))
	{
		std::fprintf(stderr, "translate failed:\n%s\n", Hlsl2Glsl_GetInfoLog(handle));
		Hlsl2Glsl_DestructCompiler(handle);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	const char* glsl = Hlsl2Glsl_GetShader(handle);
	if (!glsl || !std::strstr(glsl, "gl_FragData"))
	{
		std::fprintf(stderr, "no GLSL produced\n");
		Hlsl2Glsl_DestructCompiler(handle);
		Hlsl2Glsl_Shutdown();
		return 1;
	}

	std::ofstream out(argv[1]);
	if (!out)
	{
		std::fprintf(stderr, "cannot open %s for writing\n", argv[1]);
		Hlsl2Glsl_DestructCompiler(handle);
		Hlsl2Glsl_Shutdown();
		return 1;
	}
	out << glsl;
	out.close();

	std::printf("wrote %s (%d bytes, %d uniform(s), bounded recursion depth %d)\n",
	            argv[1], (int)std::strlen(glsl), Hlsl2Glsl_GetUniformCount(handle), maxDepth);

	Hlsl2Glsl_DestructCompiler(handle);
	Hlsl2Glsl_Shutdown();
	return 0;
}

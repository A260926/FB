//=============================================================================
//
// examples/reinterpolate.cpp
//
// Offline translation example for the HLSL attribute re-interpolation
// intrinsics. Usage:
//
//     reinterpolate <output-directory>
//
// The example parses three real materials (two fragment inputs, a shared
// helper and dynamic position arguments) with the production HLSLParser and
// translates them with GLSLGenerator using
// Options::reinterpolateAttributes = true and Version_400. It writes:
//
//     <output-directory>/sample.glsl   -> interpolateAtSample
//     <output-directory>/centroid.glsl -> interpolateAtCentroid
//     <output-directory>/snapped.glsl -> interpolateAtOffset
//
// The generated calls always re-interpolate the original global fragment
// inputs (frag_<semantic>); component projections such as .yx are emitted after
// the native call.
//
// C++17 and the standard library only; no GPU or shader SDK required.
//
//=============================================================================

#include "HLSLParser.h"
#include "GLSLGenerator.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

using namespace M4;

static bool TranslateMaterial(const char* hlslSource, const char* outputPath)
{
    Allocator allocator;
    HLSLTree tree(&allocator);
    HLSLParser parser(&allocator, "reinterpolate_material.hlsl", hlslSource, std::strlen(hlslSource));

    if (!parser.Parse(&tree))
    {
        std::fprintf(stderr, "reinterpolate example: parsing failed for %s\n", outputPath);
        return false;
    }

    GLSLGenerator generator;
    GLSLGenerator::Options options;
    options.reinterpolateAttributes = true;

    if (!generator.Generate(&tree,
                            GLSLGenerator::Target_FragmentShader,
                            GLSLGenerator::Version_400,
                            "Material",
                            options))
    {
        std::fprintf(stderr,
                     "reinterpolate example: generation failed for %s at %s:%d: %s\n",
                     outputPath,
                     generator.GetLastErrorFile(),
                     generator.GetLastErrorLine(),
                     generator.GetLastErrorDetail());
        return false;
    }

    const char* result = generator.GetResult();
    if (result == NULL)
    {
        std::fprintf(stderr, "reinterpolate example: empty result for %s\n", outputPath);
        return false;
    }

    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    if (!output)
    {
        std::fprintf(stderr, "reinterpolate example: cannot open %s for writing\n", outputPath);
        return false;
    }

    output.write(result, static_cast<std::streamsize>(std::strlen(result)));
    output.close();

    std::printf("reinterpolate example: wrote %s (%zu bytes)\n",
                outputPath, std::strlen(result));
    return true;
}

// Two inputs (float4 TEXCOORD0, float2 TEXCOORD1), a shared helper and a
// dynamic uint sample index. The same helper is specialized per origin so the
// two call sites re-interpolate their own global and keep the xy / yx order.
static const char* kSampleMaterial =
R"HLSL(
uint DynamicSample(uint seed) {
    return seed;
}

float2 ReadAtSample(float2 uv, uint sampleIndex) {
    return EvaluateAttributeAtSample(uv, sampleIndex);
}

float4 Material(float4 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1, uint sampleIndex) : SV_Target {
    float2 a = ReadAtSample(uv0.xy, DynamicSample(sampleIndex));
    float2 b = ReadAtSample(uv1.yx, DynamicSample(sampleIndex + uint(1)));
    return float4(a.x + b.x, a.y + b.y, 0.5, 1.0);
}
)HLSL";

// Centroid evaluation with the original perspective / non-perspective
// qualifiers carried onto the fragment interface.
static const char* kCentroidMaterial =
R"HLSL(
float2 ReadAtCentroid(float2 uv) {
    return EvaluateAttributeCentroid(uv);
}

float4 Material(linear float4 uv0 : TEXCOORD0, noperspective float2 uv1 : TEXCOORD1, float weight) : SV_Target {
    float2 a = ReadAtCentroid(uv0.xy);
    float2 b = ReadAtCentroid(uv1.yx);
    return float4(a.x * weight + b.x, a.y * weight + b.y, 0.5, 1.0);
}
)HLSL";

// Snapped evaluation: the int2 offsets are in 1/16-pixel units (range
// [-8, 7]) and are converted to pixel-space vec2 offsets for
// interpolateAtOffset by the generated scale helper.
static const char* kSnappedMaterial =
R"HLSL(
int2 DynamicOffset(int x, int y) {
    return int2(x, y);
}

float2 ReadAtSnapped(float2 uv, int2 offset) {
    return EvaluateAttributeSnapped(uv, offset);
}

float4 Material(float4 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1) : SV_Target {
    int2 offsetA = DynamicOffset(-8, 7);
    int2 offsetB = DynamicOffset(3, -4);
    float2 a = ReadAtSnapped(uv0.xy, offsetA);
    float2 b = ReadAtSnapped(uv1.yx, offsetB);
    return float4(a.x + b.x, a.y + b.y, 0.5, 1.0);
}
)HLSL";

int main(int argc, char** argv)
{
    const char* outputDirectory = (argc > 1 && argv[1] != NULL) ? argv[1] : ".";

    const std::string directory = outputDirectory;
    const std::string samplePath   = directory + "/sample.glsl";
    const std::string centroidPath = directory + "/centroid.glsl";
    const std::string snappedPath  = directory + "/snapped.glsl";

    if (!TranslateMaterial(kSampleMaterial, samplePath.c_str()))   return 1;
    if (!TranslateMaterial(kCentroidMaterial, centroidPath.c_str())) return 1;
    if (!TranslateMaterial(kSnappedMaterial, snappedPath.c_str()))    return 1;

    std::puts("REINTERPOLATE_EXAMPLE_OK");
    return 0;
}

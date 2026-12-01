//=============================================================================
//
// checks/interpolation_target.cpp
//
// Verification for the EvaluateAttributeAtSample / EvaluateAttributeCentroid
// / EvaluateAttributeSnapped parsing and GLSL 4.00 re-interpolation chain.
//
// Registers the origins / calls / compat groups consumed by
// task_support/driver.c via task_cases / task_case_count and TASK_CHECK.
// This file intentionally defines no main().
//
// The "calls" numeric cases generate real GLSL with the production parser and
// generator, then compile the generated translation unit together with a small
// standard-C++ host adapter (embedded below) and execute it over four samples
// with two distinct inputs, checking UV values, interpolation call counts and
// branch side effects.
//
//=============================================================================

#include "task_support/check.h"

#include "HLSLParser.h"
#include "GLSLGenerator.h"
#include "HLSLGenerator.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace M4;

//---------------------------------------------------------------------------
// Small helpers
//---------------------------------------------------------------------------

static bool Contains(const std::string& haystack, const std::string& needle)
{
    return needle.empty() || haystack.find(needle) != std::string::npos;
}

static int CountOccurrences(const std::string& haystack, const std::string& needle)
{
    if (needle.empty()) return 0;
    int count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos)
    {
        ++count;
        pos += needle.size();
    }
    return count;
}

static int LineOf(const std::string& source, const std::string& needle)
{
    size_t pos = source.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (size_t i = 0; i < pos; ++i)
        if (source[i] == '\n') ++line;
    return line;
}

static std::string ReadFileText(const std::string& path)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return std::string();
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

static bool WriteFileText(const std::string& path, const std::string& contents)
{
    std::ofstream file(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(contents.data(), (std::streamsize)contents.size());
    return file.good();
}

struct GenResult
{
    bool        ok = false;
    std::string out;
    std::string err;
    int         line = -1;
};

static GenResult GenerateHLSL(const char* source, const char* entry,
                             bool reinterpolate, GLSLGenerator::Version version,
                             GLSLGenerator::Target target)
{
    GenResult result;
    Allocator allocator;
    HLSLTree tree(&allocator);
    HLSLParser parser(&allocator, "check.hlsl", source, std::strlen(source));
    if (!parser.Parse(&tree))
    {
        result.err = "parser rejected the source";
        return result;
    }

    GLSLGenerator generator;
    GLSLGenerator::Options options;
    options.reinterpolateAttributes = reinterpolate;
    result.ok = generator.Generate(&tree, target, version, entry, options);
    const char* generated = generator.GetResult();
    result.out = generated != NULL ? generated : "";
    const char* detail = generator.GetLastErrorDetail();
    result.err = detail != NULL ? detail : "";
    result.line = generator.GetLastErrorLine();
    return result;
}

static bool GenerateHLSLRoundTrip(const char* source, const char* entry, std::string& hlslText)
{
    Allocator allocator;
    HLSLTree tree(&allocator);
    HLSLParser parser(&allocator, "check.hlsl", source, std::strlen(source));
    if (!parser.Parse(&tree)) return false;
    HLSLGenerator generator;
    if (!generator.Generate(&tree, HLSLGenerator::Target_PixelShader, entry, /*legacy=*/false))
        return false;
    const char* result = generator.GetResult();
    if (result == NULL) return false;
    hlslText = result;
    return true;
}

// Returns the component projection trailing a native interpolate call, e.g.
// for "interpolateAtSample(frag_TEXCOORD0, int (s)).yx;" returns ".yx".
static std::string CallProjection(const std::string& glsl, const std::string& callName,
                                  const std::string& globalName)
{
    std::string anchor = callName + "(" + globalName;
    size_t pos = glsl.find(anchor);
    if (pos == std::string::npos) return std::string();
    size_t open = glsl.find('(', pos + callName.size());
    int depth = 0;
    size_t i = open;
    for (; i < glsl.size(); ++i)
    {
        if (glsl[i] == '(') ++depth;
        else if (glsl[i] == ')')
        {
            --depth;
            if (depth == 0) { ++i; break; }
        }
    }
    if (i < glsl.size() && glsl[i] == '.')
    {
        size_t end = i + 1;
        while (end < glsl.size() && std::strchr("xyzw", glsl[end]) != NULL) ++end;
        return glsl.substr(i, end - i);
    }
    return std::string();
}

//---------------------------------------------------------------------------
// Runtime C++ execution adapter for the generated numeric shaders
//---------------------------------------------------------------------------

static const char* kHostHeader =
R"HOST(
#pragma once
// Limited standard-C++ host adapter for the generated interpolation GLSL.
#include <cstdio>
#include <cstdlib>
#include <vector>

struct V2 {
    float x = 0.0f, y = 0.0f;
    V2() = default;
    template <class T> V2(T a, T b) : x((float)a), y((float)b) {}
};
struct Sw2 {
    float x = 0.0f, y = 0.0f;
    operator V2() const { return V2(x, y); }
};
struct V3 {
    float x = 0, y = 0, z = 0;
    V3() = default;
    template <class T> V3(T a, T b, T c) : x((float)a), y((float)b), z((float)c) {}
};
struct V4 {
    float x = 0, y = 0, z = 0, w = 0;
    Sw2 xy;
    Sw2 yx;
    V4() { sync(); }
    V4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) { sync(); }
    V4(const V2& a, const V2& b) : x(a.x), y(a.y), z(b.x), w(b.y) { sync(); }
    void sync() { xy.x = x; xy.y = y; yx.x = y; yx.y = x; }
};
using vec2 = V2; using vec3 = V3; using vec4 = V4;
using ivec2 = V2; using ivec3 = V3; using ivec4 = V4;
using uint = unsigned int;
using uvec2 = V2; using uvec3 = V3; using uvec4 = V4;
struct B2 { bool x = false, y = false; };
struct B3 { bool x = false, y = false, z = false; };
struct B4 { bool x = false, y = false, z = false, w = false; };
using bvec2 = B2; using bvec3 = B3; using bvec4 = B4;
template <int N> struct HostMatrix {
    float v[N][N]{};
    float* operator[](int i) { return v[i]; }
    const float* operator[](int i) const { return v[i]; }
};
using mat3 = HostMatrix<3>;
using mat4 = HostMatrix<4>;

extern V4 frag_TEXCOORD0;
extern V4 frag_TEXCOORD1;
extern V4 rast_FragData[1];

static int g_interpSampleCalls[2] = {0, 0};
static int g_interpCentroidCalls = 0;
static int g_interpOffsetCalls = 0;
static std::vector<int> g_sampleArgs[2];
static std::vector<V2> g_offsetArgs;

static void adapter_copy_fail(const char* fn) {
    std::fprintf(stderr, "ADAPTER_COPY_FAIL: %s received a local copy instead of the original input\n", fn);
    std::exit(77);
}
static V4 sim_sample(int id, int s) {
    V4 r;
    if (id == 0) {
        r.x = 1.0f + 0.25f * (float)s;
        r.y = 1.1f + 0.25f * (float)s;
        r.z = 1.2f + 0.25f * (float)s;
        r.w = 1.3f + 0.25f * (float)s;
    } else {
        r.x = 10.0f + 0.5f * (float)s;
        r.y = 10.25f + 0.5f * (float)s;
        r.z = 10.5f + 0.5f * (float)s;
        r.w = 10.75f + 0.5f * (float)s;
    }
    r.sync();
    return r;
}
static int identify_original(const V4& t, const char* fn) {
    if (&t == &frag_TEXCOORD0) return 0;
    if (&t == &frag_TEXCOORD1) return 1;
    adapter_copy_fail(fn);
    return -1;
}
static V4 interpolateAtSample(const V4& interpolant, int sample) {
    int id = identify_original(interpolant, "interpolateAtSample");
    ++g_interpSampleCalls[id];
    g_sampleArgs[id].push_back(sample);
    return sim_sample(id, sample);
}
static V4 interpolateAtCentroid(const V4& interpolant) {
    int id = identify_original(interpolant, "interpolateAtCentroid");
    ++g_interpCentroidCalls;
    return sim_sample(id, 4);
}
static V4 interpolateAtOffset(const V4& interpolant, V2 offset) {
    int id = identify_original(interpolant, "interpolateAtOffset");
    ++g_interpOffsetCalls;
    g_offsetArgs.push_back(offset);
    V4 r = sim_sample(id, 0);
    r.x += offset.x; r.y += offset.y;
    r.sync();
    return r;
}
)HOST";

static const char* kNumericSampleHLSL =
R"HLSL(
uint g_bumpCount = 0;
int g_branchA = 0;
int g_branchB = 0;
uint g_runSample = 0;
uint bumpSample(uint x) { g_bumpCount += 1; return x; }
float2 readSample(float2 uv, uint s) {
    return EvaluateAttributeAtSample(uv, s);
}
float4 shade(float4 uv0 : TEXCOORD0, float4 uv1 : TEXCOORD1) : SV_Target {
    uint s0 = bumpSample(g_runSample);
    uint s1 = bumpSample(g_runSample);
    float2 a = readSample(uv0.xy, s0);
    float2 b = readSample(uv1.yx, s1);
    if (a.x > 1.10) { g_branchA += 1; }
    if (a.y > 1.50 && bumpSample(uint(3)) > uint(0)) { g_branchB += 1; }
    return float4(a.x, a.y, b.x, b.y);
}
)HLSL";

static const char* kSampleRunnerCpp =
R"RUNNER(
#include "host.h"
#define in
#define out
#define uniform
#define main generated_main
#include "sample.inc"
#undef main
#undef in
#undef out
#undef uniform
#include <cmath>
#include <cstdio>
static bool nearf(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main() {
    bool ok = true;
    for (int r = 0; r < 4; ++r) {
        g_runSample = (uint)r;
        frag_TEXCOORD0 = V4(0.2f, 0.4f, 0.0f, 1.0f);
        frag_TEXCOORD1 = V4(0.6f, 0.8f, 0.0f, 1.0f);
        generated_main();
        V4 p = rast_FragData[0];
        float e0x = 1.0f + 0.25f * (float)r;
        float e0y = 1.1f + 0.25f * (float)r;
        float e1yx = 10.25f + 0.5f * (float)r;
        float e1x = 10.0f + 0.5f * (float)r;
        std::printf("RUN %d %.6f %.6f %.6f %.6f\n", r, p.x, p.y, p.z, p.w);
        if (!nearf(p.x, e0x) || !nearf(p.y, e0y) || !nearf(p.z, e1yx) || !nearf(p.w, e1x)) {
            ok = false;
            std::printf("MISMATCH r=%d got %.6f %.6f %.6f %.6f expected %.6f %.6f %.6f %.6f\n",
                        r, p.x, p.y, p.z, p.w, e0x, e0y, e1yx, e1x);
        }
    }
    std::printf("COUNTS sample0=%d sample1=%d centroid=%d offset=%d bump=%u branchA=%d branchB=%d\n",
                g_interpSampleCalls[0], g_interpSampleCalls[1], g_interpCentroidCalls,
                g_interpOffsetCalls, g_bumpCount, g_branchA, g_branchB);
    std::printf("ARGS0");
    for (size_t i = 0; i < g_sampleArgs[0].size(); ++i) std::printf(" %d", g_sampleArgs[0][i]);
    std::printf("\nARGS1");
    for (size_t i = 0; i < g_sampleArgs[1].size(); ++i) std::printf(" %d", g_sampleArgs[1][i]);
    std::printf("\n");
    if (g_interpSampleCalls[0] != 4 || g_interpSampleCalls[1] != 4 ||
        g_bumpCount != 10 || g_branchA != 3 || g_branchB != 2)
        ok = false;
    for (int r = 0; r < 4; ++r) {
        if ((int)g_sampleArgs[0].size() < 4 || g_sampleArgs[0][r] != r) ok = false;
        if ((int)g_sampleArgs[1].size() < 4 || g_sampleArgs[1][r] != r) ok = false;
    }
    std::printf(ok ? "RESULT_OK\n" : "RESULT_FAIL\n");
    return ok ? 0 : 1;
}
)RUNNER";

static const char* kSnappedHLSL =
R"HLSL(
int g_offCalls = 0;
int2 makeOffset(int x, int y) { g_offCalls += 1; return int2(x, y); }
float2 readSnapped(float2 uv, int2 offset) {
    return EvaluateAttributeSnapped(uv, offset);
}
float2 readCentroid(float2 uv) {
    return EvaluateAttributeCentroid(uv);
}
float4 shade(float4 uv0 : TEXCOORD0, float4 uv1 : TEXCOORD1) : SV_Target {
    int2 offset = makeOffset(-8, 7);
    float2 a = readSnapped(uv0.xy, offset);
    float2 b = readCentroid(uv1.yx);
    return float4(a.x, a.y, b.x, b.y);
}
)HLSL";

static const char* kSnappedRunnerCpp =
R"RUNNER(
#include "host.h"
#define in
#define out
#define uniform
#define main generated_main
#include "snapped.inc"
#undef main
#undef in
#undef out
#undef uniform
#include <cmath>
#include <cstdio>
static bool nearf(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main() {
    frag_TEXCOORD0 = V4(1.0f, 2.0f, 3.0f, 4.0f);
    frag_TEXCOORD1 = V4(5.0f, 6.0f, 7.0f, 8.0f);
    generated_main();
    V4 p = rast_FragData[0];
    std::printf("SNAP rgba %.6f %.6f %.6f %.6f\n", p.x, p.y, p.z, p.w);
    std::printf("SCOUNTS offset=%d centroid=%d offCalls=%d\n",
                g_interpOffsetCalls, g_interpCentroidCalls, g_offCalls);
    if (!g_offsetArgs.empty())
        std::printf("OFFSET %.6f %.6f\n", g_offsetArgs[0].x, g_offsetArgs[0].y);
    bool ok = true;
    if (g_interpOffsetCalls != 1 || g_interpCentroidCalls != 1 || g_offCalls != 1) ok = false;
    if (g_offsetArgs.empty() || !nearf(g_offsetArgs[0].x, -0.5f) || !nearf(g_offsetArgs[0].y, 0.4375f)) ok = false;
    // snapped G0 sample-0 value (1.0,1.1) plus the scaled offset (-0.5, +0.4375) -> (0.5, 1.5375)
    if (!nearf(p.x, 0.5f) || !nearf(p.y, 1.5375f)) ok = false;
    // centroid G1 stands in for sample 4: (12.0, 12.25, ...), projected .yx -> (12.25, 12.0)
    if (!nearf(p.z, 12.25f) || !nearf(p.w, 12.0f)) ok = false;
    std::printf(ok ? "RESULT_OK\n" : "RESULT_FAIL\n");
    return ok ? 0 : 1;
}
)RUNNER";

static std::string StripVersionLines(const std::string& glsl)
{
    std::string result;
    size_t pos = 0;
    while (pos < glsl.size())
    {
        size_t eol = glsl.find('\n', pos);
        if (eol == std::string::npos) eol = glsl.size();
        std::string line = glsl.substr(pos, eol - pos);
        if (line.rfind("#version", 0) != 0 && line.rfind("#extension", 0) != 0)
        {
            result += line;
            result += "\n";
        }
        pos = eol + 1;
    }
    return result;
}

// Generates hlsl with the active option, builds the embedded C++ adapter
// runner in .task-build/interp-check, compiles it with the C++ compiler and
// returns the runner's captured stdout. Returns false on infrastructure error.
static bool RunRuntimeCase(const char* hlsl, const char* tag, const char* runnerCpp,
                           std::string& output)
{
    GenResult generated = GenerateHLSL(hlsl, "shade", true,
                                       GLSLGenerator::Version_400,
                                       GLSLGenerator::Target_FragmentShader);
    if (!generated.ok)
    {
        std::printf("runtime generation failed: %s (line %d)\n", generated.err.c_str(), generated.line);
        return false;
    }

    const std::string work = ".task-build/interp-check";
    std::system("mkdir -p .task-build/interp-check >/dev/null 2>&1");

    if (!WriteFileText(work + "/host.h", kHostHeader))
    {
        std::printf("cannot write host adapter\n");
        return false;
    }
    if (!WriteFileText(work + "/" + tag + ".inc", StripVersionLines(generated.out)))
    {
        std::printf("cannot write generated inc\n");
        return false;
    }
    if (!WriteFileText(work + "/" + tag + "_runner.cpp", runnerCpp))
    {
        std::printf("cannot write runner\n");
        return false;
    }

    const char* cxx = std::getenv("CXX");
    if (cxx == NULL || cxx[0] == 0) cxx = "c++";

    std::string compileCmd = std::string(cxx) + " -std=c++17 -O1 " + work + "/" + tag +
                             "_runner.cpp -o " + work + "/" + tag + "_runner 2> " + work + "/" + tag + "_build.log";
    int compileStatus = std::system(compileCmd.c_str());
    if (compileStatus != 0)
    {
        std::printf("runner compile failed (status %d):\n%s\n", compileStatus,
                    ReadFileText(work + "/" + tag + "_build.log").c_str());
        return false;
    }

    std::string runCmd = work + "/" + tag + "_runner 2>&1";
    FILE* pipe = popen(runCmd.c_str(), "r");
    if (pipe == NULL) return false;
    char buffer[1024];
    while (std::fgets(buffer, sizeof(buffer), pipe) != NULL)
        output += buffer;
    int closeStatus = pclose(pipe);
    return closeStatus == 0 || Contains(output, "RESULT_OK");
}

//---------------------------------------------------------------------------
// origins group
//---------------------------------------------------------------------------

static int CaseOriginsQualifierMapping()
{
    const char* source =
        "float4 shade(linear float2 uv0 : TEXCOORD0,\n"
        "             noperspective float2 uv1 : TEXCOORD1,\n"
        "             centroid float3 uv2 : TEXCOORD2,\n"
        "             sample float4 uv3 : TEXCOORD3,\n"
        "             nointerpolation float uv4 : TEXCOORD4) : SV_Target {\n"
        "    return float4(uv0.x + uv1.x + uv2.x + uv3.x + uv4, 0.5, 0.25, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    TASK_CHECK(Contains(r.out, "#version 400\n"));
    TASK_CHECK(Contains(r.out, "smooth in vec2 frag_TEXCOORD0;"));
    TASK_CHECK(Contains(r.out, "noperspective in vec2 frag_TEXCOORD1;"));
    TASK_CHECK(Contains(r.out, "centroid in vec3 frag_TEXCOORD2;"));
    TASK_CHECK(Contains(r.out, "sample in vec4 frag_TEXCOORD3;"));
    TASK_CHECK(Contains(r.out, "flat in float frag_TEXCOORD4;"));

    // With the option off the old interface output is preserved verbatim (no
    // qualifier prefixes, legacy version).
    GenResult legacy = GenerateHLSL(source, "shade", false, GLSLGenerator::Version_140,
                                    GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(legacy.ok);
    TASK_CHECK(Contains(legacy.out, "#version 140\n"));
    TASK_CHECK(Contains(legacy.out, "in vec2 frag_TEXCOORD0;"));
    TASK_CHECK(!Contains(legacy.out, "smooth in"));
    TASK_CHECK(!Contains(legacy.out, "noperspective in"));
    TASK_CHECK(!Contains(legacy.out, "centroid in"));
    TASK_CHECK(!Contains(legacy.out, "sample in"));
    TASK_CHECK(!Contains(legacy.out, "flat in"));
    TASK_CHECK(!Contains(legacy.out, "interpolateAt"));
    return 0;
}

static int CaseOriginsStructFields()
{
    const char* source =
        "struct Input {\n"
        "    noperspective float2 uv : TEXCOORD0;\n"
        "    centroid float3 nrm : TEXCOORD1;\n"
        "};\n"
        "float4 shade(Input vin) : SV_Target {\n"
        "    float2 a = EvaluateAttributeCentroid(vin.uv);\n"
        "    float3 b = EvaluateAttributeCentroid(vin.nrm);\n"
        "    return float4(a.x + b.x, a.y + b.y, 0.5, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    TASK_CHECK(Contains(r.out, "noperspective in vec2 frag_TEXCOORD0;"));
    TASK_CHECK(Contains(r.out, "centroid in vec3 frag_TEXCOORD1;"));
    TASK_CHECK(Contains(r.out, "interpolateAtCentroid(frag_TEXCOORD0)"));
    TASK_CHECK(CallProjection(r.out, "interpolateAtCentroid", "frag_TEXCOORD0") == ".xy");
    TASK_CHECK(Contains(r.out, "interpolateAtCentroid(frag_TEXCOORD1)"));
    TASK_CHECK(CallProjection(r.out, "interpolateAtCentroid", "frag_TEXCOORD1") == ".xyz");
    // The wrapper still copies the globals into the one-level struct local.
    TASK_CHECK(Contains(r.out, "vin.uv = frag_TEXCOORD0;"));
    TASK_CHECK(Contains(r.out, "vin.nrm = frag_TEXCOORD1;"));
    return 0;
}

static int CaseOriginsSharedHelperTwoSources()
{
    const char* source =
        "float2 readSample(float2 uv, uint sampleIndex) {\n"
        "    return EvaluateAttributeAtSample(uv, sampleIndex);\n"
        "}\n"
        "float4 shade(float4 uv0 : TEXCOORD0, float4 uv1 : TEXCOORD1,\n"
        "             uint s0, uint s1) : SV_Target {\n"
        "    float2 a = readSample(uv0.xy, s0);\n"
        "    float2 b = readSample(uv1.yx, s1);\n"
        "    return float4(a.x + b.x, a.y + b.y, 0.5, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);

    // Each source gets its own re-interpolation of the ORIGINAL global, with
    // the component order of the call-site swizzle preserved after the call.
    TASK_CHECK(CountOccurrences(r.out, "interpolateAtSample(frag_TEXCOORD0,") == 1);
    TASK_CHECK(CountOccurrences(r.out, "interpolateAtSample(frag_TEXCOORD1,") == 1);
    TASK_CHECK(CallProjection(r.out, "interpolateAtSample", "frag_TEXCOORD0") == ".xy");
    TASK_CHECK(CallProjection(r.out, "interpolateAtSample", "frag_TEXCOORD1") == ".yx");
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (sampleIndex)).xy"));
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD1, int (sampleIndex)).yx"));

    // The interpolant is never the local helper parameter or a swizzle.
    TASK_CHECK(!Contains(r.out, "interpolateAtSample(uv"));
    TASK_CHECK(!Contains(r.out, "interpolateAtSample((uv)"));
    TASK_CHECK(!Contains(r.out, "interpolateAtSample(uv0"));
    TASK_CHECK(!Contains(r.out, "interpolateAtSample(uv1"));

    // The two call sites keep their original component projections as ordinary
    // arguments to the specialized helpers.
    TASK_CHECK(Contains(r.out, "(uv0).xy"));
    TASK_CHECK(Contains(r.out, "(uv1).yx"));

    // The shared helper was specialized into two distinct clones.
    TASK_CHECK(CountOccurrences(r.out, "(vec2 uv, uint sampleIndex) {") == 2);
    TASK_CHECK(CountOccurrences(r.out, "ri_readSample_") >= 4); // two definitions + two call sites
    return 0;
}

static int CaseOriginsTypeCoverage()
{
    struct TypeCase { const char* hlslType; const char* glslType; const char* projection; };
    // A scalar float root returns the scalar directly from interpolateAt* (no
    // ".x" swizzle); vector roots keep their component projection.
    const TypeCase cases[] = {
        { "float",  "float", "" },
        { "float2", "vec2",  ".xy" },
        { "float3", "vec3",  ".xyz" },
        { "float4", "vec4",  ".xyzw" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        std::string source =
            std::string("float4 shade(") + cases[i].hlslType + " uv : TEXCOORD0) : SV_Target {\n"
            "    " + cases[i].hlslType + " a = EvaluateAttributeAtSample(uv, uint(1));\n"
            "    " + cases[i].hlslType + " c = EvaluateAttributeCentroid(uv);\n"
            "    " + cases[i].hlslType + " s = EvaluateAttributeSnapped(uv, int2(2, -3));\n"
            "    return float4(a.x + c.x + s.x, a.y + c.y + s.y, 0.5, 1.0);\n"
            "}\n";
        GenResult r = GenerateHLSL(source.c_str(), "shade", true, GLSLGenerator::Version_400,
                                  GLSLGenerator::Target_FragmentShader);
        TASK_CHECK(r.ok);
        if (!r.ok) { std::printf("type case %s failed: %s\n", cases[i].hlslType, r.err.c_str()); }
        TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(1)))"));
        TASK_CHECK(CallProjection(r.out, "interpolateAtSample", "frag_TEXCOORD0") == cases[i].projection);
        TASK_CHECK(Contains(r.out, "interpolateAtCentroid(frag_TEXCOORD0)"));
        TASK_CHECK(CallProjection(r.out, "interpolateAtCentroid", "frag_TEXCOORD0") == cases[i].projection);
        TASK_CHECK(Contains(r.out, "interpolateAtOffset(frag_TEXCOORD0,"));
        TASK_CHECK(Contains(r.out, "ri_offset_scale"));
        TASK_CHECK(Contains(r.out, "0.0625"));
        TASK_CHECK(CallProjection(r.out, "interpolateAtOffset", "frag_TEXCOORD0") == cases[i].projection);
        TASK_CHECK(Contains(r.out, "ri_offset_scale") && Contains(r.out, "ivec2 o"));
    }
    return 0;
}

static int CaseOriginsPassthroughAndCopies()
{
    const char* source =
        "float2 passthrough(float2 x) { return x; }\n"
        "float2 passthrough2(float2 x) { return passthrough(x); }\n"
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    float2 b = a;\n"
        "    float2 c = b;\n"
        "    float2 p1 = passthrough(uv);\n"
        "    float2 p2 = passthrough2(c);\n"
        "    float v1 = EvaluateAttributeAtSample(a.x, uint(1));\n"
        "    float v2 = EvaluateAttributeAtSample(b.y, uint(2));\n"
        "    float v3 = EvaluateAttributeCentroid(c.x);\n"
        "    float v4 = EvaluateAttributeAtSample(passthrough(uv).x, uint(3));\n"
        "    float v5 = EvaluateAttributeAtSample(passthrough2(p1).y, uint(4));\n"
        "    float v6 = EvaluateAttributeAtSample(p2.x, uint(5));\n"
        "    return float4(v1 + v2 + v3 + v4 + v5 + v6, v2, 0.5, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    if (!r.ok) std::printf("passthrough case error: %s\n", r.err.c_str());
    // Every site must target the same original global; the component selects
    // preserve their order (.x / .y).
    TASK_CHECK(CountOccurrences(r.out, "interpolateAtSample(frag_TEXCOORD0,") == 5);
    TASK_CHECK(CountOccurrences(r.out, "interpolateAtCentroid(frag_TEXCOORD0)") == 1);
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(1))).x"));
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(2))).y"));
    TASK_CHECK(Contains(r.out, "interpolateAtCentroid(frag_TEXCOORD0).x"));
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(3))).x"));
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(4))).y"));
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(5))).x"));
    TASK_CHECK(!Contains(r.out, "interpolateAtSample(uv"));
    return 0;
}

static int CaseOriginsPartialOverwrite()
{
    // Rewriting one component leaves the other component traceable.
    const char* good =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    a.x = 0.0;\n"
        "    float v = EvaluateAttributeAtSample(a.y, uint(1));\n"
        "    return float4(v, 0.0, 0.0, 1.0);\n"
        "}\n";
    GenResult ok = GenerateHLSL(good, "shade", true, GLSLGenerator::Version_400,
                               GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(ok.ok);
    TASK_CHECK(Contains(ok.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(1))).y"));
    TASK_CHECK(Contains(ok.out, "(a).x = float (0.000000)"));

    // Re-interpolating the whole vector after a component write is ambiguous:
    // fail at the intrinsic location and report the lost-source location.
    const char* bad =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    a.x = 0.0;\n"
        "    return float4(EvaluateAttributeAtSample(a, uint(1)), 0.0, 1.0);\n"
        "}\n";
    int intrinsicLine = LineOf(bad, "EvaluateAttributeAtSample");
    int overwriteLine = LineOf(bad, "a.x = 0.0");
    GenResult failed = GenerateHLSL(bad, "shade", true, GLSLGenerator::Version_400,
                                   GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!failed.ok);
    TASK_CHECK(failed.line == intrinsicLine);
    TASK_CHECK(Contains(failed.err, "cannot locate a unique original fragment input"));
    TASK_CHECK(Contains(failed.err, "source lost at check.hlsl(" + std::to_string(overwriteLine) + ")"));
    TASK_CHECK(Contains(failed.err, "overwritten by an assignment"));
    // No partial result is reported as success.
    return 0;
}

static int CaseOriginsControlFlowMergeAndLoops()
{
    // Stable source through a loop that only ticks a counter: still traceable.
    const char* stableLoop =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    int ticks = 0;\n"
        "    for (int i = 0; i < 4; ++i) { ticks += 1; }\n"
        "    float v = EvaluateAttributeAtSample(a.y, uint(0));\n"
        "    return float4(v + ticks, 0.0, 0.0, 1.0);\n"
        "}\n";
    GenResult stable = GenerateHLSL(stableLoop, "shade", true, GLSLGenerator::Version_400,
                                   GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(stable.ok);
    TASK_CHECK(Contains(stable.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(0))).y"));
    TASK_CHECK(Contains(stable.out, "for ("));

    // Branch/loop merge may select different semantics/sources: reject with
    // the intrinsic location and a reason.
    const char* merged =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    for (int i = 0; i < 3; ++i) {\n"
        "        if (i == 0) { a = uv; }\n"
        "        else { a = float2(0.0, 0.0); }\n"
        "        continue;\n"
        "    }\n"
        "    return float4(EvaluateAttributeAtSample(a, uint(1)), 0.0, 1.0);\n"
        "}\n";
    int intrinsicLine = LineOf(merged, "EvaluateAttributeAtSample");
    GenResult failed = GenerateHLSL(merged, "shade", true, GLSLGenerator::Version_400,
                                   GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!failed.ok);
    TASK_CHECK(failed.line == intrinsicLine);
    TASK_CHECK(Contains(failed.err, "unique original fragment input") ||
               Contains(failed.err, "different fragment inputs") ||
               Contains(failed.err, "merge"));

    // A value coming from arithmetic is never a reinterpolatable object.
    const char* arithmetic =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv + float2(1.0, 2.0);\n"
        "    return float4(EvaluateAttributeCentroid(a), 0.0, 1.0);\n"
        "}\n";
    GenResult arithFail = GenerateHLSL(arithmetic, "shade", true, GLSLGenerator::Version_400,
                                      GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!arithFail.ok);
    TASK_CHECK(arithFail.line == LineOf(arithmetic, "EvaluateAttributeCentroid"));
    TASK_CHECK(Contains(arithFail.err, "arithmetic") || Contains(arithFail.err, "unique"));

    // A uniform/global is not an input origin.
    const char* uniformSource =
        "uniform float2 g_bias;\n"
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    return float4(EvaluateAttributeCentroid(g_bias), 0.0, 1.0);\n"
        "}\n";
    GenResult uniformFail = GenerateHLSL(uniformSource, "shade", true, GLSLGenerator::Version_400,
                                        GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!uniformFail.ok);
    TASK_CHECK(uniformFail.line == LineOf(uniformSource, "EvaluateAttributeCentroid"));
    return 0;
}

static int CaseOriginsUnreachableFunction()
{
    const char* source =
        "float2 badHelper(float2 uv) {\n"
        "    float2 mixed = uv + float2(1.0, 1.0);\n"
        "    return EvaluateAttributeCentroid(mixed);\n"
        "}\n"
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = EvaluateAttributeAtSample(uv, uint(1));\n"
        "    return float4(a, 0.0, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (uint(1))).xy"));
    // The unreachable bad helper does not invalidate the legal entry.
    return 0;
}

static int CaseOriginsNoInterpolationFlat()
{
    // A nointerpolation input is a per-primitive constant: the intrinsic value
    // lowers to the global projection carried through small evaluation helpers
    // so the other (possibly side-effecting) arguments still execute once.
    const char* source =
        "uint flatSampleProducer(uint x) { return x; }\n"
        "int2 flatOffsetProducer() { return int2(2, -3); }\n"
        "float4 shade(nointerpolation float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = EvaluateAttributeAtSample(uv, flatSampleProducer(uint(5)));\n"
        "    float2 c = EvaluateAttributeCentroid(uv);\n"
        "    float2 d = EvaluateAttributeSnapped(uv, flatOffsetProducer());\n"
        "    return float4(a.x, a.y, c.x + d.x, c.y + d.y);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    if (!r.ok) std::printf("flat case error: %s line=%d\n", r.err.c_str(), r.line);

    // The flat qualifier lands on the interface.
    TASK_CHECK(Contains(r.out, "flat in vec2 frag_TEXCOORD0;"));

    // Flat AtSample does NOT call interpolateAtSample on the constant input; it
    // uses the generated carrier with the projected global and the evaluated
    // (cloned, side-effecting) sample expression.
    TASK_CHECK(!Contains(r.out, "interpolateAtSample(frag_TEXCOORD0"));
    TASK_CHECK(Contains(r.out, "vec2 ri_flat_sample0(vec2 value, int sample) { return value; }"));
    TASK_CHECK(Contains(r.out,
                        "ri_flat_sample0(frag_TEXCOORD0.xy, int (ri_flatSampleProducer_"));

    // Flat Centroid keeps the constant global projection directly.
    TASK_CHECK(Contains(r.out, "vec2 c = frag_TEXCOORD0.xy;"));

    // Flat Snapped uses the offset carrier plus the 1/16->pixel scale helper,
    // and the side-effecting offset producer is evaluated as its argument.
    TASK_CHECK(Contains(r.out, "vec2 ri_flat_offset0(vec2 value, vec2 offset) { return value; }"));
    TASK_CHECK(Contains(r.out,
                        "ri_flat_offset0(frag_TEXCOORD0.xy, ri_offset_scale0(ri_flatOffsetProducer_"));
    TASK_CHECK(Contains(r.out, "vec2 ri_offset_scale0(ivec2 o) { return vec2(float(o.x) * 0.0625, float(o.y) * 0.0625); }"));
    return 0;
}

//---------------------------------------------------------------------------
// calls group
//---------------------------------------------------------------------------

static int CaseCallsNumericExecution()
{
    std::string output;
    bool ran = RunRuntimeCase(kNumericSampleHLSL, "sample", kSampleRunnerCpp, output);
    TASK_CHECK(ran);
    TASK_CHECK(Contains(output, "RESULT_OK"));
    TASK_CHECK(!Contains(output, "ADAPTER_COPY_FAIL"));

    // Four samples, two inputs with distinct values and reversed component order.
    const char* expectedRuns[4] = {
        "RUN 0 1.000000 1.100000 10.250000 10.000000",
        "RUN 1 1.250000 1.350000 10.750000 10.500000",
        "RUN 2 1.500000 1.600000 11.250000 11.000000",
        "RUN 3 1.750000 1.850000 11.750000 11.500000",
    };
    for (int i = 0; i < 4; ++i)
        TASK_CHECK(Contains(output, expectedRuns[i]));

    TASK_CHECK(Contains(output, "COUNTS sample0=4 sample1=4 centroid=0 offset=0 bump=10 branchA=3 branchB=2"));
    TASK_CHECK(Contains(output, "ARGS0 0 1 2 3"));
    TASK_CHECK(Contains(output, "ARGS1 0 1 2 3"));
    return 0;
}

static int CaseCallsSnappedOffsetExecution()
{
    std::string output;
    bool ran = RunRuntimeCase(kSnappedHLSL, "snapped", kSnappedRunnerCpp, output);
    TASK_CHECK(ran);
    TASK_CHECK(Contains(output, "RESULT_OK"));
    TASK_CHECK(!Contains(output, "ADAPTER_COPY_FAIL"));

    // int2(-8,7) in 1/16-pixel units maps to vec2(-0.5, 0.4375) at the
    // interpolateAtOffset boundary; the side-effecting offset producer ran once.
    TASK_CHECK(Contains(output, "OFFSET -0.500000 0.437500"));
    TASK_CHECK(Contains(output, "SCOUNTS offset=1 centroid=1 offCalls=1"));
    TASK_CHECK(Contains(output, "SNAP rgba 0.500000 1.537500 12.250000 12.000000"));
    return 0;
}

static int CaseCallsSideEffectAndControlPreservation()
{
    // A side-effecting sample producer is emitted once inside the native call;
    // short-circuit / ternary / loop / continue structure is preserved.
    const char* source =
        "uint nextSample(uint seed) { return seed + uint(1); }\n"
        "float4 shade(float2 uv : TEXCOORD0, bool flag) : SV_Target {\n"
        "    float2 a = EvaluateAttributeAtSample(uv, nextSample(uint(0)));\n"
        "    float2 b = flag ? EvaluateAttributeCentroid(uv) : a;\n"
        "    float ticks = 0.0;\n"
        "    for (int j = 0; j < 3; ++j) {\n"
        "        if (j == 1) { continue; }\n"
        "        ticks += 1.0;\n"
        "    }\n"
        "    if (flag && nextSample(uint(2)) > uint(0)) { ticks = 9.0; }\n"
        "    return float4(a.x + b.x + ticks, a.y + b.y, 0.5, 1.0);\n"
        "}\n";
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    // The side-effecting sample producer is emitted as the (single) int cast
    // argument of the native sample call, and rewritten to a specialized clone.
    TASK_CHECK(Contains(r.out, "interpolateAtSample(frag_TEXCOORD0, int (ri_nextSample_"));
    TASK_CHECK(Contains(r.out, "ri_nextSample_"));
    // Control-flow constructs survive lowering.
    TASK_CHECK(Contains(r.out, "&&"));
    TASK_CHECK(Contains(r.out, "?("));
    TASK_CHECK(Contains(r.out, "for ("));
    TASK_CHECK(Contains(r.out, "continue;"));
    // The short-circuit side-effect call is still present in the generated body.
    TASK_CHECK(Contains(r.out, "flag && (ri_nextSample_"));
    return 0;
}

//---------------------------------------------------------------------------
// compat group
//---------------------------------------------------------------------------

static int CaseCompatGatingFailures()
{
    const char* source =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    return float4(EvaluateAttributeAtSample(uv, uint(1)), 0.0, 1.0);\n"
        "}\n";
    int intrinsicLine = LineOf(source, "EvaluateAttributeAtSample");

    // Option off + default GLSL 140: fail with location.
    GenResult off = GenerateHLSL(source, "shade", false, GLSLGenerator::Version_140,
                                 GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!off.ok);
    TASK_CHECK(off.line == intrinsicLine);
    TASK_CHECK(Contains(off.err, "reinterpolateAttributes"));

    // Option on but version != 400: fail.
    GenResult v140 = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_140,
                                  GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!v140.ok);
    TASK_CHECK(v140.line == intrinsicLine);

    // Option on + 400 but vertex stage: fail.
    GenResult vs = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                                GLSLGenerator::Target_VertexShader);
    TASK_CHECK(!vs.ok);
    TASK_CHECK(vs.line == intrinsicLine);

    // Option off + 400 fragment: still gated by the option.
    GenResult off400 = GenerateHLSL(source, "shade", false, GLSLGenerator::Version_400,
                                   GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!off400.ok);
    TASK_CHECK(off400.line == intrinsicLine);

    // Real parsing accepts the intrinsic with typed overloads (the active
    // generation above already proves it); a wrong arity is a parse failure.
    const char* badArity =
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    return float4(EvaluateAttributeAtSample(uv), 0.0, 1.0);\n"
        "}\n";
    Allocator allocator;
    HLSLTree tree(&allocator);
    HLSLParser parser(&allocator, "check.hlsl", badArity, std::strlen(badArity));
    TASK_CHECK(!parser.Parse(&tree));
    return 0;
}

static int CaseCompatDefaultShaderUnchanged()
{
    // The exact fixed baseline translation used by task_support/baseline.cpp.
    const char* baseline =
        "float4 shade(float2 uv:TEXCOORD0):SV_Target { return float4(uv.x*2.0,uv.y+0.25,0.5,1.0); }";
    GenResult r = GenerateHLSL(baseline, "shade", false, GLSLGenerator::Version_140,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(r.ok);
    TASK_CHECK(Contains(r.out, "#version 140\n"));
    TASK_CHECK(Contains(r.out, "in vec2 frag_TEXCOORD0;"));
    TASK_CHECK(Contains(r.out, "vec4 shade(vec2 uv)"));
    TASK_CHECK(Contains(r.out, "uv = frag_TEXCOORD0;"));
    TASK_CHECK(Contains(r.out, "return vec4(((uv).x * float (2.000000)), ((uv).y + float (0.250000)), 0.500000, 1.000000);"));
    TASK_CHECK(!Contains(r.out, "interpolateAt"));
    TASK_CHECK(!Contains(r.out, "ri_"));
    TASK_CHECK(!Contains(r.out, "#version 400"));
    return 0;
}

static int CaseCompatHLSLRoundTrip()
{
    const char* material =
        "struct Input {\n"
        "    centroid float2 uv : TEXCOORD0;\n"
        "    noperspective float2 off : TEXCOORD1;\n"
        "};\n"
        "float2 readSample(float2 uv, uint s) {\n"
        "    return EvaluateAttributeAtSample(uv, s);\n"
        "}\n"
        "float4 Material(Input input, int2 snap) : SV_Target {\n"
        "    float2 a = readSample(input.uv, uint(1));\n"
        "    float2 c = EvaluateAttributeCentroid(input.off);\n"
        "    float2 d = EvaluateAttributeSnapped(input.uv, snap);\n"
        "    return float4(a.x + c.x + d.x, a.y + c.y + d.y, 0.5, 1.0);\n"
        "}\n";

    std::string hlslText;
    TASK_CHECK(GenerateHLSLRoundTrip(material, "Material", hlslText));
    TASK_CHECK(Contains(hlslText, "EvaluateAttributeAtSample"));
    TASK_CHECK(Contains(hlslText, "EvaluateAttributeCentroid"));
    TASK_CHECK(Contains(hlslText, "EvaluateAttributeSnapped"));
    TASK_CHECK(Contains(hlslText, "centroid "));
    TASK_CHECK(Contains(hlslText, "noperspective "));
    TASK_CHECK(Contains(hlslText, "TEXCOORD0"));
    TASK_CHECK(Contains(hlslText, "readSample"));

    // Re-parsing the written HLSL user material and generating GLSL 400 stays
    // usable. HLSLGenerator also emits D3D TextureSampler boilerplate
    // (Texture2D/SamplerState) that belongs to the D3D compiler path and is not
    // part of this parser's dialect, so the round-trip check re-parses the
    // user material section starting at the authored struct.
    size_t userStart = hlslText.find("struct Input {");
    TASK_CHECK(userStart != std::string::npos);
    std::string userHlsl = userStart != std::string::npos ? hlslText.substr(userStart) : hlslText;
    GenResult regen = GenerateHLSL(userHlsl.c_str(), "Material", true,
                                  GLSLGenerator::Version_400,
                                  GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(regen.ok);
    if (!regen.ok) std::printf("round-trip regen failed: %s line=%d\n", regen.err.c_str(), regen.line);
    TASK_CHECK(Contains(regen.out, "interpolateAtSample(frag_TEXCOORD0,"));
    TASK_CHECK(Contains(regen.out, "interpolateAtCentroid(frag_TEXCOORD1)"));
    TASK_CHECK(Contains(regen.out, "interpolateAtOffset(frag_TEXCOORD0,"));
    TASK_CHECK(Contains(regen.out, "centroid in vec2 frag_TEXCOORD0;"));
    TASK_CHECK(Contains(regen.out, "noperspective in vec2 frag_TEXCOORD1;"));
    return 0;
}

static int CaseCompatRecursionRejected()
{
    // A reachable recursive call chain is explicitly rejected with the
    // closing call site's source location rather than emitting a broken clone.
    const char* source =
        "float2 recurse(float2 uv, uint s) {\n"
        "    return recurse(uv, s);\n"
        "}\n"
        "float4 shade(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = recurse(uv, uint(1));\n"
        "    return float4(a, 0.0, 1.0);\n"
        "}\n";
    int cycleLine = LineOf(source, "return recurse");
    GenResult r = GenerateHLSL(source, "shade", true, GLSLGenerator::Version_400,
                             GLSLGenerator::Target_FragmentShader);
    TASK_CHECK(!r.ok);
    TASK_CHECK(Contains(r.err, "recursive"));
    TASK_CHECK(r.line == cycleLine);
    return 0;
}

static int CaseCompatReuseSwitchAndFailure()
{
    const char* treeSource =
        "float2 goodHelper(float2 uv, uint s) {\n"
        "    return EvaluateAttributeAtSample(uv, s);\n"
        "}\n"
        "float4 goodEntry(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = goodHelper(uv, uint(1));\n"
        "    return float4(a, 0.0, 1.0);\n"
        "}\n"
        "float4 badEntry(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    float2 a = uv;\n"
        "    a.x = 0.0;\n"
        "    return float4(EvaluateAttributeAtSample(a, uint(1)), 0.0, 1.0);\n"
        "}\n"
        "float4 plainEntry(float2 uv : TEXCOORD0) : SV_Target {\n"
        "    return float4(uv.x * 2.0, uv.y + 0.25, 0.5, 1.0);\n"
        "}\n";

    Allocator allocator;
    HLSLTree tree(&allocator);
    HLSLParser parser(&allocator, "check.hlsl", treeSource, std::strlen(treeSource));
    TASK_CHECK(parser.Parse(&tree));

    GLSLGenerator generator;
    GLSLGenerator::Options active;
    active.reinterpolateAttributes = true;
    GLSLGenerator::Options plain; // default: feature off

    // First successful active generation of the good entry.
    TASK_CHECK(generator.Generate(&tree, GLSLGenerator::Target_FragmentShader,
                                GLSLGenerator::Version_400, "goodEntry", active));
    TASK_CHECK(Contains(generator.GetResult(), "interpolateAtSample(frag_TEXCOORD0,"));

    // Switch to the bad entry: clean failure with the intrinsic location.
    int badLine = LineOf(treeSource, "EvaluateAttributeAtSample(a");
    TASK_CHECK(!generator.Generate(&tree, GLSLGenerator::Target_FragmentShader,
                                 GLSLGenerator::Version_400, "badEntry", active));
    TASK_CHECK(generator.GetLastErrorLine() == badLine);

    // After a failure the same generator still produces the ordinary entry
    // with the default (legacy-compatible) options.
    TASK_CHECK(generator.Generate(&tree, GLSLGenerator::Target_FragmentShader,
                                GLSLGenerator::Version_140, "plainEntry", plain));
    std::string plainOut = generator.GetResult();
    TASK_CHECK(Contains(plainOut, "#version 140\n"));
    TASK_CHECK(Contains(plainOut, "vec4 plainEntry(vec2 uv)"));
    TASK_CHECK(!Contains(plainOut, "interpolateAt"));

    // And the active good entry works again on the same tree/generator.
    TASK_CHECK(generator.Generate(&tree, GLSLGenerator::Target_FragmentShader,
                                GLSLGenerator::Version_400, "goodEntry", active));
    std::string goodOut = generator.GetResult();
    TASK_CHECK(Contains(goodOut, "interpolateAtSample(frag_TEXCOORD0,"));
    TASK_CHECK(Contains(goodOut, "ri_goodHelper_"));

    // HLSL write-back of the same untouched tree remains available.
    HLSLGenerator hlsl;
    TASK_CHECK(hlsl.Generate(&tree, HLSLGenerator::Target_PixelShader, "goodEntry", false));
    TASK_CHECK(Contains(hlsl.GetResult(), "EvaluateAttributeAtSample"));
    return 0;
}

//---------------------------------------------------------------------------
// Registration
//---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    { "origins", "qualifier_mapping",        CaseOriginsQualifierMapping },
    { "origins", "struct_fields",            CaseOriginsStructFields },
    { "origins", "shared_helper_two_sources",CaseOriginsSharedHelperTwoSources },
    { "origins", "type_coverage",            CaseOriginsTypeCoverage },
    { "origins", "passthrough_and_copies",   CaseOriginsPassthroughAndCopies },
    { "origins", "partial_overwrite",        CaseOriginsPartialOverwrite },
    { "origins", "control_flow_merge_loops", CaseOriginsControlFlowMergeAndLoops },
    { "origins", "unreachable_function",     CaseOriginsUnreachableFunction },
    { "origins", "nointerpolation_flat",     CaseOriginsNoInterpolationFlat },

    { "calls",   "numeric_execution",        CaseCallsNumericExecution },
    { "calls",   "snapped_offset_execution", CaseCallsSnappedOffsetExecution },
    { "calls",   "side_effect_control",      CaseCallsSideEffectAndControlPreservation },

    { "compat",  "gating_failures",          CaseCompatGatingFailures },
    { "compat",  "default_shader_unchanged", CaseCompatDefaultShaderUnchanged },
    { "compat",  "hlsl_round_trip",          CaseCompatHLSLRoundTrip },
    { "compat",  "reuse_switch_failure",     CaseCompatReuseSwitchAndFailure },
    { "compat",  "recursion_rejected",        CaseCompatRecursionRejected },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

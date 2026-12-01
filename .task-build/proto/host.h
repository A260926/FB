#pragma once
// Limited standard-C++ execution adapter for the generated interpolation GLSL
// subset used by checks/interpolation_target.cpp. It is NOT a GLSL compiler:
// it provides the host vector/matrix types and the interpolateAt* built-ins
// whose arguments are the original global fragment inputs.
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

// Original fragment inputs defined by the generated translation unit.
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

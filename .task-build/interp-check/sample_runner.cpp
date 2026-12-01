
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

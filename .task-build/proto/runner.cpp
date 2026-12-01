#include "host.h"

#define in
#define out
#define uniform
#define main generated_main
#include "numeric.inc"
#undef main
#undef in
#undef out
#undef uniform

#include <cmath>
#include <cstdio>

int main() {
    for (int r = 0; r < 4; ++r) {
        g_runSample = (uint)r;
        frag_TEXCOORD0 = V4(0.2f + 0.01f * r, 0.4f + 0.01f * r, 0.0f, 1.0f);
        frag_TEXCOORD1 = V4(0.6f + 0.01f * r, 0.8f + 0.01f * r, 0.0f, 1.0f);
        generated_main();
        V4 p = rast_FragData[0];
        std::printf("RUN %d %.6f %.6f %.6f %.6f\n", r, p.x, p.y, p.z, p.w);
    }
    std::printf("COUNTS sample0=%d sample1=%d centroid=%d offset=%d bump=%u branchA=%d branchB=%d\n",
                g_interpSampleCalls[0], g_interpSampleCalls[1], g_interpCentroidCalls,
                g_interpOffsetCalls, g_bumpCount, g_branchA, g_branchB);
    std::printf("ARGS0");
    for (size_t i = 0; i < g_sampleArgs[0].size(); ++i) std::printf(" %d", g_sampleArgs[0][i]);
    std::printf("\nARGS1");
    for (size_t i = 0; i < g_sampleArgs[1].size(); ++i) std::printf(" %d", g_sampleArgs[1][i]);
    std::printf("\n");
    return 0;
}

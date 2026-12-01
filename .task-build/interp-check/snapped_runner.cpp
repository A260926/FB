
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

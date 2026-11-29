#include <cassert>
#include <cstdio>
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"
int main() {
    const double points[] = {0,0,0, 1,0,0, 0,1,0, 0,0,1};
    const uint32_t triangles[] = {0,2,1, 0,1,3, 0,3,2, 1,2,3};
    auto *solver = VHACD::CreateVHACD();
    VHACD::IVHACD::Parameters options;
    options.m_asyncACD = false;
    options.m_resolution = 10000;
    options.m_maxConvexHulls = 1;
    assert(solver->Compute(points, 4, triangles, 4, options));
    auto count = solver->GetNConvexHulls();
    VHACD::IVHACD::ConvexHull hull;
    assert(count == 1 && solver->GetConvexHull(0, hull));
    assert(hull.m_volume > 0.1 && hull.m_volume < 0.3);
    std::printf("vhacd hulls=%u volume_range=0.1..0.3 mesh=tetrahedron\n", count);
    solver->Release();
}

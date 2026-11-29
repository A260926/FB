#include "tesselator.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    const TESSreal a[][2] = {{0,0}, {4,0}, {4,4}, {0,4}};
    const TESSreal b[][2] = {{2,-1}, {5,-1}, {5,3}, {2,3}};
    TESStesselator *t = tessNewTess(NULL);
    tessAddContour(t, 2, a, sizeof(a[0]), 4);
    tessAddContour(t, 2, b, sizeof(b[0]), 4);
    const TESSreal normal[3] = {0,0,1};
    assert(tessTesselate(t, TESS_WINDING_ODD, TESS_BOUNDARY_CONTOURS, 3, 2, normal));
    const TESSindex *mapping = tessGetVertexIndices(t);
    int generated = 0, source = 0;
    for (int i = 0; i < tessGetVertexCount(t); ++i)
        if (mapping[i] == TESS_UNDEF) ++generated; else ++source;
    assert(tessGetElementCount(t) == 2 && generated > 0 && source > 0);
    printf("BASELINE contours=%d generated=%d source-index-present=%d\n",
           tessGetElementCount(t), generated, source > 0);
    tessDeleteTess(t);
}

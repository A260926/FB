#include <math.h>
#include <stdio.h>
#include <string.h>
#include "libvidstab.h"
#include "lensmap.h"
int main(void) {
    VSFrameInfo src, dst;
    VSLensPlaneMap luma, chroma;
    VSTransform t;
    memset(&t, 0, sizeof(t));
    vsFrameInfoInit(&src, 320, 240, PF_YUV420P);
    vsFrameInfoInit(&dst, 160, 120, PF_YUV420P);
    if (vsLensPlaneMapInit(&luma, &src, &dst, 0, 0.0, VSLensCorrectOff) != VS_OK) return 1;
    if (vsLensPlaneMapInit(&chroma, &src, &dst, 1, 0.0, VSLensCorrectOff) != VS_OK) return 2;
    double lx, ly, cx, cy;
    if (vsLensMapBackward(&luma, &t, 82, 64, &lx, &ly) != VS_OK ||
        vsLensMapBackward(&chroma, &t, 41, 32, &cx, &cy) != VS_OK) return 3;
    if (fabs(lx - 162) > 1e-6 || fabs(ly - 124) > 1e-6 ||
        fabs(2 * cx - lx) > 1e-6 || fabs(2 * cy - ly) > 1e-6) return 4;
    vsLensPlaneMapFree(&luma);
    vsLensPlaneMapFree(&chroma);
    puts("vidstab baseline YUV420 backward-map=matched");
}

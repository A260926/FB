#include <stdio.h>

#define S3L_RESOLUTION_X 320
#define S3L_RESOLUTION_Y 96
#define S3L_PERSPECTIVE_CORRECTION 1
#define S3L_NEAR_CROSS_STRATEGY 0
#define S3L_PIXEL_FUNCTION previewPixel
#include "small3dlib.h"

static unsigned calls, bad_depth;
static long near_depth, near_bary[3];

static inline void previewPixel(S3L_PixelInfo *p)
{
    ++calls;
    if (p->depth < 128 || p->depth > 900)
        ++bad_depth;
    if (p->x == 10 && p->y == 0) {
        near_depth = p->depth;
        for (unsigned i = 0; i < 3; ++i)
            near_bary[i] = p->barycentric[i];
    }
}

int main(void)
{
    S3L_Vec4 left = {-7700, 0, 128, 0};
    S3L_Vec4 right = {490, 0, 840, 0};
    S3L_Vec4 bottom = {110, 70, 900, 0};
    S3L_drawTriangle(left, right, bottom, 0, 1);
    printf("pixels=%u depth_outside_vertices=%u sample10=%ld weights=%ld,%ld,%ld\n",
           calls, bad_depth, near_depth, near_bary[0], near_bary[1], near_bary[2]);
    return 0;
}

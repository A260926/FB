/*
examples/implicit.c - resolution independent implicit mesh PPM example.

Builds a path containing a holed frame, an S shaped cubic and a single
self intersecting loop, converts it to the signed implicit triangle mesh
with tpPathBuildImplicitMesh and rasterizes pixel centers with the CPU
consumer tpImplicitMeshWinding (non-zero fill rule). No GL context, window
or gl3w call is used; only C99 and the public Tarp API are required.

Usage: implicit <output.ppm>
*/

#include <Tarp/Tarp.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EX_W 720
#define EX_H 480

static void die(const char * what)
{
    fprintf(stderr, "implicit example: %s failed: %s\n", what, tpErrorMessage());
    exit(EXIT_FAILURE);
}

/* Add a closed contour made of one cubic arc A->B with controls C0,C1 and
   let Tarp close it with the straight anchor chord. */
static tpPath make_arc_path(double ax, double ay,
                            double c0x, double c0y,
                            double c1x, double c1y,
                            double bx, double by)
{
    tpPath p = tpPathCreate();
    if (!tpPathIsValidHandle(p))
        die("tpPathCreate");
    if (tpPathMoveTo(p, (tpFloat)ax, (tpFloat)ay) != tpFalse)
        die("tpPathMoveTo");
    if (tpPathCubicCurveTo(p,
                           (tpFloat)c0x, (tpFloat)c0y,
                           (tpFloat)c1x, (tpFloat)c1y,
                           (tpFloat)bx, (tpFloat)by) != tpFalse)
        die("tpPathCubicCurveTo");
    if (tpPathClose(p) != tpFalse)
        die("tpPathClose");
    return p;
}

/* Outer rectangle plus an oppositely wound rectangular hole. The two
   contours live in one path so the mesh accumulates their signed winding. */
static tpPath make_frame_path(void)
{
    tpPath p = tpPathCreate();
    tpSegment hole[4];
    /* Hole corners in the orientation opposite to tpPathAddRect's contour
       (negative signed area in the (x,y) coordinate plane):
       (70,90) -> (70,250) -> (230,250) -> (230,90). */
    const double hx[4] = {70.0, 70.0, 230.0, 230.0};
    const double hy[4] = {90.0, 250.0, 250.0, 90.0};
    int i;

    if (!tpPathIsValidHandle(p))
        die("tpPathCreate");
    if (tpPathAddRect(p, 16.0f, 16.0f, (tpFloat)(EX_W - 32), (tpFloat)(EX_H - 32))
        != tpFalse)
        die("tpPathAddRect");

    for (i = 0; i < 4; ++i)
    {
        tpVec2 v = tpVec2Make((tpFloat)hx[i], (tpFloat)hy[i]);
        hole[i].handleIn = v;
        hole[i].position = v;
        hole[i].handleOut = v;
    }
    if (tpPathAddContour(p, hole, 4, tpTrue) != tpFalse)
        die("tpPathAddContour(hole)");
    return p;
}

int main(int argc, char ** argv)
{
    const char * outPath;
    FILE * f;
    unsigned char * pixels;
    int px, py;
    tpPath framePath, sPath, loopPath;
    tpImplicitMesh frameMesh = {0}, sMesh = {0}, loopMesh = {0};
    size_t frameTri = 0, sTri = 0, loopTri = 0;

    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
        return EXIT_FAILURE;
    }
    outPath = argv[1];

    framePath = make_frame_path();

    /* S shaped cubic (verified inflection split) placed in the middle band. */
    sPath = make_arc_path(360.0, 60.0,
                          475.0, 180.0,
                          245.0, 180.0,
                          360.0, 300.0);

    /* Single segment self intersecting loop placed at the lower right. */
    loopPath = make_arc_path(506.0, 419.0,
                              640.0, 236.0,
                              465.0, 338.0,
                              648.0, 306.0);

    if (tpPathBuildImplicitMesh(framePath, &frameMesh) != tpFalse)
        die("tpPathBuildImplicitMesh(frame)");
    if (tpPathBuildImplicitMesh(sPath, &sMesh) != tpFalse)
        die("tpPathBuildImplicitMesh(S)");
    if (tpPathBuildImplicitMesh(loopPath, &loopMesh) != tpFalse)
        die("tpPathBuildImplicitMesh(loop)");
    frameTri = frameMesh.count;
    sTri = sMesh.count;
    loopTri = loopMesh.count;

    /* The meshes own independent storage; the source paths can go away. */
    tpPathDestroy(framePath);
    tpPathDestroy(sPath);
    tpPathDestroy(loopPath);

    pixels = (unsigned char *)malloc((size_t)EX_W * EX_H * 3);
    if (!pixels)
    {
        fprintf(stderr, "implicit example: out of memory\n");
        return EXIT_FAILURE;
    }

    for (py = 0; py < EX_H; ++py)
    {
        for (px = 0; px < EX_W; ++px)
        {
            double qx = (double)px + 0.5; /* pixel center */
            double qy = (double)py + 0.5;
            int wf = tpImplicitMeshWinding(&frameMesh, qx, qy);
            int ws = tpImplicitMeshWinding(&sMesh, qx, qy);
            int wl = tpImplicitMeshWinding(&loopMesh, qx, qy);
            unsigned char * dst = &pixels[((size_t)py * EX_W + px) * 3];

            /* background: warm paper */
            unsigned char r = 246, g = 248, b = 252;

            /* holed frame: nonzero winding; the reversed hole cancels the
               outer contour's winding inside the hole. */
            if (wf != 0)
            {
                r = 62; g = 108; b = 176;
            }
            /* S curve shape */
            if (ws != 0)
            {
                r = 38; g = 158; b = 92;
            }
            /* loop shape */
            if (wl != 0)
            {
                r = 205; g = 72; b = 62;
            }
            dst[0] = r;
            dst[1] = g;
            dst[2] = b;
        }
    }

    f = fopen(outPath, "wb");
    if (!f)
    {
        fprintf(stderr, "implicit example: cannot open %s for writing\n", outPath);
        free(pixels);
        return EXIT_FAILURE;
    }
    if (fprintf(f, "P6\n%d %d\n255\n", EX_W, EX_H) < 0 ||
        fwrite(pixels, 1, (size_t)EX_W * EX_H * 3, f) !=
            (size_t)EX_W * EX_H * 3 ||
        fclose(f) != 0)
    {
        fprintf(stderr, "implicit example: failed writing %s\n", outPath);
        free(pixels);
        return EXIT_FAILURE;
    }

    free(pixels);
    tpImplicitMeshClear(&frameMesh);
    tpImplicitMeshClear(&sMesh);
    tpImplicitMeshClear(&loopMesh);

    printf("IMPLICIT_EXAMPLE wrote %s %dx%d frameTris=%zu sTris=%zu loopTris=%zu\n",
           outPath, EX_W, EX_H, frameTri, sTri, loopTri);
    return EXIT_SUCCESS;
}

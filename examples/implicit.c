/*
Implicit curve triangle mesh example (CPU only, no GL context, no
window): builds a path with a holed contour, an S-shaped contour and a
single segment loop, converts it into a resolution independent implicit
triangle mesh and rasterizes it into a P6 PPM by querying the signed
winding number at pixel centers (nonzero fill rule).

Usage: implicit <output.ppm>
*/
#include <Tarp/Tarp.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define WIDTH 480
#define HEIGHT 360

/* add a circle contour made of 4 kappa arcs; ccw != 0 for
counterclockwise (y up), 0 for clockwise (a hole for the nonzero rule) */
static void add_circle_seg(tpPath p, double cx, double cy, double r, int ccw)
{
    double k = 0.55228474983 * r;
    tpSegment segs[4];
    int i;
    for (i = 0; i < 4; ++i)
    {
        double a0 = (ccw ? i : 4 - i) * 1.5707963267948966;
        double x0 = cx + r * cos(a0), y0 = cy + r * sin(a0);
        double tx = -sin(a0), ty = cos(a0);
        if (!ccw)
        {
            tx = -tx;
            ty = -ty;
        }
        segs[i].position = tpVec2Make((tpFloat)x0, (tpFloat)y0);
        segs[i].handleOut = tpVec2Make((tpFloat)(x0 + k * tx), (tpFloat)(y0 + k * ty));
        segs[i].handleIn = tpVec2Make((tpFloat)(x0 - k * tx), (tpFloat)(y0 - k * ty));
    }
    tpPathAddContour(p, segs, 4, tpTrue);
}

int main(int argc, char **argv)
{
    static unsigned char img[HEIGHT][WIDTH][3];
    tpPath path;
    tpImplicitMesh mesh = {0};
    int x, y, filled = 0;
    FILE *f;

    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
        return 1;
    }

    path = tpPathCreate();

    /* holed contour: outer circle CCW, inner circle CW (nonzero hole) */
    add_circle_seg(path, 120, 235, 80, 1);
    add_circle_seg(path, 120, 235, 35, 0);

    /* S-shaped flag contour (two serpentine edges + straight sides) */
    tpPathMoveTo(path, 230, 140);
    tpPathCubicCurveTo(path, 275, 175, 325, 105, 390, 140); /* top S edge */
    tpPathLineTo(path, 390, 55);
    tpPathCubicCurveTo(path, 345, 20, 295, 90, 230, 55);    /* bottom S edge */
    tpPathClose(path);

    /* single segment loop: one cubic with an interior double point.
    The loop sits at (380, 270); its tails leave the canvas through the
    right and bottom edges, and the closing chord hugs the tails so the
    enclosed tail strips stay thin. */
    {
        /* loop cubic: x = 4t^3-5t^2+1.84t+0.79, y = -6t^3+7t^2-2.26t+1.41
        (double point (1.0, 1.2) at t = 0.3 and t = 0.7), scaled by 200
        and translated so the double point lands on (380, 270) */
        double a[4][2] = {{0.79, 1.41}, {1.84, -2.26}, {-5, 7}, {4, -6}};
        double q[4][2], sc = 200.0, ox = 180.0, oy = 30.0;
        int i;
        for (i = 0; i < 4; ++i)
        {
            q[i][0] = a[i][0];
            q[i][1] = a[i][1];
        }
        /* power basis -> bezier control points */
        {
            double b[4][2];
            b[0][0] = q[0][0];
            b[0][1] = q[0][1];
            b[1][0] = q[0][0] + q[1][0] / 3.0;
            b[1][1] = q[0][1] + q[1][1] / 3.0;
            b[2][0] = q[0][0] + 2.0 * q[1][0] / 3.0 + q[2][0] / 3.0;
            b[2][1] = q[0][1] + 2.0 * q[1][1] / 3.0 + q[2][1] / 3.0;
            b[3][0] = q[0][0] + q[1][0] + q[2][0] + q[3][0];
            b[3][1] = q[0][1] + q[1][1] + q[2][1] + q[3][1];
            tpPathMoveTo(path, (tpFloat)(b[0][0] * sc + ox), (tpFloat)(b[0][1] * sc + oy));
            tpPathCubicCurveTo(path,
                               (tpFloat)(b[1][0] * sc + ox), (tpFloat)(b[1][1] * sc + oy),
                               (tpFloat)(b[2][0] * sc + ox), (tpFloat)(b[2][1] * sc + oy),
                               (tpFloat)(b[3][0] * sc + ox), (tpFloat)(b[3][1] * sc + oy));
            /* close by returning to the double point (1.0, 1.2) and then
            to the start, hugging the tails */
            tpPathLineTo(path, (tpFloat)(1.0 * sc + ox), (tpFloat)(1.2 * sc + oy));
            tpPathClose(path);
        }
    }

    if (tpPathBuildImplicitMesh(path, &mesh))
    {
        fprintf(stderr, "tpPathBuildImplicitMesh failed: %s\n", tpErrorMessage());
        tpPathDestroy(path);
        return 1;
    }
    printf("implicit mesh: %lu triangles\n", (unsigned long)mesh.count);

    /* rasterize: pixel centers, nonzero fill rule, deeper windings get a
    deeper shade */
    for (y = 0; y < HEIGHT; ++y)
    {
        for (x = 0; x < WIDTH; ++x)
        {
            double px = x + 0.5;
            double py = (HEIGHT - 1 - y) + 0.5; /* y up */
            int w = tpImplicitMeshWinding(&mesh, px, py);
            unsigned char r = 255, g = 255, b = 255;
            if (w != 0)
            {
                ++filled;
                if (w == 1 || w == -1)
                {
                    r = 40;
                    g = 90;
                    b = 170;
                }
                else
                {
                    r = 170;
                    g = 40;
                    b = 60;
                }
            }
            img[y][x][0] = r;
            img[y][x][1] = g;
            img[y][x][2] = b;
        }
    }
    printf("filled pixels: %d / %d\n", filled, WIDTH * HEIGHT);
    if (!filled)
    {
        fprintf(stderr, "error: empty image\n");
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(path);
        return 1;
    }

    f = fopen(argv[1], "wb");
    if (!f)
    {
        fprintf(stderr, "error: cannot open %s\n", argv[1]);
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(path);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    fwrite(img, 1, sizeof(img), f);
    fclose(f);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(path);
    return 0;
}

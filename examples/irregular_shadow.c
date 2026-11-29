/*
 * examples/irregular_shadow.c - Off-screen material preview with
 * irregular (sample-based) shadows.
 *
 * Usage: irregular_shadow <output.ppm>
 *
 * Renders a receiver floor with thin occluder poles (sub-texel detail
 * that a fixed-resolution shadow map would quantize away) and writes a
 * PPM image plus the real batch statistics.
 */

#include "mytinygl.h"
#include "irregular_shadow.h"
#include <stdio.h>
#include <string.h>

#define W 320
#define H 240

typedef struct {
    mtgl_shadow_vertex v[256];
    size_t n;
} geobuf_t;

static void add_vert(geobuf_t *g, float x, float y, float z,
                     float nx, float ny, float nz, float u, float v)
{
    mtgl_shadow_vertex *sv = &g->v[g->n++];
    sv->position[0] = x; sv->position[1] = y; sv->position[2] = z;
    sv->normal[0] = nx; sv->normal[1] = ny; sv->normal[2] = nz;
    sv->uv[0] = u; sv->uv[1] = v;
}

static void add_quad(geobuf_t *g,
                     float ax, float ay, float az,
                     float bx, float by, float bz,
                     float cx, float cy, float cz,
                     float dx, float dy, float dz)
{
    add_vert(g, ax, ay, az, 0, 0, 1, 0, 0);
    add_vert(g, bx, by, bz, 0, 0, 1, 1, 0);
    add_vert(g, cx, cy, cz, 0, 0, 1, 1, 1);
    add_vert(g, ax, ay, az, 0, 0, 1, 0, 0);
    add_vert(g, cx, cy, cz, 0, 0, 1, 1, 1);
    add_vert(g, dx, dy, dz, 0, 0, 1, 0, 1);
}

int main(int argc, char **argv)
{
    GLState *ctx;
    geobuf_t g;
    mtgl_shadow_stats stats;
    float lm[16];
    int i, x, y;
    FILE *f;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
        return 1;
    }

    ctx = gl_create_context(W, H);
    if (!ctx) return 1;
    gl_make_current(ctx);

    glClearColor(0.05f, 0.07f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glShadeModel(GL_PHONG);
    glEnable(GL_LIGHTING);
    glEnable(GL_NORMALIZE);

    /* Camera: orthographic view of the floor */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-4, 4, -3, 3, 1, 20);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    /* Lighting: warm directional key light from up-left */
    {
        GLfloat amb[4] = {0.05f, 0.05f, 0.06f, 1.0f};
        GLfloat dif[4] = {1.0f, 0.95f, 0.85f, 1.0f};
        GLfloat pos[4] = {-0.6f, 0.0f, 0.8f, 0.0f};
        GLfloat zero[4] = {0, 0, 0, 1};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, zero);
        glLightfv(GL_LIGHT0, GL_AMBIENT, amb);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
        glLightfv(GL_LIGHT0, GL_SPECULAR, zero);
        glLightfv(GL_LIGHT0, GL_POSITION, pos);
        glEnable(GL_LIGHT0);
    }
    {
        GLfloat ma[4] = {0.1f, 0.1f, 0.1f, 1.0f};
        GLfloat md[4] = {0.9f, 0.9f, 0.9f, 1.0f};
        GLfloat me[4] = {0.08f, 0.08f, 0.09f, 1.0f};
        GLfloat ms[4] = {0, 0, 0, 1};
        glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, ma);
        glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, md);
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, ms);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, me);
    }

    /* Scene: floor at z = -8, thin poles at z = -6 */
    g.n = 0;
    add_quad(&g, -4, -3, -8, 4, -3, -8, 4, 3, -8, -4, 3, -8);
    {
        static const float poles[] = {-2.5f, -1.2f, 0.3f, 1.8f, 2.9f};
        for (i = 0; i < 5; i++) {
            float px = poles[i];
            add_quad(&g, px - 0.06f, -1.0f, -6,
                     px + 0.06f, -1.0f, -6,
                     px + 0.06f,  1.5f, -6,
                     px - 0.06f,  1.5f, -6);
        }
    }

    /* Light matrix: eye -> light clip, depth increasing away from the
     * light (toward-light direction is (-0.6, 0, 0.8)) */
    {
        double m[16] = {
            0.08, 0.0,  0.06, 0.0,
            0.0,  0.15, 0.0,  0.0,
            0.06, 0.0, -0.08, 0.0,
            0.0,  0.0,  0.0,  1.0
        };
        for (i = 0; i < 16; i++) lm[i] = (GLfloat)m[i];
    }

    if (!mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                      0.001f, &stats)) {
        fprintf(stderr, "irregular shadow call failed\n");
        gl_make_current(NULL);
        gl_destroy_context(ctx);
        return 1;
    }

    printf("camera_samples=%llu shadowed_samples=%llu hierarchy_nodes=%llu "
           "sample_triangle_tests=%llu\n",
           stats.camera_samples, stats.shadowed_samples,
           stats.hierarchy_nodes, stats.sample_triangle_tests);

    f = fopen(argv[1], "wb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        gl_make_current(NULL);
        gl_destroy_context(ctx);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            uint32_t p = ctx->framebuffer.color[y * W + x];
            unsigned char rgb[3];
            rgb[0] = (unsigned char)(p & 0xFF);
            rgb[1] = (unsigned char)((p >> 8) & 0xFF);
            rgb[2] = (unsigned char)((p >> 16) & 0xFF);
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);

    gl_make_current(NULL);
    gl_destroy_context(ctx);
    return 0;
}

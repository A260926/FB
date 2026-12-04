/*
 * MyTinyGL - irregular hard-shadow example.
 * SPDX-License-Identifier: MIT
 *
 * Renders a large receiver plane and several thin occluders with the
 * camera-sample-driven irregular shadow pass, then writes a binary PPM
 * (P6) to the path given on the command line (default irregular_shadow.ppm)
 * and prints the run statistics to stdout.  No window is opened.
 *
 * Build (see task_support/run.sh):
 *   cc -std=c99 -O1 -I. -Iinclude -Isrc examples/irregular_shadow.c \
 *      <production objects> -lm -o irregular_shadow
 */

#include "mytinygl.h"
#include "irregular_shadow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_W 96
#define VIEW_H 96
#define STRIPS 8

static mtgl_shadow_vertex vtx(float x, float y, float z,
                              float u, float v)
{
    mtgl_shadow_vertex r;
    r.position[0] = x; r.position[1] = y; r.position[2] = z;
    r.normal[0] = 0.0f; r.normal[1] = 0.0f; r.normal[2] = 1.0f;
    r.uv[0] = u; r.uv[1] = v;
    return r;
}

/* Two triangles for an axis-aligned quad on plane z = pz. */
static size_t quad(float x0, float y0, float x1, float y1, float pz,
                   mtgl_shadow_vertex *out)
{
    out[0] = vtx(x0, y0, pz, 0, 0);
    out[1] = vtx(x1, y0, pz, 1, 0);
    out[2] = vtx(x1, y1, pz, 1, 1);
    out[3] = vtx(x0, y0, pz, 0, 0);
    out[4] = vtx(x1, y1, pz, 1, 1);
    out[5] = vtx(x0, y1, pz, 0, 1);
    return 2;
}

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "irregular_shadow.ppm";

    GLState *ctx = gl_create_context(VIEW_W, VIEW_H);
    if (!ctx) {
        fprintf(stderr, "failed to create context\n");
        return 1;
    }
    gl_make_current(ctx);

    glClearColor(0.05f, 0.06f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT |
            GL_STENCIL_BUFFER_BIT);

    /* Supported fixed-function configuration for the shadow batch. */
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glShadeModel(GL_PHONG);
    glEnable(GL_LIGHTING);
    glEnable(GL_NORMALIZE);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-2.0, 2.0, -2.0, 2.0, 0.1, 10.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    /* Oblique directional light: L = normalize(0.6, 0, 0.8). */
    glEnable(GL_LIGHT0);
    GLfloat light_pos[4] = { 0.6f, 0.0f, 0.8f, 0.0f };
    glLightfv(GL_LIGHT0, GL_POSITION, light_pos);
    GLfloat light_diff[4] = { 0.7f, 0.7f, 0.7f, 1.0f };
    glLightfv(GL_LIGHT0, GL_DIFFUSE, light_diff);
    GLfloat light_spec[4] = { 0.2f, 0.2f, 0.2f, 1.0f };
    glLightfv(GL_LIGHT0, GL_SPECULAR, light_spec);

    GLfloat mat_diff[4] = { 0.55f, 0.55f, 0.6f, 1.0f };
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, mat_diff);
    GLfloat mat_spec[4] = { 0.3f, 0.3f, 0.3f, 1.0f };
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, mat_spec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 16.0f);

    /* Light matrix: orthonormal frame of L, scaled by 0.4 to fit the clip
     * cube.  Column-major, last row (0,0,0,1); depth grows away from light. */
    const GLfloat light_from_eye[16] = {
        -0.32f, 0.0f,  -0.24f, 0.0f,
         0.0f,  0.4f,   0.0f,  0.0f,
         0.24f, 0.0f,  -0.32f, 0.0f,
         0.0f,  0.0f,   0.0f,  1.0f
    };

    /* One receiver plus STRIPS thin, spatially separated occluders. */
    size_t tri_cap = 2 + (size_t)STRIPS * 2;
    mtgl_shadow_vertex *verts =
        (mtgl_shadow_vertex *)malloc(tri_cap * 3 * sizeof(*verts));
    if (!verts) {
        gl_destroy_context(ctx);
        return 1;
    }
    size_t nt = quad(-1.8f, -1.8f, 1.8f, 1.8f, -2.0f, verts);
    for (int i = 0; i < STRIPS; i++) {
        float cx = -1.5f + i * (3.0f / (STRIPS - 1));
        nt += quad(cx - 0.04f, -1.7f, cx + 0.04f, 1.7f, -1.0f,
                   verts + nt * 3);
    }

    mtgl_shadow_stats stats;
    int ok = mtgl_render_irregular_shadow(ctx, verts, nt, light_from_eye,
                                          GL_LIGHT0, 1e-4f, &stats);
    if (!ok) {
        fprintf(stderr, "irregular shadow call rejected the current state\n");
        free(verts);
        gl_destroy_context(ctx);
        return 1;
    }

    printf("irregular shadow statistics:\n");
    printf("  camera samples        : %llu\n", stats.camera_samples);
    printf("  shadowed samples      : %llu\n", stats.shadowed_samples);
    printf("  quadtree nodes        : %llu\n", stats.hierarchy_nodes);
    printf("  leaf point/tri tests  : %llu\n",
           stats.sample_triangle_tests);
    if (stats.camera_samples > 0) {
        unsigned long long naive =
            stats.camera_samples * (unsigned long long)(nt - 2);
        printf("  naive sample x tri    : %llu\n", naive);
        printf("  hierarchy speed-up    : %.2fx fewer tests\n",
               naive > 0 ? (double)naive /
                            (double)(stats.sample_triangle_tests | 1)
                          : 0.0);
    }

    /* Write the framebuffer as a binary PPM (P6). */
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "cannot open %s for writing\n", path);
        free(verts);
        gl_destroy_context(ctx);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", VIEW_W, VIEW_H);
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        color_t c = color_from_rgba32(ctx->framebuffer.color[i]);
        unsigned char rgb[3] = {
            (unsigned char)(c.r * 255.0f),
            (unsigned char)(c.g * 255.0f),
            (unsigned char)(c.b * 255.0f)
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("wrote %s\n", path);

    free(verts);
    gl_make_current(NULL);
    gl_destroy_context(ctx);
    return 0;
}

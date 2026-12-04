/*
 * MyTinyGL - OpenGL 1.x Software Renderer
 * SPDX-License-Identifier: MIT
 *
 * irregular_shadow.h - Camera-sample-driven irregular hard-shadow pass.
 *
 * The batch entry point runs a three-stage software pipeline without opening
 * any window:
 *   1. Camera pass: the opaque input triangles are transformed, clipped,
 *      coverage-tested and depth-competed exactly like the production
 *      rasterizer.  Only the final winning fragments are kept, with their
 *      perspective-correct eye-space position, normal, UV and originating
 *      triangle identity.
 *   2. Irregular shadow pass: winning receiver points are projected into the
 *      orthographic light clip volume and inserted (at continuous x/y, never
 *      rounded to texels) into a 2D quadtree.  Occluder triangles are clipped
 *      to the light volume and hierarchically rasterized onto the samples.
 *   3. Lighting/output pass: the selected directional light's direct diffuse
 *      and specular terms are multiplied by visibility; everything else in
 *      the fixed-function pipeline (emission, ambient, other lights, texture
 *      environment, fog, color/depth output) is unchanged.
 */

#ifndef MYTINYGL_IRREGULAR_SHADOW_H
#define MYTINYGL_IRREGULAR_SHADOW_H

#include "mytinygl.h"
#include <stddef.h>

/* One object-space triangle vertex.  position has homogeneous w = 1;
 * normal and uv follow the same submission conventions as glNormal3f /
 * glTexCoord2f. */
typedef struct {
    GLfloat position[3];
    GLfloat normal[3];
    GLfloat uv[2];
} mtgl_shadow_vertex;

/* Per-call statistics.  All counters describe this call only. */
typedef struct {
    unsigned long long camera_samples;        /* final camera-winning fragments */
    unsigned long long shadowed_samples;      /* winning samples found occluded */
    unsigned long long hierarchy_nodes;       /* quadtree nodes actually built */
    unsigned long long sample_triangle_tests; /* real leaf point/triangle tests */
} mtgl_shadow_stats;

/*
 * Render a batch of triangle_count opaque triangles (3 * triangle_count
 * vertices) with an irregular hard-shadow channel for selected_light.
 *
 * Returns 1 on success, 0 when the active context state is outside the
 * supported configuration (see README / task_support/shadow-api.md).  On
 * failure no framebuffer pixel or GL state is modified.  On success only the
 * color and depth of the camera-winning fragments of this batch change.
 *
 * light_clip_from_eye is a column-major, non-singular affine matrix mapping
 * eye space to an orthographic light clip volume with x/y/z in [-1, 1];
 * its last row is (0, 0, 0, 1).  The caller guarantees that increasing light
 * depth points away from selected_light, which must be an enabled
 * directional (w = 0) light.  bias is a non-negative constant on the
 * normalized (z_clip + 1) / 2 depth scale: a fragment is shadowed only when
 * z_occluder + bias < z_receiver, so equal depths never self-shadow.
 *
 * triangle_count == 0 is a successful no-op that zeroes *stats.
 */
int mtgl_render_irregular_shadow(GLState *ctx,
                                 const mtgl_shadow_vertex *vertices,
                                 size_t triangle_count,
                                 const GLfloat light_clip_from_eye[16],
                                 GLenum selected_light,
                                 GLfloat bias,
                                 mtgl_shadow_stats *stats);

#endif /* MYTINYGL_IRREGULAR_SHADOW_H */

/*
 * MyTinyGL - Irregular shadow channel
 *
 * irregular_shadow.h - Camera-visibility-driven irregular (sample-based)
 * shadow rendering for the off-screen material preview use case.
 *
 * Instead of a fixed-resolution shadow map, the final visible surface
 * samples of this batch are captured through the normal camera pipeline,
 * projected into the light's clip volume, and the occluder triangles are
 * rasterized hierarchically against those irregular sample positions.
 * Material lighting is then evaluated with the selected light's direct
 * diffuse/specular terms scaled by the per-sample visibility.
 *
 * Supported context state (anything else makes the call fail and leave
 * the framebuffer and all GL state untouched):
 *   - shade model GL_PHONG, polygon mode GL_FILL (front and back)
 *   - GL_DEPTH_TEST enabled, depth func GL_LESS, depth mask GL_TRUE
 *   - GL_LIGHTING enabled
 *   - GL_BLEND, GL_ALPHA_TEST, GL_STENCIL_TEST, GL_CULL_FACE and
 *     GL_SCISSOR_TEST all disabled
 *   - selected_light (GL_LIGHT0..GL_LIGHT7) enabled and directional
 *     (position w == 0)
 *   - not inside glBegin/glEnd and not compiling a display list
 *
 * light_clip_from_eye is a column-major affine matrix (last row
 * 0,0,0,1) mapping eye space to an orthographic light clip volume
 * [-1,1]^3.  The caller guarantees that increasing light depth points
 * away from the selected directional light.  Depths are compared on
 * the normalized (z_clip + 1) / 2 scale; bias is a non-negative
 * constant on that same scale and equal depths never occlude.
 */

#ifndef MYTINYGL_IRREGULAR_SHADOW_H
#define MYTINYGL_IRREGULAR_SHADOW_H

#include "mytinygl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    GLfloat position[3];  /* object-space position (homogeneous w = 1) */
    GLfloat normal[3];    /* object-space normal */
    GLfloat uv[2];        /* texture coordinates */
} mtgl_shadow_vertex;

typedef struct {
    unsigned long long camera_samples;        /* final winning receiver samples */
    unsigned long long shadowed_samples;      /* of those, occluded ones */
    unsigned long long hierarchy_nodes;       /* quadtree nodes built */
    unsigned long long sample_triangle_tests; /* real leaf point-triangle tests */
} mtgl_shadow_stats;

/*
 * Render a batch of opaque object-space triangles with irregular shadows.
 *
 * vertices: 3 * triangle_count vertices (positions, normals, UVs).
 *           May be NULL when triangle_count == 0 (successful no-op).
 * triangle_count: number of triangles in this batch.
 * light_clip_from_eye: column-major eye-space -> light clip matrix.
 * selected_light: GL_LIGHT0 .. GL_LIGHT7 (must be enabled, directional).
 * bias: non-negative depth bias on the normalized (z_clip+1)/2 scale.
 * stats: receives this call's statistics (must be non-NULL).
 *
 * Returns 1 on success, 0 on failure (unsupported state or bad input;
 * framebuffer and GL state are left unchanged).
 */
int mtgl_render_irregular_shadow(GLState *ctx,
                                 const mtgl_shadow_vertex *vertices,
                                 size_t triangle_count,
                                 const GLfloat light_clip_from_eye[16],
                                 GLenum selected_light,
                                 GLfloat bias,
                                 mtgl_shadow_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* MYTINYGL_IRREGULAR_SHADOW_H */

/*
 * MyTinyGL - Irregular shadow channel
 *
 * irregular_shadow.c - Camera-visibility-driven irregular shadow rendering.
 *
 * Pipeline:
 *   1. Camera pass: the batch triangles go through the regular vertex
 *      transform, homogeneous clipping (clip_triangle), coverage and
 *      GL_LESS depth competition (against the pre-existing framebuffer
 *      depth and within the batch, in input order).  For every pixel
 *      where the batch finally wins, a receiver sample records the
 *      eye-space position, eye-space normal, UV and source triangle
 *      identity.  Geometric attributes are interpolated with screen
 *      barycentrics weighted by 1/w and renormalized (never recovered
 *      from quantized colors).
 *   2. Light pass: winning receivers are projected by the caller's
 *      eye->light-clip matrix and inserted (continuous x/y, no texel
 *      snapping) into a 2D quadtree (leaf capacity 8, depth cap 24,
 *      overflow leaves only for coincident coordinates or the cap).
 *      The same batch triangles are transformed into light clip space,
 *      clipped against the six light planes with clip_triangle and
 *      hierarchically rasterized against the tree: conservative screen
 *      rectangles and edge half-spaces reject nodes, only candidate
 *      leaves test receiver points (closed-triangle coverage, planar
 *      barycentric depth, occluded iff z_occluder + bias < z_receiver).
 *   3. Lighting pass: the selected light's direct diffuse and specular
 *      terms are multiplied by the sample visibility; emission, global
 *      ambient and the other lights are kept.  Terms are summed
 *      unclamped and clamped once at the end (same clamp as
 *      compute_lighting), then texture environment, fog and the
 *      color/depth output run as usual.
 */

#include "irregular_shadow.h"
#include "clipping.h"
#include "allocation.h"
#include <math.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Small helpers (mirrors of raster.c internals, kept local)           */
/* ------------------------------------------------------------------ */

static float is_edge_function(float ax, float ay, float bx, float by, float px, float py)
{
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

/* Perspective divide: clip space to NDC, stores 1/w in position.w */
static void is_perspective_divide(vertex_t *v)
{
    if (fabsf(v->position.w) < 1e-6f) {
        v->position.x = 0.0f;
        v->position.y = 0.0f;
        v->position.z = 0.0f;
        v->position.w = 1.0f;
        return;
    }
    float inv_w = 1.0f / v->position.w;
    v->position.x *= inv_w;
    v->position.y *= inv_w;
    v->position.z *= inv_w;
    v->position.w = inv_w;
}

/* ------------------------------------------------------------------ */
/* Receiver sample (one per camera-winning pixel)                      */
/* ------------------------------------------------------------------ */

typedef struct {
    int32_t x, y;          /* pixel coordinates */
    float depth;           /* camera depth in the [depth_near, depth_far] scale */
    vec3_t eye_pos;        /* perspective-correct eye-space position */
    vec3_t eye_normal;     /* perspective-correct eye-space normal */
    vec2_t uv;             /* perspective-correct texture coordinates */
    float fog_z;           /* fog coordinate (-eye_pos.z) */
    float tex_lod;         /* LOD estimate of the source fan triangle */
    int32_t tri_id;        /* source triangle index in this batch */
    int is_back_facing;    /* source fan triangle orientation */
    int shadowed;          /* visibility result of the light pass */
    float lx, ly, lz;      /* light clip coordinates */
    int in_volume;         /* receiver inside the light clip volume */
} is_sample_t;

/* Light-space receiver point (only in-volume samples) */
typedef struct {
    float x, y, z;         /* light clip position */
    int32_t sample;        /* index into the sample array */
} is_receiver_t;

/* ------------------------------------------------------------------ */
/* Quadtree over receiver light x/y                                    */
/* ------------------------------------------------------------------ */

#define IS_QT_LEAF_CAP 8
#define IS_QT_MAX_DEPTH 24

typedef struct {
    float x0, y0, x1, y1;  /* conservative node bounds */
    int child[4];          /* child node indices, -1 when absent */
    int start, count;      /* leaf: range in the permutation array */
    int is_leaf;
} is_qt_node_t;

typedef struct {
    is_qt_node_t *nodes;
    size_t node_count, node_cap;
    int32_t *perm;         /* receiver indices partitioned per subtree */
    int32_t *scratch;      /* partition scratch, same size as perm */
} is_qt_t;

static int is_qt_alloc_node(is_qt_t *qt)
{
    if (qt->node_count >= qt->node_cap) {
        size_t new_cap = qt->node_cap ? qt->node_cap * 2 : 64;
        is_qt_node_t *nn = mtgl_realloc(qt->nodes, new_cap * sizeof(*nn));
        if (!nn) return -1;
        qt->nodes = nn;
        qt->node_cap = new_cap;
    }
    return (int)qt->node_count++;
}

/* Quadrant of a point relative to a center: bit0 = x >= cx, bit1 = y >= cy */
static int is_qt_quadrant(float x, float y, float cx, float cy)
{
    return (x >= cx ? 1 : 0) | (y >= cy ? 2 : 0);
}

/* Recursively build the tree over perm[start .. start+count).
 * Splitting rule: x < cx -> left, x >= cx -> right (same for y), so
 * center-line ownership is deterministic and no sample is ever lost.
 * A leaf overflows the capacity of 8 only when all its coordinates
 * coincide or the depth cap of 24 is reached. */
static int is_qt_build(is_qt_t *qt, const is_receiver_t *recv,
                       float x0, float y0, float x1, float y1,
                       int depth, int start, int count)
{
    int idx = is_qt_alloc_node(qt);
    if (idx < 0) return -1;
    is_qt_node_t *node = &qt->nodes[idx];
    node->x0 = x0; node->y0 = y0;
    node->x1 = x1; node->y1 = y1;
    node->child[0] = node->child[1] = node->child[2] = node->child[3] = -1;
    node->start = start;
    node->count = count;
    node->is_leaf = 1;

    if (count > IS_QT_LEAF_CAP && depth < IS_QT_MAX_DEPTH) {
        /* Check for fully coincident coordinates (allowed to overflow) */
        float fx = recv[qt->perm[start]].x;
        float fy = recv[qt->perm[start]].y;
        int coincident = 1;
        for (int i = 1; i < count; i++) {
            const is_receiver_t *r = &recv[qt->perm[start + i]];
            if (r->x != fx || r->y != fy) { coincident = 0; break; }
        }
        if (!coincident) {
            float cx = (x0 + x1) * 0.5f;
            float cy = (y0 + y1) * 0.5f;
            int qcount[4] = {0, 0, 0, 0};
            int qstart[4];
            for (int i = 0; i < count; i++) {
                const is_receiver_t *r = &recv[qt->perm[start + i]];
                qcount[is_qt_quadrant(r->x, r->y, cx, cy)]++;
            }
            qstart[0] = 0;
            qstart[1] = qstart[0] + qcount[0];
            qstart[2] = qstart[1] + qcount[1];
            qstart[3] = qstart[2] + qcount[2];
            {
                int qfill[4] = {qstart[0], qstart[1], qstart[2], qstart[3]};
                for (int i = 0; i < count; i++) {
                    int32_t s = qt->perm[start + i];
                    const is_receiver_t *r = &recv[s];
                    int q = is_qt_quadrant(r->x, r->y, cx, cy);
                    qt->scratch[qfill[q]++] = s;
                }
                memcpy(qt->perm + start, qt->scratch, (size_t)count * sizeof(int32_t));
            }
            node->is_leaf = 0;
            for (int q = 0; q < 4; q++) {
                if (qcount[q] == 0) continue;
                float cx0 = (q & 1) ? cx : x0;
                float cx1 = (q & 1) ? x1 : cx;
                float cy0 = (q & 2) ? cy : y0;
                float cy1 = (q & 2) ? y1 : cy;
                int cidx = is_qt_build(qt, recv, cx0, cy0, cx1, cy1,
                                       depth + 1, start + qstart[q], qcount[q]);
                if (cidx < 0) return -1;
                qt->nodes[idx].child[q] = cidx;
            }
        }
    }
    return idx;
}

/* ------------------------------------------------------------------ */
/* Hierarchical light-space rasterization                              */
/* ------------------------------------------------------------------ */

typedef struct {
    float x[3], y[3], z[3]; /* light clip fan triangle */
    float area;             /* twice the signed area */
    float inv_area;
    float minx, maxx, miny, maxy;
} is_ltri_t;

/* Rejection margin: keeps node tests conservative under float rounding */
#define IS_REJECT_EPS 1e-5f

/* Conservative test: may the axis-aligned rectangle contain a point
 * covered by the triangle?  Uses the triangle's bounding box and the
 * three directed edge half-spaces evaluated at the rectangle corners
 * (exact extrema for linear functions), never the node center. */
static int is_rect_tri_overlap(float x0, float y0, float x1, float y1, const is_ltri_t *t)
{
    if (t->maxx < x0 - IS_REJECT_EPS || t->minx > x1 + IS_REJECT_EPS ||
        t->maxy < y0 - IS_REJECT_EPS || t->miny > y1 + IS_REJECT_EPS)
        return 0;

    float cx[4] = {x0, x1, x0, x1};
    float cy[4] = {y0, y0, y1, y1};
    for (int e = 0; e < 3; e++) {
        int a = e, b = (e + 1) % 3;
        float vmin = 0.0f, vmax = 0.0f;
        for (int c = 0; c < 4; c++) {
            float v = is_edge_function(t->x[a], t->y[a], t->x[b], t->y[b], cx[c], cy[c]);
            if (c == 0) { vmin = vmax = v; }
            else {
                if (v < vmin) vmin = v;
                if (v > vmax) vmax = v;
            }
        }
        if (t->area > 0.0f) {
            if (vmax < -IS_REJECT_EPS) return 0; /* rect fully outside this edge */
        } else {
            if (vmin > IS_REJECT_EPS) return 0;
        }
    }
    return 1;
}

typedef struct {
    GLState *ctx;
    is_sample_t *samples;
    const is_receiver_t *receivers;
    const is_qt_t *qt;
    float bias;
    unsigned long long tests; /* sample_triangle_tests counter */
} is_occlude_ctx_t;

static void is_occlude_node(is_occlude_ctx_t *oc, int node_idx, const is_ltri_t *t)
{
    const is_qt_t *qt = oc->qt;
    const is_qt_node_t *node = &qt->nodes[node_idx];

    if (!is_rect_tri_overlap(node->x0, node->y0, node->x1, node->y1, t))
        return;

    if (node->is_leaf) {
        for (int i = 0; i < node->count; i++) {
            const is_receiver_t *r = &oc->receivers[qt->perm[node->start + i]];
            is_sample_t *s = &oc->samples[r->sample];
            float e0, e1, e2, b0, b1, b2, z_occ, d_occ, d_recv;

            if (s->shadowed) continue; /* already determined: skip, do not count */
            oc->tests++;

            e0 = is_edge_function(t->x[1], t->y[1], t->x[2], t->y[2], r->x, r->y);
            e1 = is_edge_function(t->x[2], t->y[2], t->x[0], t->y[0], r->x, r->y);
            e2 = is_edge_function(t->x[0], t->y[0], t->x[1], t->y[1], r->x, r->y);

            /* Closed-triangle coverage */
            if (t->area > 0.0f) {
                if (e0 < 0.0f || e1 < 0.0f || e2 < 0.0f) continue;
            } else {
                if (e0 > 0.0f || e1 > 0.0f || e2 > 0.0f) continue;
            }

            b0 = e0 * t->inv_area;
            b1 = e1 * t->inv_area;
            b2 = e2 * t->inv_area;

            /* Planar barycentric light depth, normalized to [0,1] */
            z_occ = b0 * t->z[0] + b1 * t->z[1] + b2 * t->z[2];
            d_occ = (z_occ + 1.0f) * 0.5f;
            d_recv = (r->z + 1.0f) * 0.5f;

            if (d_occ + oc->bias < d_recv)
                s->shadowed = 1;
        }
        return;
    }

    for (int q = 0; q < 4; q++) {
        if (node->child[q] >= 0)
            is_occlude_node(oc, node->child[q], t);
    }
}

/* ------------------------------------------------------------------ */
/* Batch context                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    GLState *ctx;
    const mtgl_shadow_vertex *verts;
    size_t triangle_count;
    mat4_t light_mat;

    /* camera pass */
    float *priv_depth;        /* private depth copy (framebuffer untouched on failure) */
    int32_t *sample_map;      /* pixel -> sample index, -1 when none */
    is_sample_t *samples;
    size_t sample_count, sample_cap;

    /* light pass */
    is_receiver_t *receivers;
    size_t receiver_count;
    is_qt_t qt;

    unsigned long long tests;
} is_batch_t;

static void is_batch_free(is_batch_t *b)
{
    mtgl_free(b->priv_depth);
    mtgl_free(b->sample_map);
    mtgl_free(b->samples);
    mtgl_free(b->receivers);
    mtgl_free(b->qt.nodes);
    mtgl_free(b->qt.perm);
    mtgl_free(b->qt.scratch);
    memset(b, 0, sizeof(*b));
}

/* Build a vertex_t from an input vertex, mirroring emit_vertex() in
 * gl_api.c (modelview/projection transform, normal matrix, texture
 * matrix, current color) without touching any GL state. */
static vertex_t is_emit_vertex(is_batch_t *b, const mtgl_shadow_vertex *in)
{
    GLState *ctx = b->ctx;
    mat4_t mv = mat4_from_array(ctx->modelview_matrix[ctx->modelview_stack_depth]);
    vec4_t obj = vec4(in->position[0], in->position[1], in->position[2], 1.0f);
    vec4_t eye = mat4_mul_vec4(mv, obj);

    mat4_t normal_mat = mat4_normal_matrix(mv);
    vec4_t n4 = mat4_mul_vec4(normal_mat,
                              vec4(in->normal[0], in->normal[1], in->normal[2], 0.0f));
    vec3_t eye_normal = vec3_normalize(vec3(n4.x, n4.y, n4.z));

    vec4_t pos = transform_vertex(ctx, in->position[0], in->position[1],
                                  in->position[2], 1.0f);

    vec2_t texcoord = vec2(in->uv[0], in->uv[1]);
    mat4_t tex_mat = mat4_from_array(ctx->texture_matrix[ctx->texture_stack_depth]);
    vec4_t tex4 = mat4_mul_vec4(tex_mat, vec4(texcoord.x, texcoord.y, 0.0f, 1.0f));
    if (tex4.w != 0.0f && tex4.w != 1.0f) {
        texcoord = vec2(tex4.x / tex4.w, tex4.y / tex4.w);
    } else {
        texcoord = vec2(tex4.x, tex4.y);
    }

    vertex_t v;
    v.position = pos;
    v.color = ctx->current_color;
    v.texcoord = texcoord;
    v.normal = vec3(in->normal[0], in->normal[1], in->normal[2]);
    v.eye_z = -eye.z;
    v.eye_pos = vec3(eye.x, eye.y, eye.z);
    v.eye_normal = eye_normal;
    return v;
}

/* Record (or replace) the winning sample at pixel (x, y) */
static int is_record_sample(is_batch_t *b, int32_t x, int32_t y, float depth,
                            vec3_t eye_pos, vec3_t eye_normal, vec2_t uv,
                            float tex_lod, int32_t tri_id, int is_back_facing)
{
    GLState *ctx = b->ctx;
    size_t pix = (size_t)y * (size_t)ctx->framebuffer.width + (size_t)x;
    int32_t idx = b->sample_map[pix];
    if (idx < 0) {
        if (b->sample_count >= b->sample_cap) {
            size_t new_cap = b->sample_cap ? b->sample_cap * 2 : 256;
            is_sample_t *ns = mtgl_realloc(b->samples, new_cap * sizeof(*ns));
            if (!ns) return -1;
            b->samples = ns;
            b->sample_cap = new_cap;
        }
        idx = (int32_t)b->sample_count++;
        b->sample_map[pix] = idx;
    }
    is_sample_t *s = &b->samples[idx];
    s->x = x;
    s->y = y;
    s->depth = depth;
    s->eye_pos = eye_pos;
    s->eye_normal = eye_normal;
    s->uv = uv;
    s->fog_z = -eye_pos.z;
    s->tex_lod = tex_lod;
    s->tri_id = tri_id;
    s->is_back_facing = is_back_facing;
    s->shadowed = 0;
    s->in_volume = 0;
    return 0;
}

/* Camera-pass rasterization of one clipped fan triangle: same coverage
 * and GL_LESS depth competition as rasterize_triangle_smooth(), but
 * records perspective-correct receiver samples instead of shading. */
static int is_camera_rasterize(is_batch_t *b,
    int32_t x0, int32_t y0, float z0, float w0_inv, vec2_t uv0, vec3_t ep0, vec3_t en0,
    int32_t x1, int32_t y1, float z1, float w1_inv, vec2_t uv1, vec3_t ep1, vec3_t en1,
    int32_t x2, int32_t y2, float z2, float w2_inv, vec2_t uv2, vec3_t ep2, vec3_t en2,
    int32_t tri_id, int is_back_facing, float tex_lod)
{
    GLState *ctx = b->ctx;
    framebuffer_t *fb = &ctx->framebuffer;

    int32_t minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int32_t minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int32_t maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int32_t maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);

    if (minX < ctx->viewport_x) minX = ctx->viewport_x;
    if (minY < ctx->viewport_y) minY = ctx->viewport_y;
    if (maxX >= ctx->viewport_x + ctx->viewport_w) maxX = ctx->viewport_x + ctx->viewport_w - 1;
    if (maxY >= ctx->viewport_y + ctx->viewport_h) maxY = ctx->viewport_y + ctx->viewport_h - 1;

    if (minX > maxX || minY > maxY) return 0;

    float area = is_edge_function((float)x0, (float)y0, (float)x1, (float)y1,
                                  (float)x2, (float)y2);
    if (fabsf(area) < 0.5f) return 0;
    float inv_area = 1.0f / area;

    float u0_w = uv0.x * w0_inv, v0_w = uv0.y * w0_inv;
    float u1_w = uv1.x * w1_inv, v1_w = uv1.y * w1_inv;
    float u2_w = uv2.x * w2_inv, v2_w = uv2.y * w2_inv;

    for (int32_t y = minY; y <= maxY; y++) {
        for (int32_t x = minX; x <= maxX; x++) {
            float e0 = is_edge_function((float)x1, (float)y1, (float)x2, (float)y2, (float)x, (float)y);
            float e1 = is_edge_function((float)x2, (float)y2, (float)x0, (float)y0, (float)x, (float)y);
            float e2 = is_edge_function((float)x0, (float)y0, (float)x1, (float)y1, (float)x, (float)y);

            if (!((area > 0.0f && e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f) ||
                  (area < 0.0f && e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f)))
                continue;

            float b0 = e0 * inv_area;
            float b1 = e1 * inv_area;
            float b2 = e2 * inv_area;

            float z = b0 * z0 + b1 * z1 + b2 * z2;
            float depth = (z + 1.0f) * 0.5f * (ctx->depth_far - ctx->depth_near)
                        + ctx->depth_near;

            /* GL_LESS depth competition against the private depth copy
             * (seeded from the real framebuffer, so prior contents
             * participate in the occlusion). */
            size_t pix = (size_t)y * (size_t)fb->width + (size_t)x;
            if (!(depth < b->priv_depth[pix]))
                continue;
            b->priv_depth[pix] = depth;

            /* Perspective-correct interpolation: screen barycentrics
             * weighted by 1/w and renormalized. */
            float one_over_w = b0 * w0_inv + b1 * w1_inv + b2 * w2_inv;
            float w = 1.0f / one_over_w;

            vec3_t eye_pos = vec3(
                (b0 * ep0.x * w0_inv + b1 * ep1.x * w1_inv + b2 * ep2.x * w2_inv) * w,
                (b0 * ep0.y * w0_inv + b1 * ep1.y * w1_inv + b2 * ep2.y * w2_inv) * w,
                (b0 * ep0.z * w0_inv + b1 * ep1.z * w1_inv + b2 * ep2.z * w2_inv) * w);
            vec3_t eye_normal = vec3(
                (b0 * en0.x * w0_inv + b1 * en1.x * w1_inv + b2 * en2.x * w2_inv) * w,
                (b0 * en0.y * w0_inv + b1 * en1.y * w1_inv + b2 * en2.y * w2_inv) * w,
                (b0 * en0.z * w0_inv + b1 * en1.z * w1_inv + b2 * en2.z * w2_inv) * w);
            vec2_t uv = vec2(
                (b0 * u0_w + b1 * u1_w + b2 * u2_w) * w,
                (b0 * v0_w + b1 * v1_w + b2 * v2_w) * w);

            if (is_record_sample(b, x, y, depth, eye_pos, eye_normal, uv,
                                 tex_lod, tri_id, is_back_facing) != 0)
                return -1;
        }
    }
    return 0;
}

/* LOD estimate, mirroring rasterize_triangle_smooth() */
static float is_tex_lod(GLState *ctx, float area, vec2_t uv0, vec2_t uv1, vec2_t uv2)
{
    texture_t *tex = NULL;
    if ((ctx->flags & FLAG_TEXTURE_2D) && ctx->bound_texture_2d != 0)
        tex = texture_get(&ctx->textures, ctx->bound_texture_2d);
    if (!tex || !tex->pixels) return 0.0f;

    float screen_area = fabsf(area) * 0.5f;
    float du1 = (uv1.x - uv0.x) * (float)tex->width;
    float dv1 = (uv1.y - uv0.y) * (float)tex->height;
    float du2 = (uv2.x - uv0.x) * (float)tex->width;
    float dv2 = (uv2.y - uv0.y) * (float)tex->height;
    float texel_area = fabsf(du1 * dv2 - du2 * dv1) * 0.5f;

    float lod = 0.0f;
    if (screen_area > 0.0f) {
        float tpp = texel_area / screen_area;
        if (tpp > 0.0f) {
            lod = log2f(tpp) * 0.5f;
            if (lod < 0.0f) lod = 0.0f;
        }
    }
    return lod;
}

/* Camera pass: transform, clip, coverage and depth competition */
static int is_camera_pass(is_batch_t *b)
{
    GLState *ctx = b->ctx;

    for (size_t t = 0; t < b->triangle_count; t++) {
        vertex_t tri[3];
        vertex_t clipped[MAX_CLIP_VERTS];
        int clip_count;

        tri[0] = is_emit_vertex(b, &b->verts[t * 3 + 0]);
        tri[1] = is_emit_vertex(b, &b->verts[t * 3 + 1]);
        tri[2] = is_emit_vertex(b, &b->verts[t * 3 + 2]);

        clip_count = clip_triangle(tri, clipped);
        if (clip_count < 3) continue;

        for (int j = 0; j < clip_count; j++)
            is_perspective_divide(&clipped[j]);

        for (int j = 1; j + 1 < clip_count; j++) {
            int32_t x0, y0, x1, y1, x2, y2;
            ndc_to_screen(ctx, clipped[0].position.x, clipped[0].position.y, &x0, &y0);
            ndc_to_screen(ctx, clipped[j].position.x, clipped[j].position.y, &x1, &y1);
            ndc_to_screen(ctx, clipped[j + 1].position.x, clipped[j + 1].position.y, &x2, &y2);

            float signed_area = (float)(x1 - x0) * (float)(y2 - y0)
                              - (float)(x2 - x0) * (float)(y1 - y0);
            int is_back_facing;
            if (ctx->front_face == GL_CCW) {
                is_back_facing = (signed_area >= 0);
            } else {
                is_back_facing = (signed_area < 0);
            }

            float tex_lod = is_tex_lod(ctx, signed_area,
                                       clipped[0].texcoord, clipped[j].texcoord,
                                       clipped[j + 1].texcoord);

            if (is_camera_rasterize(b,
                    x0, y0, clipped[0].position.z, clipped[0].position.w,
                    clipped[0].texcoord, clipped[0].eye_pos, clipped[0].eye_normal,
                    x1, y1, clipped[j].position.z, clipped[j].position.w,
                    clipped[j].texcoord, clipped[j].eye_pos, clipped[j].eye_normal,
                    x2, y2, clipped[j + 1].position.z, clipped[j + 1].position.w,
                    clipped[j + 1].texcoord, clipped[j + 1].eye_pos, clipped[j + 1].eye_normal,
                    (int32_t)t, is_back_facing, tex_lod) != 0)
                return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Light pass                                                          */
/* ------------------------------------------------------------------ */

static int is_light_pass(is_batch_t *b, float bias)
{
    GLState *ctx = b->ctx;
    mat4_t lm = b->light_mat;

    if (b->sample_count == 0) return 0; /* no receivers: nothing to test */

    /* Project winning receivers into the light clip volume */
    b->receivers = mtgl_alloc(b->sample_count * sizeof(is_receiver_t));
    if (!b->receivers) return -1;
    b->receiver_count = 0;

    for (size_t i = 0; i < b->sample_count; i++) {
        is_sample_t *s = &b->samples[i];
        vec4_t lp = mat4_mul_vec4(lm, vec4(s->eye_pos.x, s->eye_pos.y, s->eye_pos.z, 1.0f));
        s->lx = lp.x;
        s->ly = lp.y;
        s->lz = lp.z;
        if (lp.x >= -1.0f && lp.x <= 1.0f &&
            lp.y >= -1.0f && lp.y <= 1.0f &&
            lp.z >= -1.0f && lp.z <= 1.0f) {
            is_receiver_t *r = &b->receivers[b->receiver_count++];
            r->x = lp.x;
            r->y = lp.y;
            r->z = lp.z;
            r->sample = (int32_t)i;
            s->in_volume = 1;
        }
    }

    if (b->receiver_count == 0) return 0; /* nothing to test: all visible */

    /* Build the quadtree over continuous light x/y (no texel snapping) */
    b->qt.perm = mtgl_alloc(b->receiver_count * sizeof(int32_t));
    b->qt.scratch = mtgl_alloc(b->receiver_count * sizeof(int32_t));
    if (!b->qt.perm || !b->qt.scratch) return -1;
    for (size_t i = 0; i < b->receiver_count; i++)
        b->qt.perm[i] = (int32_t)i;

    if (is_qt_build(&b->qt, b->receivers, -1.0f, -1.0f, 1.0f, 1.0f,
                    0, 0, (int)b->receiver_count) < 0)
        return -1;

    /* Rasterize the batch triangles (including any outside the camera)
     * into the irregular receiver positions */
    mat4_t mv = mat4_from_array(ctx->modelview_matrix[ctx->modelview_stack_depth]);
    mat4_t lmv = mat4_mul(lm, mv);

    is_occlude_ctx_t oc;
    oc.ctx = ctx;
    oc.samples = b->samples;
    oc.receivers = b->receivers;
    oc.qt = &b->qt;
    oc.bias = bias;
    oc.tests = 0;

    for (size_t t = 0; t < b->triangle_count; t++) {
        vertex_t ltri[3];
        vertex_t clipped[MAX_CLIP_VERTS];
        int clip_count;

        memset(ltri, 0, sizeof(ltri));
        for (int k = 0; k < 3; k++) {
            const mtgl_shadow_vertex *in = &b->verts[t * 3 + k];
            ltri[k].position = mat4_mul_vec4(lmv,
                vec4(in->position[0], in->position[1], in->position[2], 1.0f));
        }

        /* Six-plane light clip with the repository's clip_triangle */
        clip_count = clip_triangle(ltri, clipped);
        if (clip_count < 3) continue;

        /* Each fan triangle of the clipped polygon is a test triangle */
        for (int j = 1; j + 1 < clip_count; j++) {
            is_ltri_t lt;
            const vertex_t *fv[3] = {&clipped[0], &clipped[j], &clipped[j + 1]};
            for (int k = 0; k < 3; k++) {
                float w = fv[k]->position.w;
                if (fabsf(w) < 1e-6f) w = (w < 0.0f) ? -1e-6f : 1e-6f;
                lt.x[k] = fv[k]->position.x / w;
                lt.y[k] = fv[k]->position.y / w;
                lt.z[k] = fv[k]->position.z / w;
            }
            lt.area = is_edge_function(lt.x[0], lt.y[0], lt.x[1], lt.y[1],
                                       lt.x[2], lt.y[2]);
            if (lt.area == 0.0f) continue; /* zero-area: covers nothing */
            lt.inv_area = 1.0f / lt.area;
            lt.minx = lt.x[0] < lt.x[1] ? (lt.x[0] < lt.x[2] ? lt.x[0] : lt.x[2])
                                        : (lt.x[1] < lt.x[2] ? lt.x[1] : lt.x[2]);
            lt.maxx = lt.x[0] > lt.x[1] ? (lt.x[0] > lt.x[2] ? lt.x[0] : lt.x[2])
                                        : (lt.x[1] > lt.x[2] ? lt.x[1] : lt.x[2]);
            lt.miny = lt.y[0] < lt.y[1] ? (lt.y[0] < lt.y[2] ? lt.y[0] : lt.y[2])
                                        : (lt.y[1] < lt.y[2] ? lt.y[1] : lt.y[2]);
            lt.maxy = lt.y[0] > lt.y[1] ? (lt.y[0] > lt.y[2] ? lt.y[0] : lt.y[2])
                                        : (lt.y[1] > lt.y[2] ? lt.y[1] : lt.y[2]);

            if (b->qt.node_count > 0)
                is_occlude_node(&oc, 0, &lt);
        }
    }

    b->tests = oc.tests;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Lighting pass                                                       */
/* ------------------------------------------------------------------ */

/* compute_lighting() with the selected light's direct diffuse and
 * specular terms scaled by visibility.  Terms are summed unclamped and
 * clamped once at the end, exactly like the original. */
static color_t is_compute_lighting(GLState *ctx, vec3_t eye_pos, vec3_t eye_normal,
                                   material_t *mat, int selected, float visibility)
{
    color_t result = color_add(mat->emission,
                               color_mul(mat->ambient, ctx->light_model_ambient));
    result.a = mat->diffuse.a;

    vec3_t N = eye_normal;
    if (ctx->flags & FLAG_NORMALIZE)
        N = vec3_normalize(N);

    for (int i = 0; i < MAX_LIGHTS; i++) {
        if (!ctx->lights[i].enabled) continue;
        light_t *light = &ctx->lights[i];

        vec3_t L;
        float attenuation = 1.0f;

        if (light->position.w == 0.0f) {
            L = vec3_normalize(vec3(light->position.x, light->position.y,
                                    light->position.z));
        } else {
            vec3_t light_pos = vec3(light->position.x, light->position.y,
                                    light->position.z);
            vec3_t to_light = vec3_sub(light_pos, eye_pos);
            float dist = vec3_length(to_light);
            if (dist < 1e-6f) dist = 1e-6f;
            L = vec3_scale(to_light, 1.0f / dist);

            float atten_denom = light->constant_attenuation +
                                light->linear_attenuation * dist +
                                light->quadratic_attenuation * dist * dist;
            if (atten_denom < 1e-6f) atten_denom = 1e-6f;
            attenuation = 1.0f / atten_denom;

            if (light->spot_cutoff < 180.0f) {
                vec3_t spot_dir = vec3_normalize(light->spot_direction);
                float cos_angle = -vec3_dot(L, spot_dir);
                float cos_cutoff = cosf(light->spot_cutoff * 3.14159265f / 180.0f);
                if (cos_angle < cos_cutoff) {
                    attenuation = 0.0f;
                } else {
                    attenuation *= powf(cos_angle, light->spot_exponent);
                }
            }
        }

        if (attenuation <= 0.0f) continue;

        /* Ambient contribution (kept for every light, selected included) */
        result = color_add(result,
                           color_scale(color_mul(mat->ambient, light->ambient),
                                       attenuation));

        float vis = (i == selected) ? visibility : 1.0f;

        float NdotL = vec3_dot(N, L);
        if (NdotL > 0.0f) {
            result = color_add(result,
                               color_scale(color_mul(mat->diffuse, light->diffuse),
                                           attenuation * NdotL * vis));

            if (mat->shininess > 0.0f) {
                vec3_t V = ctx->light_model_local_viewer
                    ? vec3_normalize(vec3_scale(eye_pos, -1.0f))
                    : vec3(0.0f, 0.0f, 1.0f);
                vec3_t H = vec3_normalize(vec3_add(L, V));
                float NdotH = vec3_dot(N, H);
                if (NdotH > 0.0f) {
                    float spec = powf(NdotH, mat->shininess) * attenuation * vis;
                    result = color_add(result,
                                       color_scale(color_mul(mat->specular,
                                                             light->specular),
                                                   spec));
                }
            }
        }
    }

    return color_clamp(result);
}

/* Write a pixel honoring the color mask (mirrors write_pixel_masked) */
static void is_write_pixel_masked(GLState *ctx, int32_t x, int32_t y, color_t c)
{
    framebuffer_t *fb = &ctx->framebuffer;

    if (ctx->color_mask_r && ctx->color_mask_g && ctx->color_mask_b && ctx->color_mask_a) {
        framebuffer_putpixel(fb, x, y, color_to_rgba32(c));
        return;
    }
    if (!ctx->color_mask_r && !ctx->color_mask_g && !ctx->color_mask_b && !ctx->color_mask_a)
        return;

    pixel_t dst_pixel = framebuffer_getpixel(fb, x, y);
    color_t dst = color_from_rgba32(dst_pixel);
    if (ctx->color_mask_r) dst.r = c.r;
    if (ctx->color_mask_g) dst.g = c.g;
    if (ctx->color_mask_b) dst.b = c.b;
    if (ctx->color_mask_a) dst.a = c.a;
    framebuffer_putpixel(fb, x, y, color_to_rgba32(dst));
}

static void is_lighting_pass(is_batch_t *b, int selected)
{
    GLState *ctx = b->ctx;
    framebuffer_t *fb = &ctx->framebuffer;

    texture_t *tex = NULL;
    if ((ctx->flags & FLAG_TEXTURE_2D) && ctx->bound_texture_2d != 0)
        tex = texture_get(&ctx->textures, ctx->bound_texture_2d);

    for (size_t i = 0; i < b->sample_count; i++) {
        is_sample_t *s = &b->samples[i];
        float visibility = s->shadowed ? 0.0f : 1.0f;

        material_t *mat = &ctx->material_front;
        vec3_t eye_normal = s->eye_normal;
        if (s->is_back_facing && ctx->light_model_two_side) {
            eye_normal = vec3_scale(eye_normal, -1.0f);
            mat = &ctx->material_back;
        }

        color_t c = is_compute_lighting(ctx, s->eye_pos, eye_normal, mat,
                                        selected, visibility);

        /* Texture environment (same modes as the regular pipeline) */
        if (tex && tex->pixels) {
            uint32_t texel = texture_sample_lod(tex, s->uv.x, s->uv.y, s->tex_lod);
            color_t tex_color = color_from_rgba32(texel);
            switch (ctx->tex_env_mode) {
                case GL_REPLACE:
                    c = tex_color;
                    break;
                case GL_DECAL:
                    c = color_lerp_rgb(c, tex_color, tex_color.a);
                    break;
                case GL_BLEND:
                    c = color_blend_per_channel(c, tex_color, ctx->tex_env_color);
                    break;
                case GL_ADD:
                    c = color_add_rgb_mul_a(c, tex_color);
                    break;
                case GL_MODULATE:
                default:
                    c = color_mul(c, tex_color);
                    break;
            }
        }

        /* Fog */
        if (ctx->flags & FLAG_FOG) {
            float fog_coord = s->fog_z;
            float f;
            switch (ctx->fog_mode) {
                case GL_LINEAR:
                    f = (ctx->fog_end != ctx->fog_start)
                        ? (ctx->fog_end - fog_coord) / (ctx->fog_end - ctx->fog_start)
                        : 1.0f;
                    break;
                case GL_EXP:
                    f = expf(-ctx->fog_density * fog_coord);
                    break;
                case GL_EXP2: {
                    float d = ctx->fog_density * fog_coord;
                    f = expf(-d * d);
                    break;
                }
                default:
                    f = 1.0f;
                    break;
            }
            if (f < 0.0f) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            c = color_lerp_rgb(ctx->fog_color, c, f);
        }

        c = color_clamp(c);

        /* Commit color and depth for this camera-winning pixel */
        framebuffer_putdepth(fb, s->x, s->y, s->depth);
        is_write_pixel_masked(ctx, s->x, s->y, c);
    }
}

/* ------------------------------------------------------------------ */
/* Validation                                                          */
/* ------------------------------------------------------------------ */

static int is_supported(GLState *ctx, const mtgl_shadow_vertex *vertices,
                        size_t triangle_count, const GLfloat light_clip_from_eye[16],
                        GLenum selected_light, GLfloat bias,
                        mtgl_shadow_stats *stats)
{
    if (!ctx || !stats) return 0;
    if (!light_clip_from_eye) return 0;
    if (triangle_count > 0 && !vertices) return 0;

    /* Not inside glBegin/glEnd or display list compilation */
    if (ctx->flags & FLAG_INSIDE_BEGIN_END) return 0;
    if (ctx->list_index != 0) return 0;

    /* Only GL_PHONG shading and GL_FILL polygon mode */
    if (ctx->shade_model != GL_PHONG) return 0;
    if (ctx->polygon_mode_front != GL_FILL || ctx->polygon_mode_back != GL_FILL)
        return 0;

    /* Lighting must be enabled */
    if (!(ctx->flags & FLAG_LIGHTING)) return 0;

    /* GL_LESS depth test with depth writes */
    if (!(ctx->flags & FLAG_DEPTH_TEST)) return 0;
    if (ctx->depth_func != GL_LESS) return 0;
    if (ctx->depth_mask != GL_TRUE) return 0;

    /* blend, alpha test, stencil, cull, scissor must all be off */
    if (ctx->flags & (FLAG_BLEND | FLAG_ALPHA_TEST | FLAG_STENCIL_TEST |
                      FLAG_CULL_FACE | FLAG_SCISSOR_TEST)) return 0;

    /* Selected light must be an enabled directional light */
    if (selected_light < GL_LIGHT0 || selected_light > GL_LIGHT7) return 0;
    {
        const light_t *light = &ctx->lights[selected_light - GL_LIGHT0];
        if (!light->enabled) return 0;
        if (light->position.w != 0.0f) return 0;
    }

    /* Bias is a non-negative constant on the normalized depth scale */
    if (!isfinite(bias) || bias < 0.0f) return 0;

    /* Light matrix: finite, affine, last row 0,0,0,1 */
    for (int i = 0; i < 16; i++) {
        if (!isfinite(light_clip_from_eye[i])) return 0;
    }
    if (light_clip_from_eye[3] != 0.0f || light_clip_from_eye[7] != 0.0f ||
        light_clip_from_eye[11] != 0.0f || light_clip_from_eye[15] != 1.0f)
        return 0;

    return 1;
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                  */
/* ------------------------------------------------------------------ */

int mtgl_render_irregular_shadow(GLState *ctx,
                                 const mtgl_shadow_vertex *vertices,
                                 size_t triangle_count,
                                 const GLfloat light_clip_from_eye[16],
                                 GLenum selected_light,
                                 GLfloat bias,
                                 mtgl_shadow_stats *stats)
{
    is_batch_t b;
    int selected;

    if (!is_supported(ctx, vertices, triangle_count, light_clip_from_eye,
                      selected_light, bias, stats))
        return 0;

    memset(stats, 0, sizeof(*stats));
    if (triangle_count == 0)
        return 1; /* successful no-op */

    memset(&b, 0, sizeof(b));
    b.ctx = ctx;
    b.verts = vertices;
    b.triangle_count = triangle_count;
    b.light_mat = mat4_from_array(light_clip_from_eye);
    selected = (int)(selected_light - GL_LIGHT0);

    {
        framebuffer_t *fb = &ctx->framebuffer;
        size_t npix = (size_t)fb->width * (size_t)fb->height;

        b.priv_depth = mtgl_alloc(npix * sizeof(float));
        b.sample_map = mtgl_alloc(npix * sizeof(int32_t));
        if (!b.priv_depth || !b.sample_map) {
            is_batch_free(&b);
            return 0;
        }
        /* Seed the private depth copy from the framebuffer so the
         * existing contents participate in the camera competition */
        memcpy(b.priv_depth, fb->depth, npix * sizeof(float));
        memset(b.sample_map, 0xFF, npix * sizeof(int32_t));
    }

    if (is_camera_pass(&b) != 0) {
        is_batch_free(&b);
        return 0;
    }

    if (is_light_pass(&b, bias) != 0) {
        is_batch_free(&b);
        return 0;
    }

    is_lighting_pass(&b, selected);

    /* Statistics: only this call's final winning receiver samples */
    stats->camera_samples = (unsigned long long)b.sample_count;
    stats->shadowed_samples = 0;
    for (size_t i = 0; i < b.sample_count; i++) {
        if (b.samples[i].shadowed)
            stats->shadowed_samples++;
    }
    stats->hierarchy_nodes = (unsigned long long)b.qt.node_count;
    stats->sample_triangle_tests = b.tests;

    is_batch_free(&b);
    return 1;
}

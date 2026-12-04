/*
 * MyTinyGL - OpenGL 1.x Software Renderer
 * SPDX-License-Identifier: MIT
 *
 * irregular_shadow.c - Camera-sample-driven irregular hard-shadow pass.
 *
 * See irregular_shadow.h and task_support/shadow-api.md.  The implementation
 * deliberately reuses the production pipeline's building blocks (vertex
 * transform, clip_triangle homogeneous clipping, edge-function coverage,
 * GL_LESS depth competition, compute_lighting term structure, texture
 * environment and fog) while keeping every scratch allocation local to the
 * call.  No state of the context is modified beyond the color and depth of
 * this batch's final camera-winning fragments.
 */

#include "irregular_shadow.h"
#include "clipping.h"
#include "lighting.h"
#include "textures.h"

#include <math.h>
#include <string.h>

/* ====================================================================== */
/* Small helpers                                                          */
/* ====================================================================== */

static inline float ishad_edge(float ax, float ay, float bx, float by,
                               float px, float py)
{
    /* Same convention as raster.c: twice the signed area. */
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

static inline vec4_t ishad_affine(const GLfloat *m, vec3_t p)
{
    /* Column-major affine transform, last row is guaranteed (0,0,0,1). */
    return vec4(
        m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
        m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
        m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14],
        1.0f);
}

static inline int ishad_finite_vec3(vec3_t v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline int ishad_finite_vec2(vec2_t v)
{
    return isfinite(v.x) && isfinite(v.y);
}

/* Determinant of the upper-left 3x3 of a column-major 4x4 matrix. */
static float ishad_det3(const GLfloat *m)
{
    float a = m[0], b = m[1], c = m[2];
    float d = m[4], e = m[5], f = m[6];
    float g = m[8], h = m[9], i = m[10];
    return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
}

/* ====================================================================== */
/* Support validation                                                     */
/* ====================================================================== */

static int ishad_supported(GLState *ctx, const mtgl_shadow_vertex *vertices,
                           size_t triangle_count, const GLfloat *light_mat,
                           GLenum selected_light, GLfloat bias, int *light_index)
{
    if (ctx == NULL || light_mat == NULL || light_index == NULL) return 0;

    if (selected_light < GL_LIGHT0 || selected_light > GL_LIGHT7) return 0;
    int li = (int)(selected_light - GL_LIGHT0);

    /* Call may not nest in immediate mode or display list compilation. */
    if (ctx->flags & FLAG_INSIDE_BEGIN_END) return 0;
    if (ctx->list_index != 0) return 0;

    /* Fixed pipeline configuration required by this pass. */
    if (ctx->shade_model != GL_PHONG) return 0;
    if (ctx->polygon_mode_front != GL_FILL || ctx->polygon_mode_back != GL_FILL)
        return 0;
    if (!(ctx->flags & FLAG_DEPTH_TEST)) return 0;
    if (ctx->depth_func != GL_LESS || ctx->depth_mask != GL_TRUE) return 0;
    if (ctx->flags & (FLAG_BLEND | FLAG_ALPHA_TEST | FLAG_STENCIL_TEST |
                      FLAG_CULL_FACE | FLAG_SCISSOR_TEST))
        return 0;

    /* Selected light must be an enabled directional source. */
    if (!ctx->lights[li].enabled) return 0;
    if (ctx->lights[li].position.w != 0.0f) return 0;

    /* Bias lives on the normalized [0, 1] light-depth scale. */
    if (!isfinite(bias) || bias < 0.0f) return 0;

    /* Light matrix: finite affine orthographic transform, non-singular. */
    for (int i = 0; i < 16; i++) {
        if (!isfinite(light_mat[i])) return 0;
    }
    if (light_mat[3] != 0.0f || light_mat[7] != 0.0f ||
        light_mat[11] != 0.0f || light_mat[15] != 1.0f)
        return 0;
    if (ishad_det3(light_mat) == 0.0f) return 0;

    /* Input validation. */
    if (triangle_count > 0) {
        if (vertices == NULL) return 0;
        size_t n = triangle_count * 3u;
        for (size_t i = 0; i < n; i++) {
            vec3_t p = vec3(vertices[i].position[0], vertices[i].position[1],
                            vertices[i].position[2]);
            vec3_t nrm = vec3(vertices[i].normal[0], vertices[i].normal[1],
                              vertices[i].normal[2]);
            vec2_t uv = vec2(vertices[i].uv[0], vertices[i].uv[1]);
            if (!ishad_finite_vec3(p) || !ishad_finite_vec3(nrm) ||
                !ishad_finite_vec2(uv))
                return 0;
            /* Object-space w is contractually 1; a valid normal has length. */
            if (vec3_dot(nrm, nrm) <= 0.0f) return 0;
        }
    }
    *light_index = li;
    return 1;
}

/* ====================================================================== */
/* Camera-stage records                                                   */
/* ====================================================================== */

typedef struct {
    int32_t px, py;                 /* window pixel */
    float depth;                    /* window depth as written by the FB */
    vec3_t eye_pos;                 /* perspective-correct eye position */
    vec3_t eye_normal;              /* perspective-correct eye normal */
    vec2_t uv;                      /* perspective-correct texture coords */
    unsigned int triangle;          /* original input triangle identity */
    int back_facing;                /* fan winding, for two-sided lighting */
    /* Light-space data (filled after tree insertion). */
    float lx, ly, lz;               /* light clip coordinates */
    float ldepth;                   /* (lz + 1) / 2 */
    int in_light_volume;            /* x/y/z within [-1, 1] */
    int shadowed;
    /* Quadtree leaf linkage. */
    int next_in_leaf;               /* -1 terminates the leaf chain */
} ishad_sample;

typedef struct {
    int child[4];                   /* -1 for a leaf */
    int first_sample;               /* head of the leaf sample chain */
    float xmin, ymin, xmax, ymax;
    int depth;
} ishad_node;

#define ISHAD_LEAF_CAPACITY 8
#define ISHAD_MAX_DEPTH    24

/* ====================================================================== */
/* Quadtree over continuous light-space x/y sample positions              */
/* ====================================================================== */

typedef struct {
    ishad_node *nodes;
    size_t count;
    size_t capacity;
} ishad_tree;

static int tree_init(ishad_tree *t, float xmin, float ymin, float xmax,
                     float ymax)
{
    t->nodes = (ishad_node *)mtgl_alloc(sizeof(ishad_node));
    if (!t->nodes) return 0;
    t->count = 1;
    t->capacity = 1;
    ishad_node *root = &t->nodes[0];
    root->child[0] = root->child[1] = root->child[2] = root->child[3] = -1;
    root->first_sample = -1;
    root->xmin = xmin; root->ymin = ymin;
    root->xmax = xmax; root->ymax = ymax;
    root->depth = 0;
    return 1;
}

static void tree_free(ishad_tree *t)
{
    mtgl_free(t->nodes);
    t->nodes = NULL;
    t->count = t->capacity = 0;
}

static int tree_new_node(ishad_tree *t, int parent_id, int quad,
                         float xmin, float ymin, float xmax, float ymax)
{
    if (t->count == t->capacity) {
        size_t nc = t->capacity * 2;
        ishad_node *nn = (ishad_node *)mtgl_realloc(t->nodes,
                                                    nc * sizeof(ishad_node));
        if (!nn) return -1;
        t->nodes = nn;
        t->capacity = nc;
    }
    int id = (int)t->count++;
    ishad_node *nd = &t->nodes[id];
    nd->child[0] = nd->child[1] = nd->child[2] = nd->child[3] = -1;
    nd->first_sample = -1;
    nd->xmin = xmin; nd->ymin = ymin;
    nd->xmax = xmax; nd->ymax = ymax;
    nd->depth = t->nodes[parent_id].depth + 1;
    t->nodes[parent_id].child[quad] = id;
    return id;
}

/* Return 1 only when every sample of a leaf shares identical x and y. */
static int leaf_all_coincident(const ishad_node *leaf,
                               const ishad_sample *samples)
{
    if (leaf->first_sample == -1) return 0;
    const ishad_sample *first = &samples[leaf->first_sample];
    for (int s = leaf->first_sample; s != -1; s = samples[s].next_in_leaf) {
        if (samples[s].lx != first->lx || samples[s].ly != first->ly)
            return 0;
    }
    return 1;
}

static int leaf_size(const ishad_node *leaf, const ishad_sample *samples)
{
    int n = 0;
    for (int s = leaf->first_sample; s != -1; s = samples[s].next_in_leaf)
        n++;
    return n;
}

/* Insert sample index si into the tree.  Split rule: points strictly less
 * than the midline go to the low half; points on the midline go to the high
 * half, which is deterministic and never drops a sample. */
static int tree_insert(ishad_tree *t, ishad_sample *samples, int si,
                       int node_id)
{
    float x = samples[si].lx;
    float y = samples[si].ly;

    ishad_node *nd = &t->nodes[node_id];
    if (nd->child[0] != -1) {
        /* Internal node: descend. */
        float midx = 0.5f * (nd->xmin + nd->xmax);
        float midy = 0.5f * (nd->ymin + nd->ymax);
        int qx = (x < midx) ? 0 : 1;
        int qy = (y < midy) ? 0 : 1;
        int child = nd->child[qy * 2 + qx];
        return tree_insert(t, samples, si, child);
    }

    /* Leaf: chain the sample first. */
    samples[si].next_in_leaf = nd->first_sample;
    nd->first_sample = si;

    if (leaf_size(nd, samples) <= ISHAD_LEAF_CAPACITY) return 1;
    if (nd->depth >= ISHAD_MAX_DEPTH) return 1;              /* capped overflow */
    if (leaf_all_coincident(nd, samples)) return 1;         /* exact overlap */

    /* Split the leaf and re-insert its samples.  Cache the bounds before any
     * allocation, since realloc may move the node array. */
    int old_chain = nd->first_sample;
    float xmin = nd->xmin, ymin = nd->ymin;
    float xmax = nd->xmax, ymax = nd->ymax;
    t->nodes[node_id].first_sample = -1;
    float midx = 0.5f * (xmin + xmax);
    float midy = 0.5f * (ymin + ymax);

    int children[4];
    for (int q = 0; q < 4; q++) {
        int qx = q & 1;
        int qy = (q >> 1) & 1;
        float cx0 = qx ? midx : xmin;
        float cx1 = qx ? xmax : midx;
        float cy0 = qy ? midy : ymin;
        float cy1 = qy ? ymax : midy;
        children[q] = tree_new_node(t, node_id, q, cx0, cy0, cx1, cy1);
        if (children[q] < 0) return 0;
    }

    while (old_chain != -1) {
        int cur = old_chain;
        old_chain = samples[cur].next_in_leaf;
        int qx = (samples[cur].lx < midx) ? 0 : 1;
        int qy = (samples[cur].ly < midy) ? 0 : 1;
        if (!tree_insert(t, samples, cur, children[qy * 2 + qx])) return 0;
    }
    return 1;
}

/* ====================================================================== */
/* Hierarchical light-space rasterization                                 */
/* ====================================================================== */

typedef struct {
    unsigned long long node_count;
    unsigned long long tests;
    unsigned long long shadowed;
    GLfloat bias;
} ishad_shadow_ctx;

/* Conservative rectangle vs. triangle test using the three directed edge
 * half-spaces.  The node rectangle is rejected only when all four of its
 * corners lie strictly on the outside of an edge; boundary values (edge
 * function == 0) are kept because triangle coverage is closed. */
static int node_may_intersect_triangle(const ishad_node *nd,
                                       const float vx[3], const float vy[3],
                                       float area)
{
    const float cx[4] = { nd->xmin, nd->xmax, nd->xmax, nd->xmin };
    const float cy[4] = { nd->ymin, nd->ymin, nd->ymax, nd->ymax };

    for (int e = 0; e < 3; e++) {
        int e1 = (e + 1) % 3;
        int e2 = (e + 2) % 3;
        float lo = 0.0f, hi = 0.0f;
        for (int k = 0; k < 4; k++) {
            float f = ishad_edge(vx[e1], vy[e1], vx[e2], vy[e2],
                                 cx[k], cy[k]);
            if (k == 0) { lo = hi = f; }
            else { if (f < lo) lo = f; if (f > hi) hi = f; }
        }
        if (area > 0.0f) {
            if (hi < 0.0f) return 0;       /* whole rect strictly outside */
        } else {
            if (lo > 0.0f) return 0;
        }
    }
    return 1;
}

static void rasterize_light_triangle(ishad_shadow_ctx *sc,
                                     const ishad_tree *tree,
                                     ishad_sample *samples,
                                     int node_id,
                                     const float vx[3], const float vy[3],
                                     const float vz[3], float area)
{
    const ishad_node *nd = &tree->nodes[node_id];

    /* Conservative screen rectangle rejection against the node bounds. */
    float txmin = vx[0], txmax = vx[0], tymin = vy[0], tymax = vy[0];
    for (int k = 1; k < 3; k++) {
        if (vx[k] < txmin) txmin = vx[k];
        if (vx[k] > txmax) txmax = vx[k];
        if (vy[k] < tymin) tymin = vy[k];
        if (vy[k] > tymax) tymax = vy[k];
    }
    if (nd->xmin > txmax || nd->xmax < txmin ||
        nd->ymin > tymax || nd->ymax < tymin)
        return;

    if (!node_may_intersect_triangle(nd, vx, vy, area)) return;

    if (nd->child[0] != -1) {
        for (int q = 0; q < 4; q++) {
            rasterize_light_triangle(sc, tree, samples, nd->child[q],
                                     vx, vy, vz, area);
        }
        return;
    }

    /* Candidate leaf: test only the samples held here. */
    float inv_area = 1.0f / area;
    for (int si = nd->first_sample; si != -1;
         si = samples[si].next_in_leaf) {
        ishad_sample *s = &samples[si];
        if (s->shadowed) continue;            /* already determined: skip */
        if (!s->in_light_volume) continue;    /* outside clip stays visible */

        sc->tests++;                          /* one real point/triangle test */

        float e0 = ishad_edge(vx[1], vy[1], vx[2], vy[2], s->lx, s->ly);
        float e1 = ishad_edge(vx[2], vy[2], vx[0], vy[0], s->lx, s->ly);
        float e2 = ishad_edge(vx[0], vy[0], vx[1], vy[1], s->lx, s->ly);

        /* Closed triangle coverage, winding independent. */
        int inside = (area > 0.0f)
            ? (e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f)
            : (e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f);
        if (!inside) continue;

        /* Plane-evaluated light depth from 2D barycentrics. */
        float b0 = e0 * inv_area;
        float b1 = e1 * inv_area;
        float b2 = e2 * inv_area;
        float z_clip = b0 * vz[0] + b1 * vz[1] + b2 * vz[2];
        float z_occ = 0.5f * (z_clip + 1.0f);

        /* Strict inequality: equal depth never occludes. */
        if (z_occ + sc->bias < s->ldepth) {
            s->shadowed = 1;
            sc->shadowed++;
        }
    }
}

/* ====================================================================== */
/* Lighting with a per-light visibility mask                              */
/* ====================================================================== */

/* Mirrors compute_lighting() in lighting.h term for term; the only
 * difference is that the direct diffuse and specular contributions of
 * light vis_index are scaled by visibility (0 or 1).  Everything is summed
 * unclamped and color_clamp() runs exactly once at the end. */
static color_t lighting_with_visibility(GLState *ctx, vec3_t eye_pos,
                                         vec3_t eye_normal, material_t *mat,
                                         int vis_index, int visibility)
{
    color_t result = color_add(mat->emission,
                               color_mul(mat->ambient,
                                         ctx->light_model_ambient));
    result.a = mat->diffuse.a;

    vec3_t N = eye_normal;
    if (ctx->flags & FLAG_NORMALIZE) {
        N = vec3_normalize(N);
    }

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
                float cos_cutoff = cosf(
                    light->spot_cutoff * 3.14159265f / 180.0f);
                if (cos_angle < cos_cutoff) {
                    attenuation = 0.0f;
                } else {
                    attenuation *= powf(cos_angle, light->spot_exponent);
                }
            }
        }

        if (attenuation <= 0.0f) continue;

        /* Light ambient is unaffected by the shadow visibility term. */
        result = color_add(result,
                           color_scale(color_mul(mat->ambient,
                                                 light->ambient),
                                       attenuation));

        float NdotL = vec3_dot(N, L);
        if (NdotL > 0.0f) {
            float vis = (i == vis_index) ? (float)visibility : 1.0f;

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
                    float spec = powf(NdotH, mat->shininess) *
                                 attenuation * vis;
                    result = color_add(result,
                        color_scale(color_mul(mat->specular,
                                              light->specular), spec));
                }
            }
        }
    }

    return color_clamp(result);
}

/* Texture environment, identical to the GL_FILL Phong fragment path. */
static color_t apply_texture_env(GLState *ctx, color_t c, vec2_t uv)
{
    if (!(ctx->flags & FLAG_TEXTURE_2D) || ctx->bound_texture_2d == 0)
        return c;
    texture_t *tex = texture_get(&ctx->textures, ctx->bound_texture_2d);
    if (!tex || !tex->pixels) return c;

    uint32_t texel = texture_sample(tex, uv.x, uv.y);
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
    return c;
}

/* Fog factor math, identical to the production fragment path. */
static color_t apply_fog(GLState *ctx, color_t c, float eye_z)
{
    if (!(ctx->flags & FLAG_FOG)) return c;

    float fog_coord = eye_z;   /* stored as the raster's eye_z = -eye.z */
    float f = 1.0f;
    switch (ctx->fog_mode) {
        case GL_LINEAR:
            if (ctx->fog_end != ctx->fog_start)
                f = (ctx->fog_end - fog_coord) /
                    (ctx->fog_end - ctx->fog_start);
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
    return color_lerp_rgb(ctx->fog_color, c, f);
}

static void write_pixel_masked_local(GLState *ctx, int32_t x, int32_t y,
                                     color_t c)
{
    framebuffer_t *fb = &ctx->framebuffer;
    if (ctx->color_mask_r && ctx->color_mask_g &&
        ctx->color_mask_b && ctx->color_mask_a) {
        framebuffer_putpixel(fb, x, y, color_to_rgba32(c));
        return;
    }
    if (!ctx->color_mask_r && !ctx->color_mask_g &&
        !ctx->color_mask_b && !ctx->color_mask_a)
        return;

    color_t dst = color_from_rgba32(framebuffer_getpixel(fb, x, y));
    if (ctx->color_mask_r) dst.r = c.r;
    if (ctx->color_mask_g) dst.g = c.g;
    if (ctx->color_mask_b) dst.b = c.b;
    if (ctx->color_mask_a) dst.a = c.a;
    framebuffer_putpixel(fb, x, y, color_to_rgba32(dst));
}

/* ====================================================================== */
/* Camera pass: build production-equivalent clip-space vertices           */
/* ====================================================================== */

static vertex_t build_camera_vertex(GLState *ctx,
                                    const mtgl_shadow_vertex *in,
                                    vec3_t *eye_pos_out)
{
    mat4_t mv = mat4_from_array(
        ctx->modelview_matrix[ctx->modelview_stack_depth]);
    mat4_t proj = mat4_from_array(
        ctx->projection_matrix[ctx->projection_stack_depth]);

    vec4_t obj = vec4(in->position[0], in->position[1], in->position[2], 1.0f);
    vec4_t eye = mat4_mul_vec4(mv, obj);
    vec3_t eye_pos = vec3(eye.x, eye.y, eye.z);
    *eye_pos_out = eye_pos;

    vec3_t obj_normal = vec3(in->normal[0], in->normal[1], in->normal[2]);
    mat4_t normal_mat = mat4_normal_matrix(mv);
    vec4_t n4 = mat4_mul_vec4(normal_mat,
                              vec4(obj_normal.x, obj_normal.y,
                                   obj_normal.z, 0.0f));
    vec3_t eye_normal = vec3_normalize(vec3(n4.x, n4.y, n4.z));

    /* Texture matrix, including the projective divide done by emit_vertex. */
    vec2_t texcoord = vec2(in->uv[0], in->uv[1]);
    mat4_t tex_mat = mat4_from_array(
        ctx->texture_matrix[ctx->texture_stack_depth]);
    vec4_t tex4 = mat4_mul_vec4(tex_mat,
                                vec4(texcoord.x, texcoord.y, 0.0f, 1.0f));
    if (tex4.w != 0.0f && tex4.w != 1.0f)
        texcoord = vec2(tex4.x / tex4.w, tex4.y / tex4.w);
    else
        texcoord = vec2(tex4.x, tex4.y);

    vertex_t v;
    v.position = mat4_mul_vec4(proj, eye);
    v.color = ctx->current_color;
    v.texcoord = texcoord;
    v.normal = obj_normal;
    v.eye_z = -eye.z;
    v.eye_pos = eye_pos;
    v.eye_normal = eye_normal;
    return v;
}

/* Rasterize one post-clip camera fan triangle into the sample records.
 * Coverage and depth competition follow raster.c exactly; the framebuffer
 * is only read (existing geometry participates), never written here. */
typedef struct {
    GLState *ctx;
    int32_t *pixel_slot;
    ishad_sample *samples;      /* arena, may move when grown */
    size_t sample_count;
    size_t sample_cap;
    unsigned long long camera_samples;
} ishad_camera_pass;

static int camera_raster_fan(ishad_camera_pass *pass, const vertex_t *cv,
                             int i1, int i2, unsigned int tri_id,
                             int back_facing)
{
    GLState *ctx = pass->ctx;
    framebuffer_t *fb = &ctx->framebuffer;
    int32_t *pixel_slot = pass->pixel_slot;
    int32_t x0, y0, x1, y1, x2, y2;
    ndc_to_screen(ctx, cv[0].position.x, cv[0].position.y, &x0, &y0);
    ndc_to_screen(ctx, cv[i1].position.x, cv[i1].position.y, &x1, &y1);
    ndc_to_screen(ctx, cv[i2].position.x, cv[i2].position.y, &x2, &y2);

    int32_t minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int32_t minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int32_t maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int32_t maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);

    if (minX < ctx->viewport_x) minX = ctx->viewport_x;
    if (minY < ctx->viewport_y) minY = ctx->viewport_y;
    if (maxX >= ctx->viewport_x + ctx->viewport_w)
        maxX = ctx->viewport_x + ctx->viewport_w - 1;
    if (maxY >= ctx->viewport_y + ctx->viewport_h)
        maxY = ctx->viewport_y + ctx->viewport_h - 1;
    if (minX > maxX || minY > maxY) return 1;
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX >= fb->width) maxX = fb->width - 1;
    if (maxY >= fb->height) maxY = fb->height - 1;
    if (minX > maxX || minY > maxY) return 1;

    float area = ishad_edge((float)x0, (float)y0, (float)x1, (float)y1,
                            (float)x2, (float)y2);
    if (fabsf(area) < 0.5f) return 1;       /* same degenerate guard */
    float inv_area = 1.0f / area;

    float z0 = cv[0].position.z, z1 = cv[i1].position.z, z2 = cv[i2].position.z;
    float iw0 = cv[0].position.w, iw1 = cv[i1].position.w, iw2 = cv[i2].position.w;

    for (int32_t y = minY; y <= maxY; y++) {
        for (int32_t x = minX; x <= maxX; x++) {
            float e0 = ishad_edge((float)x1, (float)y1, (float)x2, (float)y2,
                                  (float)x, (float)y);
            float e1 = ishad_edge((float)x2, (float)y2, (float)x0, (float)y0,
                                  (float)x, (float)y);
            float e2 = ishad_edge((float)x0, (float)y0, (float)x1, (float)y1,
                                  (float)x, (float)y);

            if (!((area > 0.0f && e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f) ||
                  (area < 0.0f && e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f)))
                continue;

            float b0 = e0 * inv_area;
            float b1 = e1 * inv_area;
            float b2 = e2 * inv_area;

            float z = b0 * z0 + b1 * z1 + b2 * z2;
            float depth = (z + 1.0f) * 0.5f *
                          (float)(ctx->depth_far - ctx->depth_near) +
                          (float)ctx->depth_near;

            int32_t pid = y * fb->width + x;
            int existing = pixel_slot[pid];
            int slot;
            if (existing >= 0) {
                /* Strict GL_LESS against this batch's current winner; an
                 * equal-depth later triangle must not take the pixel. */
                if (!(depth < pass->samples[existing].depth)) continue;
                slot = existing;
            } else {
                /* First batch fragment here: the existing framebuffer
                 * geometry still participates in the competition. */
                if (!(depth < fb->depth[pid])) continue;
                if (pass->sample_count == pass->sample_cap) {
                    size_t nc = pass->sample_cap ? pass->sample_cap * 2 : 64;
                    ishad_sample *ns = (ishad_sample *)mtgl_realloc(
                        pass->samples, nc * sizeof(ishad_sample));
                    if (!ns) return 0;
                    pass->samples = ns;
                    pass->sample_cap = nc;
                }
                slot = (int)pass->sample_count++;
                pixel_slot[pid] = slot;
                pass->camera_samples++;
            }

            /* Perspective-correct attributes: screen barycentrics times
             * 1/w, renormalized by the interpolated 1/w. */
            float inv_w = b0 * iw0 + b1 * iw1 + b2 * iw2;
            float w = 1.0f / inv_w;

            vec3_t eye_pos = vec3_scale(vec3_add(vec3_add(
                vec3_scale(cv[0].eye_pos, b0 * iw0),
                vec3_scale(cv[i1].eye_pos, b1 * iw1)),
                vec3_scale(cv[i2].eye_pos, b2 * iw2)), w);
            vec3_t eye_normal = vec3_scale(vec3_add(vec3_add(
                vec3_scale(cv[0].eye_normal, b0 * iw0),
                vec3_scale(cv[i1].eye_normal, b1 * iw1)),
                vec3_scale(cv[i2].eye_normal, b2 * iw2)), w);
            vec2_t uv = vec2(
                (b0 * cv[0].texcoord.x * iw0 +
                 b1 * cv[i1].texcoord.x * iw1 +
                 b2 * cv[i2].texcoord.x * iw2) * w,
                (b0 * cv[0].texcoord.y * iw0 +
                 b1 * cv[i1].texcoord.y * iw1 +
                 b2 * cv[i2].texcoord.y * iw2) * w);

            ishad_sample *s = &pass->samples[slot];
            s->px = x; s->py = y;
            s->depth = depth;
            s->eye_pos = eye_pos;
            s->eye_normal = eye_normal;
            s->uv = uv;
            s->triangle = tri_id;
            s->back_facing = back_facing;
            s->shadowed = 0;
            s->next_in_leaf = -1;
        }
    }
    return 1;
}

/* ====================================================================== */
/* Entry point                                                            */
/* ====================================================================== */

int mtgl_render_irregular_shadow(GLState *ctx,
                                 const mtgl_shadow_vertex *vertices,
                                 size_t triangle_count,
                                 const GLfloat light_clip_from_eye[16],
                                 GLenum selected_light,
                                 GLfloat bias,
                                 mtgl_shadow_stats *stats)
{
    if (stats == NULL) return 0;
    memset(stats, 0, sizeof(*stats));

    int light_index = -1;
    if (!ishad_supported(ctx, vertices, triangle_count, light_clip_from_eye,
                         selected_light, bias, &light_index))
        return 0;

    if (triangle_count == 0) return 1;      /* successful empty operation */

    int ok = 0;
    size_t vert_count = triangle_count * 3u;
    vertex_t *cam_verts = NULL;
    vec3_t *eye_positions = NULL;
    int32_t *pixel_slot = NULL;
    ishad_camera_pass pass;
    pass.ctx = ctx;
    pass.pixel_slot = NULL;
    pass.samples = NULL;
    pass.sample_count = 0;
    pass.sample_cap = 0;
    pass.camera_samples = 0;
    ishad_tree tree;
    tree.nodes = NULL; tree.count = tree.capacity = 0;

    framebuffer_t *fb = &ctx->framebuffer;
    size_t pixels = (size_t)fb->width * (size_t)fb->height;

    cam_verts = (vertex_t *)mtgl_alloc(vert_count * sizeof(vertex_t));
    eye_positions = (vec3_t *)mtgl_alloc(vert_count * sizeof(vec3_t));
    pixel_slot = (int32_t *)mtgl_alloc(pixels * sizeof(int32_t));
    if (!cam_verts || !eye_positions || !pixel_slot) goto cleanup;
    for (size_t i = 0; i < pixels; i++) pixel_slot[i] = -1;
    pass.pixel_slot = pixel_slot;

    /* ---- Stage 1a: transform every input vertex (copies, no borrows). -- */
    for (size_t i = 0; i < vert_count; i++) {
        cam_verts[i] = build_camera_vertex(ctx, &vertices[i],
                                           &eye_positions[i]);
    }

    /* ---- Stage 1b: homogeneous clip, coverage and GL_LESS competition. - */
    for (size_t t = 0; t < triangle_count; t++) {
        vertex_t tri[3] = {
            cam_verts[3 * t], cam_verts[3 * t + 1], cam_verts[3 * t + 2]
        };
        vertex_t clipped[MAX_CLIP_VERTS];
        int clip_count = clip_triangle(tri, clipped);
        if (clip_count < 3) continue;

        for (int j = 0; j < clip_count; j++) {
            if (fabsf(clipped[j].position.w) >= 1e-6f) {
                float inv_w = 1.0f / clipped[j].position.w;
                clipped[j].position.x *= inv_w;
                clipped[j].position.y *= inv_w;
                clipped[j].position.z *= inv_w;
                clipped[j].position.w = inv_w;
            } else {
                clipped[j].position.x = 0.0f;
                clipped[j].position.y = 0.0f;
                clipped[j].position.z = 0.0f;
                clipped[j].position.w = 1.0f;
            }
        }

        for (int j = 1; j + 1 < clip_count; j++) {
            int32_t x0, y0, x1, y1, x2, y2;
            ndc_to_screen(ctx, clipped[0].position.x, clipped[0].position.y,
                          &x0, &y0);
            ndc_to_screen(ctx, clipped[j].position.x, clipped[j].position.y,
                          &x1, &y1);
            ndc_to_screen(ctx, clipped[j + 1].position.x,
                          clipped[j + 1].position.y, &x2, &y2);
            float signed_area = (float)(x1 - x0) * (float)(y2 - y0) -
                                (float)(x2 - x0) * (float)(y1 - y0);
            int back_facing = (ctx->front_face == GL_CCW)
                ? (signed_area >= 0.0f) : (signed_area < 0.0f);

            if (!camera_raster_fan(&pass, clipped, j, j + 1,
                                   (unsigned int)t, back_facing))
                goto cleanup;
        }
    }

    ishad_sample *samples = pass.samples;
    size_t sample_count = pass.sample_count;
    unsigned long long camera_samples = pass.camera_samples;

    if (sample_count == 0) {
        /* Nothing visible: nothing to shadow and nothing to write. */
        stats->camera_samples = 0;
        ok = 1;
        goto cleanup;
    }

    /* ---- Stage 2a: project winners into continuous light clip space. ---- */
    size_t in_volume = 0;
    float bxmin = 0.0f, bxmax = 0.0f, bymin = 0.0f, bymax = 0.0f;
    for (size_t i = 0; i < sample_count; i++) {
        vec4_t lp = ishad_affine(light_clip_from_eye, samples[i].eye_pos);
        samples[i].lx = lp.x;
        samples[i].ly = lp.y;
        samples[i].lz = lp.z;
        samples[i].ldepth = 0.5f * (lp.z + 1.0f);
        samples[i].in_light_volume =
            (lp.x >= -1.0f && lp.x <= 1.0f &&
             lp.y >= -1.0f && lp.y <= 1.0f &&
             lp.z >= -1.0f && lp.z <= 1.0f);
        if (!samples[i].in_light_volume) continue;   /* stays visible */

        if (in_volume == 0) {
            bxmin = bxmax = lp.x;
            bymin = bymax = lp.y;
        } else {
            if (lp.x < bxmin) bxmin = lp.x;
            if (lp.x > bxmax) bxmax = lp.x;
            if (lp.y < bymin) bymin = lp.y;
            if (lp.y > bymax) bymax = lp.y;
        }
        in_volume++;
    }

    ishad_shadow_ctx sc;
    sc.node_count = 0;
    sc.tests = 0;
    sc.shadowed = 0;
    sc.bias = bias;

    if (in_volume > 0) {
        /* Degenerate root bounds: keep a finite, non-empty rectangle. */
        if (bxmax == bxmin) bxmax = bxmin + 1e-9f;
        if (bymax == bymin) bymax = bymin + 1e-9f;

        if (!tree_init(&tree, bxmin, bymin, bxmax, bymax)) goto cleanup;
        /* Only in-volume samples are indexed; the rest can never be tested
         * and therefore remain lit.  Positions are the continuous light
         * clip x/y, never rounded to a regular texel grid. */
        for (size_t i = 0; i < sample_count; i++) {
            if (samples[i].in_light_volume &&
                !tree_insert(&tree, samples, (int)i, 0))
                goto cleanup;
        }
        sc.node_count = tree.count;

        /* ---- Stage 2b: every input triangle is a potential occluder,
         * including triangles the camera frustum clipped away.  Clip each
         * to the six light planes, then hierarchically rasterize every
         * fan. ---------------------------------------------------------- */
        for (size_t t = 0; t < triangle_count; t++) {
            vertex_t ltri[3];
            for (int k = 0; k < 3; k++) {
                vec4_t lp = ishad_affine(light_clip_from_eye,
                                         eye_positions[3 * t + k]);
                ltri[k].position = lp;
                ltri[k].color = color(0, 0, 0, 1);
                ltri[k].texcoord = vec2(0, 0);
                ltri[k].normal = vec3(0, 0, 1);
                ltri[k].eye_z = 0.0f;
                ltri[k].eye_pos = vec3(lp.x, lp.y, lp.z);
                ltri[k].eye_normal = vec3(0, 0, 1);
            }

            vertex_t lclipped[MAX_CLIP_VERTS];
            int lcount = clip_triangle(ltri, lclipped);
            if (lcount < 3) continue;

            for (int j = 0; j < lcount; j++) {
                if (fabsf(lclipped[j].position.w) >= 1e-6f) {
                    float inv_w = 1.0f / lclipped[j].position.w;
                    lclipped[j].position.x *= inv_w;
                    lclipped[j].position.y *= inv_w;
                    lclipped[j].position.z *= inv_w;
                    lclipped[j].position.w = inv_w;
                }
            }

            for (int j = 1; j + 1 < lcount; j++) {
                float vx[3] = { lclipped[0].position.x,
                                lclipped[j].position.x,
                                lclipped[j + 1].position.x };
                float vy[3] = { lclipped[0].position.y,
                                lclipped[j].position.y,
                                lclipped[j + 1].position.y };
                float vz[3] = { lclipped[0].position.z,
                                lclipped[j].position.z,
                                lclipped[j + 1].position.z };
                float area = ishad_edge(vx[0], vy[0], vx[1], vy[1],
                                        vx[2], vy[2]);
                if (fabsf(area) < 1e-12f) continue;  /* degenerate fan */
                rasterize_light_triangle(&sc, &tree, samples, 0,
                                         vx, vy, vz, area);
            }
        }
    }

    /* ---- Stage 3: lighting, texture, fog and final framebuffer output. - */
    for (size_t i = 0; i < sample_count; i++) {
        ishad_sample *s = &samples[i];

        vec3_t n = s->eye_normal;
        material_t *mat = &ctx->material_front;
        if (s->back_facing && ctx->light_model_two_side) {
            n = vec3_scale(n, -1.0f);
            mat = &ctx->material_back;
        }

        color_t c;
        if (ctx->flags & FLAG_LIGHTING) {
            c = lighting_with_visibility(ctx, s->eye_pos, n, mat,
                                         light_index,
                                         s->shadowed ? 0 : 1);
        } else {
            c = ctx->current_color;
        }

        c = apply_texture_env(ctx, c, s->uv);
        c = apply_fog(ctx, c, -s->eye_pos.z);
        c = color_clamp(c);

        /* Only this batch's winning pixels change; depth is written with
         * the value that won the GL_LESS competition. */
        framebuffer_putdepth(fb, s->px, s->py, s->depth);
        write_pixel_masked_local(ctx, s->px, s->py, c);
    }

    stats->camera_samples = camera_samples;
    stats->shadowed_samples = sc.shadowed;
    stats->hierarchy_nodes = sc.node_count;
    stats->sample_triangle_tests = sc.tests;
    ok = 1;

cleanup:
    tree_free(&tree);
    mtgl_free(pass.samples);
    mtgl_free(pixel_slot);
    mtgl_free(eye_positions);
    mtgl_free(cam_verts);
    return ok;
}

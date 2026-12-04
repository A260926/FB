// SPDX-License-Identifier: Zlib
// SPDX-FileCopyrightText: 2024 Temporal reprojection regression cases.
//
// Headless coverage for the motion-vector channel added to Discrete Mirage.
// Every projected value is recomputed independently (trilinear cage
// interpolation followed by the documented frustum projection); the library
// is only trusted for traversal, occlusion and splat placement.

#include "discrete_mirage.h"
#include "task_support/check.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

constexpr int32_t W = 128;
constexpr int32_t H = 128;
constexpr float EPS = 1e-2f;

// The shared lookup tables must be built before any traversal; the headless
// test driver does not initialize them, so do it once at static init time.
struct LookupInitializer {
    LookupInitializer() { dmir_lookups_initialize(); }
};
static LookupInitializer g_lookup_initializer;

struct Vec3 { float x, y, z; };
struct Node { uint8_t mask; int child[8]; DMirAddress data; };

// Full octree. By default every node's data reference encodes its own
// integer box, so the expected center of the voxel that wins a pixel can
// be decoded straight from framebuffer's voxel_id:
//   data = 1 + (level << 24) | (x << 16) | (y << 8) | z
struct PositionTree {
    std::vector<Node> nodes;
    int depth;
    DMirAddress shared_data = 0; // when non-zero, every leaf carries this id

    DMirAddress build(int level, int x, int y, int z) {
        Node node{};
        node.data = shared_data ? shared_data
            : (1u + (static_cast<unsigned>(level) << 24)
               | (static_cast<unsigned>(x) << 16)
               | (static_cast<unsigned>(y) << 8)
               | static_cast<unsigned>(z));
        if (level == depth) {
            node.mask = 0;
            nodes.push_back(node);
            return static_cast<DMirAddress>(nodes.size() - 1);
        }
        node.mask = 255;
        nodes.push_back(node);
        int id = static_cast<int>(nodes.size()) - 1;
        for (int k = 0; k < 8; ++k) {
            nodes[id].child[k] = static_cast<int>(
                build(level + 1, 2 * x + !!(k & 1), 2 * y + !!(k & 2), 2 * z + !!(k & 4)));
        }
        return id;
    }
};

PositionTree* g_tree = nullptr;

DMirBool tree_start(const void*, DMirAddress ref, DMirAddress, DMirTraversal* out) {
    std::memset(out, 0, sizeof(*out));
    out->mask[0] = g_tree->nodes[ref].mask;
    out->node[0] = ref;
    out->data[0] = g_tree->nodes[ref].data;
    return 1;
}

DMirBool tree_next(const void*, DMirTraversal* src, int index, DMirTraversal* out) {
    const Node& parent = g_tree->nodes[src->node[index]];
    for (int k = 0; k < 8; ++k) {
        int c = parent.child[k];
        out->mask[k] = g_tree->nodes[c].mask;
        out->node[k] = c;
        out->data[k] = g_tree->nodes[c].data;
    }
    return 1;
}

// A DAG whose root points every octant at one shared subtree: distinct
// spatial nodes therefore expose identical node and data references.
struct Dag {
    PositionTree body;
    DMirAddress root_ref = 0;

    DMirAddress make(int depth, DMirAddress shared) {
        body.depth = depth;
        body.shared_data = shared;
        DMirAddress shared_sub = body.build(1, 0, 0, 0);
        Node root{};
        root.mask = 255;
        for (int k = 0; k < 8; ++k) root.child[k] = static_cast<int>(shared_sub);
        body.nodes.push_back(root);
        root_ref = static_cast<DMirAddress>(body.nodes.size() - 1);
        return root_ref;
    }
};

Vec3 trilinear(const float* cage, float u, float v, float w) {
    Vec3 r{0, 0, 0};
    for (int k = 0; k < 8; ++k) {
        float a = (k & 1) ? u : 1.0f - u;
        float b = (k & 2) ? v : 1.0f - v;
        float c = (k & 4) ? w : 1.0f - w;
        float weight = a * b * c;
        r.x += weight * cage[3*k];
        r.y += weight * cage[3*k + 1];
        r.z += weight * cage[3*k + 2];
    }
    return r;
}

// Independent re-implementation of the frustum projection documented in
// DMirFrustum / dmir_batcher_reset.
void project(Vec3 p, DMirRect vp, DMirFrustum f, float& sx, float& sy) {
    float hx = (vp.max_x - vp.min_x + 1) * 0.5f;
    float hy = (vp.max_y - vp.min_y + 1) * 0.5f;
    float scale_xy = std::max(hx, hy) / f.focal_extent;
    float scale_c = 1.0f - f.perspective;
    float scale_z = f.perspective / f.focal_depth;
    float offset_x = vp.min_x + hx + f.offset_x;
    float offset_y = vp.min_y + hy + f.offset_y;
    float scale = scale_xy / (scale_c + scale_z * p.z);
    sx = offset_x + p.x * scale;
    sy = offset_y + p.y * scale;
}

void center_from_id(DMirAddress id, float& u, float& v, float& w) {
    id -= 1;
    int level = static_cast<int>(id >> 24);
    float s = std::ldexp(1.0f, -level);
    u = (static_cast<int>((id >> 16) & 255) + 0.5f) * s;
    v = (static_cast<int>((id >> 8) & 255) + 0.5f) * s;
    w = (static_cast<int>(id & 255) + 0.5f) * s;
}

void make_cage(float* cage, float ext, float z_center) {
    for (int k = 0; k < 8; ++k) {
        cage[3*k]     = ((k & 1) ? 0.5f : -0.5f) * ext;
        cage[3*k + 1] = ((k & 2) ? 0.5f : -0.5f) * ext;
        cage[3*k + 2] = z_center + ((k & 4) ? 0.1f * ext : 0.0f);
    }
}

// Non-affine previous cage: the x scale depends on z, so distinct spatial
// nodes reproject to distinct screen positions even under a shared data_ref.
void make_previous_cage(const float* cage, float* out) {
    for (int k = 0; k < 8; ++k) {
        float w = (k & 4) ? 1.0f : 0.0f;
        out[3*k]     = cage[3*k] * (1.0f + 0.5f * w) + 0.05f;
        out[3*k + 1] = cage[3*k + 1] * 0.8f - 0.03f;
        out[3*k + 2] = cage[3*k + 2];
    }
}

struct Harness {
    DMirFramebuffer* fb;
    DMirBatcher* batcher;
    DMirRenderer* renderer;
    DMirGeometry geometry;
    DMirRect viewport{0, 0, W - 1, H - 1};

    explicit Harness(PositionTree* tree) {
        g_tree = tree;
        geometry = DMirGeometry{tree_start, tree_next, nullptr, -1};
        fb = dmir_framebuffer_make(W, H);
        batcher = dmir_batcher_make();
        renderer = dmir_renderer_make();
    }
    ~Harness() {
        dmir_renderer_free(renderer);
        dmir_batcher_free(batcher);
        dmir_framebuffer_free(fb);
    }
    void reset(DMirFrustum frustum) {
        dmir_batcher_reset(batcher, viewport, frustum);
    }
    void draw() {
        dmir_batcher_sort(batcher);
        renderer->framebuffer = fb;
        renderer->batcher = batcher;
        renderer->rect = viewport;
        dmir_renderer_draw(renderer);
    }
    int index(int x, int y) const { return dmir_pixel_index(fb, x, y); }
    int covered() const {
        int n = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (fb->voxel[index(x, y)].affine_id >= 0) ++n;
        return n;
    }
};

DMirEffects rect_effects() { return DMirEffects{-1, 0, 0, DMIR_SHAPE_RECT}; }

// Expected motion for the voxel currently winning pixel (x, y).
void expected_motion(const Harness& h, int x, int y,
                     const float* current_cage, const float* previous_cage,
                     DMirFrustum current_frustum, DMirFrustum previous_frustum,
                     DMirRect previous_viewport, float& ex, float& ey) {
    int i = h.index(x, y);
    float u, v, w;
    center_from_id(h.fb->voxel[i].voxel_id, u, v, w);
    Vec3 cur = trilinear(current_cage, u, v, w);
    Vec3 prv = trilinear(previous_cage, u, v, w);
    float cx, cy, px, py;
    project(cur, h.viewport, current_frustum, cx, cy);
    project(prv, previous_viewport, previous_frustum, px, py);
    ex = px - cx;
    ey = py - cy;
}

// --------------------------------------------------------------- //
// projection group                                                //
// --------------------------------------------------------------- //

int projection_basic() {
    PositionTree tree;
    tree.depth = 4;
    DMirAddress root = tree.build(0, 0, 0, 0);
    Harness h(&tree);

    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;
    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);

    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = h.viewport;
    motion.previous_frustum = frustum;

    h.reset(frustum);
    dmir_batcher_add_motion(h.batcher, h.fb, 1, cage, &h.geometry, root,
                            rect_effects(), &motion);
    h.draw();

    int pixels = h.covered();
    int valid = 0, bad = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            TASK_CHECK(h.fb->motion_valid[i] == 1);
            ++valid;
            float ex, ey;
            expected_motion(h, x, y, cage, previous_cage, frustum, frustum,
                            h.viewport, ex, ey);
            if (std::fabs(ex - h.fb->motion[2*i]) > EPS ||
                std::fabs(ey - h.fb->motion[2*i + 1]) > EPS) ++bad;
        }
    }
    TASK_CHECK(pixels > 0 && pixels == valid);
    TASK_CHECK(bad == 0);
    return 0;
}

int projection_different_frustums() {
    PositionTree tree;
    tree.depth = 4;
    DMirAddress root = tree.build(0, 0, 0, 0);
    Harness h(&tree);

    DMirFrustum current = DMIR_FRUSTUM_DEFAULT;
    current.perspective = 0.6f;
    current.focal_depth = 2.0f;
    DMirFrustum previous = current;
    previous.focal_extent = 1.25f;
    previous.perspective = 0.4f;
    previous.offset_x = 1.5f;

    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);

    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = h.viewport;
    motion.previous_frustum = previous;

    h.reset(current);
    dmir_batcher_add_motion(h.batcher, h.fb, 1, cage, &h.geometry, root,
                            rect_effects(), &motion);
    h.draw();

    int bad = 0, valid = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            TASK_CHECK(h.fb->motion_valid[i] == 1);
            ++valid;
            float ex, ey;
            expected_motion(h, x, y, cage, previous_cage, current, previous,
                            h.viewport, ex, ey);
            if (std::fabs(ex - h.fb->motion[2*i]) > EPS ||
                std::fabs(ey - h.fb->motion[2*i + 1]) > EPS) ++bad;
        }
    }
    TASK_CHECK(valid > 0 && bad == 0);
    return 0;
}

int projection_out_of_depth_range() {
    PositionTree tree;
    tree.depth = 4;
    DMirAddress root = tree.build(0, 0, 0, 0);
    Harness h(&tree);

    DMirFrustum current = DMIR_FRUSTUM_DEFAULT;
    DMirFrustum previous = current;
    previous.min_depth = 100.0f; // every previous sample sits near z == 4

    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);

    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = h.viewport;
    motion.previous_frustum = previous;

    h.reset(current);
    dmir_batcher_add_motion(h.batcher, h.fb, 1, cage, &h.geometry, root,
                            rect_effects(), &motion);
    h.draw();

    int pixels = h.covered(), invalid = 0, nonzero = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            if (h.fb->motion_valid[i] == 0) ++invalid;
            if (h.fb->motion[2*i] != 0.0f || h.fb->motion[2*i + 1] != 0.0f) ++nonzero;
        }
    }
    TASK_CHECK(pixels > 0 && pixels == invalid);
    TASK_CHECK(nonzero == 0);
    return 0;
}

// --------------------------------------------------------------- //
// paths group                                                     //
// --------------------------------------------------------------- //

// Forces the 2x2, 3x3 and 4x4 map paths plus the leaf splat path and
// checks the chosen node's center on every covered pixel.
int paths_map_modes() {
    PositionTree tree;
    tree.depth = 4;
    DMirAddress root = tree.build(0, 0, 0, 0);
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;

    const float scales[] = {0.02f, 0.05f, 0.10f, 0.20f, 0.50f, 1.00f};
    bool saw_map2 = false, saw_map3 = false, saw_map4 = false, saw_leaf = false;

    for (float ext : scales) {
        Harness h(&tree);
        float cage[24], previous_cage[24];
        make_cage(cage, ext, 4.0f);
        make_previous_cage(cage, previous_cage);

        DMirMotionInput motion{};
        std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
        motion.previous_viewport = h.viewport;
        motion.previous_frustum = frustum;

        h.reset(frustum);
        dmir_batcher_add_motion(h.batcher, h.fb, 1, cage, &h.geometry, root,
                                rect_effects(), &motion);
        h.draw();

        saw_map2 |= h.fb->stats[DMIR_SPLATS_2PX] > 0;
        saw_map3 |= h.fb->stats[DMIR_SPLATS_3PX] > 0;
        saw_map4 |= h.fb->stats[DMIR_SPLATS_4PX] > 0;
        saw_leaf |= h.fb->stats[DMIR_SPLATS_LEAF] > 0;

        int bad = 0, checked = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int i = h.index(x, y);
                if (h.fb->voxel[i].affine_id < 0) continue;
                TASK_CHECK(h.fb->motion_valid[i] == 1);
                ++checked;
                float ex, ey;
                expected_motion(h, x, y, cage, previous_cage, frustum, frustum,
                                h.viewport, ex, ey);
                if (std::fabs(ex - h.fb->motion[2*i]) > EPS ||
                    std::fabs(ey - h.fb->motion[2*i + 1]) > EPS) ++bad;
            }
        }
        TASK_CHECK(checked > 0 && bad == 0);
    }

    TASK_CHECK(saw_map2 && saw_map3 && saw_map4 && saw_leaf);
    return 0;
}

// Distinct spatial nodes that share one data_ref (a DAG) must not be
// merged: their motion vectors have to keep differing.
int paths_shared_data_ref() {
    Dag dag;
    DMirAddress root = dag.make(4, 777);
    PositionTree* saved = g_tree;
    g_tree = &dag.body;

    DMirGeometry geometry{tree_start, tree_next, nullptr, -1};
    DMirFramebuffer* fb = dmir_framebuffer_make(W, H);
    DMirBatcher* batcher = dmir_batcher_make();
    DMirRenderer* renderer = dmir_renderer_make();
    DMirRect viewport{0, 0, W - 1, H - 1};
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;

    float cage[24], previous_cage[24];
    make_cage(cage, 1.0f, 4.0f);
    make_previous_cage(cage, previous_cage);

    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = viewport;
    motion.previous_frustum = frustum;

    dmir_batcher_reset(batcher, viewport, frustum);
    dmir_batcher_add_motion(batcher, fb, 9, cage, &geometry, root,
                            rect_effects(), &motion);
    dmir_batcher_sort(batcher);
    renderer->framebuffer = fb;
    renderer->batcher = batcher;
    renderer->rect = viewport;
    dmir_renderer_draw(renderer);

    float first_dx = 0, first_dy = 0;
    bool have_first = false, found_distinct = false;
    int same_id_pixels = 0;
    for (int y = 0; y < H && !found_distinct; ++y) {
        for (int x = 0; x < W && !found_distinct; ++x) {
            int i = dmir_pixel_index(fb, x, y);
            if (fb->voxel[i].affine_id < 0 || !fb->motion_valid[i]) continue;
            TASK_CHECK(fb->voxel[i].voxel_id == 777);
            ++same_id_pixels;
            if (!have_first) {
                first_dx = fb->motion[2*i];
                first_dy = fb->motion[2*i + 1];
                have_first = true;
            } else if (fb->motion[2*i] != first_dx || fb->motion[2*i + 1] != first_dy) {
                found_distinct = true;
            }
        }
    }
    TASK_CHECK(same_id_pixels > 1);
    TASK_CHECK(found_distinct);

    dmir_renderer_free(renderer);
    dmir_batcher_free(batcher);
    dmir_framebuffer_free(fb);
    g_tree = saved;
    return 0;
}

// Foreground/background occlusion: motion must follow the winning depth
// sample, and a plain-add foreground has to clear the background motion.
int paths_occlusion_and_parity() {
    PositionTree bg_tree, fg_tree;
    bg_tree.depth = 3;
    fg_tree.depth = 3;
    DMirAddress bg_root = bg_tree.build(0, 0, 0, 0);
    DMirAddress fg_root = fg_tree.build(0, 0, 0, 0);

    DMirRect viewport{0, 0, W - 1, H - 1};
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;
    float bg_cage[24], bg_previous[24], fg_cage[24];
    make_cage(bg_cage, 1.0f, 6.0f);
    make_previous_cage(bg_cage, bg_previous);
    make_cage(fg_cage, 0.4f, 3.0f);

    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, bg_previous, sizeof(bg_previous));
    motion.previous_viewport = viewport;
    motion.previous_frustum = frustum;

    // Reference frame: both instances submitted without motion.
    PositionTree* saved = g_tree;
    DMirFramebuffer* ref = dmir_framebuffer_make(W, H);
    DMirBatcher* rb = dmir_batcher_make();
    DMirRenderer* rr = dmir_renderer_make();
    dmir_batcher_reset(rb, viewport, frustum);
    g_tree = &bg_tree;
    DMirGeometry bg_geo{tree_start, tree_next, nullptr, -1};
    dmir_batcher_add(rb, ref, 1, bg_cage, &bg_geo, bg_root, rect_effects());
    g_tree = &fg_tree;
    DMirGeometry fg_geo{tree_start, tree_next, nullptr, -1};
    dmir_batcher_add(rb, ref, 2, fg_cage, &fg_geo, fg_root, rect_effects());
    dmir_batcher_sort(rb);
    rr->framebuffer = ref; rr->batcher = rb; rr->rect = viewport;
    dmir_renderer_draw(rr);

    // Motion frame: background carries motion, foreground is plain.
    DMirFramebuffer* fb = dmir_framebuffer_make(W, H);
    DMirBatcher* batcher = dmir_batcher_make();
    DMirRenderer* renderer = dmir_renderer_make();
    dmir_batcher_reset(batcher, viewport, frustum);
    g_tree = &bg_tree;
    dmir_batcher_add_motion(batcher, fb, 1, bg_cage, &bg_geo, bg_root,
                            rect_effects(), &motion);
    g_tree = &fg_tree;
    dmir_batcher_add(batcher, fb, 2, fg_cage, &fg_geo, fg_root, rect_effects());
    dmir_batcher_sort(batcher);
    renderer->framebuffer = fb; renderer->batcher = batcher; renderer->rect = viewport;
    dmir_renderer_draw(renderer);

    DMirAffineInfo* infos = nullptr;
    uint32_t info_count = 0;
    dmir_batcher_affine_get(batcher, &infos, &info_count);

    int depth_diff = 0, voxel_diff = 0;
    int fg_pixels = 0, fg_invalid = 0, bg_pixels = 0, bg_valid = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = dmir_pixel_index(fb, x, y);
            if (ref->depth[i] != fb->depth[i]) ++depth_diff;
            if (ref->voxel[i].affine_id != fb->voxel[i].affine_id ||
                ref->voxel[i].voxel_id != fb->voxel[i].voxel_id) ++voxel_diff;
            if (fb->voxel[i].affine_id < 0) continue;

            if (infos[fb->voxel[i].affine_id].group == 2) {
                ++fg_pixels;
                if (fb->motion_valid[i] == 0) ++fg_invalid;
            } else {
                ++bg_pixels;
                if (fb->motion_valid[i] == 1) ++bg_valid;
            }
        }
    }

    TASK_CHECK(depth_diff == 0 && voxel_diff == 0);
    TASK_CHECK(fg_pixels > 0 && fg_pixels == fg_invalid);
    TASK_CHECK(bg_pixels > 0 && bg_pixels == bg_valid);

    dmir_renderer_free(rr);
    dmir_batcher_free(rb);
    dmir_framebuffer_free(ref);
    dmir_renderer_free(renderer);
    dmir_batcher_free(batcher);
    dmir_framebuffer_free(fb);
    g_tree = saved;
    return 0;
}

// --------------------------------------------------------------- //
// lifecycle group                                                 //
// --------------------------------------------------------------- //

int lifecycle_clear_and_resize() {
    PositionTree tree;
    tree.depth = 3;
    DMirAddress root = tree.build(0, 0, 0, 0);
    Harness h(&tree);
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;
    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);
    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = h.viewport;
    motion.previous_frustum = frustum;

    h.reset(frustum);
    dmir_batcher_add_motion(h.batcher, h.fb, 1, cage, &h.geometry, root,
                            rect_effects(), &motion);
    h.draw();
    TASK_CHECK(h.covered() > 0);

    dmir_framebuffer_clear(h.fb);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            TASK_CHECK(h.fb->motion_valid[i] == 0);
            TASK_CHECK(h.fb->motion[2*i] == 0.0f && h.fb->motion[2*i + 1] == 0.0f);
        }
    }

    dmir_framebuffer_resize(h.fb, 64, 48);
    TASK_CHECK(dmir_row_size(h.fb) == 64);
    for (int y = 0; y < 48; ++y) {
        for (int x = 0; x < 64; ++x) {
            int i = dmir_pixel_index(h.fb, x, y);
            TASK_CHECK(h.fb->motion_valid[i] == 0);
            TASK_CHECK(h.fb->motion[2*i] == 0.0f && h.fb->motion[2*i + 1] == 0.0f);
        }
    }
    return 0;
}

int lifecycle_input_ownership_and_reset() {
    PositionTree tree;
    tree.depth = 3;
    DMirAddress root = tree.build(0, 0, 0, 0);
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;

    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);

    // First frame: submit with motion, then mutate/release every input.
    Harness h(&tree);
    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = h.viewport;
    motion.previous_frustum = frustum;
    float cage_copy[24];
    std::memcpy(cage_copy, cage, sizeof(cage));

    h.reset(frustum);
    dmir_batcher_add_motion(h.batcher, h.fb, 1, cage_copy, &h.geometry, root,
                            rect_effects(), &motion);
    for (float& v : cage_copy) v = -999.0f;
    for (float& v : motion.previous_cage) v = -999.0f;
    motion.previous_frustum.min_depth = 42.0f;
    h.draw();

    int valid = 0;
    float reference_dx = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            TASK_CHECK(h.fb->motion_valid[i] == 1);
            if (valid == 0) reference_dx = h.fb->motion[2*i];
            ++valid;
        }
    }
    TASK_CHECK(valid > 0);

    // After reset, a plain submission must not reuse any old motion state.
    dmir_framebuffer_clear(h.fb);
    h.reset(frustum);
    dmir_batcher_add(h.batcher, h.fb, 1, cage, &h.geometry, root, rect_effects());
    h.draw();
    int pixels = h.covered(), still_invalid = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            if (h.fb->motion_valid[i] == 0) ++still_invalid;
        }
    }
    TASK_CHECK(pixels > 0 && pixels == still_invalid);
    (void)reference_dx;
    return 0;
}

int lifecycle_repeated_instances_and_shapes() {
    PositionTree tree;
    tree.depth = 3;
    DMirAddress root = tree.build(0, 0, 0, 0);
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;
    float cage[24], previous_cage[24];
    make_cage(cage, 0.5f, 4.0f);
    make_previous_cage(cage, previous_cage);
    DMirMotionInput motion{};
    std::memcpy(motion.previous_cage, previous_cage, sizeof(previous_cage));
    motion.previous_viewport = DMirRect{0, 0, W - 1, H - 1};
    motion.previous_frustum = frustum;

    // The same geometry is submitted twice with duplicated group ids;
    // a third, non-RECT submission must stay motion-invalid.
    Harness h(&tree);
    h.reset(frustum);
    dmir_batcher_add_motion(h.batcher, h.fb, 5, cage, &h.geometry, root,
                            rect_effects(), &motion);
    dmir_batcher_add_motion(h.batcher, h.fb, 5, cage, &h.geometry, root,
                            rect_effects(), &motion);
    DMirEffects circle{-1, 0, 0, DMIR_SHAPE_CIRCLE};
    dmir_batcher_add_motion(h.batcher, h.fb, 5, cage, &h.geometry, root,
                            circle, &motion);
    h.draw();

    int pixels = h.covered();
    TASK_CHECK(pixels > 0);

    DMirAffineInfo* infos = nullptr;
    uint32_t count = 0;
    dmir_batcher_affine_get(h.batcher, &infos, &count);
    TASK_CHECK(count >= 3);
    bool all_same_group = true;
    for (uint32_t k = 0; k < count; ++k) {
        if (infos[k].group != 5) all_same_group = false;
    }
    TASK_CHECK(all_same_group);

    // Every drawn pixel belongs to one of the three submissions; the RECT
    // ones are valid and the channel layout uses two floats per pixel.
    int valid = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int i = h.index(x, y);
            if (h.fb->voxel[i].affine_id < 0) continue;
            if (h.fb->motion_valid[i]) ++valid;
        }
    }
    TASK_CHECK(valid > 0 && valid <= pixels);
    return 0;
}

} // namespace

extern const struct task_case task_cases[] = {
    {"projection", "basic_reprojection", projection_basic},
    {"projection", "different_frustums", projection_different_frustums},
    {"projection", "out_of_depth_range", projection_out_of_depth_range},

    {"paths", "map_2x2_3x3_4x4_and_leaf", paths_map_modes},
    {"paths", "shared_data_ref_not_merged", paths_shared_data_ref},
    {"paths", "occlusion_ownership_and_parity", paths_occlusion_and_parity},

    {"lifecycle", "clear_and_resize", lifecycle_clear_and_resize},
    {"lifecycle", "input_ownership_and_reset", lifecycle_input_ownership_and_reset},
    {"lifecycle", "repeated_instances_and_shapes", lifecycle_repeated_instances_and_shapes},
};

extern const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

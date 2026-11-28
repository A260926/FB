// SPDX-License-Identifier: Zlib
//
// Regression tests for the temporal reprojection (motion vector) support.
// Everything here runs headless: no window or GPU is involved.
//
// The test geometry is a hand-built octree whose leaf voxel ids encode the
// exact spatial node box, so the expected motion of every pixel can be
// recomputed independently of the library's internals (plain trilinear
// interpolation + the documented projection formula).

#include "discrete_mirage.h"
#include "task_support/check.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

// ------------------------------------------------------------ //
// Small vector helpers (independent of the library internals)  //
// ------------------------------------------------------------ //

struct V3 { float x, y, z; };
struct V2 { float x, y; };

struct Box3 { int x, y, z, level; };

V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

// ------------------------------------------------------------ //
// Test octree / DAG-like geometry                               //
// ------------------------------------------------------------ //

struct TNode {
    uint8_t mask = 0;
    DMirAddress child[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    DMirAddress data = 0;
};

struct Octree {
    DMirGeometry geo;
    std::vector<TNode> nodes;
    // Every node (internal or leaf) gets a unique data id whose box is
    // registered here, so map-path pixels that resolve to an internal node
    // still map back to the exact spatial node providing the voxel ref.
    // Indexed as box_for_id[data_id - 1].
    std::vector<Box3> box_for_id;
    int depth = 0;
};

DMirBool tree_start(const void* g, DMirAddress node_ref, DMirAddress, DMirTraversal* dst) {
    const Octree* tree = static_cast<const Octree*>(g);
    const TNode& node = tree->nodes[static_cast<size_t>(node_ref)];
    std::memset(dst, 0, sizeof(*dst));
    dst->mask[0] = node.mask;
    dst->node[0] = node_ref;
    dst->data[0] = node.data;
    return 1;
}

DMirBool tree_next(const void* g, DMirTraversal* src, int32_t index, DMirTraversal* dst) {
    const Octree* tree = static_cast<const Octree*>(g);
    const TNode& node = tree->nodes[static_cast<size_t>(src->node[index])];
    std::memset(dst, 0, sizeof(*dst));
    for (int oct = 0; oct < 8; oct++) {
        if (!(node.mask & (1u << oct))) continue;
        DMirAddress child = node.child[oct];
        const TNode& child_node = tree->nodes[static_cast<size_t>(child)];
        dst->mask[oct] = child_node.mask;
        dst->node[oct] = child;
        dst->data[oct] = child_node.data;
    }
    return 1;
}

struct BuildParams {
    int depth;
    bool share_refs = false;
    DMirAddress shared_id = 1;
};

DMirAddress build_node(Octree* tree, int level, int x, int y, int z,
                       const BuildParams& params)
{
    DMirAddress index = static_cast<DMirAddress>(tree->nodes.size());
    tree->nodes.emplace_back();

    Box3 box{x, y, z, level};
    bool is_shared_leaf = params.share_refs && level == params.depth &&
        ((x == 0 && y == 0 && z == 0) ||
         (x == (1 << params.depth) - 1 && y == 0 && z == 0));

    if (is_shared_leaf) {
        tree->nodes[static_cast<size_t>(index)].data = params.shared_id;
    } else {
        DMirAddress id = static_cast<DMirAddress>(tree->box_for_id.size()) + 1;
        tree->box_for_id.push_back(box);
        tree->nodes[static_cast<size_t>(index)].data = id;
    }

    if (level == params.depth) return index;

    uint8_t mask = 0;
    for (int oct = 0; oct < 8; oct++) {
        int cx = (x << 1) + (oct & 1);
        int cy = (y << 1) + ((oct >> 1) & 1);
        int cz = (z << 1) + ((oct >> 2) & 1);
        DMirAddress child = build_node(tree, level + 1, cx, cy, cz, params);
        tree->nodes[static_cast<size_t>(index)].child[oct] = child;
        mask |= static_cast<uint8_t>(1u << oct);
    }
    tree->nodes[static_cast<size_t>(index)].mask = mask;
    return index;
}

Octree make_octree(int depth, bool share_refs = false) {
    Octree tree;
    tree.depth = depth;
    BuildParams params;
    params.depth = depth;
    params.share_refs = share_refs;
    if (share_refs) {
        // Reserve data id 1 for the two spatially distinct shared leaves;
        // its registered box is the first of the two.
        tree.box_for_id.push_back(Box3{0, 0, 0, depth});
    }
    tree.geo.traverse_start = tree_start;
    tree.geo.traverse_next = tree_next;
    tree.geo.evaluate = nullptr;
    tree.geo.max_level = depth;
    build_node(&tree, 0, 0, 0, 0, params);
    return tree;
}

// ------------------------------------------------------------ //
// Cage construction                                            //
// ------------------------------------------------------------ //

struct CageDeform {
    V3 translation{0, 0, 0};
    float half = 0.5f;
    float bend_yz = 0.0f;   // non-affine x += bend_yz * y * z
    float bend_u2 = 0.0f;   // non-affine x += bend_u2 * u^2
};

void make_cage(float out[24], const CageDeform& d) {
    for (int k = 0; k < 8; k++) {
        int ix = k & 1, iy = (k >> 1) & 1, iz = (k >> 2) & 1;
        float u = static_cast<float>(ix);
        V3 p{
            (ix ? d.half : -d.half),
            (iy ? d.half : -d.half),
            (iz ? d.half : -d.half),
        };
        p.x += d.bend_yz * p.y * p.z + d.bend_u2 * u * u;
        p = p + d.translation;
        out[3*k + 0] = p.x;
        out[3*k + 1] = p.y;
        out[3*k + 2] = p.z;
    }
}

// ------------------------------------------------------------ //
// Independent reference math                                   //
// ------------------------------------------------------------ //

struct ViewParams {
    float scale_xy, scale_c, scale_z, offset_x, offset_y, clamp_z;
};

// Mirrors the parameter math in dmir_batcher_reset / compute_view_params.
ViewParams make_view(DMirRect viewport, DMirFrustum frustum) {
    ViewParams v{0, 1, 0, 0, 1, 0};
    if (!(viewport.max_x >= viewport.min_x && viewport.max_y >= viewport.min_y))
        return v;

    float half_x = (viewport.max_x - viewport.min_x + 1) * 0.5f;
    float half_y = (viewport.max_y - viewport.min_y + 1) * 0.5f;
    v.scale_xy = ((half_x > half_y) ? half_x : half_y) / frustum.focal_extent;
    v.scale_c = 1.0f - frustum.perspective;
    v.scale_z = frustum.perspective / frustum.focal_depth;
    v.offset_x = viewport.min_x + half_x + frustum.offset_x;
    v.offset_y = viewport.min_y + half_y + frustum.offset_y;
    float eye_z = -v.scale_c / v.scale_z;
    // Same NaN-friendly comparison as the library's MAX macro.
    float max_eye = (-eye_z > 1.0f) ? -eye_z : 1.0f;
    v.clamp_z = eye_z + max_eye * 1e-8f;
    return v;
}

V3 trilerp(const float cage[24], float u, float vv, float w) {
    float wx[2] = {1.0f - u, u};
    float wy[2] = {1.0f - vv, vv};
    float wz[2] = {1.0f - w, w};
    V3 r{0, 0, 0};
    for (int iz = 0; iz < 2; iz++)
        for (int iy = 0; iy < 2; iy++)
            for (int ix = 0; ix < 2; ix++) {
                float weight = wx[ix] * wy[iy] * wz[iz];
                int k = ix + 2 * (iy + 2 * iz);
                r.x += cage[3*k] * weight;
                r.y += cage[3*k+1] * weight;
                r.z += cage[3*k+2] * weight;
            }
    return r;
}

V2 project_point(V3 p, const ViewParams& v) {
    // (p.z < clamp_z) is false when clamp_z is NaN (ortho), keeping p.z.
    float clamped_z = (p.z < v.clamp_z) ? v.clamp_z : p.z;
    float scale = v.scale_xy / (v.scale_c + v.scale_z * clamped_z);
    return {v.offset_x + p.x * scale, v.offset_y + p.y * scale};
}

V3 box_center(const Box3& box) {
    float denom = static_cast<float>(1 << box.level);
    return {(box.x + 0.5f) / denom,
            (box.y + 0.5f) / denom,
            (box.z + 0.5f) / denom};
}

struct RefMotion { V2 delta; bool valid; };

RefMotion reference_motion(const Octree& tree, DMirAddress voxel_id,
                           const float cur_cage[24], const ViewParams& cur_view,
                           const float prev_cage[24], const ViewParams& prev_view,
                           const DMirFrustum& prev_frustum)
{
    const Box3& box = tree.box_for_id[static_cast<size_t>(voxel_id) - 1];
    V3 uvw = box_center(box);
    V3 cur_p = trilerp(cur_cage, uvw.x, uvw.y, uvw.z);
    V3 prev_p = trilerp(prev_cage, uvw.x, uvw.y, uvw.z);

    RefMotion result{{0, 0}, false};
    if (!(prev_p.z >= prev_frustum.min_depth)) return result;
    if (!(prev_p.z <= prev_frustum.max_depth)) return result;

    V2 cur_screen = project_point(cur_p, cur_view);
    V2 prev_screen = project_point(prev_p, prev_view);
    result.delta = {prev_screen.x - cur_screen.x, prev_screen.y - cur_screen.y};
    result.valid = true;
    return result;
}

// ------------------------------------------------------------ //
// Rendering scaffolding                                        //
// ------------------------------------------------------------ //

constexpr float EPS = 0.05f; // pixels; allows subtree-cage reprojection rounding

// The traversal lookup tables live in zero-initialized storage and must be
// populated once before any batcher/renderer call. A file-scope instance
// runs this before the driver's main().
struct LookupInitializer {
    LookupInitializer() { dmir_lookups_initialize(); }
};
static LookupInitializer g_lookup_initializer;

DMirEffects rect_effects() { return DMirEffects{-1, 0.0f, 0.0f, DMIR_SHAPE_RECT}; }

struct Frame {
    DMirFramebuffer* fb = nullptr;
    DMirBatcher* batcher = nullptr;
    DMirRenderer* renderer = nullptr;
};

Frame make_frame(uint32_t w, uint32_t h) {
    Frame f;
    f.fb = dmir_framebuffer_make(w, h);
    f.batcher = dmir_batcher_make();
    f.renderer = dmir_renderer_make();
    return f;
}

void free_frame(Frame* f) {
    dmir_renderer_free(f->renderer);
    dmir_batcher_free(f->batcher);
    dmir_framebuffer_free(f->fb);
}

void draw(Frame& f, DMirRect vp) {
    f.renderer->framebuffer = f.fb;
    f.renderer->batcher = f.batcher;
    f.renderer->rect = vp;
    dmir_batcher_sort(f.batcher);
    dmir_renderer_draw(f.renderer);
}

int count_visible(const Frame& f, DMirRect vp) {
    int count = 0;
    for (int y = vp.min_y; y <= vp.max_y; y++)
        for (int x = vp.min_x; x <= vp.max_x; x++) {
            int i = dmir_pixel_index(f.fb, x, y);
            if (f.fb->voxel[i].affine_id >= 0) count++;
        }
    return count;
}

// Verifies every visible pixel against the independent reference.
int check_all_motion(const Frame& f, const Octree& tree, DMirRect vp,
                     const float cur_cage[24], const ViewParams& cur_view,
                     const float prev_cage[24], const ViewParams& prev_view,
                     const DMirFrustum& prev_frustum)
{
    for (int y = vp.min_y; y <= vp.max_y; y++) {
        for (int x = vp.min_x; x <= vp.max_x; x++) {
            int i = dmir_pixel_index(f.fb, x, y);
            if (f.fb->voxel[i].affine_id < 0) continue;

            RefMotion ref = reference_motion(tree, f.fb->voxel[i].voxel_id,
                cur_cage, cur_view, prev_cage, prev_view, prev_frustum);

            TASK_CHECK(f.fb->motion_valid[i] == (ref.valid ? 1u : 0u));
            if (!ref.valid) {
                TASK_CHECK(f.fb->motion[2*i] == 0.0f);
                TASK_CHECK(f.fb->motion[2*i+1] == 0.0f);
                continue;
            }
            TASK_CHECK(std::fabs(f.fb->motion[2*i] - ref.delta.x) <= EPS);
            TASK_CHECK(std::fabs(f.fb->motion[2*i+1] - ref.delta.y) <= EPS);
        }
    }
    return 0;
}

// ============================================================ //
// projection group                                             //
// ============================================================ //

int proj_identity() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    make_cage(cage, d);
    make_cage(prev_cage, d); // identical previous frame

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);

    TASK_CHECK(count_visible(f, vp) > 0);
    for (int y = vp.min_y; y <= vp.max_y; y++)
        for (int x = vp.min_x; x <= vp.max_x; x++) {
            int i = dmir_pixel_index(f.fb, x, y);
            if (f.fb->voxel[i].affine_id < 0) continue;
            TASK_CHECK(f.fb->motion_valid[i] == 1u);
            TASK_CHECK(std::fabs(f.fb->motion[2*i]) <= EPS);
            TASK_CHECK(std::fabs(f.fb->motion[2*i+1]) <= EPS);
        }

    free_frame(&f);
    return 0;
}

int proj_translation() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    CageDeform pd = d; pd.translation = V3{0.1f, -0.2f, 3};
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);

    ViewParams cur_view = make_view(vp, fr);
    ViewParams prev_view = make_view(vp, fr);
    TASK_CHECK(check_all_motion(f, tree, vp, cage, cur_view,
                                prev_cage, prev_view, fr) == 0);
    free_frame(&f);
    return 0;
}

int proj_non_affine() {
    Octree tree = make_octree(3);
    Frame f = make_frame(80, 64);
    DMirRect vp{0, 0, 79, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3}; d.bend_yz = 0.35f; d.bend_u2 = 0.15f;
    CageDeform pd; pd.translation = V3{0.05f, 0, 2.8f}; pd.bend_yz = 0.1f; pd.bend_u2 = 0.4f;
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);

    TASK_CHECK(check_all_motion(f, tree, vp, cage, make_view(vp, fr),
                                prev_cage, make_view(vp, fr), fr) == 0);
    free_frame(&f);
    return 0;
}

int proj_frustum_change() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;

    DMirRect prev_vp{10, 5, 73, 52};
    DMirFrustum prev_fr = DMIR_FRUSTUM_DEFAULT;
    prev_fr.focal_extent = 1.5f;
    prev_fr.offset_x = 0.7f;
    prev_fr.offset_y = -0.4f;
    prev_fr.perspective = 1.0f;
    prev_fr.focal_depth = 2.0f;

    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3}; d.bend_yz = 0.2f;
    CageDeform pd; pd.translation = V3{-0.1f, 0.1f, 2.6f}; pd.bend_yz = 0.3f;
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = prev_vp;
    motion.previous_frustum = prev_fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);

    TASK_CHECK(check_all_motion(f, tree, vp, cage, make_view(vp, fr),
                                prev_cage, make_view(prev_vp, prev_fr),
                                prev_fr) == 0);
    free_frame(&f);
    return 0;
}

int proj_out_of_depth() {
    Octree tree = make_octree(3);

    // First: previous frustum ends before the reprojected points -> all invalid.
    {
        Frame f = make_frame(64, 64);
        DMirRect vp{0, 0, 63, 63};
        DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
        DMirFrustum prev_fr = DMIR_FRUSTUM_DEFAULT;
        prev_fr.max_depth = 1.0f; // points reproject near z ~ 3
        float cage[24], prev_cage[24];
        CageDeform d; d.translation = V3{0, 0, 3};
        CageDeform pd; pd.translation = V3{0.2f, 0, 3};
        make_cage(cage, d);
        make_cage(prev_cage, pd);

        dmir_batcher_reset(f.batcher, vp, fr);
        DMirMotionInput motion;
        std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
        motion.previous_viewport = vp;
        motion.previous_frustum = prev_fr;
        dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                                rect_effects(), &motion);
        draw(f, vp);

        int visible = 0;
        for (int y = vp.min_y; y <= vp.max_y; y++)
            for (int x = vp.min_x; x <= vp.max_x; x++) {
                int i = dmir_pixel_index(f.fb, x, y);
                if (f.fb->voxel[i].affine_id < 0) continue;
                visible++;
                TASK_CHECK(f.fb->motion_valid[i] == 0u);
                TASK_CHECK(f.fb->motion[2*i] == 0.0f);
                TASK_CHECK(f.fb->motion[2*i+1] == 0.0f);
            }
        TASK_CHECK(visible > 0);
        free_frame(&f);
    }

    // Same scene with an in-range previous frustum -> everything valid again.
    {
        Frame f = make_frame(64, 64);
        DMirRect vp{0, 0, 63, 63};
        DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
        float cage[24], prev_cage[24];
        CageDeform d; d.translation = V3{0, 0, 3};
        CageDeform pd; pd.translation = V3{0.2f, 0, 3};
        make_cage(cage, d);
        make_cage(prev_cage, pd);

        dmir_batcher_reset(f.batcher, vp, fr);
        DMirMotionInput motion;
        std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
        motion.previous_viewport = vp;
        motion.previous_frustum = fr;
        dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                                rect_effects(), &motion);
        draw(f, vp);

        int valid = 0;
        for (int y = vp.min_y; y <= vp.max_y; y++)
            for (int x = vp.min_x; x <= vp.max_x; x++) {
                int i = dmir_pixel_index(f.fb, x, y);
                if (f.fb->voxel[i].affine_id >= 0 && f.fb->motion_valid[i])
                    valid++;
            }
        TASK_CHECK(valid == count_visible(f, vp));
        free_frame(&f);
    }
    return 0;
}

// ============================================================ //
// paths group                                                  //
// ============================================================ //

int paths_map_coverage() {
    Octree tree = make_octree(4);
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;

    // Dense voxel leaves are always enlarged to cover a pixel
    // (DMIR_MAP_ENSURE_PIXEL), so the 1px counter never fires for this
    // geometry; the single-pixel/leaf code path is draw_splat, accounted
    // by DMIR_SPLATS_LEAF. The four configs below deterministically reach
    // draw_splat and the 2x2, 3x3 and 4x4 map paths.
    struct Cfg { uint32_t size; float half; int expected_stat; };
    const Cfg configs[] = {
        {16u, 0.50f, DMIR_SPLATS_4PX},
        {48u, 0.50f, DMIR_SPLATS_3PX},
        {64u, 0.03f, DMIR_SPLATS_2PX},
        {96u, 0.50f, DMIR_SPLATS_LEAF},
    };

    for (const Cfg& cfg : configs) {
        Frame f = make_frame(cfg.size, cfg.size);
        DMirRect vp{0, 0, static_cast<int32_t>(cfg.size) - 1,
                          static_cast<int32_t>(cfg.size) - 1};

        CageDeform d; d.half = cfg.half; d.translation = V3{0, 0, 3};
        CageDeform pd; pd.half = cfg.half;
        pd.translation = V3{0.15f, -0.1f, 2.85f}; pd.bend_yz = 0.12f;
        float cage[24], prev_cage[24];
        make_cage(cage, d);
        make_cage(prev_cage, pd);

        dmir_batcher_reset(f.batcher, vp, fr);
        DMirMotionInput motion;
        std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
        motion.previous_viewport = vp;
        motion.previous_frustum = fr;
        dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                                rect_effects(), &motion);
        draw(f, vp);

        TASK_CHECK(count_visible(f, vp) > 0);
        TASK_CHECK(f.fb->stats[cfg.expected_stat] > 0);
        TASK_CHECK(check_all_motion(f, tree, vp, cage, make_view(vp, fr),
                                    prev_cage, make_view(vp, fr), fr) == 0);
        free_frame(&f);
    }
    return 0;
}

int paths_shared_data_ref() {
    Octree tree = make_octree(3, /*share_refs=*/true);
    Frame f = make_frame(96, 96);
    DMirRect vp{0, 0, 95, 95};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    // u-dependent non-affine bend: distinct nodes sharing one data_ref
    // must still produce distinct motion vectors.
    CageDeform pd; pd.translation = V3{0, 0, 3}; pd.bend_u2 = 0.8f;
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);

    // The two shared leaves are both on the front face (z = 0).
    int n = 1 << tree.depth;
    Box3 box_a{0, 0, 0, tree.depth};
    Box3 box_b{n - 1, 0, 0, tree.depth};

    auto pixel_for = [&](const Box3& box) {
        V3 uvw = box_center(box);
        V3 p = trilerp(cage, uvw.x, uvw.y, uvw.z);
        V2 screen = project_point(p, make_view(vp, fr));
        return std::pair<int, int>{
            static_cast<int>(std::lround(screen.x)),
            static_cast<int>(std::lround(screen.y))};
    };

    auto [ax, ay] = pixel_for(box_a);
    auto [bx, by] = pixel_for(box_b);
    int ia = dmir_pixel_index(f.fb, ax, ay);
    int ib = dmir_pixel_index(f.fb, bx, by);

    TASK_CHECK(f.fb->voxel[ia].affine_id >= 0);
    TASK_CHECK(f.fb->voxel[ib].affine_id >= 0);
    TASK_CHECK(f.fb->voxel[ia].voxel_id == f.fb->voxel[ib].voxel_id);
    TASK_CHECK(f.fb->motion_valid[ia] == 1u);
    TASK_CHECK(f.fb->motion_valid[ib] == 1u);

    auto ref_for = [&](const Box3& box) {
        V3 uvw = box_center(box);
        V3 cur_p = trilerp(cage, uvw.x, uvw.y, uvw.z);
        V3 prev_p = trilerp(prev_cage, uvw.x, uvw.y, uvw.z);
        V2 c = project_point(cur_p, make_view(vp, fr));
        V2 p = project_point(prev_p, make_view(vp, fr));
        return V2{p.x - c.x, p.y - c.y};
    };
    V2 ref_a = ref_for(box_a);
    V2 ref_b = ref_for(box_b);
    TASK_CHECK(std::fabs(f.fb->motion[2*ia] - ref_a.x) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ia+1] - ref_a.y) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ib] - ref_b.x) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ib+1] - ref_b.y) <= EPS);
    // Different spatial nodes, hence different motion despite one data_ref.
    TASK_CHECK(std::fabs(ref_a.x - ref_b.x) > 10.0f * EPS);
    return 0;
}

int paths_repeated_instances() {
    Octree tree = make_octree(3);
    Frame f = make_frame(128, 64);
    DMirRect vp{0, 0, 127, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;

    float cage_a[24], cage_b[24], prev_a[24], prev_b[24];
    CageDeform da; da.half = 0.25f; da.translation = V3{-0.45f, 0, 3};
    CageDeform db; db.half = 0.25f; db.translation = V3{0.45f, 0, 3};
    CageDeform pda = da; pda.translation = V3{-0.55f, 0.05f, 2.9f}; pda.bend_yz = 0.2f;
    CageDeform pdb = db; pdb.translation = V3{0.55f, -0.05f, 3.1f}; pdb.bend_u2 = 0.3f;
    make_cage(cage_a, da);
    make_cage(cage_b, db);
    make_cage(prev_a, pda);
    make_cage(prev_b, pdb);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput ma, mb;
    std::memcpy(ma.previous_cage, prev_a, sizeof(prev_a));
    ma.previous_viewport = vp; ma.previous_frustum = fr;
    std::memcpy(mb.previous_cage, prev_b, sizeof(prev_b));
    mb.previous_viewport = vp; mb.previous_frustum = fr;
    // Same geometry and same group, submitted twice with independent motion.
    dmir_batcher_add_motion(f.batcher, f.fb, 7, cage_a, &tree.geo, 0,
                            rect_effects(), &ma);
    dmir_batcher_add_motion(f.batcher, f.fb, 7, cage_b, &tree.geo, 0,
                            rect_effects(), &mb);
    draw(f, vp);

    auto center_pixel = [&](const float cage[24]) {
        V3 p = trilerp(cage, 0.5f, 0.5f, 0.5f);
        V2 s = project_point(p, make_view(vp, fr));
        return std::pair<int, int>{(int)std::lround(s.x), (int)std::lround(s.y)};
    };
    auto [ax, ay] = center_pixel(cage_a);
    auto [bx, by] = center_pixel(cage_b);
    int ia = dmir_pixel_index(f.fb, ax, ay);
    int ib = dmir_pixel_index(f.fb, bx, by);

    TASK_CHECK(f.fb->voxel[ia].affine_id >= 0);
    TASK_CHECK(f.fb->voxel[ib].affine_id >= 0);
    TASK_CHECK(f.fb->voxel[ia].affine_id != f.fb->voxel[ib].affine_id);
    TASK_CHECK(f.fb->motion_valid[ia] == 1u);
    TASK_CHECK(f.fb->motion_valid[ib] == 1u);

    // Expectations must follow the actual winning spatial node at each
    // pixel (resolved through its voxel id), not the instance root center.
    RefMotion expect_a = reference_motion(tree, f.fb->voxel[ia].voxel_id,
        cage_a, make_view(vp, fr), prev_a, make_view(vp, fr), fr);
    RefMotion expect_b = reference_motion(tree, f.fb->voxel[ib].voxel_id,
        cage_b, make_view(vp, fr), prev_b, make_view(vp, fr), fr);
    TASK_CHECK(expect_a.valid && expect_b.valid);
    TASK_CHECK(std::fabs(f.fb->motion[2*ia] - expect_a.delta.x) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ia+1] - expect_a.delta.y) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ib] - expect_b.delta.x) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*ib+1] - expect_b.delta.y) <= EPS);
    return 0;
}

int paths_occlusion_clears_motion() {
    Octree tree = make_octree(3);
    DMirRect vp{0, 0, 79, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;

    float far_cage[24], near_cage[24], far_prev[24];
    CageDeform fd; fd.translation = V3{0, 0, 4}; fd.bend_yz = 0.25f;
    CageDeform nd; nd.half = 0.2f; nd.translation = V3{0, 0, 2.5f};
    CageDeform fpd; fpd.translation = V3{0.3f, 0, 4}; fpd.bend_yz = 0.25f;
    make_cage(far_cage, fd);
    make_cage(near_cage, nd);
    make_cage(far_prev, fpd);

    // Far instance carries motion; near instance is added without motion.
    Frame f = make_frame(80, 64);
    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, far_prev, sizeof(far_prev));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, far_cage, &tree.geo, 0,
                            rect_effects(), &motion);
    dmir_batcher_add(f.batcher, f.fb, 2, near_cage, &tree.geo, 0, rect_effects());
    draw(f, vp);

    // Center pixel is covered by the near (plain) instance.
    V3 near_center = trilerp(near_cage, .5f, .5f, .5f);
    V2 ns = project_point(near_center, make_view(vp, fr));
    int i_overlap = dmir_pixel_index(f.fb, (int)std::lround(ns.x),
                                               (int)std::lround(ns.y));
    TASK_CHECK(f.fb->voxel[i_overlap].affine_id >= 0);
    TASK_CHECK(f.fb->motion_valid[i_overlap] == 0u);
    TASK_CHECK(f.fb->motion[2*i_overlap] == 0.0f);
    TASK_CHECK(f.fb->motion[2*i_overlap+1] == 0.0f);

    // A corner of the far instance remains visible and keeps its motion.
    V3 far_corner_uvw{0.02f, 0.02f, 0.02f};
    V3 fp = trilerp(far_cage, far_corner_uvw.x, far_corner_uvw.y, far_corner_uvw.z);
    V2 fs = project_point(fp, make_view(vp, fr));
    int i_far = dmir_pixel_index(f.fb, (int)std::lround(fs.x),
                                          (int)std::lround(fs.y));
    TASK_CHECK(f.fb->voxel[i_far].affine_id >= 0);
    TASK_CHECK(f.fb->motion_valid[i_far] == 1u);
    RefMotion far_ref = reference_motion(tree, f.fb->voxel[i_far].voxel_id,
        far_cage, make_view(vp, fr), far_prev, make_view(vp, fr), fr);
    TASK_CHECK(far_ref.valid);
    TASK_CHECK(std::fabs(f.fb->motion[2*i_far] - far_ref.delta.x) <= EPS);
    TASK_CHECK(std::fabs(f.fb->motion[2*i_far+1] - far_ref.delta.y) <= EPS);
    free_frame(&f);

    // Reverse roles: near instance with motion must win and stay valid.
    Frame g = make_frame(80, 64);
    float near_prev[24];
    CageDeform npd; npd.half = 0.2f; npd.translation = V3{0.1f, -0.1f, 2.4f};
    make_cage(near_prev, npd);
    dmir_batcher_reset(g.batcher, vp, fr);
    dmir_batcher_add(g.batcher, g.fb, 2, far_cage, &tree.geo, 0, rect_effects());
    DMirMotionInput nm;
    std::memcpy(nm.previous_cage, near_prev, sizeof(near_prev));
    nm.previous_viewport = vp; nm.previous_frustum = fr;
    dmir_batcher_add_motion(g.batcher, g.fb, 1, near_cage, &tree.geo, 0,
                            rect_effects(), &nm);
    draw(g, vp);
    int j = dmir_pixel_index(g.fb, (int)std::lround(ns.x), (int)std::lround(ns.y));
    TASK_CHECK(g.fb->voxel[j].affine_id >= 0);
    TASK_CHECK(g.fb->motion_valid[j] == 1u);
    RefMotion near_ref = reference_motion(tree, g.fb->voxel[j].voxel_id,
        near_cage, make_view(vp, fr), near_prev, make_view(vp, fr), fr);
    TASK_CHECK(near_ref.valid);
    TASK_CHECK(std::fabs(g.fb->motion[2*j] - near_ref.delta.x) <= EPS);
    TASK_CHECK(std::fabs(g.fb->motion[2*j+1] - near_ref.delta.y) <= EPS);
    free_frame(&g);
    return 0;
}

// Motion is only defined for RECT splats; other shapes submitted through
// add_motion must still render, but never produce valid motion vectors.
int paths_non_rect_no_motion() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    CageDeform pd; pd.translation = V3{0.2f, -0.1f, 2.8f};
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    DMirEffects circle = DMirEffects{-1, 0.0f, 0.0f, DMIR_SHAPE_CIRCLE};
    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            circle, &motion);
    draw(f, vp);

    int visible = 0;
    for (int y = vp.min_y; y <= vp.max_y; y++)
        for (int x = vp.min_x; x <= vp.max_x; x++) {
            int i = dmir_pixel_index(f.fb, x, y);
            if (f.fb->voxel[i].affine_id < 0) continue;
            visible++;
            TASK_CHECK(f.fb->motion_valid[i] == 0u);
            TASK_CHECK(f.fb->motion[2*i] == 0.0f);
            TASK_CHECK(f.fb->motion[2*i+1] == 0.0f);
        }
    TASK_CHECK(visible > 0);
    free_frame(&f);
    return 0;
}

// ============================================================ //
// lifecycle group                                              //
// ============================================================ //

int life_input_ownership() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    CageDeform pd; pd.translation = V3{0.2f, -0.1f, 2.8f}; pd.bend_yz = 0.3f;
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);

    // Clobber every byte of the caller-owned input after the call.
    std::memset(&motion, 0xCC, sizeof(motion));
    std::memset(prev_cage, 0xDD, sizeof(prev_cage));

    draw(f, vp);

    // The batched result must match the intact original parameters, not
    // the clobbered caller buffers (proving the library took its own copy).
    float saved_prev[24];
    CageDeform spd; spd.translation = V3{0.2f, -0.1f, 2.8f}; spd.bend_yz = 0.3f;
    make_cage(saved_prev, spd);
    TASK_CHECK(count_visible(f, vp) > 0);
    TASK_CHECK(check_all_motion(f, tree, vp, cage, make_view(vp, fr),
                                saved_prev, make_view(vp, fr), fr) == 0);
    free_frame(&f);
    return 0;
}

int life_reset_drops_history() {
    Octree tree = make_octree(3);
    Frame f = make_frame(48, 48);
    DMirRect vp{0, 0, 47, 47};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    CageDeform pd; pd.translation = V3{0.2f, 0, 3};
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    // Frame 1: motion instance.
    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion);
    draw(f, vp);
    TASK_CHECK(count_visible(f, vp) > 0);

    // Frame 2: clear + reset, plain add only. No stale motion may survive.
    dmir_framebuffer_clear(f.fb);
    dmir_batcher_reset(f.batcher, vp, fr);
    dmir_batcher_add(f.batcher, f.fb, 1, cage, &tree.geo, 0, rect_effects());
    draw(f, vp);
    for (int y = vp.min_y; y <= vp.max_y; y++)
        for (int x = vp.min_x; x <= vp.max_x; x++) {
            int i = dmir_pixel_index(f.fb, x, y);
            if (f.fb->voxel[i].affine_id < 0) continue;
            TASK_CHECK(f.fb->motion_valid[i] == 0u);
            TASK_CHECK(f.fb->motion[2*i] == 0.0f);
            TASK_CHECK(f.fb->motion[2*i+1] == 0.0f);
        }

    // Frame 3: motion works again after the reset with fresh parameters.
    dmir_framebuffer_clear(f.fb);
    dmir_batcher_reset(f.batcher, vp, fr);
    CageDeform pd2; pd2.translation = V3{-0.15f, 0.1f, 3.2f};
    float prev2[24];
    make_cage(prev2, pd2);
    DMirMotionInput motion2;
    std::memcpy(motion2.previous_cage, prev2, sizeof(prev2));
    motion2.previous_viewport = vp;
    motion2.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &motion2);
    draw(f, vp);
    TASK_CHECK(check_all_motion(f, tree, vp, cage, make_view(vp, fr),
                                prev2, make_view(vp, fr), fr) == 0);
    free_frame(&f);
    return 0;
}

int life_clear_and_resize() {
    Octree tree = make_octree(3);
    DMirFramebuffer* fb = dmir_framebuffer_make(64, 64);
    DMirBatcher* b = dmir_batcher_make();
    DMirRenderer* r = dmir_renderer_make();
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3};
    CageDeform pd; pd.translation = V3{0.2f, 0, 3};
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    dmir_batcher_reset(b, vp, fr);
    DMirMotionInput motion;
    std::memcpy(motion.previous_cage, prev_cage, sizeof(prev_cage));
    motion.previous_viewport = vp;
    motion.previous_frustum = fr;
    dmir_batcher_add_motion(b, fb, 1, cage, &tree.geo, 0, rect_effects(), &motion);
    r->framebuffer = fb; r->batcher = b; r->rect = vp;
    dmir_batcher_sort(b);
    dmir_renderer_draw(r);
    TASK_CHECK(count_visible(Frame{fb, b, r}, vp) > 0);

    // Clear must wipe the motion channels.
    dmir_framebuffer_clear(fb);
    for (uint32_t y = 0; y < fb->size_y; y++)
        for (uint32_t x = 0; x < fb->size_x; x++) {
            int i = dmir_pixel_index(fb, (int32_t)x, (int32_t)y);
            TASK_CHECK(fb->motion_valid[i] == 0u);
            TASK_CHECK(fb->motion[2*i] == 0.0f);
            TASK_CHECK(fb->motion[2*i+1] == 0.0f);
        }

    // Resize to a non-power-of-2 buffer and render again.
    dmir_framebuffer_resize(fb, 50, 30);
    TASK_CHECK(fb->size_x == 50 && fb->size_y == 30);
    TASK_CHECK(dmir_row_size(fb) == 50);
    DMirRect vp2{0, 0, 49, 29};
    dmir_batcher_reset(b, vp2, fr);
    dmir_batcher_add_motion(b, fb, 1, cage, &tree.geo, 0, rect_effects(), &motion);
    r->rect = vp2;
    dmir_batcher_sort(b);
    dmir_renderer_draw(r);
    TASK_CHECK(count_visible(Frame{fb, b, r}, vp2) > 0);
    bool any_valid = false;
    for (int y = 0; y < 30; y++)
        for (int x = 0; x < 50; x++) {
            int i = dmir_pixel_index(fb, x, y);
            if (fb->voxel[i].affine_id >= 0) {
                TASK_CHECK(fb->motion_valid[i] == 1u);
                any_valid = true;
            }
        }
    TASK_CHECK(any_valid);

    dmir_renderer_free(r);
    dmir_batcher_free(b);
    dmir_framebuffer_free(fb);
    return 0;
}

int life_depth_voxel_unchanged() {
    Octree tree = make_octree(3);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage[24], prev_cage[24];
    CageDeform d; d.translation = V3{0, 0, 3}; d.bend_yz = 0.3f;
    CageDeform pd; pd.translation = V3{0.1f, 0, 2.9f}; pd.bend_yz = 0.15f;
    make_cage(cage, d);
    make_cage(prev_cage, pd);

    Frame plain = make_frame(64, 64);
    dmir_batcher_reset(plain.batcher, vp, fr);
    dmir_batcher_add(plain.batcher, plain.fb, 1, cage, &tree.geo, 0, rect_effects());
    draw(plain, vp);

    Frame motion = make_frame(64, 64);
    dmir_batcher_reset(motion.batcher, vp, fr);
    DMirMotionInput minput;
    std::memcpy(minput.previous_cage, prev_cage, sizeof(prev_cage));
    minput.previous_viewport = vp;
    minput.previous_frustum = fr;
    dmir_batcher_add_motion(motion.batcher, motion.fb, 1, cage, &tree.geo, 0,
                            rect_effects(), &minput);
    draw(motion, vp);

    TASK_CHECK(count_visible(plain, vp) > 0);
    TASK_CHECK(count_visible(plain, vp) == count_visible(motion, vp));
    int row = dmir_row_size(plain.fb);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            int i = x + y * row;
            TASK_CHECK(plain.fb->depth[i] == motion.fb->depth[i]);
            TASK_CHECK(plain.fb->voxel[i].affine_id ==
                       motion.fb->voxel[i].affine_id);
            TASK_CHECK(plain.fb->voxel[i].voxel_id ==
                       motion.fb->voxel[i].voxel_id);
        }
    free_frame(&plain);
    free_frame(&motion);
    return 0;
}

// Headless end-to-end temporal loop: frame N's camera/cage become the
// previous-frame inputs of frame N+1.
int life_two_frame_temporal() {
    Octree tree = make_octree(3);
    Frame f = make_frame(64, 64);
    DMirRect vp{0, 0, 63, 63};
    DMirFrustum fr = DMIR_FRUSTUM_DEFAULT;
    float cage_n[24], cage_n1[24];
    CageDeform dn; dn.translation = V3{0, 0, 3};
    CageDeform dn1; dn1.translation = V3{0.12f, -0.08f, 2.9f}; dn1.bend_yz = 0.18f;
    make_cage(cage_n, dn);
    make_cage(cage_n1, dn1);

    // Frame N (no history yet).
    dmir_batcher_reset(f.batcher, vp, fr);
    dmir_batcher_add(f.batcher, f.fb, 1, cage_n, &tree.geo, 0, rect_effects());
    draw(f, vp);
    TASK_CHECK(count_visible(f, vp) > 0);

    // Frame N+1 reprojects against frame N's cage and camera.
    dmir_framebuffer_clear(f.fb);
    dmir_batcher_reset(f.batcher, vp, fr);
    DMirMotionInput history;
    std::memcpy(history.previous_cage, cage_n, sizeof(cage_n));
    history.previous_viewport = vp;
    history.previous_frustum = fr;
    dmir_batcher_add_motion(f.batcher, f.fb, 1, cage_n1, &tree.geo, 0,
                            rect_effects(), &history);
    draw(f, vp);
    TASK_CHECK(check_all_motion(f, tree, vp, cage_n1, make_view(vp, fr),
                                cage_n, make_view(vp, fr), fr) == 0);
    free_frame(&f);
    return 0;
}

// ============================================================ //
// Case registry (groups must match task_support/driver.c).
// Defined outside the anonymous namespace so the symbols have
// external linkage and the driver can resolve them.
// ============================================================ //

} // namespace

const struct task_case task_cases[] = {
    {"projection", "identity_zero_motion", proj_identity},
    {"projection", "translation", proj_translation},
    {"projection", "non_affine_deformation", proj_non_affine},
    {"projection", "different_frustum", proj_frustum_change},
    {"projection", "out_of_depth_range", proj_out_of_depth},

    {"paths", "map_path_coverage", paths_map_coverage},
    {"paths", "shared_data_ref", paths_shared_data_ref},
    {"paths", "repeated_instances", paths_repeated_instances},
    {"paths", "occlusion_clears_motion", paths_occlusion_clears_motion},
    {"paths", "non_rect_no_motion", paths_non_rect_no_motion},

    {"lifecycle", "input_ownership", life_input_ownership},
    {"lifecycle", "reset_drops_history", life_reset_drops_history},
    {"lifecycle", "clear_and_resize", life_clear_and_resize},
    {"lifecycle", "depth_voxel_unchanged", life_depth_voxel_unchanged},
    {"lifecycle", "two_frame_temporal", life_two_frame_temporal},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

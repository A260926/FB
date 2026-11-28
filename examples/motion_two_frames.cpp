// SPDX-License-Identifier: Zlib
//
// Headless two-frame example for temporal reprojection (motion vectors).
// No window or GPU is required: it renders two frames into an off-screen
// framebuffer and prints the motion vector of the center pixel.
//
// Build (from the repository root, after task_support/build.sh):
//   c++ -std=c++17 -I discrete_mirage/include \
//       examples/motion_two_frames.cpp .task-build/libdmir.a -lm -o motion_demo
//
// Frame N is rendered normally. Frame N+1 is rendered with
// dmir_batcher_add_motion, feeding frame N's cage/viewport/frustum as the
// "previous frame" inputs. Each visible pixel then carries the screen-space
// delta from its previous-frame position to its current-frame position.
//
// The renderer library itself is C; this sample is C++ only because the
// public header's file-scope constants have internal linkage under C++
// (the demo and the regression tests consume the API the same way).

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "discrete_mirage.h"

namespace {

// A trivial geometry consisting of a single leaf voxel.
DMirBool leaf_start(const void* geometry, DMirAddress node_ref,
                    DMirAddress data_ref, DMirTraversal* dst) {
    (void)geometry; (void)data_ref;
    std::memset(dst, 0, sizeof(*dst));
    dst->mask[0] = 0; // leaf: no children
    dst->node[0] = node_ref;
    dst->data[0] = node_ref;
    return 1;
}
DMirBool leaf_next(const void* geometry, DMirTraversal* src,
                   int32_t index, DMirTraversal* dst) {
    (void)geometry; (void)src; (void)index; (void)dst;
    return 0; // never reached for a single-leaf geometry
}

// Eight corner vertices of a cube centered on the view axis, with an
// optional x/y translation applied to every corner.
void make_cage(float cage[24], float z, float dx, float dy) {
    for (int k = 0; k < 8; k++) {
        cage[3*k + 0] = (k & 1 ? 0.5f : -0.5f) + dx;
        cage[3*k + 1] = (k & 2 ? 0.5f : -0.5f) + dy;
        cage[3*k + 2] = z + (k & 4 ? 0.1f : 0.0f);
    }
}

} // namespace

int main() {
    dmir_lookups_initialize();

    const uint32_t W = 64, H = 64;
    DMirRect viewport = {0, 0, (int32_t)W - 1, (int32_t)H - 1};
    DMirFrustum frustum = DMIR_FRUSTUM_DEFAULT;
    DMirEffects effects = {-1, 0.0f, 0.0f, DMIR_SHAPE_RECT};

    DMirFramebuffer* fb = dmir_framebuffer_make(W, H);
    DMirBatcher* batcher = dmir_batcher_make();
    DMirRenderer* renderer = dmir_renderer_make();
    renderer->framebuffer = fb;
    renderer->batcher = batcher;
    renderer->rect = viewport;

    DMirGeometry geometry = {leaf_start, leaf_next, nullptr, 0};

    // ---- Frame N: no history yet, plain add ----
    float cage_n[24];
    make_cage(cage_n, 3.0f, 0.0f, 0.0f);

    dmir_framebuffer_clear(fb);
    dmir_batcher_reset(batcher, viewport, frustum);
    dmir_batcher_add(batcher, fb, /*group=*/1, cage_n, &geometry,
                     /*root=*/7, effects);
    dmir_batcher_sort(batcher);
    dmir_renderer_draw(renderer);

    // ---- Frame N+1: reproject against frame N ----
    float cage_n1[24];
    make_cage(cage_n1, 3.0f, 0.15f, -0.10f); // moved since last frame

    DMirMotionInput motion;
    // Owned copy of the previous frame's parameters; the caller may free or
    // overwrite these immediately after dmir_batcher_add_motion returns.
    std::memcpy(motion.previous_cage, cage_n, sizeof(cage_n));
    motion.previous_viewport = viewport;
    motion.previous_frustum = frustum;

    dmir_framebuffer_clear(fb);
    dmir_batcher_reset(batcher, viewport, frustum);
    dmir_batcher_add_motion(batcher, fb, /*group=*/1, cage_n1, &geometry,
                            /*root=*/7, effects, &motion);
    dmir_batcher_sort(batcher);
    dmir_renderer_draw(renderer);

    int center = dmir_pixel_index(fb, W / 2, H / 2);
    if (fb->voxel[center].affine_id < 0) {
        std::printf("center pixel is empty\n");
    } else if (!fb->motion_valid[center]) {
        std::printf("center pixel has no valid motion (outside previous depth range?)\n");
    } else {
        // motion = previous screen position - current screen position (pixels)
        std::printf("center motion: dx=%.3f dy=%.3f pixels\n",
                    fb->motion[2 * center], fb->motion[2 * center + 1]);
    }

    dmir_renderer_free(renderer);
    dmir_batcher_free(batcher);
    dmir_framebuffer_free(fb);
    return 0;
}

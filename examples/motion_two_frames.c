// SPDX-License-Identifier: Zlib
// SPDX-FileCopyrightText: 2024 Temporal reprojection two-frame example.
//
// Windowless example of dmir_batcher_add_motion(). It renders two frames of
// the same voxel octree with a deforming cage:
//   * frame 0 has no history, so it is submitted with dmir_batcher_add()
//     and its motion channel stays invalid;
//   * frame 1 is submitted with dmir_batcher_add_motion(), handing the
//     library frame 0's cage / viewport / frustum. Each visible pixel then
//     carries a motion vector (previous screen position - current screen
//     position, in pixels) plus a validity byte.
// Build (headless, no graphics window):
//   cc -std=c11 -Idiscrete_mirage/include examples/motion_two_frames.c \
//      .task-build/libdmir.a -lm -o motion_two_frames

#include "discrete_mirage.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 64
#define HEIGHT 64
#define TREE_DEPTH 3

// A minimal full octree. Node 0 is the root; every internal node has all
// eight children, and leaves report their own index as the voxel id.
typedef struct ExampleNode {
    uint8_t mask;
    int child[8];
    DMirAddress leaf_id;
} ExampleNode;

typedef struct ExampleTree {
    ExampleNode nodes[1024]; // depth-3 full octree needs 1+8+64+512 = 585
    int count;
} ExampleTree;

// The geometry callbacks receive the DMirGeometry struct itself (the API has
// no separate user-context pointer), so the tree is reached via file scope.
static ExampleTree* g_example_tree = NULL;

static int tree_build(int level) {
    int id = g_example_tree->count++;
    if (level == TREE_DEPTH) {
        g_example_tree->nodes[id].mask = 0;
        g_example_tree->nodes[id].leaf_id = (DMirAddress)(id + 1);
        return id;
    }
    g_example_tree->nodes[id].mask = 255;
    for (int k = 0; k < 8; ++k) {
        g_example_tree->nodes[id].child[k] = tree_build(level + 1);
    }
    return id;
}

static DMirBool example_start(const void* geometry, DMirAddress ref,
                              DMirAddress data_ref, DMirTraversal* out) {
    (void)geometry;
    (void)data_ref;
    const ExampleTree* tree = g_example_tree;
    memset(out, 0, sizeof(*out));
    out->mask[0] = tree->nodes[ref].mask;
    out->node[0] = ref;
    out->data[0] = tree->nodes[ref].leaf_id;
    return 1;
}

static DMirBool example_next(const void* geometry, DMirTraversal* src,
                             int index, DMirTraversal* out) {
    (void)geometry;
    const ExampleTree* tree = g_example_tree;
    const ExampleNode* parent = &tree->nodes[src->node[index]];
    for (int k = 0; k < 8; ++k) {
        int child = parent->child[k];
        out->mask[k] = tree->nodes[child].mask;
        out->node[k] = child;
        out->data[k] = tree->nodes[child].leaf_id;
    }
    return 1;
}

// A slightly non-affine cage: the +z face is widened and the cage is shifted
// horizontally by "shift_x", so motion genuinely varies per voxel.
static void make_cage(float cage[24], float ext, float z_center, float shift_x) {
    for (int k = 0; k < 8; ++k) {
        float widen = (k & 4) ? 0.15f * ext : 0.0f;
        cage[3*k]     = shift_x + (((k & 1) ? 0.5f : -0.5f) * ext + widen);
        cage[3*k + 1] = ((k & 2) ? 0.5f : -0.5f) * ext;
        cage[3*k + 2] = z_center + ((k & 4) ? 0.1f * ext : 0.0f);
    }
}

typedef struct FrameParams {
    float cage[24];
    DMirRect viewport;
    DMirFrustum frustum;
} FrameParams;

int main(void) {
    dmir_lookups_initialize();

    ExampleTree tree;
    tree.count = 0;
    g_example_tree = &tree;
    DMirAddress root = (DMirAddress)tree_build(0);
    DMirGeometry geometry = {example_start, example_next, NULL, -1};

    DMirFramebuffer* framebuffer = dmir_framebuffer_make(WIDTH, HEIGHT);
    DMirBatcher* batcher = dmir_batcher_make();
    DMirRenderer* renderer = dmir_renderer_make();
    DMirRect viewport = {0, 0, WIDTH - 1, HEIGHT - 1};
    DMirEffects effects = {-1, 0, 0, DMIR_SHAPE_RECT};

    FrameParams previous = {0};
    int have_previous = 0;

    for (int frame = 0; frame < 2; ++frame) {
        FrameParams current;
        current.viewport = viewport;
        current.frustum = DMIR_FRUSTUM_DEFAULT;
        // The cage drifts to the right between frames.
        make_cage(current.cage, 0.6f, 4.0f, 0.10f * (float)frame);

        dmir_framebuffer_clear(framebuffer);
        dmir_batcher_reset(batcher, current.viewport, current.frustum);

        if (!have_previous) {
            // First frame: no history, no motion vectors.
            dmir_batcher_add(batcher, framebuffer, 1, current.cage,
                             &geometry, root, effects);
        } else {
            DMirMotionInput motion;
            memcpy(motion.previous_cage, previous.cage, sizeof(previous.cage));
            motion.previous_viewport = previous.viewport;
            motion.previous_frustum = previous.frustum;
            // The call copies everything; "motion" and the cage can be
            // reused or freed immediately afterwards.
            dmir_batcher_add_motion(batcher, framebuffer, 1, current.cage,
                                    &geometry, root, effects, &motion);
        }

        dmir_batcher_sort(batcher);
        renderer->framebuffer = framebuffer;
        renderer->batcher = batcher;
        renderer->rect = current.viewport;
        dmir_renderer_draw(renderer);

        int covered = 0, valid = 0;
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                int i = dmir_pixel_index(framebuffer, x, y);
                if (framebuffer->voxel[i].affine_id < 0) continue;
                ++covered;
                if (framebuffer->motion_valid[i]) ++valid;
            }
        }

        printf("frame %d: covered=%d motion_valid=%d\n", frame, covered, valid);

        if (have_previous) {
            // Show a concrete motion vector from the first covered pixel.
            for (int y = 0; y < HEIGHT; ++y) {
                for (int x = 0; x < WIDTH; ++x) {
                    int i = dmir_pixel_index(framebuffer, x, y);
                    if (framebuffer->motion_valid[i]) {
                        printf("  pixel (%d,%d) motion dx=%.3f dy=%.3f px "
                               "(previous - current screen position)\n",
                               x, y,
                               framebuffer->motion[2*i],
                               framebuffer->motion[2*i + 1]);
                        y = HEIGHT; // break both loops
                        break;
                    }
                }
            }
        }

        previous = current;
        have_previous = 1;
    }

    dmir_renderer_free(renderer);
    dmir_batcher_free(batcher);
    dmir_framebuffer_free(framebuffer);
    return 0;
}

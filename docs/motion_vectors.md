# Temporal motion vectors

This document describes the temporal reprojection support added on top of
the existing depth/voxel renderer. All rendering stays on the CPU and works
without a window; only `DMIR_SHAPE_RECT` splats produce motion.

## New public types and functions

### `DMirMotionInput`

```c
typedef struct DMirMotionInput {
    float previous_cage[24];   // 8 corner triplets, same layout as cage
    DMirRect previous_viewport;
    DMirFrustum previous_frustum;
} DMirMotionInput;
```

It describes the **previous frame** of one geometry instance, in the same
view space as the current-frame `cage` passed to the batcher:

* `previous_cage` — the previous frame's cage (eight `(x, y, z)` corners).
* `previous_viewport` / `previous_frustum` — the projection parameters used
  when the previous frame was rendered.

### `dmir_batcher_add_motion(...)`

Same arguments as `dmir_batcher_add(...)`, followed by
`const DMirMotionInput* motion`. The batcher takes an **owned copy** of every
value (including the cage array), so the caller may modify or release the
input immediately after the call returns.

`dmir_batcher_add(...)` keeps working unchanged and may be mixed freely with
the motion entry point in the same batch. Pixels won by an instance added
through the plain entry never carry valid motion. The same geometry can be
submitted several times, each with its own motion input; `group` does not
need to be unique.

## Framebuffer channels

Two channels are allocated alongside `depth` and `voxel`, using the same row
stride as the other buffers (see `dmir_row_size`):

* `float* motion` — two consecutive floats per pixel: `motion[2*i] = dx`,
  `motion[2*i+1] = dy`.
* `uint8_t* motion_valid` — non-zero when the vector is valid.

When valid, `(dx, dy)` is the **previous-frame screen coordinate minus the
current-frame screen coordinate** of the same sample point, expressed in
pixels. When invalid, both components are zero and `motion_valid` is zero.

## Which point is reprojected

The sample point is the center (in root `[0,1]^3` coordinates) of the exact
spatial node that provides the current voxel reference — not the instance
center or a parent node. This also holds for the small-node 2×2, 3×3 and 4×4
map paths, which resolve to the actual selected child/grandchild.

For that node:

1. Its root-normalized coordinate is trilinearly interpolated through the
   current subtree cage, then projected with the batcher's current
   viewport/frustum.
2. The same root coordinate is trilinearly interpolated through
   `previous_cage` and projected with `previous_viewport`/`previous_frustum`.
3. `motion = previous_screen - current_screen`.

Because the position is derived from the node box rather than the voxel id,
two distinct spatial nodes that share one `data_ref` (common in DAGs) still
receive independent, correct vectors.

## Validity rules

* A vector is invalid (zeroed, `motion_valid = 0`) when the reprojected
  previous-frame point falls outside the previous frustum's depth range
  (`min_depth` .. `max_depth`).
* Previous-frame **occlusion is not considered**: a point is still valid if
  it would have been hidden behind something else last frame.
* Pixels drawn by a non-motion instance, or by a splat shape other than
  `DMIR_SHAPE_RECT`, are invalid.

## Consistency with depth and voxel selection

The depth, voxel and motion channels always describe the same winning
sample. Motion travels with the deferred fragment through the occlusion
competition and is written together with depth/voxel when the fragment wins;
when a later (closer) instance overwrites a pixel, it also overwrites the
motion, clearing it if the new owner has no valid motion. Enabling motion
does not change depth or voxel output.

## Lifecycle

* `dmir_framebuffer_clear` and `dmir_framebuffer_resize` reset both motion
  channels (all vectors zeroed, all validity flags cleared).
* `dmir_batcher_reset` discards all previously submitted motion parameters;
  nothing from an earlier frame leaks into the next batch.
* `dmir_batcher_free` releases the stored motion copies.

## Typical two-frame loop

```c
// Frame N: render normally.
dmir_batcher_reset(batcher, viewport, frustum);
dmir_batcher_add(batcher, fb, group, cage_n, geometry, root, effects);
// ... sort + draw ...

// Frame N+1: hand frame N's camera/cage to the motion entry point.
DMirMotionInput history;
memcpy(history.previous_cage, cage_n, sizeof(cage_n));
history.previous_viewport = viewport;
history.previous_frustum = frustum;

dmir_framebuffer_clear(fb);
dmir_batcher_reset(batcher, viewport, frustum);
dmir_batcher_add_motion(batcher, fb, group, cage_n1, geometry, root,
                        effects, &history);
// ... sort + draw; read fb->motion / fb->motion_valid ...
```

A complete, windowless program is provided in
[`examples/motion_two_frames.cpp`](../examples/motion_two_frames.cpp), and the
expected behavior is exercised headlessly by `tests/motion_cases.cpp`
(groups `projection`, `paths`, `lifecycle`).

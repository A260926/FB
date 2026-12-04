# Temporal motion vectors

The CPU renderer can output a per-pixel motion vector alongside the existing
depth and voxel-selection channels. This is what a temporal reprojector
needs when the framebuffer only stores depth and `voxel_id`: shared DAG
nodes and deformed cages make it impossible to recover a pixel's model-space
position from the voxel id alone, so the renderer derives the position from
the actual spatial node that won each pixel.

## Framebuffer channels

`DMirFramebuffer` gains two arrays, allocated with the same row pitch as the
`depth` and `voxel` buffers (use `dmir_row_size` / `dmir_pixel_index`):

* `float* motion` — two consecutive floats per pixel, `dx` then `dy`.
* `uint8_t* motion_valid` — one byte per pixel; non-zero means the vector
  in `motion` is usable.

When valid, the vector is

```
(dx, dy) = previous-frame screen position - current-frame screen position
```

in pixels. Both `dmir_framebuffer_clear` and `dmir_framebuffer_resize` reset
the channels (every `motion_valid` byte to zero and every vector to
`(0, 0)`).

## Submitting an instance with history

`dmir_batcher_add` keeps its original signature and behavior; pixels it draws
never produce valid motion.

```c
void dmir_batcher_add_motion(
    DMirBatcher* batcher, DMirFramebuffer* framebuffer,
    uint32_t group, float* cage, DMirGeometry* geometry,
    DMirAddress root, DMirEffects effects,
    const DMirMotionInput* motion);
```

The first arguments are identical to `dmir_batcher_add`. The trailing
`DMirMotionInput` describes the previous frame:

```c
typedef struct DMirMotionInput {
    float previous_cage[24];     // 8 view-space corner triplets
    DMirRect previous_viewport;  // previous viewport
    DMirFrustum previous_frustum; // previous projection parameters
} DMirMotionInput;
```

The current frame still uses the `cage` argument and the batcher's own
viewport / frustum. The batcher copies every value (including the current
cage), so the caller may modify or free `cage` and `motion` as soon as the
call returns.

The two entry points can be mixed in one batch. The same geometry may be
submitted any number of times, each with its own `DMirMotionInput`; `group`
is not required to be unique. `dmir_batcher_reset` discards all previously
submitted motion parameters.

## How a vector is computed

For each visible pixel, the renderer takes the center of the spatial node
that actually supplies the voxel reference — not the instance or parent-node
center. The node is identified by its integer octree box, so two distinct
spatial nodes that share the same `data_ref` (as happens in a DAG) still
produce different vectors and are never merged.

Given the node center's cage-local coordinates `(u, v, w)` in `[0, 1]^3`:

1. trilinearly interpolate the current cage to get the current view-space
   point;
2. trilinearly interpolate `previous_cage` at the same `(u, v, w)` to get
   the previous view-space point;
3. project both points with their respective viewport / frustum;
4. subtract the current screen position from the previous one.

If the previous view-space point lies outside the previous frustum's
`[min_depth, max_depth]` range, the pixel is marked invalid and its vector
is zeroed. Previous-frame occlusion is intentionally not considered.

The integer box is carried through every traversal mode — cage subdivision,
orthographic traversal, and the 2×2 / 3×3 / 4×4 octant and sub-octant maps —
so the map paths keep the center of the exact child or grandchild the map
selected instead of substituting a parent center.

## Deferred writes and occlusion

With deferred splatting, the motion parameters travel with each fragment.
After the depth competition, the surviving fragment writes depth, voxel id
and motion together, so all three always describe the same winning sample.
If a later, nearer instance was submitted through plain `dmir_batcher_add`
(or uses a non-RECT shape), overwriting a pixel clears that pixel's motion
vector and marks it invalid.

## Scope

Only `DMIR_SHAPE_RECT` splats produce motion vectors. Point, square, circle
and cube shapes keep their existing rendering behavior and write
motion-invalid pixels; no separate octree projector is introduced.

## Headless two-frame example

See `examples/motion_two_frames.c`. It renders frame 0 without history
(motion invalid) and frame 1 with the previous cage / viewport / frustum,
then reports the resulting vectors. It needs no graphics window:

```
cc -std=c11 -Idiscrete_mirage/include \
   examples/motion_two_frames.c .task-build/libdmir.a -lm \
   -o motion_two_frames
```

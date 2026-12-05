# mini3d

3D software rendering tutorial, without any performance optimization, mainly explains how to write a fixed pipeline software renderer. Although the main code is only 700 lines, it is small but complete.

## Features

* Single File: The source code consists of only one file, mini3d.c, which implements all the functionality. It is easy to read and understand.
* Independent Compilation: There is no third-party library dependency and no complex project directory.
* Model Standard: Uses the standard D3D coordinate model, left-handed system with WORLD/VIEW/PROJECTION matrices.
* Clipping Implementation: Implements simple CVV (Canonical View Volume) clipping.
* Texture Support: Supports textures up to a maximum of 1024 x 1024.
* Depth Buffering: Uses a depth buffer to determine the order of image rendering.
* Perspective Texture Mapping: Implements perspective texture mapping and perspective color filling.
* Edge Calculation: Accurately calculates polygon edge coverage.
* Simplified Implementation: The rendering engine consists of only 700 lines of code, with clear modules and a prominent main structure.
* Detailed Comments: The primary code is well-documented with detailed comments.

## Compile

* mingw: 
		gcc -O3 mini3d.c -o mini3d.exe -lgdi32
* msvc:
		cl -O2 -nologo mini3d.c 
* Compiled version:
[https://github.com/skywind3000/mini3d/releases](https://github.com/skywind3000/mini3d/releases)

## Reyes surface microgrid pipeline (mini3d.h / reyes.h / reyes.c / reyes_grid.c)

A bounded microgrid (Reyes-style) off-screen pipeline on top of the original triangle path: it consumes bicubic patches with procedural displacement directly, split/dices by on-screen size, clips against the six frustum planes and feeds the original trapezoid/scanline raster — no pre-generated dense mesh is required. The original core types are exposed by the new `mini3d.h`; the surface entry points live in `reyes.h`.

### Interface

```c
#include "reyes.h"   /* pulls in mini3d.h, <stddef.h>, <stdint.h> */
int reyes_render(device_t *device, const reyes_patch *patches, size_t count,
                 const reyes_options *options, reyes_stats *stats);
```

### Control point order and surface definition

* `cp[4*j+i]` is the bicubic Bernstein control point at `(u=i/3, v=j/3)`, `u,v` in `[0,1]`.
* World surface: `S(u,v) = sum_i sum_j B_i^3(u) B_j^3(v) cp[4*j+i] + displacement_axis * amplitude * sin(2*pi*ku*u) * sin(2*pi*kv*v)`.
* Displacement is exactly zero on the four boundary edges; `displacement_axis` and `light_dir` are world unit vectors; `ku,kv` in `1..8`; `amplitude` may be negative or zero (flat patches allowed).
* Normals come from the analytic `du x dv` (normalized); vertex color = `color * (ambient + (1-ambient) * max(0, n.light_dir))`; double-sided, normal follows the parameter orientation (never flipped toward the camera).

### Shared edges

* Edge order is `u=0, u=1, v=0, v=1` with local station parameters `v, v, u, u`.
* `edge_id = 0` means unconnected; a nonzero id must appear on exactly two edges. `edge_reverse` maps the local parameter to the common `t` or `1-t`.
* The caller guarantees the corresponding control curves agree in the common direction (identical geometry with different ids is not welded); both sides emit identical common parameter stations.

### Camera and state

* `world` must be identity, `view` a finite rigid body, `projection` a `matrix_set_perspective` result matching `near_z/far_z` (`0 < near < far`).
* Only `RENDER_STATE_COLOR` is supported. Input and device matrices, texture and `render_state` are left untouched; the device's previous color/depth participates as the occlusion starting point; the `occlusion` switch only changes the amount of work, never the image.

### Memory limits

* Vertices evaluated for any single live grid <= `max_grid_vertices` (in `[16, 4096]`).
* Total simultaneously live evaluated vertices <= 2 x `max_grid_vertices` (leaf-by-leaf streaming, never materializing the whole microtriangle net; capacity shortage keeps splitting).
* Resident input control points, scalar station tables and frame color/depth do not count as grid vertices.

### Return values

* ` 1`: success; new color/depth and `stats` are published.
* ` 0`: parameter or allocation error.
* `-1`: fineness/capacity cannot be met within `max_depth` (in `1..16`).
* On failure the device color/depth, device state and `stats` keep their previous values (no half image is published), and the next legal call still renders; an empty scene (`count = 0`) succeeds with color/depth preserved and all-zero stats.

## Demonstration

Texture Mapping：RENDER_STATE_TEXTURE
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_1.png)

Color Filling：RENDER_STATE_COLOR
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_0.png)

Wireframe Rendering：RENDER_STATE_WIREFRAME
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_2.png)

Added Lighting and Bicubic Interpolation (screenshot of lighting effect added by a friend to Mini3D)
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_3.png)

## Basic TO-DO:

* Add backface culling
* Implement simple lighting
* Provide more rendering modes
* Implement texture sampling with bicubic interpolation

## Advanced TO-DO:

* Derive and prove all geometric knowledge used in the program
* Optimize vertex computation performance
* Optimize draw_scanline performance
* Load textures from BMP/TGA files
* Load BSP scenes and implement roaming.

## Explanation of principles

- [Wei Yixiao: How do OpenGL and DirectX determine the position of pixels only based on vertices?](https://skywind.me/blog/archives/2594)
- [Wei Yixiao: How does the computer access the graphics card at a low level?](https://skywind.me/blog/archives/1774)

## Related Projects

- [RenderHelp](https://github.com/skywind3000/RenderHelp)：Another implementation of a streamlined software renderer with support for programmable rendering pipelines, for more details see https://skywind.me/blog/archives/2589

## Welcome to donate:

![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/donation.png)

Your donation is the greatest recognition for this tutorial. You are welcome to use Alipay to scan the QR code above to make a donation. The donated funds will be used to improve the tutorial documentation and illustrations, as well as to help me write more interesting tutorials.



## Welcome to follow us:

blog: https://skywind.me/blog

zhihu: https://www.zhihu.com/people/skywind3000 

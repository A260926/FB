[![Actions](https://github.com/sammycage/plutovg/actions/workflows/main.yml/badge.svg)](https://github.com/sammycage/plutovg/actions)
[![License](https://img.shields.io/badge/License-MIT-blue.svg)](https://github.com/sammycage/plutovg/blob/main/LICENSE)
[![Releases](https://img.shields.io/github/v/release/sammycage/plutovg)](https://github.com/sammycage/plutovg/releases)
[![CodeFactor](https://www.codefactor.io/repository/github/sammycage/plutovg/badge)](https://www.codefactor.io/repository/github/sammycage/plutovg)

# PlutoVG
PlutoVG is a standalone 2D vector graphics library in C.

## Features
- Path Filling, Stroking and Dashing
- Solid, Gradient and Texture Paints
- Fonts and Texts
- Clipping and Compositing
- Transformations
- Images

## Example
```c
#include <plutovg.h>

int main(void)
{
    const int width = 150;
    const int height = 150;

    const float center_x = width / 2.f;
    const float center_y = height / 2.f;
    const float face_radius = 70;
    const float mouth_radius = 50;
    const float eye_radius = 10;
    const float eye_offset_x = 25;
    const float eye_offset_y = 20;
    const float eye_x = center_x - eye_offset_x;
    const float eye_y = center_y - eye_offset_y;

    plutovg_surface_t* surface = plutovg_surface_create(width, height);
    plutovg_canvas_t* canvas = plutovg_canvas_create(surface);

    plutovg_canvas_save(canvas);
    plutovg_canvas_arc(canvas, center_x, center_y, face_radius, 0, PLUTOVG_TWO_PI, 0);
    plutovg_canvas_set_rgb(canvas, 1, 1, 0);
    plutovg_canvas_fill_preserve(canvas);
    plutovg_canvas_set_rgb(canvas, 0, 0, 0);
    plutovg_canvas_set_line_width(canvas, 5);
    plutovg_canvas_stroke(canvas);
    plutovg_canvas_restore(canvas);

    plutovg_canvas_save(canvas);
    plutovg_canvas_arc(canvas, eye_x, eye_y, eye_radius, 0, PLUTOVG_TWO_PI, 0);
    plutovg_canvas_arc(canvas, center_x + eye_offset_x, eye_y, eye_radius, 0, PLUTOVG_TWO_PI, 0);
    plutovg_canvas_set_rgb(canvas, 0, 0, 0);
    plutovg_canvas_fill(canvas);
    plutovg_canvas_restore(canvas);

    plutovg_canvas_save(canvas);
    plutovg_canvas_arc(canvas, center_x, center_y, mouth_radius, 0, PLUTOVG_PI, 0);
    plutovg_canvas_set_rgb(canvas, 0, 0, 0);
    plutovg_canvas_set_line_width(canvas, 5);
    plutovg_canvas_stroke(canvas);
    plutovg_canvas_restore(canvas);

    plutovg_surface_write_to_png(surface, "smiley.png");
    plutovg_canvas_destroy(canvas);
    plutovg_surface_destroy(surface);
    return 0;
}
```

output:

![smiley.png](smiley.png)

## Installation

Follow the steps below to install PlutoVG using either [Meson](https://mesonbuild.com/) or [CMake](https://cmake.org/).

### Using Meson

```bash
git clone https://github.com/sammycage/plutovg.git
cd plutovg
meson setup build
meson compile -C build
meson install -C build
```

### Using CMake

```bash
git clone https://github.com/sammycage/plutovg.git
cd plutovg
cmake -B build .
cmake --build build
cmake --install build
```

## Atlas texture paints

`plutovg_paint_create_atlas_texture()` creates a texture paint whose source is
one frame of a larger atlas surface. It is useful for sprite sheets and glyph
atlases that trim transparent borders and store frames rotated to save space.

### Frame coordinates

A `plutovg_atlas_frame_t` describes where a frame lives and how it is stored:

- `frame_width` / `frame_height` — the full logical frame, including any removed
  transparent border. Drawing and tiling always happen in these coordinates, as
  if the border had never been removed.
- `trim_x` / `trim_y` — the offset of the visible content inside the logical
  frame.
- `trim_width` / `trim_height` — the size of the visible content *before*
  rotation.
- `atlas_x` / `atlas_y` — the top-left corner of the content in the atlas surface.
- `rotated` — when true the content is stored rotated 90° clockwise, so its
  physical footprint in the atlas is `trim_height` × `trim_width`.

For unrotated content, logical content texel `(i, j)` (with `i`/`j` measured from
`trim_x`/`trim_y`) is stored at `(atlas_x + i, atlas_y + j)`. For rotated
content it is stored at `(atlas_x + trim_height - 1 - j, atlas_y + i)`.

Taps outside the trimmed content rectangle are transparent. For
`PLUTOVG_TEXTURE_TYPE_PLAIN` taps outside the logical frame are transparent;
for `PLUTOVG_TEXTURE_TYPE_TILED` the logical frame wraps modulo
`frame_width`/`frame_height`. Sampling is bilinear premultiplied ARGB in all
cases, including translation-only transforms. Pixels from neighbouring atlas
frames and padding never contribute to the filtered result.

### Ownership and lifetime

- The frame descriptor is copied; later changes to the caller's struct have no
  effect on the paint.
- The atlas surface is referenced by the paint. Releasing the caller's own
  reference is safe while the paint is alive.
- Pixels are not copied at creation. The paint reads the atlas lazily, so edits
  made through other canvases or directly by the caller are picked up by the next
  draw. Every pixel needed by one draw call is snapshotted when that draw begins,
  so a single draw is stable and remains correct even when the source and
  destination buffers alias (including different `create_for_data` wrappers with
  different bases and padded strides). Buffers must have a positive, four-byte
  aligned stride and be used serially.
- The snapshot only allocates `trim_width * trim_height` texels (the physical
  content), never the whole logical frame or the whole atlas.
- If you wrap external pixels with `plutovg_surface_create_for_data`, the caller
  owns that memory and must keep it alive (and unmodified mid-draw) for the
  lifetime of the paint.
- Invalid arguments return `NULL`: null atlas or frame, non-positive sizes,
  negative offsets, a content rectangle outside the logical frame, a physical
  rectangle outside the atlas (including overflow), or a non-finite or
  non-invertible matrix.

Example:
```c
plutovg_atlas_frame_t frame = {
    .atlas_x = 64, .atlas_y = 0,
    .trim_width = 20, .trim_height = 30,
    .frame_width = 24, .frame_height = 32,
    .trim_x = 2, .trim_y = 1,
    .rotated = true,
};
plutovg_paint_t* paint = plutovg_paint_create_atlas_texture(
    atlas, &frame, PLUTOVG_TEXTURE_TYPE_TILED, 1.f, NULL);
plutovg_canvas_set_paint(canvas, paint);
plutovg_canvas_paint(canvas);
plutovg_paint_destroy(paint);
```

## Projects using PlutoVG
- [LunaSVG](https://github.com/sammycage/lunasvg)
- [PlutoSVG](https://github.com/sammycage/plutosvg)

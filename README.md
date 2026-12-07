*This project is not actively maintained.*

NanoVG
==========

NanoVG is small antialiased vector graphics rendering library for OpenGL. It has lean API modeled after HTML5 canvas API. It is aimed to be a practical and fun toolset for building scalable user interfaces and visualizations.

## Screenshot

![screenshot of some text rendered witht the sample program](/example/screenshot-01.png?raw=true)

Usage
=====

The NanoVG API is modeled loosely on HTML5 canvas API. If you know canvas, you're up to speed with NanoVG in no time.

## Creating drawing context

The drawing context is created using platform specific constructor function. If you're using the OpenGL 2.0 back-end the context is created as follows:
```C
#define NANOVG_GL2_IMPLEMENTATION	// Use GL2 implementation.
#include "nanovg_gl.h"
...
struct NVGcontext* vg = nvgCreateGL2(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
```

The first parameter defines flags for creating the renderer.

- `NVG_ANTIALIAS` means that the renderer adjusts the geometry to include anti-aliasing. If you're using MSAA, you can omit this flags. 
- `NVG_STENCIL_STROKES` means that the render uses better quality rendering for (overlapping) strokes. The quality is mostly visible on wider strokes. If you want speed, you can omit this flag.

Currently there is an OpenGL back-end for NanoVG: [nanovg_gl.h](/src/nanovg_gl.h) for OpenGL 2.0, OpenGL ES 2.0, OpenGL 3.2 core profile and OpenGL ES 3. The implementation can be chosen using a define as in above example. See the header file and examples for further info. 

*NOTE:* The render target you're rendering to must have stencil buffer.

## Drawing shapes with NanoVG

Drawing a simple shape using NanoVG consists of four steps: 1) begin a new shape, 2) define the path to draw, 3) set fill or stroke, 4) and finally fill or stroke the path.

```C
nvgBeginPath(vg);
nvgRect(vg, 100,100, 120,30);
nvgFillColor(vg, nvgRGBA(255,192,0,255));
nvgFill(vg);
```

Calling `nvgBeginPath()` will clear any existing paths and start drawing from blank slate. There are number of number of functions to define the path to draw, such as rectangle, rounded rectangle and ellipse, or you can use the common moveTo, lineTo, bezierTo and arcTo API to compose the paths step by step.

## Understanding Composite Paths

Because of the way the rendering backend is build in NanoVG, drawing a composite path, that is path consisting from multiple paths defining holes and fills, is a bit more involved. NanoVG uses even-odd filling rule and by default the paths are wound in counter clockwise order. Keep that in mind when drawing using the low level draw API. In order to wind one of the predefined shapes as a hole, you should call `nvgPathWinding(vg, NVG_HOLE)`, or `nvgPathWinding(vg, NVG_CW)` _after_ defining the path.

``` C
nvgBeginPath(vg);
nvgRect(vg, 100,100, 120,30);
nvgCircle(vg, 120,120, 5);
nvgPathWinding(vg, NVG_HOLE);	// Mark circle as a hole.
nvgFillColor(vg, nvgRGBA(255,192,0,255));
nvgFill(vg);
```

## Vector text outlines: nvgTextPath

`nvgText()` draws text as cached glyph texture quadrilaterals, so a glyph's
holes and curved edges cannot be used as path geometry. `nvgTextPath()` appends
the **real TrueType glyph outlines** of one single line of UTF-8 text to the
current path instead:

``` C
float nvgTextPath(NVGcontext* ctx, float x, float y, const char* string, const char* end);
```

Each glyph contour (outer shapes and counters, including quadratic/cubic
curves and their control points) is converted into ordinary NanoVG path
commands (`nvgMoveTo` / `nvgLineTo` / `nvgQuadTo` / `nvgBezierTo` /
`nvgClosePath`); counters nested inside an outer contour are emitted with
`nvgPathWinding(vg, NVG_HOLE)`. The curves then go through the same adaptive
subdivision chain as every other path when `nvgFill()` / `nvgStroke()` is
called, so the result is genuine vector geometry -- never a bitmap border, a
pixel grid or a handful of fixed straight segments. The intended use is to
compose the line and icons in one path and fill it with a gradient before
stroking the real outlines:

``` C
nvgBeginPath(vg);
nvgRect(vg, 40, 40, 120, 80);          // existing icon/sub-path is kept
nvgTextPath(vg, 60, 110, "B O", NULL); // append glyph outlines
NVGpaint grad = nvgLinearGradient(vg, 60, 70, 60, 120,
                                  nvgRGBA(255, 40, 40, 255),
                                  nvgRGBA(30, 60, 255, 255));
nvgFillPaint(vg, grad);
nvgFill(vg);                            // gradient fill over outlines + icon
nvgStrokeColor(vg, nvgRGBA(0, 0, 0, 255));
nvgStrokeWidth(vg, 2.0f);
nvgStroke(vg);                          // stroke along the real glyph edges
```

### Coordinate and layout conventions

- `(x, y)` use exactly the same local text origin and alignment rules as
  `nvgText()`: the current font face, font size, letter spacing, kerning and
  fallback fonts apply, and the horizontal (`LEFT`/`CENTER`/`RIGHT`) and
  vertical (`TOP`/`MIDDLE`/`BOTTOM`/`BASELINE`) align flags are honored.
- Layout is computed in **local text coordinates** first. The returned float is
  the local X cursor where the laid-out line ends -- the same advance
  `nvgText()` returns for identical settings; at unit transform and
  device-pixel-ratio 1 the two results agree within 0.01 local units (they use
  the same text iterator). The outline vertices themselves are **not**
  pixel-snapped.
- The outline points are submitted as path commands in local space, and the
  current transformation matrix is applied when those commands are appended,
  exactly as for `nvgMoveTo()`/`nvgBezierTo()`. Non-uniform scaling, skewing,
  rotation and reflection therefore transform the outlines (including curve
  controls and hole relationships) and still fill/stroke correctly. The
  device pixel ratio only affects curve tessellation tolerance and the AA
  fringe, not the local outline coordinates.
- If `end` is `NULL`, the NUL-terminated `string` is processed to its end;
  otherwise only the byte range `[string, end)` is handled (pass a UTF-8
  character boundary for well-formed text). Spaces advance the pen but emit
  no contour; a codepoint with no glyph in the base font or any configured
  fallback appends nothing.
- Scope is the fonts understood by the bundled `stb_truetype` parser and
  left-to-right single-line text; no complex text shaping is performed.

### Path and state conventions

- `nvgTextPath()` never calls `nvgBeginPath()` and never clears the path: all
  sub-paths already defined in the current path are preserved, and the glyph
  contours are appended after them. It also does not fill or stroke -- the
  caller invokes `nvgFill()` and/or `nvgStroke()` afterwards.
- It does not modify the saved text/font state (`nvgFontSize`,
  `nvgTextLetterSpacing`, `nvgTextAlign`, `nvgFontFaceId`, ...). It ignores
  `nvgFontBlur()` for the outlines.
- Appending outlines does not create glyph-atlas rectangles, rasterize glyph
  bitmaps, upload textures or draw triangles. It is safe to interleave
  `nvgTextPath()` with `nvgText()`: bitmap text still renders normally and
  reuses the cached atlas glyphs, while vector outlines never touch the
  texture path. (The context's initial font-atlas texture created by
  `nvgCreateInternal()` is unrelated.)

The behavior is exercised by `task_support/text_path_test.c` (built and run
through `sh task_support/check.sh target`), which records the actual fill and
stroke geometry through the render callbacks and checks B/O inner/outer
contours and hole winding numbers, the position after a space, UTF-8 `end`
cutoff, the NotoEmoji `U+1F600` fallback outline, combined sub-paths, two
appends, transforms and DPRs, interleaved bitmap text and texture events.

## Rendering is wrong, what to do?

- make sure you have created NanoVG context using one of the `nvgCreatexxx()` calls
- make sure you have initialised OpenGL with *stencil buffer*
- make sure you have cleared stencil buffer
- make sure all rendering calls happen between `nvgBeginFrame()` and `nvgEndFrame()`
- to enable more checks for OpenGL errors, add `NVG_DEBUG` flag to `nvgCreatexxx()`
- if the problem still persists, please report an issue!

## OpenGL state touched by the backend

The OpenGL back-end touches following states:

When textures are uploaded or updated, the following pixel store is set to defaults: `GL_UNPACK_ALIGNMENT`, `GL_UNPACK_ROW_LENGTH`, `GL_UNPACK_SKIP_PIXELS`, `GL_UNPACK_SKIP_ROWS`. Texture binding is also affected. Texture updates can happen when the user loads images, or when new font glyphs are added. Glyphs are added as needed between calls to  `nvgBeginFrame()` and `nvgEndFrame()`.

The data for the whole frame is buffered and flushed in `nvgEndFrame()`. The following code illustrates the OpenGL state touched by the rendering code:
```C
	glUseProgram(prog);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	glFrontFace(GL_CCW);
	glEnable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glStencilMask(0xffffffff);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	glStencilFunc(GL_ALWAYS, 0, 0xffffffff);
	glActiveTexture(GL_TEXTURE0);
	glBindBuffer(GL_UNIFORM_BUFFER, buf);
	glBindVertexArray(arr);
	glBindBuffer(GL_ARRAY_BUFFER, buf);
	glBindTexture(GL_TEXTURE_2D, tex);
	glUniformBlockBinding(... , GLNVG_FRAG_BINDING);
```

## API Reference

See the header file [nanovg.h](/src/nanovg.h) for API reference.

## Ports

- [DX11 port](https://github.com/cmaughan/nanovg) by [Chris Maughan](https://github.com/cmaughan)
- [Metal port](https://github.com/ollix/MetalNanoVG) by [Olli Wang](https://github.com/olliwang)
- [bgfx port](https://github.com/bkaradzic/bgfx/tree/master/examples/20-nanovg) by [Branimir Karadžić](https://github.com/bkaradzic)

## Projects using NanoVG

- [Processing API simulation by vinjn](https://github.com/island-org/island/blob/master/include/sketch2d.h)
- [NanoVG for .NET, C# P/Invoke binding](https://github.com/sbarisic/nanovg_dotnet)

## License
The library is licensed under [zlib license](LICENSE.txt)
Fonts used in examples:
- Roboto licensed under [Apache license](http://www.apache.org/licenses/LICENSE-2.0)
- Entypo licensed under CC BY-SA 4.0.
- Noto Emoji licensed under [SIL Open Font License, Version 1.1](http://scripts.sil.org/cms/scripts/page.php?site_id=nrsi&id=OFL)

## Discussions
[NanoVG mailing list](https://groups.google.com/forum/#!forum/nanovg)

## Links
Uses [stb_truetype](http://nothings.org) (or, optionally, [freetype](http://freetype.org)) for font rendering.
Uses [stb_image](http://nothings.org) for image loading.

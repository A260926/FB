# <img src="misc/banner.png" alt="Euc" width="100%" margin-left=auto margin-right=auto/>

[![crates.io](https://img.shields.io/crates/v/euc.svg)](https://crates.io/crates/euc)
[![crates.io](https://docs.rs/euc/badge.svg)](https://docs.rs/euc)
[![License](https://img.shields.io/badge/license-MIT%2FApache--2.0-blue.svg)](https://github.com/zesterer/euc)
![actions-badge](https://github.com/zesterer/euc/workflows/Rust/badge.svg?branch=master)

# <img src="misc/example.png" alt="Utah teapot, rendered with shadow-mapping and phong shading at 60 fps"/>

## Example

```rust
// A type that specifies a rendering pipeline.
// You can add fields to this type, like uniforms in traditional GPU shader programs.
struct Triangle;

impl<'r> Pipeline<'r> for Triangle {
    type Vertex = [f32; 2]; // Each vertex has an x and y component
    type VertexData = Unit; // No data is passed from the vertex shader to the fragment shader
    type Primitives = TriangleList; // Our vertices come in the form of a list of triangles
    type Fragment = [u8; 3]; // Each fragment is 3 bytes: red, green, and blue
    type Pixel = [u8; 3]; // Color buffer pixels have the same format as fragments.

    // Vertex shader (determines the screen-space position of each vertex)
    fn vertex(&self, pos: &Self::Vertex<'_>) -> ([f32; 4], Self::VertexData) {
        ([pos[0], pos[1], 0.0, 1.0], Unit)
    }

    // Fragment shader (determines the colour of each triangle fragment)
    fn fragment(&self, _: Self::VertexData) -> Self::Fragment {
        [255, 0, 0] // Paint the triangle red
    }

    // Blend shader (determines how to blend new fragments into the existing colour buffer)
    fn blend(&self, _: Self::Pixel, col: Self::Fragment) -> Self::Pixel {
        col // Just replace the color buffer's previous pixel
    }
}

// Create a new color buffer to render to
let mut color = Buffer2d::new([640, 480], [0; 3]);

Triangle.render(
    // Specify the coordinates of the triangle's corners
    &[[-1.0, -1.0], [1.0, -1.0], [0.0, 1.0]],
    // Specify the color buffer to render to
    &mut color,
    // We have no need for a depth buffer, so use `Empty` as a substitute
    &mut Empty::default(),
);
```

## Fetch Passes (reading the color attachment)

Beyond the one-shot `Pipeline::render` entry point, `euc` provides a persistent
[`FetchPass`] for material composition that depends on the color already committed at the
current fine sample (layered rendering, refraction-like reads, discard-driven holes, and so
on). A fetch pass drives the **same** vertex → geometry → triangle rasterizer → depth → blend
chain as `render`, but invokes a context-bearing fragment entry for every depth-passing fine
sample. The legacy `Pipeline::fragment` / `Pipeline::render` API is unchanged and remains fully
supported.

```rust
use euc::{
    Buffer2d, DepthMode, FetchContext, FetchMode, FetchPass, FragmentResult, Pipeline, Unit,
};

struct Layer {
    tint: f32,
}

impl<'r> Pipeline<'r> for Layer {
    type Vertex = [f32; 2];
    type VertexData = Unit;
    type Primitives = euc::TriangleList;
    type Fragment = f32;
    type Pixel = f32;

    fn depth_mode(&self) -> DepthMode {
        DepthMode::LESS_WRITE // existing depth rules (Less/Equal/Greater/None + write flag)
    }

    fn vertex(&self, pos: &[f32; 2]) -> ([f32; 4], Unit) {
        ([pos[0], pos[1], 0.5, 1.0], Unit)
    }

    // Required by the trait; the default `fetch_fragment` delegates here for pipelines that
    // do not need a fetch context.
    fn fragment(&self, _: Unit) -> f32 {
        self.tint
    }

    fn blend(&self, old: f32, new: f32) -> f32 {
        old + new // additive composition; `old` is always the live target color
    }

    // The context-bearing entry.
    fn fetch_fragment<'a>(
        &self,
        ctx: &mut FetchContext<'a, f32>,
        _data: Unit,
    ) -> FragmentResult<f32> {
        let previous = ctx.fetch(); // color at ctx.position (current fine sample only)
        if ctx.position[0] % 7 == 0 {
            return FragmentResult::Discard; // no color blend, no depth write
        }
        FragmentResult::Keep(previous * 0.5 + self.tint * 0.5)
    }
}

let mut color = Buffer2d::fill([256, 256], 0.0f32);
let mut depth = Buffer2d::fill([256, 256], 1.0f32);

// Creation requires both targets to share the same non-zero fine-sample size.
// On error `FetchPassError` is returned; no shader runs and no target is modified.
let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();
// Or, for a barrier-frozen read:
// let mut pass = FetchPass::non_coherent(&mut color, &mut depth).unwrap();
// Or explicitly:
// let mut pass = FetchPass::new(FetchMode::NonCoherent, &mut color, &mut depth).unwrap();

let layer_a = Layer { tint: 0.25 };
pass.draw(
    &layer_a,
    &[[-1.0, -1.0], [3.0, -1.0], [-1.0, 3.0]], // classic full-screen triangle
);

// NonCoherent: publish all commits so far into a fresh color snapshot.
// Coherent: a no-op (coherent reads always observe the live target).
pass.barrier();

// The same pass may draw a different `Pipeline` type (its `Pixel` must match the
// color target's texel type).
let layer_b = Layer { tint: 0.75 };
pass.draw(&layer_b, &[[-0.5, -0.5], [0.5, -0.5], [0.0, 0.5]]);

// End the pass; this does not execute any extra draw. The exclusive target borrows are
// returned and the targets can be used again.
let (_color, _depth) = pass.finish();
```

### Public API

| Item | Description |
| --- | --- |
| `FetchMode::Coherent` | `fetch()` reads the live color target at the current fine sample, observing earlier fragments in input-primitive and draw order (including blended results). |
| `FetchMode::NonCoherent` | `fetch()` reads a complete color snapshot taken at pass creation or at the most recent `barrier()`. A finished `draw` does **not** refresh the snapshot; `barrier()` publishes every prior commit. |
| `FragmentResult::Keep(Fragment)` | Commit the fragment: the pipeline's `blend` runs against the **live** old color (when `PixelMode::WRITE`) and the interpolated depth is written (when `DepthMode::write`). |
| `FragmentResult::Discard` | Commit nothing: neither color nor depth is touched, so back layers and depth holes are preserved. |
| `FetchContext::position: [usize; 2]` | Integer fine-sample index `[x, y]` into both targets. |
| `FetchContext::sample: [f32; 2]` | Rasterizer-space fine-sample coordinate at which vertex attributes were interpolated (the same coordinate the legacy fragment stage receives). |
| `FetchContext::depth: f32` | The interpolated depth that would be committed on `Keep`. |
| `FetchContext::fetch() -> Pixel` | Clone of the color attachment at the **current fine sample** only — never an averaged/MSAA-resolved pixel. |
| `FetchPass::new(mode, color: &'a mut C, depth: &'a mut D) -> Result<Self, FetchPassError>` | Create the pass. `C: Target<Texel = Px>`, `D: Target<Texel = f32>`; sizes must be equal and non-zero. |
| `FetchPass::coherent(...)` / `FetchPass::non_coherent(...)` | Convenience constructors. |
| `pass.mode()` / `pass.size()` | Inspect the mode and shared fine-sample size. |
| `pass.draw(&pipeline, vertices)` | Run one draw through the pass. The pipeline must implement `Pipeline<'r, Pixel = C::Texel> + Send + Sync`; the vertex/geometry/depth/blend chain is the one used by `render`. The call joins all parallel row workers before returning. |
| `pass.barrier(&mut self)` | Refresh the `NonCoherent` snapshot from the live color target (no-op for `Coherent`). |
| `pass.finish(self) -> (&'a mut C, &'a mut D)` | End the pass without an extra draw and return the exclusive target borrows. |
| `Pipeline::fetch_fragment(&self, ctx, vs_out) -> FragmentResult<Fragment>` | The context-bearing entry. The default implementation returns `Keep(self.fragment(vs_out))`, so existing pipelines work unchanged through a pass. |

`FetchPassError` is `Empty { color, depth }` (a zero-sized target) or
`SizeMismatch { color, depth }` (the two fine-sample dimensions differ).

### Lifetimes and aliasing

A `FetchPass<'a, C, D>` holds `&'a mut C` and `&'a mut D` for its entire lifetime. While the
pass is alive the color and depth targets are exclusively borrowed by it: the caller cannot
keep or create another writable alias to either target (the Rust borrow checker enforces
this). `FetchPass::finish` consumes the pass and returns the two mutable references; dropping
the pass also ends the borrows. A single pass can drive any number of sequential draws with
different pipelines as long as each pipeline's `Pixel` equals the color target's texel type
(and the targets implement `Send + Sync` for the parallel build).

### Ordering, depth and sampling rules

- **Depth first.** The existing [`DepthMode`] test (`None`, `Less`, `Equal`, `Greater`, with or
  without writes, including `DepthMode::new(test, write)`) rejects occluded samples before
  `fetch_fragment` runs. Equal-depth and no-test behavior is unchanged from `render`.
- **Discard semantics.** `Discard` skips both the blend and the depth write; `Keep` commits
  color (subject to `PixelMode`) and the original interpolated depth together. With color
  writes disabled (`PixelMode::PASS`) but depth enabled, the context entry still runs, so a
  shader can `Discard` to leave depth holes that expose back layers.
- **Coherent order.** For a given fine sample, the owning row worker processes primitives in
  input order across each draw, and draws are sequential and joined; hence coherent fetches see
  exactly the submissions preceding the current fragment in primitive/draw order, including
  blend output. Different fine samples are not serialized against one another: the parallel
  scheduler claims whole rows atomically and assigns each row to exactly one worker.
- **Frozen reads.** In `NonCoherent` mode every `fetch()` reads the snapshot from creation or
  the latest barrier; draw completion alone never publishes. Blend reads the live target in
  both modes.
- **Fine samples and MSAA.** The target buffer dimensions are the fine-sample grid (euc's
  current convention). `AaMode::None` and `AaMode::Msaa { level: 1..=6 }` are accepted on
  fetch draws; when fetch is enabled every depth-passing fine sample is shaded independently
  via `fetch_fragment` — the legacy coarse-grid fragment cache and bilinear resolve are not
  used. Pipelines drawn through the ordinary `Pipeline::render` path keep the original MSAA
  cache behavior exactly.
- **Primitive support.** Triangle lists (`TriangleList`) are the first supported primitive;
  geometry-stage expansion, shared edges, near-plane clipping, multiple draws and row-parallel
  scheduling all follow the same submission order. The serial (`--cfg` unset) and parallel
  (`--cfg feature="par"`) builds produce identical colors, depths, fetch values and fragment
  call counts.

### Verification

- `checks/fetch_target.rs` registers 12 hand-computed cases across the `visibility`, `commit`
  and `samples` groups (at least two cases and four runtime checks per group) via
  `task_support/check.rs`.
- `examples/fetch_layers.rs <output-dir>` renders the barrier-before/after layering scene and
  writes `coherent.ppm` and `noncoherent.ppm` (P6).
- `bash task_support/run.sh target` builds the library and the above artifacts in both serial
  and parallel configurations, runs all checks and the legacy triangle baseline, and compares
  the two builds' PPM output byte-for-byte.

## What is `euc`?

`euc` is a [software-rendering](https://en.wikipedia.org/wiki/Software_rendering)
crate for rendering 3D scenes on the CPU. The API is designed to be clean,
powerful, and heavily leans on Rust's type system to ensure correct usage.

`euc` is fast enough to render simple scenes in real-time and supports
thread-based parallelism to accelerate rendering.

## Features

- Write shaders in Rust (vertex, geometry, fragment and blend shaders)
- Persistent **fetch passes** that let fragment shaders read the color attachment at the
  current fine sample, with `Coherent` (live, submission-order) and `NonCoherent`
  (barrier-published snapshot) modes
- Multithreading support for parallel rendering acceleration
- Many supported primitives and vertex formats (triangle lists, line pairs, etc.)
- N-dimensional textures and samplers (including support for filtering, clamping, tiling, mirroring, etc.)
- Customisable coordinate space (choose compatibility with OpenGL, Vulkan, DirectX, or Metal)
- Built-in support for index buffers
- MSAA (Multi-Sample Anti-Aliasing)

## Why?

Below are a few circumstances in which you might want to use `euc`.

### Learning and experimentation

Modern graphics APIs are complex, verbose beasts. The code required to set them
up properly requires a lot of bureaucratic mumbo jumbo. This problem has only
become worse with the latest iteration of graphics APIs. Vulkan's canonical
['Hello Triangle' example](https://vulkan-tutorial.com/code/16_swap_chain_recreation.cpp)
is, when shader code is included, 994 lines of code. Compare that to `euc`'s 34.
This is obviously not without tradeoff: Vulkan is a powerful modern graphics API
that's designed for high-performance GPGPU on a vast array of hardware while
`euc` is simply a humble software-renderer.

However, for someone new to 3D rendering that wants to explore new techniques
without all of the bureaucratic cruft, `euc` might well serve a useful purpose.

### Static images, pre-renders, and UI

`euc` may not be well-suited to high-performance real-time graphics, but there
are many applications that don't require this. For example,
[Veloren](https://veloren.net/) currently uses `euc` to pre-render 3D item
models as icons to be displayed in-game later.

`euc` is also more than fast enough for soft real-time applications such as UI
rendering, particularly for state-driven UIs that only update when events occur.
In addition, tricky rendering problems like font rasterization become much
simpler to solve on the CPU.

### Embedded

`euc` doesn't require `std` to run. Are you writing a toy OS? Do you want a
pretty UI with a 3D graphics API but you don't want to write your own GPU
drivers? `euc` has you covered, even for simple real-time graphics.

### Testing

`euc` doesn't need a GPU to run. Most servers and CI machines don't have access
to one either. If you want to check the consistency of some rendered output,
`euc` is perfect for the job.

### Unconventional environments

Access to render surfaces for most modern graphics APIs is done through a window
manager or similar such component that manages access to framebuffers. Don't
have access to that because you're writing a 3D command-line game? `euc` might
be what you're looking for. In addition, `euc` uses Rust's type system to allow
rendering to unconventional framebuffer formats. Now you can render to a `char`
buffer!

### Relaxed data access patterns

GPUs are brilliantly fast, but there's a reason that we don't use them for
everything: they're also *heavily* optimised around very specific kinds of data
manipulation. CPUs are more general-purpose and as a result, `euc` allows much
more dynamic access to rendering resources.

## Coordinate System

By default, `euc` uses a left-handed coordinate system with 0-1 z clipping (like
Vulkan). However, both of these properties can be changed independently and
`euc` provides coordinate system constants that correspond to those of common
graphics APIs such as:

- `CoordinateMode::VULKAN`
- `CoordinateMode::OPENGL`
- `CoordinateMode::METAL`
- `CoordinateMode::DIRECTX`

Note that using these constants do not change the coordinates of things like
texture samplers, yet.

## Release Mode

Cargo, by default, compiles Rust code in debug mode. In this mode, very few
optimisations are made upon the code, and as a result the performance of
software rendering tends to suffer. To experience this project with good
performance, make sure to compile with the `--release` flag.

## `no_std`

`euc` can be compiled on platforms that lack standard library support. This
makes it ideal for rendering 3D graphics on embedded devices. You can enable
`no_std` support by disabling the default features and enabling the `libm`
feature in your `Cargo.toml` file like so:

```toml
[dependencies]
euc = { version = "x.y.z", default-features = false, features = ["libm"] }
```

## Goals

- Support programmable shaders written in Rust.

- Support common pipeline features such as texture samplers, multiple rendering
  passes, uniform data, etc.

- Simple, elegant API that scales well and doesn't get in the way.

- Correctness, where doing so doesn't significantly compromise performance.

## Non-Goals

- Extreme optimisation (although obvious low-hanging fruit will be picked).

- Compliance/compatibility with an existing API (i.e: OpenGL).

## License

`euc` is distributed under either of:

- Apache License, Version 2.0, (LICENSE-APACHE or http://www.apache.org/licenses/LICENSE-2.0)

- MIT license (LICENSE-MIT or http://opensource.org/licenses/MIT)

at the discretion of the user.

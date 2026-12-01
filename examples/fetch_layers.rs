//! Fetch-pass layering demo.
//!
//! Renders the same three draw sequence twice into fresh targets: once with a
//! [`FetchMode::Coherent`](euc::FetchMode::Coherent) pass and once with a
//! [`FetchMode::NonCoherent`](euc::FetchMode::NonCoherent) pass, and writes the results as
//! P6 PPM images (`coherent.ppm` and `noncoherent.ppm`) into the directory given as the first
//! argument.
//!
//! The sequence deliberately places the visible mode difference *before* a barrier:
//!
//! 1. A warm "back wall" triangle is drawn opaquely.
//! 2. A full-screen material layer composites `ctx.fetch()` with a cyan tint. In the coherent
//!    pass the fetch reads the wall's committed color inside the wall footprint; in the
//!    non-coherent pass it reads the creation snapshot (the clear color) everywhere.
//! 3. A barrier publishes all prior commits for the non-coherent snapshot.
//! 4. A small yellow accent triangle is drawn on top; after the barrier both modes fetch the
//!    same live state there, so that region matches between the two images.
//!
//! Build/run (offline, via the task harness):
//! ```sh
//! rustc --edition=2021 --extern euc=.build/seq/libeuc.rlib \
//!   -L dependency=.build/seq examples/fetch_layers.rs -o .build/seq/example
//! .build/seq/example .build/seq/images
//! ```

use std::path::Path;

use euc::{
    Buffer2d, DepthMode, FetchContext, FetchMode, FetchPass, FragmentResult, Pipeline, PixelMode,
    Texture, TriangleList, Unit, WeightedSum,
};

const W: usize = 120;
const H: usize = 120;

/// A linear RGB color used as both the color-target texel and the fragment type.
#[derive(Clone, Copy)]
struct Rgb([f32; 3]);

impl Rgb {
    fn new(r: f32, g: f32, b: f32) -> Self {
        Self([r, g, b])
    }
    fn channel(self, i: usize) -> f32 {
        self.0[i]
    }
}

// Euc requires fragment types to be interpolatable (the legacy MSAA resolve uses it); the
// fetch path shades every fine sample directly, but the bound still has to be satisfied.
impl WeightedSum for Rgb {
    fn weighted_sum<const N: usize>(values: [Self; N], weights: [f32; N]) -> Self {
        let mut out = [0.0f32; 3];
        for (value, weight) in values.iter().zip(weights.iter()) {
            for i in 0..3 {
                out[i] += value.0[i] * weight;
            }
        }
        Rgb(out)
    }
}

/// A pipeline whose context entry composites the fetched color with a uniform tint.
struct CompositePipe {
    z: f32,
    tint: Rgb,
    /// Weight of the new tint; `1.0` paints the tint outright.
    tint_weight: f32,
}

impl CompositePipe {
    fn paint(z: f32, tint: Rgb) -> Self {
        Self {
            z,
            tint,
            tint_weight: 1.0,
        }
    }
    fn composite(z: f32, tint: Rgb, tint_weight: f32) -> Self {
        Self {
            z,
            tint,
            tint_weight,
        }
    }
}

impl<'r> Pipeline<'r> for CompositePipe {
    type Vertex = [f32; 2];
    type VertexData = Unit;
    type Primitives = TriangleList;
    type Fragment = Rgb;
    type Pixel = Rgb;

    fn pixel_mode(&self) -> PixelMode {
        PixelMode::WRITE
    }
    fn depth_mode(&self) -> DepthMode {
        DepthMode::LESS_WRITE
    }

    fn vertex(&self, pos: &[f32; 2]) -> ([f32; 4], Unit) {
        // Default VULKAN coordinate mode: left-handed, y-down, z clip 0..=1.
        ([pos[0], pos[1], self.z, 1.0], Unit)
    }

    // The legacy entry is only used if this pipeline is driven through `Pipeline::render`;
    // the fetch pass always calls `fetch_fragment`.
    fn fragment(&self, _: Unit) -> Rgb {
        self.tint
    }

    // The fragment produced by `fetch_fragment` is already the final composited color, so the
    // blend stage is a replace. The blend still reads the live target old color inside euc.
    fn blend(&self, _old: Rgb, new: Rgb) -> Rgb {
        new
    }

    fn fetch_fragment<'a>(
        &self,
        ctx: &mut FetchContext<'a, Rgb>,
        _vertex_data: Unit,
    ) -> FragmentResult<Rgb> {
        let previous = ctx.fetch();
        let w = self.tint_weight;
        let composed = Rgb([
            previous.channel(0) * (1.0 - w) + self.tint.channel(0) * w,
            previous.channel(1) * (1.0 - w) + self.tint.channel(1) * w,
            previous.channel(2) * (1.0 - w) + self.tint.channel(2) * w,
        ]);
        FragmentResult::Keep(composed)
    }
}

/// The warm back-wall triangle (screen footprint: left edge and bottom-left diagonal).
fn wall_triangle() -> [[f32; 2]; 3] {
    [[-1.2, -1.2], [0.6, -1.2], [-1.2, 1.2]]
}

/// The classic full-screen NDC triangle covering every fine sample.
fn fullscreen_triangle() -> [[f32; 2]; 3] {
    [[-1.0, -1.0], [3.0, -1.0], [-1.0, 3.0]]
}

/// A small accent triangle in the top-right of the screen.
///
/// Vertex order is chosen so its winding survives euc's default back-face culling in the
/// default VULKAN coordinate mode.
fn accent_triangle() -> [[f32; 2]; 3] {
    [[0.17, 0.92], [0.58, 0.17], [0.92, 0.92]]
}

fn render_mode(mode: FetchMode) -> Buffer2d<Rgb> {
    let clear = Rgb::new(0.05, 0.07, 0.15); // dark navy
    let mut color = Buffer2d::fill([W, H], clear);
    let mut depth = Buffer2d::fill([W, H], 1.0f32);

    let mut pass = FetchPass::new(mode, &mut color, &mut depth).expect("targets have equal non-zero sizes");

    // Draw 1: opaque warm wall, far depth.
    let wall = CompositePipe::paint(0.80, Rgb::new(0.90, 0.28, 0.16));
    pass.draw(&wall, &wall_triangle());

    // Draw 2: full-screen fetch composite with a cyan material, nearer depth.
    // This is where Coherent and NonCoherent reads diverge (no barrier yet).
    let layer = CompositePipe::composite(0.35, Rgb::new(0.20, 0.80, 0.95), 0.55);
    pass.draw(&layer, &fullscreen_triangle());

    // Publish all prior commits; refreshes the NonCoherent snapshot only.
    pass.barrier();

    // Draw 3: small post-barrier yellow accent, nearest depth.
    let accent = CompositePipe::composite(0.15, Rgb::new(1.00, 0.82, 0.20), 0.60);
    pass.draw(&accent, &accent_triangle());

    // End the pass (releasing its exclusive borrows) and return the owned color target.
    pass.finish();
    color
}

fn to_byte(value: f32) -> u8 {
    (value.clamp(0.0, 1.0) * 255.0).round() as u8
}

fn write_ppm(path: &Path, image: &Buffer2d<Rgb>) {
    let mut bytes = Vec::with_capacity(16 + W * H * 3);
    bytes.extend_from_slice(format!("P6\n{W} {H}\n255\n").as_bytes());
    for y in 0..H {
        for x in 0..W {
            let c = image.read([x, y]);
            bytes.push(to_byte(c.channel(0)));
            bytes.push(to_byte(c.channel(1)));
            bytes.push(to_byte(c.channel(2)));
        }
    }
    std::fs::write(path, bytes).expect("failed to write PPM output");
}

fn main() {
    let out_dir = std::env::args()
        .nth(1)
        .expect("usage: fetch_layers <output-directory>");
    let out = Path::new(&out_dir);
    std::fs::create_dir_all(out).expect("failed to create output directory");

    let coherent = render_mode(FetchMode::Coherent);
    let noncoherent = render_mode(FetchMode::NonCoherent);

    let coherent_path = out.join("coherent.ppm");
    let noncoherent_path = out.join("noncoherent.ppm");
    write_ppm(&coherent_path, &coherent);
    write_ppm(&noncoherent_path, &noncoherent);

    // Report a couple of hand-picked samples so the mode difference is visible in logs too.
    let sample = |img: &Buffer2d<Rgb>, x: usize, y: usize| {
        let c = img.read([x, y]);
        format!("({:3},{:3}) = ({:.3},{:.3},{:.3})", x, y, c.channel(0), c.channel(1), c.channel(2))
    };
    println!("fetch_layers: wrote {}", coherent_path.display());
    println!("fetch_layers: wrote {}", noncoherent_path.display());
    println!("  coherent    wall region [20,100]: {}", sample(&coherent, 20, 100));
    println!("  noncoherent wall region [20,100]: {}", sample(&noncoherent, 20, 100));
    println!("  coherent    background  [110,10]: {}", sample(&coherent, 110, 10));
    println!("  noncoherent background  [110,10]: {}", sample(&noncoherent, 110, 10));
    println!("  coherent    accent      [95, 30]: {}", sample(&coherent, 95, 30));
    println!("  noncoherent accent      [95, 30]: {}", sample(&noncoherent, 95, 30));
}

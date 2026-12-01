//! Runtime checks for the persistent [`euc::FetchPass`] API.
//!
//! Registered through `task_support/runner.rs` via `TaskCase`/`Checks` from
//! `task_support/check.rs`. The sequences below are tiny hand-computed primitive streams
//! (full-screen triangles, a shared-edge quad and a near-plane-crossing triangle); the expected
//! sample sets and values were derived from the rasterizer's integer barycentric rule and then
//! verified to be identical under the serial and parallel euc builds (the runner is compiled and
//! executed once per build by `task_support/run.sh`).

use crate::check::{Checks, TaskCase};
use euc::{
    primitives::PrimitiveKind, AaMode, Buffer2d, DepthMode, FetchMode, FetchPass, FragmentResult,
    PixelMode, Pipeline, Target, Texture, TriangleList, Unit,
};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Mutex;

// ---------------------------------------------------------------------------
// Shared recording pipeline
// ---------------------------------------------------------------------------

#[derive(Clone, Copy, Debug)]
struct FRec {
    x: usize,
    y: usize,
    depth: f32,
    fetched: f32,
    vs: f32,
}

struct Rec {
    calls: AtomicUsize,
    legacy_calls: AtomicUsize,
    discards: AtomicUsize,
    keeps: AtomicUsize,
    geom: AtomicUsize,
    blends: AtomicUsize,
    recs: Mutex<Vec<FRec>>,
}

impl Rec {
    fn new() -> Self {
        Self {
            calls: AtomicUsize::new(0),
            legacy_calls: AtomicUsize::new(0),
            discards: AtomicUsize::new(0),
            keeps: AtomicUsize::new(0),
            geom: AtomicUsize::new(0),
            blends: AtomicUsize::new(0),
            recs: Mutex::new(Vec::new()),
        }
    }
    fn take_recs(&self) -> Vec<FRec> {
        self.recs.lock().unwrap().clone()
    }
    fn calls(&self) -> usize {
        self.calls.load(Ordering::Relaxed)
    }
    fn legacy_calls(&self) -> usize {
        self.legacy_calls.load(Ordering::Relaxed)
    }
    fn discards(&self) -> usize {
        self.discards.load(Ordering::Relaxed)
    }
    fn keeps(&self) -> usize {
        self.keeps.load(Ordering::Relaxed)
    }
    fn geom(&self) -> usize {
        self.geom.load(Ordering::Relaxed)
    }
    fn blends(&self) -> usize {
        self.blends.load(Ordering::Relaxed)
    }
}

#[derive(Clone, Copy)]
enum Shade {
    /// Always Keep(`value`); the context fetch is still recorded.
    Const,
    /// Keep the fetched color.
    FetchKeep,
    /// Keep `value`; the context fetch is recorded.
    FetchConst,
    /// Keep the interpolated vertex data.
    Vertex,
    /// Discard samples with `(x + y) % 2 == 0`, otherwise Keep(`value`).
    CheckerDiscard,
    /// Discard samples on even `x` columns, otherwise Keep(`value`).
    EvenXDiscard,
}

#[derive(Clone, Copy)]
enum BlendKind {
    Replace,
    Add,
}

struct Pipe {
    rec: Rec,
    dm: DepthMode,
    pm: PixelMode,
    aa: AaMode,
    shade: Shade,
    blend: BlendKind,
    value: f32,
    double_geom: bool,
    /// `(copy_z, copy_value)` applied to the geometry-expanded copy.
    copy: Option<(f32, f32)>,
    /// NDC x offset applied to every vertex of the geometry-expanded copy.
    shift_x: f32,
}

impl Pipe {
    fn new(shade: Shade, dm: DepthMode, pm: PixelMode, blend: BlendKind, value: f32) -> Self {
        Self {
            rec: Rec::new(),
            dm,
            pm,
            aa: AaMode::None,
            shade,
            blend,
            value,
            double_geom: false,
            copy: None,
            shift_x: 0.0,
        }
    }
    fn with_aa(mut self, aa: AaMode) -> Self {
        self.aa = aa;
        self
    }
    fn with_geometry_copy(mut self, shift_x: f32, copy: (f32, f32)) -> Self {
        self.double_geom = true;
        self.shift_x = shift_x;
        self.copy = Some(copy);
        self
    }
}

impl<'r> Pipeline<'r> for Pipe {
    type Vertex = [f32; 4];
    type VertexData = f32;
    type Primitives = TriangleList;
    type Fragment = f32;
    type Pixel = f32;

    fn pixel_mode(&self) -> PixelMode {
        self.pm
    }
    fn depth_mode(&self) -> DepthMode {
        self.dm
    }
    fn aa_mode(&self) -> AaMode {
        self.aa
    }

    fn vertex(&self, v: &[f32; 4]) -> ([f32; 4], f32) {
        // [ndc_x, ndc_y, depth, layer_value]
        ([v[0], v[1], v[2], 1.0], v[3])
    }

    fn geometry<O>(
        &self,
        prim: <TriangleList as PrimitiveKind<f32>>::Primitive,
        mut output: O,
    ) where
        O: FnMut(<TriangleList as PrimitiveKind<f32>>::Primitive),
    {
        self.rec.geom.fetch_add(1, Ordering::Relaxed);
        output(prim);
        if self.double_geom {
            let mut copy = prim;
            let (copy_z, copy_value) = self.copy.unwrap();
            for vertex in &mut copy {
                vertex.0[0] += self.shift_x;
                vertex.0[2] = copy_z;
                vertex.1 = copy_value;
            }
            output(copy);
        }
    }

    fn fragment(&self, v: f32) -> f32 {
        self.rec.legacy_calls.fetch_add(1, Ordering::Relaxed);
        v
    }

    fn blend(&self, old: f32, new: f32) -> f32 {
        self.rec.blends.fetch_add(1, Ordering::Relaxed);
        match self.blend {
            BlendKind::Replace => new,
            BlendKind::Add => old + new,
        }
    }

    fn fetch_fragment<'a>(
        &self,
        ctx: &mut euc::FetchContext<'a, f32>,
        vs: f32,
    ) -> FragmentResult<f32> {
        self.rec.calls.fetch_add(1, Ordering::Relaxed);
        let fetched = ctx.fetch();
        self.rec.recs.lock().unwrap().push(FRec {
            x: ctx.position[0],
            y: ctx.position[1],
            depth: ctx.depth,
            fetched,
            vs,
        });

        match self.shade {
            Shade::Const | Shade::FetchConst => FragmentResult::Keep(self.value),
            Shade::FetchKeep => FragmentResult::Keep(fetched),
            Shade::Vertex => FragmentResult::Keep(vs),
            Shade::CheckerDiscard => {
                if (ctx.position[0] + ctx.position[1]) % 2 == 0 {
                    self.rec.discards.fetch_add(1, Ordering::Relaxed);
                    FragmentResult::Discard
                } else {
                    self.rec.keeps.fetch_add(1, Ordering::Relaxed);
                    FragmentResult::Keep(self.value)
                }
            }
            Shade::EvenXDiscard => {
                if ctx.position[0] % 2 == 0 {
                    self.rec.discards.fetch_add(1, Ordering::Relaxed);
                    FragmentResult::Discard
                } else {
                    self.rec.keeps.fetch_add(1, Ordering::Relaxed);
                    FragmentResult::Keep(self.value)
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// A second, distinct pipeline type that does NOT override fetch_fragment.
// Through a FetchPass it exercises the default context entry, which delegates to the legacy
// fragment entry (the compatibility path for existing pipelines).
// ---------------------------------------------------------------------------

struct DefaultPipe {
    calls: AtomicUsize,
    value: f32,
    z: f32,
}

impl DefaultPipe {
    fn new(value: f32, z: f32) -> Self {
        Self {
            calls: AtomicUsize::new(0),
            value,
            z,
        }
    }
    fn calls(&self) -> usize {
        self.calls.load(Ordering::Relaxed)
    }
}

impl<'r> Pipeline<'r> for DefaultPipe {
    type Vertex = [f32; 2];
    type VertexData = Unit;
    type Primitives = TriangleList;
    type Fragment = f32;
    type Pixel = f32;

    fn depth_mode(&self) -> DepthMode {
        DepthMode::LESS_WRITE
    }

    fn vertex(&self, pos: &[f32; 2]) -> ([f32; 4], Unit) {
        ([pos[0], pos[1], self.z, 1.0], Unit)
    }

    fn fragment(&self, _: Unit) -> f32 {
        self.calls.fetch_add(1, Ordering::Relaxed);
        self.value
    }

    fn blend(&self, _old: f32, new: f32) -> f32 {
        new
    }
}

// ---------------------------------------------------------------------------
// Geometry helpers and assertion utilities
// ---------------------------------------------------------------------------

const EPS: f32 = 1e-5;

fn near(a: f32, b: f32) -> bool {
    (a - b).abs() <= EPS
}

/// The classic NDC full-screen triangle; under euc's default VULKAN coordinate mode it covers
/// every integer fine sample of the target.
fn fs_tri(z: f32, value: f32) -> [[f32; 4]; 3] {
    [
        [-1.0, -1.0, z, value],
        [3.0, -1.0, z, value],
        [-1.0, 3.0, z, value],
    ]
}

/// The same full-screen triangle for pipelines whose vertex is `[f32; 2]` and carry z in the
/// pipeline state.
fn fs_tri2() -> [[f32; 2]; 3] {
    [[-1.0, -1.0], [3.0, -1.0], [-1.0, 3.0]]
}

fn flatten(tris: &[[[f32; 4]; 3]]) -> Vec<[f32; 4]> {
    tris.iter().flat_map(|t| t.iter().copied()).collect()
}

fn count_near(buf: &Buffer2d<f32>, w: usize, h: usize, target: f32) -> usize {
    buf.raw()
        .iter()
        .take(w * h)
        .filter(|v| near(**v, target))
        .count()
}

fn positions_sorted(recs: &[FRec]) -> Vec<(usize, usize)> {
    let mut p: Vec<(usize, usize)> = recs.iter().map(|r| (r.x, r.y)).collect();
    p.sort();
    p.dedup();
    p
}

fn all_positions(w: usize, h: usize) -> Vec<(usize, usize)> {
    let mut p = Vec::with_capacity(w * h);
    for y in 0..h {
        for x in 0..w {
            p.push((x, y));
        }
    }
    p.sort();
    p
}

// ---------------------------------------------------------------------------
// visibility group
// ---------------------------------------------------------------------------

fn case_coherent_prior_draw(c: &mut Checks) {
    let (w, h) = (8usize, 8usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    let back = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.25,
    );
    pass.draw(&back, &fs_tri(0.8, 0.25));

    let front = Pipe::new(
        Shade::FetchKeep,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.0,
    );
    pass.draw(&front, &fs_tri(0.3, 0.0));

    let (cr, dr) = pass.finish();

    c.check(back.rec.calls() == n, "coherent: back draw shades every fine sample");
    c.check(front.rec.calls() == n, "coherent: front draw shades every fine sample");
    c.check(back.rec.blends() == n && front.rec.blends() == n, "coherent: both draws blend each kept sample");

    let frecs = front.rec.take_recs();
    c.check(frecs.len() == n, "coherent: exactly one fetch record per front sample");
    c.check(
        positions_sorted(&frecs) == all_positions(w, h),
        "coherent: context positions cover the whole fine-sample grid",
    );
    c.check(
        frecs.iter().all(|r| near(r.fetched, 0.25)),
        "coherent: front fetch sees the committed back color (including blend)",
    );
    c.check(
        frecs.iter().all(|r| near(r.depth, 0.3)),
        "coherent: context exposes the interpolated front depth",
    );

    c.check(count_near(cr, w, h, 0.25) == n, "coherent: final color is the fetched back color everywhere");
    c.check(count_near(dr, w, h, 0.3) == n, "coherent: final depth is the nearer front depth everywhere");
    c.check(near(cr.read([0, 0]), 0.25) && near(dr.read([0, 0]), 0.3), "coherent: corner sample values");
    c.check(near(cr.read([7, 7]), 0.25) && near(dr.read([7, 7]), 0.3), "coherent: far corner sample values");
}

fn case_noncoherent_snapshot_barrier(c: &mut Checks) {
    let (w, h) = (6usize, 6usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::non_coherent(&mut color, &mut depth).unwrap();
    c.check(pass.mode() == FetchMode::NonCoherent, "noncoherent: mode accessor");
    c.check(pass.size() == [w, h], "noncoherent: size accessor");

    let a = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.25,
    );
    pass.draw(&a, &fs_tri(0.8, 0.25));

    // B fetches through the frozen creation snapshot (clear color 0) but writes 0.5 live.
    let b = Pipe::new(
        Shade::FetchConst,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.5,
    );
    pass.draw(&b, &fs_tri(0.3, 0.5));
    let b_recs = b.rec.take_recs();
    c.check(b.rec.calls() == n, "barrier: B shades all samples");
    c.check(b_recs.iter().all(|r| near(r.fetched, 0.0)), "barrier: pre-barrier fetch reads the creation snapshot");
    c.check(b_recs.iter().all(|r| near(r.depth, 0.3)), "barrier: B depth is interpolated");

    // The draw above must not refresh the snapshot; the barrier publishes A and B.
    pass.barrier();

    let cpipe = Pipe::new(
        Shade::FetchKeep,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.0,
    );
    pass.draw(&cpipe, &fs_tri(0.2, 0.0));
    let c_recs = cpipe.rec.take_recs();
    c.check(cpipe.rec.calls() == n, "barrier: C shades all samples");
    c.check(c_recs.iter().all(|r| near(r.fetched, 0.5)), "barrier: post-barrier fetch reads the published live color");
    c.check(c_recs.iter().all(|r| near(r.depth, 0.2)), "barrier: C depth is interpolated");

    let (cr, dr) = pass.finish();
    c.check(count_near(cr, w, h, 0.5) == n, "barrier: final color is B's committed 0.5");
    c.check(count_near(dr, w, h, 0.2) == n, "barrier: final depth is C's 0.2");
    c.check(a.rec.blends() == n && b.rec.blends() == n && cpipe.rec.blends() == n, "barrier: every draw ran its blend stage");
}

fn case_creation_validation(c: &mut Checks) {
    // Size mismatch.
    let mut color_bad = Buffer2d::fill([3usize, 4], 7.0f32);
    let mut depth_bad = Buffer2d::fill([4usize, 4], 9.0f32);
    let err = FetchPass::new(FetchMode::Coherent, &mut color_bad, &mut depth_bad).err();
    match err {
        Some(euc::FetchPassError::SizeMismatch { color, depth }) => {
            c.check(color == [3, 4] && depth == [4, 4], "creation: size-mismatch error reports both sizes");
        }
        other => c.check(false, &format!("creation: expected SizeMismatch, got {other:?}")),
    }
    c.check(color_bad.raw().iter().all(|v| *v == 7.0), "creation: failed mismatch leaves color target untouched");
    c.check(depth_bad.raw().iter().all(|v| *v == 9.0), "creation: failed mismatch leaves depth target untouched");

    // Zero dimension on the color target.
    let mut color_zero = Buffer2d::fill([0usize, 4], 0.0f32);
    let mut depth_ok = Buffer2d::fill([4usize, 4], 1.0f32);
    let err = FetchPass::coherent(&mut color_zero, &mut depth_ok).err();
    c.check(
        matches!(err, Some(euc::FetchPassError::Empty { color: [0, 4], depth: [4, 4] })),
        "creation: zero color dimension is an Empty error",
    );

    // Zero dimension on the depth target.
    let mut color_ok = Buffer2d::fill([4usize, 4], 0.0f32);
    let mut depth_zero = Buffer2d::fill([4usize, 0], 1.0f32);
    let err = FetchPass::non_coherent(&mut color_ok, &mut depth_zero).err();
    c.check(
        matches!(err, Some(euc::FetchPassError::Empty { color: [4, 4], depth: [4, 0] })),
        "creation: zero depth dimension is an Empty error",
    );

    // Successful creation, use, and finish returning the exclusive borrows.
    let mut color = Buffer2d::fill([4usize, 4], 0.0f32);
    let mut depth = Buffer2d::fill([4usize, 4], 1.0f32);
    let pass = FetchPass::new(FetchMode::Coherent, &mut color, &mut depth).unwrap();
    c.check(pass.mode() == FetchMode::Coherent && pass.size() == [4, 4], "creation: valid pass reports mode and size");
    let (cr, dr) = pass.finish();
    cr.write(2, 3, 1.0);
    dr.write(2, 3, 0.5);
    c.check(cr.read([2, 3]) == 1.0 && dr.read([2, 3]) == 0.5, "creation: finish returns usable target borrows");
}

// ---------------------------------------------------------------------------
// commit group
// ---------------------------------------------------------------------------

/// Two full-screen primitives in one draw with additive blending.
///
/// Hand reference (5x5, initial color 0, depth 1):
/// - primitive 1: z=0.30, layer 0.25. Depth passes (0.30 < 1); additive blend writes
///   0 + 0.25 = 0.25; a coherent fetch at this moment reads 0.0 (nothing committed yet).
/// - primitive 2: z=0.25, layer 0.50. Depth passes (0.25 < 0.30); additive blend reads the
///   LIVE old color 0.25 and writes 0.75; a coherent fetch reads 0.25 (primitive 1's blend).
/// - NonCoherent fetches always read the creation snapshot (0.0), while blending stays live.
fn additive_layer_sequence(c: &mut Checks, mode: FetchMode) {
    let (w, h) = (5usize, 5usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::new(mode, &mut color, &mut depth).unwrap();

    let tris = [fs_tri(0.30, 0.25), fs_tri(0.25, 0.50)];
    let verts = flatten(&tris);
    let pipe = Pipe::new(
        Shade::Vertex,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Add,
        0.0,
    );
    pass.draw(&pipe, &verts);

    let recs = pipe.rec.take_recs();
    c.check(pipe.rec.calls() == 2 * n, &format!("{mode:?}: both primitives shade every sample ({})", pipe.rec.calls()));
    c.check(pipe.rec.blends() == 2 * n, &format!("{mode:?}: additive blend runs for every kept fragment"));
    c.check(recs.len() == 2 * n, &format!("{mode:?}: two fetch records per fine sample"));

    // Count records per sample position: each sample is covered by both full-screen primitives.
    let mut per_sample = [0usize; 25];
    for r in &recs {
        per_sample[r.y * w + r.x] += 1;
    }
    c.check(per_sample.iter().all(|k| *k == 2), &format!("{mode:?}: every sample has exactly two primitive records"));

    let (cr, dr) = pass.finish();
    c.check(count_near(cr, w, h, 0.75) == n, &format!("{mode:?}: live additive blends produce 0.25+0.50=0.75"));
    c.check(count_near(dr, w, h, 0.25) == n, &format!("{mode:?}: nearest primitive's depth is committed"));

    // Split records by the per-primitive interpolated depth tags.
    let p1: Vec<&FRec> = recs.iter().filter(|r| near(r.depth, 0.30)).collect();
    let p2: Vec<&FRec> = recs.iter().filter(|r| near(r.depth, 0.25)).collect();
    c.check(p1.len() == n && p2.len() == n, &format!("{mode:?}: depth tags split the two primitives"));

    match mode {
        FetchMode::Coherent => {
            c.check(p1.iter().all(|r| near(r.fetched, 0.0)), "coherent commit: first primitive fetches the initial color 0");
            c.check(p2.iter().all(|r| near(r.fetched, 0.25)), "coherent commit: second primitive fetches the first's blended 0.25");
            // Ordering sanity: within each sample the z-nearer record is the later commit.
            c.check(
                p2.iter().all(|r| near(r.vs, 0.50)) && p1.iter().all(|r| near(r.vs, 0.25)),
                "coherent commit: interpolated layer values match each primitive",
            );
        }
        FetchMode::NonCoherent => {
            c.check(p1.iter().all(|r| near(r.fetched, 0.0)), "noncoherent commit: first primitive reads frozen snapshot 0");
            c.check(p2.iter().all(|r| near(r.fetched, 0.0)), "noncoherent commit: second primitive still reads frozen snapshot 0");
            c.check(
                count_near(cr, w, h, 0.75) == n,
                "noncoherent commit: blending nevertheless reads the live old color",
            );
        }
    }
}

fn case_blend_vs_frozen(c: &mut Checks) {
    additive_layer_sequence(c, FetchMode::Coherent);
    additive_layer_sequence(c, FetchMode::NonCoherent);
}

fn case_discard_holes(c: &mut Checks) {
    let (w, h) = (8usize, 8usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // Back layer: opaque 0.10 at z=0.9.
    let back = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.10,
    );
    pass.draw(&back, &fs_tri(0.9, 0.10));

    // Front layer at z=0.2: checkerboard discard on even-parity samples.
    let front = Pipe::new(
        Shade::CheckerDiscard,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.90,
    );
    pass.draw(&front, &fs_tri(0.2, 0.90));

    let (cr, dr) = pass.finish();

    c.check(back.rec.calls() == n && back.rec.blends() == n, "discard: back layer fully committed");
    c.check(front.rec.calls() == n, "discard: front entry runs for every depth-passing sample");
    c.check(front.rec.discards() == 32 && front.rec.keeps() == 32, "discard: exactly 32 checker samples discarded/kept");
    c.check(front.rec.blends() == 32, "discard: only Keep samples reach the blend stage");

    c.check(count_near(cr, w, h, 0.10) == 32, "discard: 32 holes retain the back color");
    c.check(count_near(cr, w, h, 0.90) == 32, "discard: 32 kept samples hold the front color");
    c.check(count_near(dr, w, h, 0.9) == 32, "discard: holes do not occupy depth (back depth remains)");
    c.check(count_near(dr, w, h, 0.2) == 32, "discard: kept samples commit the interpolated front depth");

    c.check(near(cr.read([0, 0]), 0.10) && near(dr.read([0, 0]), 0.9), "discard: (0,0) even parity is a hole");
    c.check(near(cr.read([1, 0]), 0.90) && near(dr.read([1, 0]), 0.2), "discard: (1,0) odd parity is kept");
    c.check(near(cr.read([7, 7]), 0.10) && near(dr.read([7, 7]), 0.9), "discard: (7,7) parity 14 is a hole");
    c.check(near(cr.read([4, 3]), 0.90) && near(dr.read([4, 3]), 0.2), "discard: (4,3) parity 7 is kept");
}

fn case_depth_only_output(c: &mut Checks) {
    let (w, h) = (6usize, 6usize);
    let n = w * h;
    let sentinel = 0.37f32;
    let mut color = Buffer2d::fill([w, h], sentinel);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // Color write disabled, depth write enabled: the entry must still run.
    let back = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::PASS,
        BlendKind::Replace,
        1.0,
    );
    pass.draw(&back, &fs_tri(0.8, 1.0));

    let front = Pipe::new(
        Shade::EvenXDiscard,
        DepthMode::LESS_WRITE,
        PixelMode::PASS,
        BlendKind::Replace,
        0.9,
    );
    pass.draw(&front, &fs_tri(0.3, 0.9));
    let frecs = front.rec.take_recs();

    let (cr, dr) = pass.finish();

    c.check(back.rec.calls() == n, "depth-only: back entry runs with color disabled");
    c.check(back.rec.blends() == 0, "depth-only: no blend when pixel mode is PASS");
    c.check(front.rec.calls() == n, "depth-only: front entry runs with color disabled");
    c.check(front.rec.discards() == 18 && front.rec.keeps() == 18, "depth-only: 18 even-x discards / 18 keeps on 6x6");
    c.check(front.rec.blends() == 0, "depth-only: front never blends");
    c.check(frecs.len() == n && frecs.iter().all(|r| near(r.fetched, sentinel)), "depth-only: fetch still reads the color attachment");

    c.check(cr.raw().iter().all(|v| near(*v, sentinel)), "depth-only: color target is never modified");
    let even_x_depth_kept_back = (0..h).all(|y| (0..w).step_by(2).all(|x| near(dr.read([x, y]), 0.8)));
    let odd_x_depth_front = (0..h).all(|y| (1..w).step_by(2).all(|x| near(dr.read([x, y]), 0.3)));
    c.check(even_x_depth_kept_back, "depth-only: discarded even columns preserve the back depth 0.8");
    c.check(odd_x_depth_front, "depth-only: kept odd columns commit front depth 0.3");
    c.check(near(dr.read([0, 0]), 0.8) && near(dr.read([5, 5]), 0.3), "depth-only: corner depth spot checks");
}

// ---------------------------------------------------------------------------
// samples group
// ---------------------------------------------------------------------------

fn case_depth_occlusion_and_equal(c: &mut Checks) {
    let (w, h) = (6usize, 6usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // Near layer at z=0.3 with LESS_WRITE: passes against the clear depth 1.0 and owns depth.
    let near_pipe = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.50,
    );
    pass.draw(&near_pipe, &fs_tri(0.30, 0.50));

    // Far layer at z=0.7 with the same LESS rule: 0.7 < 0.3 is false at every sample, so the
    // depth gate rejects it BEFORE the context entry (and before blend).
    let far_pipe = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.90,
    );
    pass.draw(&far_pipe, &fs_tri(0.70, 0.90));

    // Equal-depth rule with EQUAL_WRITE: z=0.30 compares equal to the stored 0.30 and passes.
    let equal_pipe = Pipe::new(
        Shade::Const,
        DepthMode::EQUAL_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.80,
    );
    pass.draw(&equal_pipe, &fs_tri(0.30, 0.80));

    let (cr, dr) = pass.finish();

    c.check(near_pipe.rec.calls() == n, "depth gate: near layer reaches the entry at every sample");
    c.check(near_pipe.rec.blends() == n, "depth gate: near layer blends");
    c.check(far_pipe.rec.calls() == 0, "depth gate: occluded far layer never reaches the fetch entry");
    c.check(far_pipe.rec.blends() == 0, "depth gate: occluded far layer never blends");
    c.check(equal_pipe.rec.calls() == n, "depth rule: Equal accepts the same depth");
    c.check(equal_pipe.rec.blends() == n, "depth rule: equal-depth fragment commits its color");
    c.check(count_near(cr, w, h, 0.80) == n, "depth gate: equal layer replaces the near color");
    c.check(count_near(dr, w, h, 0.30) == n, "depth gate: committed depth stays the shared 0.30");
    c.check(!cr.raw().iter().any(|v| near(*v, 0.90)), "depth gate: the rejected far color 0.90 never appears");
}

fn case_mixed_pipeline_types(c: &mut Checks) {
    let (w, h) = (6usize, 6usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // First draw: a different pipeline type with no fetch_fragment override. The pass must use
    // the default context entry, which delegates to its legacy fragment.
    let plain = DefaultPipe::new(0.30, 0.8);
    pass.draw(&plain, &fs_tri2());
    c.check(plain.calls() == n, "mixed pipelines: default fetch entry delegates to fragment per sample");

    // Second draw on the same pass with the recording context pipeline; it must observe the
    // first (different) pipeline's committed color.
    let fetch = Pipe::new(
        Shade::FetchKeep,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.0,
    );
    pass.draw(&fetch, &fs_tri(0.3, 0.0));
    let recs = fetch.rec.take_recs();

    c.check(fetch.rec.calls() == n, "mixed pipelines: second distinct pipeline shades all samples");
    c.check(recs.len() == n && recs.iter().all(|r| near(r.fetched, 0.30)), "mixed pipelines: fetch sees the other pipeline's layer");
    let (cr, dr) = pass.finish();
    c.check(count_near(cr, w, h, 0.30) == n, "mixed pipelines: final color is the fetched layer");
    c.check(count_near(dr, w, h, 0.3) == n, "mixed pipelines: depth follows the second draw");
}

fn case_msaa_levels_per_sample(c: &mut Checks) {
    let (w, h) = (7usize, 5usize);
    let n = w * h;
    let levels: [AaMode; 7] = [
        AaMode::None,
        AaMode::Msaa { level: 1 },
        AaMode::Msaa { level: 2 },
        AaMode::Msaa { level: 3 },
        AaMode::Msaa { level: 4 },
        AaMode::Msaa { level: 5 },
        AaMode::Msaa { level: 6 },
    ];

    for aa in levels {
        let mut color = Buffer2d::fill([w, h], 0.0f32);
        let mut depth = Buffer2d::fill([w, h], 1.0f32);
        let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();
        let pipe = Pipe::new(
            Shade::Const,
            DepthMode::NONE,
            PixelMode::WRITE,
            BlendKind::Replace,
            1.0,
        )
        .with_aa(aa);
        pass.draw(&pipe, &fs_tri(0.5, 1.0));
        let recs = pipe.rec.take_recs();
        let label = match aa {
            AaMode::None => "None".to_string(),
            AaMode::Msaa { level } => format!("Msaa{level}"),
            _ => "Other".to_string(),
        };
        c.check(pipe.rec.calls() == n, &format!("samples {label}: fetch entry called once per fine sample ({})", pipe.rec.calls()));
        c.check(recs.len() == n, &format!("samples {label}: one context record per fine sample"));
        c.check(
            positions_sorted(&recs) == all_positions(w, h),
            &format!("samples {label}: every fine sample position is shaded independently"),
        );
        let (cr, _dr) = pass.finish();
        c.check(count_near(cr, w, h, 1.0) == n, &format!("samples {label}: all fine samples committed"));
    }

    // The legacy render path keeps its coarse MSAA fragment cache and must NOT call the
    // context entry (it has no fetch pass here).
    let mut color = Buffer2d::fill([8usize, 8], 0.0f32);
    let mut depth = Buffer2d::fill([8usize, 8], 1.0f32);
    let legacy = Pipe::new(
        Shade::Const,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.5,
    )
    .with_aa(AaMode::Msaa { level: 2 });
    legacy.render(&fs_tri(0.5, 0.5), &mut color, &mut depth);
    c.check(legacy.rec.legacy_calls() > 0, "legacy MSAA render still invokes the old fragment entry");
    c.check(
        legacy.rec.legacy_calls() < 64,
        &format!("legacy MSAA level=2 keeps the coarse cache ({} fragment calls vs 64 fine samples)", legacy.rec.legacy_calls()),
    );
    c.check(legacy.rec.calls() == 0, "legacy render never calls the context-bearing entry");
    c.check(count_near(&color, 8, 8, 0.5) == 64, "legacy MSAA render still resolves a full image");
}

fn case_small_target_parallel(c: &mut Checks) {
    for &(w, h) in &[(1usize, 1usize), (2, 2), (4, 3), (3, 5), (6, 20)] {
        let n = w * h;
        let mut color = Buffer2d::fill([w, h], 0.0f32);
        let mut depth = Buffer2d::fill([w, h], 1.0f32);
        let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

        let back = Pipe::new(
            Shade::Const,
            DepthMode::LESS_WRITE,
            PixelMode::WRITE,
            BlendKind::Replace,
            0.25,
        );
        pass.draw(&back, &fs_tri(0.9, 0.25));

        let front = Pipe::new(
            Shade::CheckerDiscard,
            DepthMode::LESS_WRITE,
            PixelMode::WRITE,
            BlendKind::Replace,
            0.75,
        );
        pass.draw(&front, &fs_tri(0.2, 0.75));
        let frecs = front.rec.take_recs();

        // Hand enumeration of the checker rule.
        let expected_discard = (0..h)
            .flat_map(|y| (0..w).map(move |x| (x, y)))
            .filter(|(x, y)| (x + y) % 2 == 0)
            .count();
        let expected_keep = n - expected_discard;

        c.check(back.rec.calls() == n, &format!("small {w}x{h}: back covers every sample"));
        c.check(front.rec.calls() == n, &format!("small {w}x{h}: front covers every sample under row scheduling"));
        c.check(
            front.rec.discards() == expected_discard && front.rec.keeps() == expected_keep,
            &format!("small {w}x{h}: checker partition matches hand enumeration (discard {})", front.rec.discards()),
        );
        c.check(
            frecs.iter().all(|r| near(r.fetched, 0.25)),
            &format!("small {w}x{h}: coherent fetch across the two draws sees the back layer"),
        );

        let (cr, dr) = pass.finish();
        let back_color_count = count_near(cr, w, h, 0.25);
        let front_color_count = count_near(cr, w, h, 0.75);
        c.check(back_color_count == expected_discard && front_color_count == expected_keep,
            &format!("small {w}x{h}: color partition {back_color_count}/{front_color_count}"));
        let back_depth_count = (0..n).filter(|i| near(dr.raw()[*i], 0.9)).count();
        let front_depth_count = (0..n).filter(|i| near(dr.raw()[*i], 0.2)).count();
        c.check(back_depth_count == expected_discard && front_depth_count == expected_keep,
            &format!("small {w}x{h}: depth partition {back_depth_count}/{front_depth_count}"));
    }
}

fn case_geometry_expansion(c: &mut Checks) {
    let (w, h) = (8usize, 8usize);
    let n = w * h;
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // Oversized input triangle (screen edges land ~4px outside the grid). The geometry stage
    // emits it twice:
    //   original  : z=0.80, layer 0.25 (covers all 64 samples)
    //   copy      : shifted +0.5 NDC x (~2 screen px), z=0.30, layer 0.75 (still covers all 64)
    let big: [[f32; 4]; 3] = [
        [-2.0, -2.0, 0.8, 0.25],
        [4.0, -2.0, 0.8, 0.25],
        [-2.0, 4.0, 0.8, 0.25],
    ];
    let pipe = Pipe::new(
        Shade::Vertex,
        DepthMode::LESS_WRITE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.0,
    )
    .with_geometry_copy(0.5, (0.30, 0.75));
    pass.draw(&pipe, &big);

    let recs = pipe.rec.take_recs();
    c.check(pipe.rec.geom() == 1, "geometry: the single input primitive passes through geometry once");
    c.check(pipe.rec.calls() == 2 * n, &format!("geometry: two expanded primitives shade all samples ({})", pipe.rec.calls()));
    c.check(recs.len() == 2 * n, "geometry: two records per fine sample");

    let original: Vec<&FRec> = recs.iter().filter(|r| near(r.depth, 0.8)).collect();
    let copy: Vec<&FRec> = recs.iter().filter(|r| near(r.depth, 0.3)).collect();
    c.check(original.len() == n && copy.len() == n, "geometry: depth tags separate original and expanded copy");
    c.check(original.iter().all(|r| near(r.fetched, 0.0)), "geometry order: original fetches the empty target");
    c.check(
        copy.iter().all(|r| near(r.fetched, 0.25)),
        "geometry order: expanded copy fetches the original's committed 0.25 in submission order",
    );
    c.check(
        original.iter().all(|r| near(r.vs, 0.25)) && copy.iter().all(|r| near(r.vs, 0.75)),
        "geometry: expanded copy carries its own interpolated layer data",
    );

    let (cr, dr) = pass.finish();
    c.check(count_near(cr, w, h, 0.75) == n, "geometry: later expanded copy wins the color everywhere");
    c.check(count_near(dr, w, h, 0.3) == n, "geometry: nearer expanded copy owns the depth everywhere");
    c.check(pipe.rec.blends() == 2 * n, "geometry: both expanded primitives go through blend");
}

fn case_shared_edge_quad(c: &mut Checks) {
    let (w, h) = (8usize, 8usize);
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();

    // Full viewport quad split along the screen anti-diagonal x + y = 8:
    // A (first) covers {x+y >= 8} (28 samples, 7 shared edge samples);
    // B (second) covers {x+y <= 8} (43 samples, the same 7 edge samples).
    let quad = [
        [
            [-1.0, -1.0, 0.5, 0.25],
            [1.0, -1.0, 0.5, 0.25],
            [1.0, 1.0, 0.5, 0.25],
        ],
        [
            [-1.0, -1.0, 0.5, 0.75],
            [1.0, 1.0, 0.5, 0.75],
            [-1.0, 1.0, 0.5, 0.75],
        ],
    ];
    let pipe = Pipe::new(
        Shade::Vertex,
        DepthMode::NONE,
        PixelMode::WRITE,
        BlendKind::Replace,
        0.0,
    );
    pass.draw(&pipe, &flatten(&quad));

    let recs = pipe.rec.take_recs();
    c.check(pipe.rec.calls() == 71, &format!("shared edge: 28 + 43 fragment calls (edge sampled twice), got {}", pipe.rec.calls()));
    c.check(pipe.rec.blends() == 71, "shared edge: every coverage call blends");

    let mut counts = [0usize; 64];
    for r in &recs {
        counts[r.y * w + r.x] += 1;
    }
    let mut doubled: Vec<(usize, usize)> = (0..h)
        .flat_map(|y| (0..w).map(move |x| (x, y)))
        .filter(|&(x, y)| counts[y * w + x] == 2)
        .collect();
    let mut expected_edge = vec![(1, 7), (2, 6), (3, 5), (4, 4), (5, 3), (6, 2), (7, 1)];
    doubled.sort();
    expected_edge.sort();
    c.check(doubled == expected_edge, "shared edge: exactly the seven anti-diagonal samples are covered by both triangles");
    c.check((0..64).filter(|i| counts[*i] == 1).count() == 57, "shared edge: the other 57 samples are covered once");

    let (cr, _dr) = pass.finish();
    // A-only region is x + y >= 9 (21 samples) and keeps A's 0.25.
    c.check(count_near(cr, w, h, 0.25) == 21, "shared edge: A-only region retains the first triangle's color");
    c.check(count_near(cr, w, h, 0.75) == 43, "shared edge: B-only plus the shared edge take the later triangle's color");
    c.check(near(cr.read([7, 7]), 0.25) && near(cr.read([7, 6]), 0.25) && near(cr.read([6, 7]), 0.25), "shared edge: deep A-only corners are 0.25");
    c.check(near(cr.read([0, 0]), 0.75) && near(cr.read([0, 7]), 0.75) && near(cr.read([7, 0]), 0.75), "shared edge: deep B-only corners are 0.75");
    c.check(near(cr.read([4, 4]), 0.75) && near(cr.read([1, 7]), 0.75) && near(cr.read([7, 1]), 0.75), "shared edge: later primitive wins the shared edge in submission order");
}

fn case_cross_near_plane(c: &mut Checks) {
    let (w, h) = (8usize, 8usize);
    // Screen-space triangle with vertices (0,8) z=-1 and (0,0)/(8,8) z=+1. The VULKAN clip
    // range is 0..=1; the hand-derived interpolated depth is z(x,y) = 1 - (y-x)/4. Samples with
    // y-x >= 5 have z < 0 and are clipped before the fragment entry; y-x == 4 gives z == 0
    // and is accepted (inclusive clip). Coverage without clipping is the 36 samples y >= x.
    let tri = [[
        [-1.0, -1.0, -1.0, 1.0],
        [1.0, -1.0, 1.0, 1.0],
        [-1.0, 1.0, 1.0, 1.0],
    ]];
    let mut color = Buffer2d::fill([w, h], 0.0f32);
    let mut depth = Buffer2d::fill([w, h], 1.0f32);
    let mut pass = FetchPass::coherent(&mut color, &mut depth).unwrap();
    let pipe = Pipe::new(
        Shade::Vertex,
        DepthMode::NONE,
        PixelMode::WRITE,
        BlendKind::Replace,
        1.0,
    );
    pass.draw(&pipe, &flatten(&tri));

    let recs = pipe.rec.take_recs();
    let mut expected: Vec<(usize, usize)> = (0..h)
        .flat_map(|y| (0..w).map(move |x| (x, y)))
        .filter(|&(x, y)| y >= x && y - x <= 4)
        .collect();
    expected.sort();
    c.check(pipe.rec.calls() == 30, &format!("near plane: 36 covered minus 6 clipped = 30 entries, got {}", pipe.rec.calls()));
    c.check(positions_sorted(&recs) == expected, "near plane: entry positions match the hand-derived clipped set");
    c.check(recs.iter().all(|r| r.depth >= -1e-6 && r.depth <= 1.0 + 1e-6), "near plane: every shaded depth is inside the clip range");

    let z_at = |x: usize, y: usize| -> Option<f32> {
        recs.iter().find(|r| r.x == x && r.y == y).map(|r| r.depth)
    };
    c.check(z_at(0, 4).map_or(false, |z| near(z, 0.0)), "near plane: (0,4) sits exactly on the z=0 clip boundary and is shaded");
    c.check(z_at(0, 3).map_or(false, |z| near(z, 0.25)), "near plane: (0,3) interpolated depth is 0.25");
    c.check(z_at(7, 7).map_or(false, |z| near(z, 1.0)), "near plane: (7,7) interpolated depth is 1.0");
    c.check(z_at(0, 5).is_none() && z_at(0, 7).is_none() && z_at(2, 7).is_none(), "near plane: negative-z samples never reach the entry");

    let (cr, _dr) = pass.finish();
    c.check(count_near(cr, w, h, 1.0) == 30, "near plane: exactly the 30 surviving samples are colored");
    c.check(near(cr.read([0, 7]), 0.0) && near(cr.read([0, 5]), 0.0) && near(cr.read([2, 7]), 0.0), "near plane: clipped holes keep the clear color");
}

// ---------------------------------------------------------------------------
// Registration consumed by task_support/runner.rs
// ---------------------------------------------------------------------------

pub static CASES: &[TaskCase] = &[
    TaskCase { group: "visibility", name: "coherent_prior_draw_visible", run: case_coherent_prior_draw },
    TaskCase { group: "visibility", name: "noncoherent_snapshot_barrier", run: case_noncoherent_snapshot_barrier },
    TaskCase { group: "visibility", name: "creation_validation_and_borrow", run: case_creation_validation },
    TaskCase { group: "commit", name: "live_blend_vs_frozen_fetch", run: case_blend_vs_frozen },
    TaskCase { group: "commit", name: "discard_checker_holes", run: case_discard_holes },
    TaskCase { group: "commit", name: "depth_only_output", run: case_depth_only_output },
    TaskCase { group: "commit", name: "depth_occlusion_and_equal", run: case_depth_occlusion_and_equal },
    TaskCase { group: "commit", name: "mixed_pipeline_types_default_entry", run: case_mixed_pipeline_types },
    TaskCase { group: "samples", name: "msaa_levels_per_fine_sample", run: case_msaa_levels_per_sample },
    TaskCase { group: "samples", name: "small_target_parallel_scheduling", run: case_small_target_parallel },
    TaskCase { group: "samples", name: "geometry_expansion_order", run: case_geometry_expansion },
    TaskCase { group: "samples", name: "shared_edge_quad_order", run: case_shared_edge_quad },
    TaskCase { group: "samples", name: "cross_near_plane_clip", run: case_cross_near_plane },
];

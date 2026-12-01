//! Persistent color-fetch passes.
//!
//! A [`FetchPass`] owns exclusive mutable borrows of a color target and a depth target for its
//! whole lifetime and lets a [`Pipeline`] run its context-bearing fragment entry
//! [`Pipeline::fetch_fragment`](crate::Pipeline::fetch_fragment) for every depth-passing fine
//! sample. The entry receives a [`FetchContext`] exposing the current fine-sample position, the
//! rasterizer-space fine-sample coordinate, the interpolated depth and a [`FetchContext::fetch`]
//! read of the color attachment at the current fine sample.
//!
//! The commit semantics are:
//!
//! 1. The regular [`DepthMode`] test rejects occluded samples before the fragment entry runs.
//! 2. [`FragmentResult::Discard`] commits nothing: neither color nor depth is touched.
//! 3. [`FragmentResult::Keep`] commits the interpolated depth (when the depth mode writes) and
//!    blends the returned fragment with the *live* color target through
//!    [`Pipeline::blend`](crate::Pipeline::blend), exactly like the legacy render path.
//!
//! Fetch visibility is controlled by [`FetchMode`]:
//!
//! - [`FetchMode::Coherent`] reads the color at the current fine sample as committed by earlier
//!   fragments in input-primitive and draw order (including blended results). Different fine
//!   samples are never serialized with respect to each other: the parallel scheduler distributes
//!   deterministic row chunks across workers and each row belongs to exactly one chunk/worker, so
//!   per-sample commit order is the global primitive/draw order. The serial build walks the same
//!   chunk plan, guaranteeing identical results to the parallel build.
//! - [`FetchMode::NonCoherent`] reads a complete snapshot of the color target taken at pass
//!   creation or at the most recent [`FetchPass::barrier`]. A draw completing does **not**
//!   refresh the snapshot; only a barrier publishes all commits made before it. Blend always
//!   reads the live target regardless of the fetch mode.

use crate::{
    pipeline::{vertex_stream, DepthMode, Pipeline},
    primitives::PrimitiveKind,
    rasterizer::{Blitter, Rasterizer},
    texture::Target,
};
use alloc::vec::Vec;
use core::{borrow::Borrow, marker::PhantomData};

/// Height (in fine samples) of each deterministic row chunk.
///
/// The serial and parallel fetch drivers iterate the *same* chunk plan. Chunking the row
/// range keeps the rasterizer's candidate enumeration (its small-bounds fast path and the
/// exact-edge row ranges) identical between the serial and parallel builds; the parallel
/// build only distributes the same chunks across worker threads.
const FETCH_CHUNK_ROWS: usize = 4;

/// The ordering model used by a [`FetchPass`] for [`FetchContext::fetch`] reads.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum FetchMode {
    /// Fetch reads the live color target at the current fine sample.
    ///
    /// Commits from earlier input primitives and earlier draws are visible at the same fine
    /// sample in submission order, including the results of blending.
    Coherent,
    /// Fetch reads a frozen full-color snapshot.
    ///
    /// The snapshot is taken when the pass is created and refreshed by
    /// [`FetchPass::barrier`]. Finishing a draw does not refresh it.
    NonCoherent,
}

/// The result of a context-bearing fragment entry.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FragmentResult<F> {
    /// Shade the sample and commit the fragment through the pipeline's blend stage together
    /// with the interpolated depth (subject to the pipeline's modes).
    Keep(F),
    /// Discard the sample: no color blend and no depth write happen.
    Discard,
}

/// An error returned by [`FetchPass::new`] (and the `coherent`/`non_coherent` constructors).
///
/// Construction never runs a shader and never modifies either target; on error the borrowed
/// targets are left untouched.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum FetchPassError {
    /// At least one of the two targets has a zero-sized dimension.
    Empty {
        /// Reported `[width, height]` of the color target.
        color: [usize; 2],
        /// Reported `[width, height]` of the depth target.
        depth: [usize; 2],
    },
    /// The color and depth targets have different fine-sample dimensions.
    SizeMismatch {
        /// Reported `[width, height]` of the color target.
        color: [usize; 2],
        /// Reported `[width, height]` of the depth target.
        depth: [usize; 2],
    },
}

impl core::fmt::Display for FetchPassError {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        match self {
            FetchPassError::Empty { color, depth } => write!(
                f,
                "fetch pass requires non-zero targets, got color {color:?} and depth {depth:?}"
            ),
            FetchPassError::SizeMismatch { color, depth } => write!(
                f,
                "fetch pass requires color and depth fine-sample sizes to match, got color {color:?} and depth {depth:?}"
            ),
        }
    }
}

/// The per-fragment context passed to [`Pipeline::fetch_fragment`].
///
/// The context is valid only for the duration of that single fragment invocation.
pub struct FetchContext<'a, Px> {
    /// The integer fine-sample index `[x, y]` into the color and depth targets.
    pub position: [usize; 2],
    /// The fine-sample coordinate in rasterizer screen space (`x`/`y` as `f32`) at which the
    /// vertex attributes were interpolated. This is the same coordinate the legacy fragment
    /// stage receives.
    pub sample: [f32; 2],
    /// The interpolated depth at this fine sample (the depth value submitted on [`Keep`]).
    pub depth: f32,
    fetch_reader: &'a dyn Fn(usize, usize) -> Px,
}

impl<'a, Px: Clone> FetchContext<'a, Px> {
    pub(crate) fn new(
        position: [usize; 2],
        sample: [f32; 2],
        depth: f32,
        fetch_reader: &'a dyn Fn(usize, usize) -> Px,
    ) -> Self {
        Self {
            position,
            sample,
            depth,
            fetch_reader,
        }
    }

    /// Read the color attachment at the **current fine sample**.
    ///
    /// The value is a clone of the color target texel at [`FetchContext::position`]; no
    /// averaging or MSAA resolve is ever performed. In [`FetchMode::Coherent`] the read observes
    /// the live target (including earlier committed blends); in [`FetchMode::NonCoherent`] it
    /// observes the snapshot published at pass creation or the last barrier.
    #[inline]
    pub fn fetch(&self) -> Px {
        (self.fetch_reader)(self.position[0], self.position[1])
    }
}

/// A persistent fetch-enabled render pass.
///
/// The pass exclusively borrows its color and depth targets for its lifetime: while a
/// [`FetchPass`] exists, the targets cannot be borrowed mutably (or otherwise aliased) by the
/// caller. Use [`FetchPass::finish`] to give the borrows back.
///
/// Multiple different [`Pipeline`]s may be drawn with the same pass via [`FetchPass::draw`];
/// only their [`Pipeline::Pixel`] type must match the color target's texel type.
pub struct FetchPass<'a, C, D>
where
    C: Target,
    D: Target<Texel = f32>,
{
    color: &'a mut C,
    depth: &'a mut D,
    mode: FetchMode,
    size: [usize; 2],
    snapshot: Option<Vec<C::Texel>>,
}

fn read_snapshot<C>(color: &C, size: [usize; 2]) -> Vec<C::Texel>
where
    C: Target,
    C::Texel: Clone,
{
    let mut snapshot = Vec::with_capacity(size[0] * size[1]);
    for y in 0..size[1] {
        for x in 0..size[0] {
            snapshot.push(color.read([x, y]));
        }
    }
    snapshot
}

impl<'a, C, D> FetchPass<'a, C, D>
where
    C: Target,
    D: Target<Texel = f32>,
{
    /// Create a fetch pass with the given ordering mode.
    ///
    /// The color and depth targets must report the same non-zero fine-sample size. Otherwise
    /// [`FetchPassError`] is returned without running any shader or modifying the targets.
    pub fn new(
        mode: FetchMode,
        color: &'a mut C,
        depth: &'a mut D,
    ) -> Result<Self, FetchPassError>
    where
        C::Texel: Clone,
    {
        let color_size = color.size();
        let depth_size = depth.size();
        if color_size[0] == 0 || color_size[1] == 0 || depth_size[0] == 0 || depth_size[1] == 0 {
            return Err(FetchPassError::Empty {
                color: color_size,
                depth: depth_size,
            });
        }
        if color_size != depth_size {
            return Err(FetchPassError::SizeMismatch {
                color: color_size,
                depth: depth_size,
            });
        }

        let snapshot = match mode {
            FetchMode::NonCoherent => Some(read_snapshot(color, color_size)),
            FetchMode::Coherent => None,
        };

        Ok(Self {
            color,
            depth,
            mode,
            size: color_size,
            snapshot,
        })
    }

    /// Create a [`FetchMode::Coherent`] pass.
    pub fn coherent(color: &'a mut C, depth: &'a mut D) -> Result<Self, FetchPassError>
    where
        C::Texel: Clone,
    {
        Self::new(FetchMode::Coherent, color, depth)
    }

    /// Create a [`FetchMode::NonCoherent`] pass.
    pub fn non_coherent(color: &'a mut C, depth: &'a mut D) -> Result<Self, FetchPassError>
    where
        C::Texel: Clone,
    {
        Self::new(FetchMode::NonCoherent, color, depth)
    }

    /// The fetch ordering mode of this pass.
    #[inline]
    pub fn mode(&self) -> FetchMode {
        self.mode
    }

    /// The shared fine-sample size `[width, height]` of the pass targets.
    #[inline]
    pub fn size(&self) -> [usize; 2] {
        self.size
    }

    /// Publish all commits made by draws before this call.
    ///
    /// For a [`FetchMode::NonCoherent`] pass this replaces the frozen color snapshot with a
    /// fresh copy of the live color target, so subsequent [`FetchContext::fetch`] calls observe
    /// every commit from earlier draws (and earlier primitives within those draws). For a
    /// [`FetchMode::Coherent`] pass this is a no-op because coherent fetches always read the
    /// live target.
    ///
    /// A draw itself never refreshes the snapshot.
    pub fn barrier(&mut self)
    where
        C::Texel: Clone,
    {
        if self.mode == FetchMode::NonCoherent {
            self.snapshot = Some(read_snapshot(self.color, self.size));
        }
    }

    /// Finish the pass and return the exclusive borrows of the color and depth targets.
    ///
    /// This does not execute any additional draw; it only ends the pass and releases the
    /// borrows. Any snapshot storage is dropped.
    pub fn finish(self) -> (&'a mut C, &'a mut D) {
        (self.color, self.depth)
    }
}

impl<'a, C, D> FetchPass<'a, C, D>
where
    C: Target + Send + Sync,
    D: Target<Texel = f32> + Send + Sync,
    C::Texel: Clone + Send + Sync,
{
    /// Draw a stream of vertices through `pipeline` into this pass's targets.
    ///
    /// The pipeline's geometry stage, triangle rasterizer, depth rules and blend stage are the
    /// same chain used by [`Pipeline::render`]; the only difference is that every depth-passing
    /// fine sample invokes [`Pipeline::fetch_fragment`] with a [`FetchContext`].
    ///
    /// The call is synchronous: when it returns, every fragment of the draw has been committed
    /// and (in the parallel build) all worker rows have joined.
    pub fn draw<'r, Pipe, S, V>(&mut self, pipeline: &Pipe, vertices: S)
    where
        Pipe: Pipeline<'r, Pixel = C::Texel> + Send + Sync,
        S: IntoIterator<Item = V>,
        V: Borrow<Pipe::Vertex>,
    {
        // Expand the geometry-expanded vertex stream once. Both builds replay the same
        // deterministic row-chunk plan below, so rasterizer enumeration is identical.
        let vertices = vertex_stream(pipeline, vertices).collect::<Vec<_>>();
        let size = self.size;
        let write_pixels = pipeline.pixel_mode().write;
        let depth_mode = pipeline.depth_mode();
        let snapshot = self.snapshot.as_deref();
        let color = &*self.color;
        let depth = &*self.depth;

        let chunks: Vec<[usize; 2]> = (0..size[1])
            .step_by(FETCH_CHUNK_ROWS)
            .map(|y0| [y0, (y0 + FETCH_CHUNK_ROWS).min(size[1])])
            .collect();

        #[cfg(not(feature = "par"))]
        {
            for [y0, y1] in chunks {
                unsafe {
                    render_fetch_inner(
                        pipeline,
                        vertices.iter().cloned(),
                        ([0, y0], [size[0], y1]),
                        size,
                        color,
                        depth,
                        snapshot,
                        write_pixels,
                        depth_mode,
                    );
                }
            }
        }

        #[cfg(feature = "par")]
        render_fetch_par(
            pipeline,
            &vertices,
            &chunks,
            size,
            color,
            depth,
            snapshot,
            write_pixels,
            depth_mode,
        );
    }
}

struct FetchBlitter<'a, 'r, Pipe, C, D>
where
    Pipe: Pipeline<'r>,
    C: Target,
    D: Target<Texel = f32>,
{
    write_pixels: bool,
    depth_mode: DepthMode,

    tgt_min: [usize; 2],
    tgt_max: [usize; 2],
    tgt_size: [usize; 2],

    pipeline: &'a Pipe,
    color: &'a C,
    depth: &'a D,
    snapshot: Option<&'a [Pipe::Pixel]>,
    primitive_count: u64,

    _lifetime: PhantomData<&'r ()>,
}

impl<'a, 'r, Pipe, C, D> Blitter<Pipe::VertexData> for FetchBlitter<'a, 'r, Pipe, C, D>
where
    Pipe: Pipeline<'r> + Send + Sync,
    C: Target<Texel = Pipe::Pixel> + Send + Sync,
    D: Target<Texel = f32> + Send + Sync,
    Pipe::Pixel: Clone + Send + Sync,
{
    fn target_size(&self) -> [usize; 2] {
        self.tgt_size
    }
    fn target_min(&self) -> [usize; 2] {
        self.tgt_min
    }
    fn target_max(&self) -> [usize; 2] {
        self.tgt_max
    }

    #[inline]
    fn begin_primitive(&mut self) {
        self.primitive_count = self.primitive_count.wrapping_add(1);
    }

    #[inline]
    unsafe fn test_fragment(&mut self, x: usize, y: usize, z: f32) -> bool {
        // Same depth rule as the legacy blitter: the test runs before the fragment entry.
        if let Some(test) = self.depth_mode.test {
            let old_z = self.depth.read_exclusive_unchecked(x, y);
            z.partial_cmp(&old_z) == Some(test)
        } else {
            true
        }
    }

    #[inline]
    unsafe fn emit_fragment<F: FnMut(f32, f32) -> Pipe::VertexData>(
        &mut self,
        x: usize,
        y: usize,
        mut get_v_data: F,
        z: f32,
    ) {
        // Interpolate vertex data exactly as the legacy per-sample (AaMode::None) path does.
        let vertex_data = get_v_data(x as f32, y as f32);

        // The reader is a plain closure over the per-row-owned target references / snapshot.
        // It never aliases another row: the parallel scheduler assigns each row to exactly one
        // worker, and this blitter only ever touches its own row band.
        let size_x = self.tgt_size[0];
        let snapshot = self.snapshot;
        let color = self.color;
        let reader = move |rx: usize, ry: usize| -> Pipe::Pixel {
            if let Some(snapshot) = snapshot {
                snapshot[ry * size_x + rx].clone()
            } else {
                color.read_exclusive_unchecked(rx, ry)
            }
        };

        let result = {
            let mut ctx = FetchContext::new(
                [x, y],
                [x as f32, y as f32],
                z,
                &reader as &dyn Fn(usize, usize) -> Pipe::Pixel,
            );
            self.pipeline.fetch_fragment(&mut ctx, vertex_data)
        };

        match result {
            // Discard: neither color nor depth is committed, so later layers (or later
            // primitives) still see the previous contents.
            FragmentResult::Discard => {}
            FragmentResult::Keep(fragment) => {
                if self.depth_mode.write {
                    self.depth.write_exclusive_unchecked(x, y, z);
                }

                if self.write_pixels {
                    // Blend always observes the live color target's old texel, even when the
                    // fetch reads a frozen NonCoherent snapshot.
                    let old_pixel = self.color.read_exclusive_unchecked(x, y);
                    let blended = self.pipeline.blend(old_pixel, fragment);
                    self.color.write_exclusive_unchecked(x, y, blended);
                }
            }
        }
    }
}

#[cfg(feature = "par")]
fn render_fetch_par<'r, Pipe, C, D>(
    pipeline: &Pipe,
    vertices: &[([f32; 4], Pipe::VertexData)],
    chunks: &[[usize; 2]],
    tgt_size: [usize; 2],
    color: &C,
    depth: &D,
    snapshot: Option<&[Pipe::Pixel]>,
    write_pixels: bool,
    depth_mode: DepthMode,
) where
    Pipe: Pipeline<'r> + Send + Sync,
    C: Target<Texel = Pipe::Pixel> + Send + Sync,
    D: Target<Texel = f32> + Send + Sync,
    Pipe::Pixel: Clone + Send + Sync,
{
    use core::sync::atomic::{AtomicUsize, Ordering};
    use std::thread;

    let threads = std::thread::available_parallelism()
        .map(|cpu| cpu.into())
        .unwrap_or(1usize)
        .max(1);
    let cursor = AtomicUsize::new(0);
    let worker_count = threads.min(chunks.len()).max(1);

    std::thread::scope(|scope| {
        for _ in 0..worker_count {
            scope.spawn(|| {
                loop {
                    // Claim a deterministic row chunk. Chunks are disjoint row bands and each
                    // chunk is processed by exactly one worker, so per-sample commit order is
                    // the input/draw order while different chunks run in parallel.
                    let idx = cursor.fetch_add(1, Ordering::Relaxed);
                    let Some(&[y0, y1]) = chunks.get(idx) else {
                        break;
                    };
                    unsafe {
                        render_fetch_inner(
                            pipeline,
                            vertices.iter().cloned(),
                            ([0, y0], [tgt_size[0], y1]),
                            tgt_size,
                            color,
                            depth,
                            snapshot,
                            write_pixels,
                            depth_mode,
                        );
                    }
                }
            });
        }
    });
}

/// Run the fetch blitter over one row band (the whole target in the serial build).
unsafe fn render_fetch_inner<'r, Pipe, S, C, D>(
    pipeline: &Pipe,
    fetch_vertex: S,
    (tgt_min, tgt_max): ([usize; 2], [usize; 2]),
    tgt_size: [usize; 2],
    color: &C,
    depth: &D,
    snapshot: Option<&[Pipe::Pixel]>,
    write_pixels: bool,
    depth_mode: DepthMode,
) where
    Pipe: Pipeline<'r> + Send + Sync,
    S: Iterator<Item = ([f32; 4], Pipe::VertexData)>,
    C: Target<Texel = Pipe::Pixel> + Send + Sync,
    D: Target<Texel = f32> + Send + Sync,
    Pipe::Pixel: Clone + Send + Sync,
{
    for i in 0..2 {
        if write_pixels {
            assert!(
                tgt_min[i] <= color.size()[i] && tgt_max[i] <= color.size()[i],
                "fetch color band out of bounds at axis {i}"
            );
        }
        if depth_mode.uses_depth() {
            assert!(
                tgt_min[i] <= depth.size()[i] && tgt_max[i] <= depth.size()[i],
                "fetch depth band out of bounds at axis {i}"
            );
        }
    }

    let principal_x = depth.preferred_axes().map_or(true, |[a, _]| a == 0);

    let blitter = FetchBlitter::<Pipe, C, D> {
        write_pixels,
        depth_mode,
        tgt_min,
        tgt_max,
        tgt_size,
        pipeline,
        color,
        depth,
        snapshot,
        primitive_count: 0,
        _lifetime: PhantomData,
    };

    <<Pipe::Primitives as PrimitiveKind<Pipe::VertexData>>::Rasterizer>::default().rasterize(
        fetch_vertex,
        principal_x,
        pipeline.coordinate_mode(),
        pipeline.rasterizer_config(),
        blitter,
    );
}

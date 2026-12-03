//! Incremental block-linear update segments.
//!
//! Tiling an entire mip chain just to upload a few changed ground-texture
//! blocks is wasteful. This module maps arbitrary pixel rectangles of an
//! already existing block-linear surface to a sparse list of
//! [`WriteSegment`]s: each segment is a byte offset into the combined tiled
//! surface plus the exact bytes that the transfer queue should write there.
//!
//! Bytes that are not covered by a returned segment (holes inside a mip,
//! alignment padding, untouched mip levels, and untouched array layers) are
//! simply not written, so the previous contents of video memory are preserved.
//!
//! # Constraints
//!
//! * Only 2D textures and 2D array textures (`depth == 1`) are supported.
//! * Rectangles are given in pixels and must line up with the format's pixel
//!   block grid (`BlockDim`, e.g. 1x1 for RGBA8 and 4x4 for BCn). The left and
//!   top edges must always be block aligned. The right and bottom edges must
//!   also be block aligned unless they reach the right/bottom edge of the mip,
//!   in which case the partial tail block is allowed.
//! * The source of a region is independent linear memory for exactly that
//!   rectangle. `pitch` is the byte stride between source rows and may be
//!   larger than the effective row size; the unused tail of each pitch row is
//!   never read.
//! * When several regions in one batch overlap, the region that appears later
//!   in the slice wins for every shared target byte.
//! * Adjacent final writes are merged into one segment. Merging never crosses
//!   bytes that no region writes, so padding and gaps stay untouched.
//!
//! The whole descriptor and every region are validated and all target offsets
//! are computed before any result is returned. The implementation only allocates
//! memory proportional to the supplied dirty bytes and the produced segments;
//! it never allocates a copy of the whole texture to diff against.
//!
//! # Example
//!
//! ```rust,no_run
//! use tegra_swizzle::surface::BlockDim;
//! use tegra_swizzle::update::{TextureDescription, UpdateRegion, build_update_segments};
//!
//! let desc = TextureDescription {
//!     width: 19,
//!     height: 9,
//!     depth: 1,
//!     block_dim: BlockDim::uncompressed(),
//!     block_height_mip0: None,
//!     bytes_per_pixel: 4,
//!     mipmap_count: 3,
//!     layer_count: 2,
//! };
//!
//! let patch = [0xABu8; 16 * 8 * 4];
//! let regions = [UpdateRegion {
//!     layer: 0,
//!     mip: 0,
//!     x: 0,
//!     y: 0,
//!     width: 16,
//!     height: 8,
//!     pitch: 16 * 4,
//!     data: &patch,
//! }];
//!
//! let segments = build_update_segments(&desc, &regions).unwrap();
//! for segment in &segments {
//!     // Hand `segment.offset` and `segment.data` to the transfer queue.
//!     assert!(segment.offset + segment.data.len() <= 6144);
//! }
//! ```
use alloc::collections::BinaryHeap;
use alloc::vec;
use alloc::vec::Vec;
use core::fmt;

use crate::arrays::align_layer_size;
use crate::blockdepth::{block_depth, mip_block_depth};
use crate::blockheight::mip_block_height;
use crate::surface::BlockDim;
use crate::swizzle::{linear_to_swizzled_offset, swizzled_mip_size};
use crate::{div_round_up, BlockHeight};

/// Description of an existing Tegra block-linear texture surface.
///
/// The fields use the same meaning and units as the parameters of
/// [`crate::surface::swizzle_surface`]: `width` and `height` are the base mip
/// dimensions in pixels, `block_dim` describes the pixel block of the format
/// (1x1 for uncompressed formats, 4x4 for BCn), and `bytes_per_pixel` is the
/// byte size of one pixel or one compressed block respectively.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct TextureDescription {
    /// Base mip width in pixels.
    pub width: u32,
    /// Base mip height in pixels.
    pub height: u32,
    /// Base mip depth in pixels. Must be `1` for the 2D update interface.
    pub depth: u32,
    /// Pixel block dimensions of the format.
    pub block_dim: BlockDim,
    /// Block height for mip 0, or `None` to infer it from the dimensions.
    pub block_height_mip0: Option<BlockHeight>,
    /// Bytes per pixel for uncompressed formats, or bytes per compressed block.
    pub bytes_per_pixel: u32,
    /// Number of mip levels.
    pub mipmap_count: u32,
    /// Number of array layers.
    pub layer_count: u32,
}

/// One dirty pixel rectangle within a single layer and mip level.
///
/// The rectangle is located by pixel coordinates `(x, y)` and pixel size
/// `width x height` relative to that mip. `data` contains the rectangle's
/// pixels/blocks in independent linear row-major order. Each source row starts
/// `pitch` bytes after the previous one; `pitch` must be at least the number
/// of effective bytes in a row and may include additional padding.
#[derive(Debug, Clone, Copy)]
pub struct UpdateRegion<'a> {
    /// Array layer index (0-based).
    pub layer: u32,
    /// Mip level index (0 is the base level, 0-based).
    pub mip: u32,
    /// Left edge in mip pixels. Must be aligned to `BlockDim.width`.
    pub x: u32,
    /// Top edge in mip pixels. Must be aligned to `BlockDim.height`.
    pub y: u32,
    /// Rectangle width in pixels.
    pub width: u32,
    /// Rectangle height in pixels.
    pub height: u32,
    /// Byte stride between consecutive source rows.
    pub pitch: usize,
    /// Linear source data for the rectangle.
    pub data: &'a [u8],
}

/// A contiguous write into the combined block-linear surface.
///
/// The transfer queue writes `data` to `offset` bytes from the start of the
/// existing tiled allocation. Segments returned by
/// [`build_update_segments`] are disjoint, sorted by `offset`, and contain the
/// final values after all overlap resolution and merging.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WriteSegment {
    /// Byte offset in the combined block-linear surface.
    pub offset: usize,
    /// Bytes to write at [`WriteSegment::offset`].
    pub data: Vec<u8>,
}

/// Errors returned by [`build_update_segments`].
#[derive(Debug, PartialEq, Eq)]
pub enum UpdateError {
    /// The interface only supports 2D and 2D array textures.
    DepthUnsupported {
        /// The requested base depth.
        depth: u32,
    },

    /// The texture description is invalid (zero dimensions or overflow).
    InvalidDescriptor {
        /// Human readable reason.
        reason: &'static str,
    },

    /// A layer index is outside `0..layer_count`.
    LayerOutOfRange {
        /// The requested layer.
        layer: u32,
        /// The configured layer count.
        layer_count: u32,
    },

    /// A mip index is outside `0..mipmap_count`.
    MipOutOfRange {
        /// The requested mip level.
        mip: u32,
        /// The configured mip count.
        mipmap_count: u32,
    },

    /// A rectangle has zero width or height.
    EmptyRectangle {
        /// Layer of the rectangle.
        layer: u32,
        /// Mip of the rectangle.
        mip: u32,
    },

    /// A pixel rectangle extends outside its mip level.
    RectangleOutOfBounds {
        /// Layer of the rectangle.
        layer: u32,
        /// Mip of the rectangle.
        mip: u32,
        /// Rectangle left edge.
        x: u32,
        /// Rectangle top edge.
        y: u32,
        /// Rectangle width.
        width: u32,
        /// Rectangle height.
        height: u32,
        /// Mip width in pixels.
        mip_width: u32,
        /// Mip height in pixels.
        mip_height: u32,
    },

    /// A rectangle edge is not on the format's pixel block grid and does not
    /// coincide with the texture's right or bottom tail edge.
    MisalignedRectangle {
        /// Layer of the rectangle.
        layer: u32,
        /// Mip of the rectangle.
        mip: u32,
        /// Which edge failed: `"left"`, `"top"`, `"right"`, or `"bottom"`.
        edge: &'static str,
        /// The unaligned coordinate.
        coordinate: u32,
        /// The block size in pixels for that axis.
        block_size: u32,
        /// The mip extent in pixels on that axis.
        extent: u32,
    },

    /// The source row pitch is smaller than the effective row byte count.
    PitchTooSmall {
        /// Supplied pitch.
        pitch: usize,
        /// Minimum required pitch.
        required: usize,
    },

    /// The source slice does not contain enough bytes for the rectangle.
    NotEnoughSourceData {
        /// Number of bytes required.
        expected: usize,
        /// Number of bytes supplied.
        actual: usize,
    },

    /// A computed tiled offset or size overflowed or left the surface.
    OffsetOutOfRange {
        /// The offending offset.
        offset: usize,
        /// The write length.
        length: usize,
        /// The total surface size in bytes.
        surface_size: usize,
    },
}

impl fmt::Display for UpdateError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            UpdateError::DepthUnsupported { depth } => write!(
                f,
                "incremental block-linear updates only support 2D/2D-array textures (depth == 1), got depth {depth}"
            ),
            UpdateError::InvalidDescriptor { reason } => {
                write!(f, "invalid texture description: {reason}")
            }
            UpdateError::LayerOutOfRange {
                layer,
                layer_count,
            } => write!(f, "layer {layer} is out of range for {layer_count} array layers"),
            UpdateError::MipOutOfRange {
                mip,
                mipmap_count,
            } => write!(f, "mip level {mip} is out of range for {mipmap_count} mipmaps"),
            UpdateError::EmptyRectangle { layer, mip } => {
                write!(f, "update rectangle for layer {layer} mip {mip} has zero width or height")
            }
            UpdateError::RectangleOutOfBounds {
                layer,
                mip,
                x,
                y,
                width,
                height,
                mip_width,
                mip_height,
            } => write!(
                f,
                "rectangle ({x},{y}) {width}x{height} on layer {layer} mip {mip} exceeds mip dimensions {mip_width}x{mip_height}"
            ),
            UpdateError::MisalignedRectangle {
                layer,
                mip,
                edge,
                coordinate,
                block_size,
                extent,
            } => write!(
                f,
                "{edge} edge coordinate {coordinate} of rectangle on layer {layer} mip {mip} is not aligned to the {block_size}-pixel block grid; only the right/bottom tail edge at extent {extent} may be unaligned"
            ),
            UpdateError::PitchTooSmall { pitch, required } => write!(
                f,
                "source row pitch {pitch} bytes is smaller than the effective row size of {required} bytes"
            ),
            UpdateError::NotEnoughSourceData { expected, actual } => write!(
                f,
                "source data has {actual} bytes but the rectangle with the given pitch requires at least {expected} bytes"
            ),
            UpdateError::OffsetOutOfRange {
                offset,
                length,
                surface_size,
            } => write!(
                f,
                "write at offset {offset} with length {length} exceeds the {surface_size}-byte block-linear surface"
            ),
        }
    }
}

#[cfg(feature = "std")]
impl std::error::Error for UpdateError {}

/// Layout of one mip level inside a layer. Offsets are relative to the start
/// of the layer's region in the combined surface.
#[derive(Debug, Clone, Copy)]
struct MipLayout {
    /// Byte offset of this mip relative to its layer start.
    base: usize,
    /// Mip width in block units (pixels for 1x1 blocks).
    width_blocks: u32,
    /// Mip height in block units.
    height_blocks: u32,
    /// Block height parameter used for this mip.
    block_height: BlockHeight,
    /// Block depth parameter used for this mip (always 1 for depth == 1).
    block_depth: u32,
    /// Mip width in pixels (`width >> mip`, before block rounding).
    mip_width_px: u32,
    /// Mip height in pixels.
    mip_height_px: u32,
    /// Tiled size of this mip in bytes.
    size: usize,
}

/// Fully validated descriptor plus the computed per-mip layout.
#[derive(Debug)]
struct SurfacePlan {
    block_width: u32,
    block_height: u32,
    bytes_per_pixel: u32,
    /// Stride between array layers in the combined tiled buffer.
    layer_stride: usize,
    /// Total size of the combined tiled surface.
    surface_size: usize,
    /// Layout of each mip, identical for every layer.
    mips: Vec<MipLayout>,
}

/// A contiguous run of destination bytes produced by mapping part of a
/// rectangle. `bytes` is stored in destination offset order, so it fills
/// `[start, end)` of the tiled surface directly.
#[derive(Debug)]
struct RawRun {
    start: usize,
    end: usize,
    /// Batch index of the region that produced this run (higher wins).
    order: usize,
    bytes: Vec<u8>,
}

/// Active run entry for the overlap sweep. `BinaryHeap` is a max-heap, so the
/// greatest `(order, id)` is the winning run at the current coordinate.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct ActiveRun {
    order: usize,
    id: usize,
}

impl Ord for ActiveRun {
    fn cmp(&self, other: &Self) -> core::cmp::Ordering {
        self.order.cmp(&other.order).then(self.id.cmp(&other.id))
    }
}

impl PartialOrd for ActiveRun {
    fn partial_cmp(&self, other: &Self) -> Option<core::cmp::Ordering> {
        Some(self.cmp(other))
    }
}

/// Validates the descriptor and computes the exact mip/layer layout used by
/// [`crate::surface::swizzle_surface`].
fn build_plan(desc: &TextureDescription) -> Result<SurfacePlan, UpdateError> {
    if desc.depth != 1 {
        return Err(UpdateError::DepthUnsupported { depth: desc.depth });
    }

    if desc.width == 0
        || desc.height == 0
        || desc.bytes_per_pixel == 0
        || desc.mipmap_count == 0
        || desc.layer_count == 0
    {
        return Err(UpdateError::InvalidDescriptor {
            reason: "width, height, bytes_per_pixel, mipmap_count and layer_count must be non-zero",
        });
    }

    let block_width = desc.block_dim.width.get();
    let block_height = desc.block_dim.height.get();
    let block_dim_depth = desc.block_dim.depth.get();
    if block_dim_depth != 1 {
        return Err(UpdateError::InvalidDescriptor {
            reason: "BlockDim.depth must be 1 for the 2D/2D-array update interface",
        });
    }

    // Mirror the overflow checks in surface::validate_surface.
    if desc
        .width
        .checked_mul(desc.height)
        .and_then(|v| v.checked_mul(desc.depth))
        .and_then(|v| v.checked_mul(desc.bytes_per_pixel))
        .is_none()
        || desc.width.checked_mul(desc.bytes_per_pixel).is_none()
        || desc.mipmap_count > u32::BITS
    {
        return Err(UpdateError::InvalidDescriptor {
            reason: "surface dimensions would overflow size calculations",
        });
    }

    // Resolve the mip-0 block height exactly like swizzle_surface_inner.
    let block_height_mip0 = desc
        .block_height_mip0
        .unwrap_or_else(|| crate::block_height_mip0(div_round_up(desc.height, block_height)));
    let block_depth_mip0 = block_depth(desc.depth);

    let mut mips = Vec::with_capacity(desc.mipmap_count as usize);
    let mut mip_sum = 0usize;
    for mip in 0..desc.mipmap_count {
        let mip_width_px = desc.width >> mip;
        let mip_height_px = desc.height >> mip;

        let width_blocks = core::cmp::max(div_round_up(mip_width_px, block_width), 1);
        let height_blocks = core::cmp::max(div_round_up(mip_height_px, block_height), 1);
        let mip_block_height = mip_block_height(height_blocks, block_height_mip0);
        let mip_block_depth = mip_block_depth(1, block_depth_mip0);

        let size = swizzled_mip_size(
            width_blocks,
            height_blocks,
            1,
            mip_block_height,
            desc.bytes_per_pixel,
        );
        let base = mip_sum;
        mip_sum = mip_sum
            .checked_add(size)
            .ok_or(UpdateError::InvalidDescriptor {
                reason: "mip sizes overflow usize",
            })?;

        mips.push(MipLayout {
            base,
            width_blocks,
            height_blocks,
            block_height: mip_block_height,
            block_depth: mip_block_depth,
            mip_width_px,
            mip_height_px,
            size,
        });
    }

    // Array layers are aligned exactly as in swizzle_surface_inner.
    let layer_stride = if desc.layer_count > 1 {
        align_layer_size(mip_sum, desc.height, desc.depth, block_height_mip0, 1)
    } else {
        mip_sum
    };

    let surface_size = layer_stride
        .checked_mul(desc.layer_count as usize)
        .ok_or(UpdateError::InvalidDescriptor {
            reason: "surface size overflows usize",
        })?;

    Ok(SurfacePlan {
        block_width,
        block_height,
        bytes_per_pixel: desc.bytes_per_pixel,
        layer_stride,
        surface_size,
        mips,
    })
}

/// Converts one validated region into mapped destination runs.
fn region_runs(
    desc: &TextureDescription,
    plan: &SurfacePlan,
    order: usize,
    region: &UpdateRegion<'_>,
) -> Result<Vec<RawRun>, UpdateError> {
    if region.layer >= desc.layer_count {
        return Err(UpdateError::LayerOutOfRange {
            layer: region.layer,
            layer_count: desc.layer_count,
        });
    }
    if region.mip >= desc.mipmap_count {
        return Err(UpdateError::MipOutOfRange {
            mip: region.mip,
            mipmap_count: desc.mipmap_count,
        });
    }
    if region.width == 0 || region.height == 0 {
        return Err(UpdateError::EmptyRectangle {
            layer: region.layer,
            mip: region.mip,
        });
    }

    let mip = &plan.mips[region.mip as usize];
    let (mip_width, mip_height) = (mip.mip_width_px, mip.mip_height_px);

    let right = region
        .x
        .checked_add(region.width)
        .ok_or(UpdateError::RectangleOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width,
            mip_height,
        })?;
    let bottom = region
        .y
        .checked_add(region.height)
        .ok_or(UpdateError::RectangleOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width,
            mip_height,
        })?;

    if region.x > mip_width || region.y > mip_height || right > mip_width || bottom > mip_height {
        return Err(UpdateError::RectangleOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width,
            mip_height,
        });
    }

    let bw = plan.block_width;
    let bh = plan.block_height;

    // Left and top edges always have to sit on the block grid.
    if region.x % bw != 0 {
        return Err(UpdateError::MisalignedRectangle {
            layer: region.layer,
            mip: region.mip,
            edge: "left",
            coordinate: region.x,
            block_size: bw,
            extent: mip_width,
        });
    }
    if region.y % bh != 0 {
        return Err(UpdateError::MisalignedRectangle {
            layer: region.layer,
            mip: region.mip,
            edge: "top",
            coordinate: region.y,
            block_size: bh,
            extent: mip_height,
        });
    }

    // Right/bottom edges may be unaligned only at the texture tail.
    if right < mip_width && right % bw != 0 {
        return Err(UpdateError::MisalignedRectangle {
            layer: region.layer,
            mip: region.mip,
            edge: "right",
            coordinate: right,
            block_size: bw,
            extent: mip_width,
        });
    }
    if bottom < mip_height && bottom % bh != 0 {
        return Err(UpdateError::MisalignedRectangle {
            layer: region.layer,
            mip: region.mip,
            edge: "bottom",
            coordinate: bottom,
            block_size: bh,
            extent: mip_height,
        });
    }

    // Block-grid span covered by the rectangle. The tail exception means the
    // last block column/row can be partial in pixels but still stores a full
    // block's bytes, exactly like the complete surface tiling.
    let block_x0 = region.x / bw;
    let block_y0 = region.y / bh;
    let block_x1 = div_round_up(right, bw);
    let block_y1 = div_round_up(bottom, bh);

    let block_cols = block_x1 - block_x0;
    let block_rows = block_y1 - block_y0;
    let row_bytes = (block_cols as usize)
        .checked_mul(plan.bytes_per_pixel as usize)
        .ok_or(UpdateError::InvalidDescriptor {
            reason: "rectangle row size overflows usize",
        })?;

    if region.pitch < row_bytes {
        return Err(UpdateError::PitchTooSmall {
            pitch: region.pitch,
            required: row_bytes,
        });
    }

    let required_bytes = (block_rows as usize - 1)
        .checked_mul(region.pitch)
        .and_then(|last_row_start| last_row_start.checked_add(row_bytes))
        .ok_or(UpdateError::InvalidDescriptor {
            reason: "source size calculation overflows usize",
        })?;
    if region.data.len() < required_bytes {
        return Err(UpdateError::NotEnoughSourceData {
            expected: required_bytes,
            actual: region.data.len(),
        });
    }

    let layer_base = (region.layer as usize)
        .checked_mul(plan.layer_stride)
        .ok_or(UpdateError::OffsetOutOfRange {
            offset: region.layer as usize,
            length: plan.layer_stride,
            surface_size: plan.surface_size,
        })?;
    let mip_base = layer_base
        .checked_add(mip.base)
        .ok_or(UpdateError::OffsetOutOfRange {
            offset: layer_base,
            length: mip.base,
            surface_size: plan.surface_size,
        })?;

    let mut runs: Vec<RawRun> = Vec::new();

    // Walk the rectangle in its independent linear row-major order and map
    // every source byte through the same address formula as full swizzling.
    // Consecutive source bytes that land at consecutive tiled addresses are
    // grouped into one run; the overlap/merge pass below combines runs further.
    for row in 0..block_rows {
        let y_coord = block_y0 + row;
        let source_row_start = row as usize * region.pitch;

        for byte_in_row in 0..row_bytes {
            let x_coord = block_x0
                .checked_mul(plan.bytes_per_pixel)
                .and_then(|base| base.checked_add(byte_in_row as u32))
                .ok_or(UpdateError::OffsetOutOfRange {
                    offset: byte_in_row,
                    length: row_bytes,
                    surface_size: plan.surface_size,
                })?;

            let mapped = linear_to_swizzled_offset(
                x_coord,
                y_coord,
                0,
                mip.width_blocks,
                mip.height_blocks,
                mip.block_height,
                mip.block_depth,
                plan.bytes_per_pixel,
            );

            if mapped >= mip.size {
                return Err(UpdateError::OffsetOutOfRange {
                    offset: mip_base + mapped,
                    length: 1,
                    surface_size: plan.surface_size,
                });
            }

            let abs_offset = mip_base
                .checked_add(mapped)
                .ok_or(UpdateError::OffsetOutOfRange {
                    offset: mip_base,
                    length: mapped,
                    surface_size: plan.surface_size,
                })?;

            if abs_offset >= plan.surface_size {
                return Err(UpdateError::OffsetOutOfRange {
                    offset: abs_offset,
                    length: 1,
                    surface_size: plan.surface_size,
                });
            }

            let byte = region.data[source_row_start + byte_in_row];

            if let Some(last) = runs.last_mut() {
                if last.order == order && last.end == abs_offset {
                    last.bytes.push(byte);
                    last.end += 1;
                    continue;
                }
            }

            runs.push(RawRun {
                start: abs_offset,
                end: abs_offset + 1,
                order,
                bytes: vec![byte],
            });
        }
    }

    Ok(runs)
}

/// Resolves overlaps with later regions winning and merges adjacent final
/// intervals into maximal contiguous write segments.
fn resolve_runs(runs: Vec<RawRun>) -> Vec<WriteSegment> {
    if runs.is_empty() {
        return Vec::new();
    }

    // All sweep coordinates are run start/end boundaries.
    let mut coordinates: Vec<usize> = runs.iter().flat_map(|r| [r.start, r.end]).collect();
    coordinates.sort_unstable();
    coordinates.dedup();

    // Runs in start order for event insertion.
    let mut start_order: Vec<usize> = (0..runs.len()).collect();
    start_order.sort_unstable_by_key(|&id| runs[id].start);

    let mut active: BinaryHeap<ActiveRun> = BinaryHeap::new();
    let mut insert_at = 0usize;
    let mut pieces: Vec<(usize, Vec<u8>)> = Vec::new();

    for (coord_index, &coord) in coordinates.iter().enumerate() {
        while insert_at < start_order.len() && runs[start_order[insert_at]].start == coord {
            let id = start_order[insert_at];
            insert_at += 1;
            active.push(ActiveRun {
                order: runs[id].order,
                id,
            });
        }

        // Drop expired runs from the heap top. Expired entries that are not at
        // the top cannot affect the winner until they rise to the top.
        while let Some(top) = active.peek() {
            if runs[top.id].end <= coord {
                active.pop();
            } else {
                break;
            }
        }

        if coord_index + 1 < coordinates.len() {
            let next_coord = coordinates[coord_index + 1];
            if let Some(winner) = active.peek() {
                let run = &runs[winner.id];
                let piece_len = next_coord - coord;
                let payload_start = coord - run.start;
                let payload = run.bytes[payload_start..payload_start + piece_len].to_vec();
                pieces.push((coord, payload));
            }
        }
    }

    // Merge adjacent pieces. Coordinates are ascending and pieces are
    // disjoint, so contiguity here means no unwritten byte lies between them.
    let mut segments: Vec<WriteSegment> = Vec::with_capacity(pieces.len());
    for (start, data) in pieces {
        if let Some(last) = segments.last_mut() {
            if last.offset.checked_add(last.data.len()) == Some(start) {
                last.data.extend_from_slice(&data);
                continue;
            }
        }
        segments.push(WriteSegment { offset: start, data });
    }

    segments
}

/// Plans incremental block-linear write segments for a batch of dirty regions.
///
/// See the [module documentation](self) for the layout and alignment rules.
/// All descriptor and region validation happens before segments are produced:
/// an error returns [`UpdateError`] and no partial segment list.
///
/// Overlapping regions are resolved with later entries taking precedence, and
/// adjacent writes are merged without crossing gaps or padding.
pub fn build_update_segments(
    description: &TextureDescription,
    updates: &[UpdateRegion<'_>],
) -> Result<Vec<WriteSegment>, UpdateError> {
    let plan = build_plan(description)?;

    let mut runs: Vec<RawRun> = Vec::new();
    for (order, region) in updates.iter().enumerate() {
        let mut region_runs = region_runs(description, &plan, order, region)?;
        runs.append(&mut region_runs);
    }

    Ok(resolve_runs(runs))
}

/// Convenience wrapper with the same flat parameter order as
/// [`crate::surface::swizzle_surface`].
///
/// `updates` is the batch of dirty rectangles described by those parameters.
pub fn swizzle_update_segments(
    width: u32,
    height: u32,
    depth: u32,
    block_dim: BlockDim,
    block_height_mip0: Option<BlockHeight>,
    bytes_per_pixel: u32,
    mipmap_count: u32,
    layer_count: u32,
    updates: &[UpdateRegion<'_>],
) -> Result<Vec<WriteSegment>, UpdateError> {
    build_update_segments(
        &TextureDescription {
            width,
            height,
            depth,
            block_dim,
            block_height_mip0,
            bytes_per_pixel,
            mipmap_count,
            layer_count,
        },
        updates,
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::cmp::max;
    use crate::surface::{deswizzle_surface, swizzle_surface};

    fn rgba_desc() -> TextureDescription {
        TextureDescription {
            width: 19,
            height: 9,
            depth: 1,
            block_dim: BlockDim::uncompressed(),
            block_height_mip0: None,
            bytes_per_pixel: 4,
            mipmap_count: 3,
            layer_count: 2,
        }
    }

    #[test]
    fn empty_batch_returns_no_segments() {
        assert_eq!(build_update_segments(&rgba_desc(), &[]).unwrap(), Vec::new());
    }

    #[test]
    fn rejects_depth_greater_than_one() {
        let desc = TextureDescription {
            depth: 2,
            ..rgba_desc()
        };
        let err = build_update_segments(&desc, &[]).unwrap_err();
        assert_eq!(err, UpdateError::DepthUnsupported { depth: 2 });
    }

    #[test]
    fn rejects_out_of_range_layer_and_mip() {
        let data = [0u8; 64];
        let bad_layer = UpdateRegion {
            layer: 2,
            mip: 0,
            x: 0,
            y: 0,
            width: 1,
            height: 1,
            pitch: 4,
            data: &data,
        };
        assert_eq!(
            build_update_segments(&rgba_desc(), &[bad_layer]).unwrap_err(),
            UpdateError::LayerOutOfRange {
                layer: 2,
                layer_count: 2
            }
        );

        let bad_mip = UpdateRegion {
            layer: 0,
            mip: 3,
            ..bad_layer
        };
        assert_eq!(
            build_update_segments(&rgba_desc(), &[bad_mip]).unwrap_err(),
            UpdateError::MipOutOfRange {
                mip: 3,
                mipmap_count: 3
            }
        );
    }

    #[test]
    fn compressed_rect_requires_block_alignment_except_tail() {
        let desc = TextureDescription {
            width: 21,
            height: 11,
            depth: 1,
            block_dim: BlockDim::block_4x4(),
            block_height_mip0: None,
            bytes_per_pixel: 16,
            mipmap_count: 1,
            layer_count: 1,
        };
        let data = [0u8; 256];

        let left_unaligned = UpdateRegion {
            layer: 0,
            mip: 0,
            x: 1,
            y: 0,
            width: 4,
            height: 4,
            pitch: 64,
            data: &data,
        };
        assert!(matches!(
            build_update_segments(&desc, &[left_unaligned]),
            Err(UpdateError::MisalignedRectangle { edge: "left", .. })
        ));

        let right_interior_unaligned = UpdateRegion {
            x: 0,
            y: 0,
            width: 6,
            height: 4,
            ..left_unaligned
        };
        assert!(matches!(
            build_update_segments(&desc, &[right_interior_unaligned]),
            Err(UpdateError::MisalignedRectangle { edge: "right", .. })
        ));

        // The right/bottom tail of a 21x11 mip is allowed to be unaligned.
        let tail = UpdateRegion {
            x: 16,
            y: 8,
            width: 5,
            height: 3,
            pitch: 48,
            data: &data,
            ..left_unaligned
        };
        let segments = build_update_segments(&desc, &[tail]).unwrap();
        assert!(!segments.is_empty());
    }

    #[test]
    fn pitch_and_source_length_are_validated() {
        let desc = rgba_desc();
        let data = [0u8; 8];
        let region = UpdateRegion {
            layer: 0,
            mip: 0,
            x: 0,
            y: 0,
            width: 16,
            height: 8,
            pitch: 16 * 4,
            data: &data,
        };
        assert_eq!(
            build_update_segments(&desc, &[region]).unwrap_err(),
            UpdateError::NotEnoughSourceData {
                expected: 8 * 64,
                actual: 8
            }
        );

        let region = UpdateRegion {
            pitch: 32,
            data: &[0u8; 512],
            ..region
        };
        assert_eq!(
            build_update_segments(&desc, &[region]).unwrap_err(),
            UpdateError::PitchTooSmall {
                pitch: 32,
                required: 64
            }
        );
    }

    #[test]
    fn segments_match_full_swizzle_and_later_overlap_wins() {
        let desc = rgba_desc();

        // Build the initial two-layer chain exactly like the example.
        let mut linear = Vec::new();
        for (w, h) in [(19usize, 9usize), (9, 4), (4, 2)] {
            linear.extend((0..w * h * 4).map(|i| (i % 251) as u8));
        }
        let first_layer = linear.clone();
        linear.extend(first_layer.iter().map(|v| 251 - *v));
        assert_eq!(linear.len(), 1720);

        let mut vram = swizzle_surface(
            desc.width,
            desc.height,
            desc.depth,
            &linear,
            desc.block_dim,
            desc.block_height_mip0,
            desc.bytes_per_pixel,
            desc.mipmap_count,
            desc.layer_count,
        )
        .unwrap();

        // A spans x=10..18 (byte x 40..71), crossing the 64-byte GOB boundary
        // at pixel x=16; rows y=2..5.
        let mut patch_a = vec![0u8; 8 * 4 * 4];
        for (i, b) in patch_a.iter_mut().enumerate() {
            *b = (0x10 + i) as u8;
        }
        // B overlaps A on x=14..18, y=3..5 and must win there.
        let mut patch_b = vec![0u8; 4 * 4 * 3];
        for (i, b) in patch_b.iter_mut().enumerate() {
            *b = (0x80 + i) as u8;
        }

        let a = UpdateRegion {
            layer: 0,
            mip: 0,
            x: 10,
            y: 2,
            width: 8,
            height: 4,
            pitch: 8 * 4,
            data: &patch_a,
        };
        let b = UpdateRegion {
            layer: 0,
            mip: 0,
            x: 14,
            y: 3,
            width: 4,
            height: 3,
            pitch: 4 * 4,
            data: &patch_b,
        };

        let segments = build_update_segments(&desc, &[a, b]).unwrap();

        // Apply the returned segments to the initial tiled image.
        for segment in &segments {
            vram[segment.offset..segment.offset + segment.data.len()]
                .copy_from_slice(&segment.data);
        }

        // Build the reference linear image with the same two updates applied
        // in order and re-swizzle it wholesale.
        let mut expected_linear = linear;
        place_test_rect(&mut expected_linear, &desc, &a);
        place_test_rect(&mut expected_linear, &desc, &b);
        let expected = swizzle_surface(
            desc.width,
            desc.height,
            desc.depth,
            &expected_linear,
            desc.block_dim,
            desc.block_height_mip0,
            desc.bytes_per_pixel,
            desc.mipmap_count,
            desc.layer_count,
        )
        .unwrap();
        assert_eq!(vram, expected);

        // Deswizzling the patched image recovers the updated linear contents.
        let restored = deswizzle_surface(
            desc.width,
            desc.height,
            desc.depth,
            &vram,
            desc.block_dim,
            desc.block_height_mip0,
            desc.bytes_per_pixel,
            desc.mipmap_count,
            desc.layer_count,
        )
        .unwrap();
        assert_eq!(restored, expected_linear);

        // Segments are disjoint and sorted.
        for pair in segments.windows(2) {
            assert!(pair[0].offset + pair[0].data.len() <= pair[1].offset);
        }
    }

    /// Test-only placement of a region into the tightly packed linear surface.
    fn place_test_rect(linear: &mut [u8], desc: &TextureDescription, r: &UpdateRegion<'_>) {
        let bw = desc.block_dim.width.get();
        let bh = desc.block_dim.height.get();
        let mip_w_px = desc.width >> r.mip;
        let mip_h_px = desc.height >> r.mip;
        let gw = max(div_round_up(mip_w_px, bw), 1);
        let _gh = max(div_round_up(mip_h_px, bh), 1);

        let mut mip_offset = (r.layer as usize)
            * deswizzled_layer_size(desc);
        for m in 0..r.mip {
            let mw = max(div_round_up(desc.width >> m, bw), 1);
            let mh = max(div_round_up(desc.height >> m, bh), 1);
            mip_offset += mw as usize * mh as usize * desc.bytes_per_pixel as usize;
        }

        let bx0 = r.x / bw;
        let by0 = r.y / bh;
        let bx1 = div_round_up(r.x + r.width, bw);
        let by1 = div_round_up(r.y + r.height, bh);
        let row_bytes = (bx1 - bx0) as usize * desc.bytes_per_pixel as usize;
        let linear_row_stride = gw as usize * desc.bytes_per_pixel as usize;

        for row in 0..(by1 - by0) {
            let dst = mip_offset
                + (by0 + row) as usize * linear_row_stride
                + bx0 as usize * desc.bytes_per_pixel as usize;
            let src = row as usize * r.pitch;
            linear[dst..dst + row_bytes].copy_from_slice(&r.data[src..src + row_bytes]);
        }
    }

    fn deswizzled_layer_size(desc: &TextureDescription) -> usize {
        let bw = desc.block_dim.width.get();
        let bh = desc.block_dim.height.get();
        let mut total = 0;
        for m in 0..desc.mipmap_count {
            let mw = max(div_round_up(desc.width >> m, bw), 1);
            let mh = max(div_round_up(desc.height >> m, bh), 1);
            total += mw as usize * mh as usize * desc.bytes_per_pixel as usize;
        }
        total
    }
}

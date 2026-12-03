//! Incremental block linear updates for textures that are already resident in memory.
//!
//! Re-tiling and re-uploading an entire mip chain is wasteful when only a few
//! regions of a surface change. The [`swizzle_update`] function converts a set
//! of independently laid out linear pixel rectangles into the tiled byte ranges
//! that store them, so the caller can issue small transfer queue writes.
//!
//! The returned [`WriteSegment`]s only cover bytes owned by the supplied
//! [`DirtyRegion`]s. Bytes for holes, untouched array layers, and untouched
//! mip levels are never part of a segment and keep whatever is already in
//! device memory.
//!
//! Only two dimensional and two dimensional array textures are supported.
//! A texture with a `depth` greater than one is rejected.
use alloc::{vec, vec::Vec};
use core::cmp::max;

use crate::{
    arrays::align_layer_size, block_height_mip0, div_round_up, mip_block_height,
    surface::BlockDim,
    swizzle::{swizzled_mip_size, swizzled_offset_2d},
    BlockHeight,
};

/// Description of an existing block linear texture that receives incremental writes.
///
/// The dimensions and parameters match the arguments used for
/// [`crate::surface::swizzle_surface`] when the texture was first uploaded.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct TextureInfo {
    /// The width of the base mip level in pixels. Must be non zero.
    pub width: u32,
    /// The height of the base mip level in pixels. Must be non zero.
    pub height: u32,
    /// The depth of the texture. Must be `1`; 3D textures are not supported.
    pub depth: u32,
    /// The dimensions in pixels of a single compressed block.
    /// Use [`BlockDim::uncompressed`] for uncompressed formats.
    pub block_dim: BlockDim,
    /// The block height of the base mip level.
    /// Use `None` to infer it from the height, matching
    /// [`crate::surface::swizzle_surface`].
    pub block_height_mip0: Option<BlockHeight>,
    /// The number of bytes stored for each compressed block
    /// (or each pixel for uncompressed formats). Must be non zero.
    pub bytes_per_pixel: u32,
    /// The number of mip levels in the texture. Must be non zero and at most 32.
    pub mipmap_count: u32,
    /// The number of array layers in the texture. Must be non zero.
    pub layer_count: u32,
}

/// A modified rectangular region of a single array layer and mip level.
///
/// The source `data` is a tightly packed or padded linear buffer that only
/// contains the pixels of this rectangle. It is independent of the full
/// surface's linear layout. Rows may use a [`DirtyRegion::pitch_in_bytes`]
/// larger than the valid row data; the extra padding bytes are ignored.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DirtyRegion<'a> {
    /// The array layer containing the region.
    pub layer: u32,
    /// The mip level containing the region, where `0` is the base level.
    pub mip: u32,
    /// The left edge of the rectangle in pixels.
    pub x: u32,
    /// The top edge of the rectangle in pixels.
    pub y: u32,
    /// The width of the rectangle in pixels.
    pub width: u32,
    /// The height of the rectangle in pixels.
    pub height: u32,
    /// The row pitch of `data` in bytes.
    /// Use `None` for a tightly packed rectangle with no row padding.
    pub pitch_in_bytes: Option<usize>,
    /// The linear source bytes for the rectangle.
    pub data: &'a [u8],
}

impl<'a> DirtyRegion<'a> {
    /// Creates a tightly packed region with no row padding.
    pub fn new(
        layer: u32,
        mip: u32,
        x: u32,
        y: u32,
        width: u32,
        height: u32,
        data: &'a [u8],
    ) -> Self {
        DirtyRegion {
            layer,
            mip,
            x,
            y,
            width,
            height,
            pitch_in_bytes: None,
            data,
        }
    }
}

/// A contiguous byte range to write to the texture at [`WriteSegment::offset`].
///
/// Segments are ordered by offset, never overlap, and only contain bytes
/// covered by at least one dirty region. Adjacent segments are merged, but a
/// segment never spans unwritten padding bytes between two written ranges.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WriteSegment {
    /// The byte offset relative to the start of the texture's allocation.
    pub offset: usize,
    /// The bytes to copy to `offset`.
    pub data: Vec<u8>,
}

/// Errors that can occur while building incremental update segments.
#[derive(Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum UpdateError {
    /// Only 2D and 2D array textures are supported, so `depth` must be `1`.
    UnsupportedDepth {
        /// The depth that was rejected.
        depth: u32,
    },
    /// A field of the [`TextureInfo`] was zero or otherwise invalid.
    InvalidTexture {
        /// The name of the invalid field.
        field: &'static str,
        /// The value that was rejected.
        value: u32,
    },
    /// The surface dimensions would overflow in size calculations.
    InvalidSurface {
        /// The texture width in pixels.
        width: u32,
        /// The texture height in pixels.
        height: u32,
        /// The bytes per pixel or compressed block.
        bytes_per_pixel: u32,
        /// The number of mip levels.
        mipmap_count: u32,
        /// The number of array layers.
        layer_count: u32,
    },
    /// A region referenced an array layer outside the texture.
    LayerOutOfBounds {
        /// The layer used by the region.
        layer: u32,
        /// The number of array layers in the texture.
        layer_count: u32,
    },
    /// A region referenced a mip level outside the texture.
    MipOutOfBounds {
        /// The mip level used by the region.
        mip: u32,
        /// The number of mip levels in the texture.
        mipmap_count: u32,
    },
    /// A region extended past the edges of its mip level.
    RegionOutOfBounds {
        /// The array layer of the region.
        layer: u32,
        /// The mip level of the region.
        mip: u32,
        /// The left edge of the region in pixels.
        x: u32,
        /// The top edge of the region in pixels.
        y: u32,
        /// The width of the region in pixels.
        width: u32,
        /// The height of the region in pixels.
        height: u32,
        /// The width of the mip level in pixels.
        mip_width: u32,
        /// The height of the mip level in pixels.
        mip_height: u32,
    },
    /// A region had a zero width or height.
    EmptyRegion {
        /// The array layer of the region.
        layer: u32,
        /// The mip level of the region.
        mip: u32,
    },
    /// A region was not aligned to the compressed block grid.
    ///
    /// Region edges must lie on compressed block boundaries. The only
    /// exception is the rightmost and bottommost edge of the texture, which
    /// may cover a partial block holding the texture tail.
    MisalignedRegion {
        /// The array layer of the region.
        layer: u32,
        /// The mip level of the region.
        mip: u32,
        /// The left edge of the region in pixels.
        x: u32,
        /// The top edge of the region in pixels.
        y: u32,
        /// The width of the region in pixels.
        width: u32,
        /// The height of the region in pixels.
        height: u32,
        /// The compressed block width in pixels.
        block_width: u32,
        /// The compressed block height in pixels.
        block_height: u32,
    },
    /// A region's row pitch was smaller than the bytes of a valid row.
    InvalidPitch {
        /// The array layer of the region.
        layer: u32,
        /// The mip level of the region.
        mip: u32,
        /// The pitch provided by the caller in bytes.
        pitch: usize,
        /// The smallest valid pitch in bytes.
        minimum_pitch: usize,
    },
    /// The source data did not contain enough bytes for the region.
    NotEnoughData {
        /// The array layer of the region.
        layer: u32,
        /// The mip level of the region.
        mip: u32,
        /// The minimum number of source bytes required.
        expected_size: usize,
        /// The number of source bytes provided.
        actual_size: usize,
    },
    /// A computed tiled offset did not fit inside the texture allocation.
    OffsetOutOfBounds {
        /// The array layer of the offending region.
        layer: u32,
        /// The mip level of the offending region.
        mip: u32,
        /// The offset that exceeded the allocation.
        offset: usize,
        /// The size of the texture allocation in bytes.
        surface_size: usize,
    },
}

#[cfg(feature = "std")]
impl std::fmt::Display for UpdateError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            UpdateError::UnsupportedDepth { depth } => {
                write!(f, "Incremental updates require depth 1 but found depth {depth}")
            }
            UpdateError::InvalidTexture { field, value } => {
                write!(f, "Invalid texture field {field} with value {value}")
            }
            UpdateError::InvalidSurface {
                width,
                height,
                bytes_per_pixel,
                mipmap_count,
                layer_count,
            } => write!(
                f,
                "Invalid surface {width}x{height} with {bytes_per_pixel} bytes per pixel, {mipmap_count} mipmaps and {layer_count} layers"
            ),
            UpdateError::LayerOutOfBounds {
                layer,
                layer_count,
            } => write!(
                f,
                "Region layer {layer} is out of bounds for a texture with {layer_count} layers"
            ),
            UpdateError::MipOutOfBounds {
                mip,
                mipmap_count,
            } => write!(
                f,
                "Region mip {mip} is out of bounds for a texture with {mipmap_count} mipmaps"
            ),
            UpdateError::RegionOutOfBounds {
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
                "Region ({x}, {y}) with size {width}x{height} on layer {layer} mip {mip} extends past the {mip_width}x{mip_height} mip"
            ),
            UpdateError::EmptyRegion { layer, mip } => {
                write!(f, "Region on layer {layer} mip {mip} must have a non zero size")
            }
            UpdateError::MisalignedRegion {
                layer,
                mip,
                x,
                y,
                width,
                height,
                block_width,
                block_height,
            } => write!(
                f,
                "Region ({x}, {y}) with size {width}x{height} on layer {layer} mip {mip} is not aligned to the {block_width}x{block_height} pixel block grid"
            ),
            UpdateError::InvalidPitch {
                layer,
                mip,
                pitch,
                minimum_pitch,
            } => write!(
                f,
                "Pitch of {pitch} bytes for a region on layer {layer} mip {mip} is smaller than the required {minimum_pitch} bytes"
            ),
            UpdateError::NotEnoughData {
                layer,
                mip,
                expected_size,
                actual_size,
            } => write!(
                f,
                "Region on layer {layer} mip {mip} needs {expected_size} source bytes but found {actual_size}"
            ),
            UpdateError::OffsetOutOfBounds {
                layer,
                mip,
                offset,
                surface_size,
            } => write!(
                f,
                "Tiled offset {offset} for layer {layer} mip {mip} exceeds the {surface_size} byte texture"
            ),
        }
    }
}

#[cfg(feature = "std")]
impl std::error::Error for UpdateError {}

#[derive(Debug, Clone, Copy)]
struct MipLayout {
    /// The mip width in compressed blocks.
    width: u32,
    /// The mip height in compressed blocks.
    height: u32,
    /// The block height parameter used when tiling this mip.
    block_height: BlockHeight,
    /// The size of the tiled mip in bytes.
    tiled_size: usize,
    /// The offset of this mip relative to the start of its layer.
    layer_relative_offset: usize,
}

/// Builds the tiled write segments needed to apply `regions` to an existing
/// block linear texture described by `texture`.
///
/// The entire batch, including every tiled offset that would be written, is
/// validated before any output is produced. When several regions write the
/// same tiled byte, the region later in the slice wins.
///
/// Memory usage scales with the number of dirty bytes and the number of
/// returned segments. The full texture is never allocated or diffed.
///
/// # Examples
///
/// ```rust no_run
/// use tegra_swizzle::surface::BlockDim;
/// use tegra_swizzle::update::{DirtyRegion, TextureInfo, swizzle_update};
///
/// let texture = TextureInfo {
///     width: 19,
///     height: 9,
///     depth: 1,
///     block_dim: BlockDim::uncompressed(),
///     block_height_mip0: None,
///     bytes_per_pixel: 4,
///     mipmap_count: 3,
///     layer_count: 2,
/// };
///
/// // Replace a block aligned rectangle in the base level of layer 0.
/// let rectangle = vec![0u8; 8 * 8 * 4];
/// let region = DirtyRegion::new(0, 0, 8, 0, 8, 8, &rectangle);
/// let segments = swizzle_update(&texture, &[region]).unwrap();
/// for segment in segments {
///     // queue a buffer-to-image copy of segment.data at segment.offset
///     let _ = (segment.offset, segment.data);
/// }
/// ```
pub fn swizzle_update(
    texture: &TextureInfo,
    regions: &[DirtyRegion<'_>],
) -> Result<Vec<WriteSegment>, UpdateError> {
    let (mips, layer_stride, surface_size) = validate_texture(texture)?;

    let block_width = texture.block_dim.width.get();
    let block_height = texture.block_dim.height.get();

    // Validate every region and every tiled offset it represents first.
    // No output is produced until the whole batch is known to be valid.
    for region in regions {
        validate_region(texture, region)?;
        check_region_offsets(
            texture,
            &mips[region.mip as usize],
            layer_stride,
            surface_size,
            block_width,
            block_height,
            region,
        )?;
    }

    // Collect one entry per written byte. Every region produces distinct
    // tiled offsets because the tiling mapping is one to one, so the total
    // number of entries is exactly the number of dirty bytes rather than the
    // size of the texture.
    let mut written: Vec<(usize, usize, u8)> = Vec::new();
    for (region_index, region) in regions.iter().enumerate() {
        let mip = &mips[region.mip as usize];
        let layer_base = layer_stride * region.layer as usize;

        for_each_region_byte(
            region,
            mip,
            layer_base,
            texture.bytes_per_pixel,
            block_width,
            block_height,
            |target, source| {
                written.push((target, region_index, region.data[source]));
                Ok(())
            },
        )?;
    }

    // Sort by tiled offset and use the region index as a tie breaker so a
    // region later in the batch overwrites an earlier one at the same byte.
    written.sort_unstable_by(|left, right| {
        left.0.cmp(&right.0).then_with(|| left.1.cmp(&right.1))
    });

    // Merge runs of adjacent offsets. A gap, even a single unwritten padding
    // byte, starts a new segment so device contents outside the dirty regions
    // are never overwritten.
    let mut segments = Vec::new();
    let mut current_offset = 0usize;
    let mut current_data: Option<Vec<u8>> = None;
    let mut previous_offset = None;
    for (offset, _region_index, value) in written {
        let duplicate = previous_offset == Some(offset);
        previous_offset = Some(offset);
        if duplicate {
            // Entries for the same offset are ordered by region index, so the
            // last one seen is the winner and replaces the earlier byte.
            let data = current_data
                .as_mut()
                .expect("a duplicate entry follows its first entry");
            *data.last_mut().expect("the open segment is never empty") = value;
            continue;
        }

        let is_adjacent = current_data
            .as_ref()
            .map(|data| current_offset + data.len() == offset)
            .unwrap_or(false);
        if !is_adjacent {
            if let Some(data) = current_data.take() {
                segments.push(WriteSegment {
                    offset: current_offset,
                    data,
                });
            }
            current_offset = offset;
            current_data = Some(vec![value]);
        } else {
            current_data.as_mut().unwrap().push(value);
        }
    }
    if let Some(data) = current_data {
        segments.push(WriteSegment {
            offset: current_offset,
            data,
        });
    }

    Ok(segments)
}

fn invalid_surface(texture: &TextureInfo) -> UpdateError {
    UpdateError::InvalidSurface {
        width: texture.width,
        height: texture.height,
        bytes_per_pixel: texture.bytes_per_pixel,
        mipmap_count: texture.mipmap_count,
        layer_count: texture.layer_count,
    }
}

fn validate_texture(texture: &TextureInfo) -> Result<(Vec<MipLayout>, usize, usize), UpdateError> {
    if texture.depth != 1 {
        return Err(UpdateError::UnsupportedDepth {
            depth: texture.depth,
        });
    }
    let nonzero_fields = [
        ("width", texture.width),
        ("height", texture.height),
        ("bytes_per_pixel", texture.bytes_per_pixel),
        ("mipmap_count", texture.mipmap_count),
        ("layer_count", texture.layer_count),
    ];
    for (field, value) in nonzero_fields {
        if value == 0 {
            return Err(UpdateError::InvalidTexture { field, value });
        }
    }
    if texture.mipmap_count > u32::BITS {
        return Err(invalid_surface(texture));
    }

    // Reject dimensions that could overflow the size calculations.
    if texture
        .width
        .checked_mul(texture.height)
        .and_then(|size| size.checked_mul(texture.bytes_per_pixel))
        .is_none()
    {
        return Err(invalid_surface(texture));
    }

    let block_width = texture.block_dim.width.get();
    let block_height = texture.block_dim.height.get();
    let block_height_mip0 = texture.block_height_mip0.unwrap_or_else(|| {
        block_height_mip0(div_round_up(texture.height, block_height))
    });

    let mut mips = Vec::with_capacity(texture.mipmap_count as usize);
    let mut layer_relative_offset = 0usize;
    for mip in 0..texture.mipmap_count {
        let mip_width = max(div_round_up(texture.width >> mip, block_width), 1);
        let mip_height = max(div_round_up(texture.height >> mip, block_height), 1);
        let mip_block_height = mip_block_height(mip_height, block_height_mip0);
        let tiled_size = swizzled_mip_size(
            mip_width,
            mip_height,
            1,
            mip_block_height,
            texture.bytes_per_pixel,
        );

        mips.push(MipLayout {
            width: mip_width,
            height: mip_height,
            block_height: mip_block_height,
            tiled_size,
            layer_relative_offset,
        });

        layer_relative_offset = layer_relative_offset
            .checked_add(tiled_size)
            .ok_or_else(|| invalid_surface(texture))?;
    }

    let layer_stride = if texture.layer_count > 1 {
        align_layer_size(
            layer_relative_offset,
            texture.height,
            1,
            block_height_mip0,
            1,
        )
    } else {
        layer_relative_offset
    };

    let surface_size = layer_stride
        .checked_mul(texture.layer_count as usize)
        .ok_or_else(|| invalid_surface(texture))?;

    Ok((mips, layer_stride, surface_size))
}

fn validate_region(texture: &TextureInfo, region: &DirtyRegion<'_>) -> Result<(), UpdateError> {
    if region.layer >= texture.layer_count {
        return Err(UpdateError::LayerOutOfBounds {
            layer: region.layer,
            layer_count: texture.layer_count,
        });
    }
    if region.mip >= texture.mipmap_count {
        return Err(UpdateError::MipOutOfBounds {
            mip: region.mip,
            mipmap_count: texture.mipmap_count,
        });
    }
    if region.width == 0 || region.height == 0 {
        return Err(UpdateError::EmptyRegion {
            layer: region.layer,
            mip: region.mip,
        });
    }

    let mip_pixel_width = max(texture.width >> region.mip, 1);
    let mip_pixel_height = max(texture.height >> region.mip, 1);

    let right = region
        .x
        .checked_add(region.width)
        .ok_or_else(|| UpdateError::RegionOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width: mip_pixel_width,
            mip_height: mip_pixel_height,
        })?;
    let bottom = region
        .y
        .checked_add(region.height)
        .ok_or_else(|| UpdateError::RegionOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width: mip_pixel_width,
            mip_height: mip_pixel_height,
        })?;
    if right > mip_pixel_width || bottom > mip_pixel_height {
        return Err(UpdateError::RegionOutOfBounds {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            mip_width: mip_pixel_width,
            mip_height: mip_pixel_height,
        });
    }

    let block_width = texture.block_dim.width.get();
    let block_height = texture.block_dim.height.get();

    // The origin always has to sit on a compressed block boundary.
    // Region extents may only be partial blocks when they are the texture's
    // own rightmost or bottommost tail.
    let touches_right_edge = right == mip_pixel_width;
    let touches_bottom_edge = bottom == mip_pixel_height;
    let horizontally_aligned =
        region.x % block_width == 0 && (touches_right_edge || region.width % block_width == 0);
    let vertically_aligned = region.y % block_height == 0
        && (touches_bottom_edge || region.height % block_height == 0);
    if !horizontally_aligned || !vertically_aligned {
        return Err(UpdateError::MisalignedRegion {
            layer: region.layer,
            mip: region.mip,
            x: region.x,
            y: region.y,
            width: region.width,
            height: region.height,
            block_width,
            block_height,
        });
    }

    let region_blocks_width = div_round_up(region.width, block_width);
    let region_blocks_height = div_round_up(region.height, block_height);
    let minimum_pitch = region_blocks_width as usize * texture.bytes_per_pixel as usize;
    let pitch = region.pitch_in_bytes.unwrap_or(minimum_pitch);
    if pitch < minimum_pitch {
        return Err(UpdateError::InvalidPitch {
            layer: region.layer,
            mip: region.mip,
            pitch,
            minimum_pitch,
        });
    }

    let expected_size = pitch
        .checked_mul(region_blocks_height as usize - 1)
        .and_then(|size| size.checked_add(minimum_pitch))
        .ok_or_else(|| invalid_surface(texture))?;
    if region.data.len() < expected_size {
        return Err(UpdateError::NotEnoughData {
            layer: region.layer,
            mip: region.mip,
            expected_size,
            actual_size: region.data.len(),
        });
    }

    Ok(())
}

#[allow(clippy::too_many_arguments)]
fn check_region_offsets(
    texture: &TextureInfo,
    mip: &MipLayout,
    layer_stride: usize,
    surface_size: usize,
    block_width: u32,
    block_height: u32,
    region: &DirtyRegion<'_>,
) -> Result<(), UpdateError> {
    let layer_base = layer_stride
        .checked_mul(region.layer as usize)
        .ok_or_else(|| invalid_surface(texture))?;
    let mip_start = layer_base + mip.layer_relative_offset;
    let mip_end = mip_start + mip.tiled_size;

    for_each_region_byte(
        region,
        mip,
        layer_base,
        texture.bytes_per_pixel,
        block_width,
        block_height,
        |target, _| {
            if target < mip_start || target >= mip_end || target >= surface_size {
                return Err(UpdateError::OffsetOutOfBounds {
                    layer: region.layer,
                    mip: region.mip,
                    offset: target,
                    surface_size,
                });
            }
            Ok(())
        },
    )
}

// Walks every byte of a region in the compressed block grid order used for
// tiling. The callback receives the tiled offset relative to the texture
// allocation and the corresponding source index inside the region's data.
fn for_each_region_byte<F>(
    region: &DirtyRegion<'_>,
    mip: &MipLayout,
    layer_base: usize,
    bytes_per_pixel: u32,
    block_width: u32,
    block_height: u32,
    mut visit: F,
) -> Result<(), UpdateError>
where
    F: FnMut(usize, usize) -> Result<(), UpdateError>,
{
    let region_blocks_width = div_round_up(region.width, block_width);
    let region_blocks_height = div_round_up(region.height, block_height);
    let pitch = region
        .pitch_in_bytes
        .unwrap_or(region_blocks_width as usize * bytes_per_pixel as usize);

    let origin_block_x = region.x / block_width;
    let origin_block_y = region.y / block_height;

    for block_y in 0..region_blocks_height {
        for block_x in 0..region_blocks_width {
            // A compressed block is a single "pixel" in the tiled byte grid.
            let tiled_x = (origin_block_x + block_x) * bytes_per_pixel;
            let tiled_y = origin_block_y + block_y;
            debug_assert!(tiled_y < mip.height);

            for byte_in_block in 0..bytes_per_pixel {
                let tiled_offset = swizzled_offset_2d(
                    tiled_x + byte_in_block,
                    tiled_y,
                    mip.width,
                    mip.block_height,
                    bytes_per_pixel,
                );
                let target = layer_base + mip.layer_relative_offset + tiled_offset;
                let source = block_y as usize * pitch
                    + block_x as usize * bytes_per_pixel as usize
                    + byte_in_block as usize;
                visit(target, source)?;
            }
        }
    }
    Ok(())
}

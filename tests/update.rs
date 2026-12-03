//! Integration tests for incremental block linear updates.
//!
//! These tests avoid external crates so they can be built the same way as
//! `example/update.rs`: compile the crate as an rlib with `rustc` and link
//! the test binary against it.
use std::collections::BTreeSet;

use tegra_swizzle::surface::{deswizzle_surface, swizzle_surface, BlockDim};
use tegra_swizzle::update::{swizzle_update, DirtyRegion, TextureInfo, UpdateError, WriteSegment};

// Deterministic pseudo random source so failures are reproducible.
struct Rng(u64);

impl Rng {
    fn new(seed: u64) -> Self {
        Rng(seed)
    }

    fn next_byte(&mut self) -> u8 {
        // Constants from Knuth's LCG.
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        (self.0 >> 33) as u8
    }
}

fn mip_dims(width: u32, height: u32, mip: u32) -> (u32, u32) {
    let w = if mip == 0 { width } else { (width >> mip).max(1) };
    let h = if mip == 0 { height } else { (height >> mip).max(1) };
    (w, h)
}

// Offsets into the tightly packed linear surface buffer, whose ordering is
// layer major and then mip major, matching deswizzle_surface. Dimensions are
// measured in compressed blocks when the format uses block compression.
fn linear_mip_offsets(
    width: u32,
    height: u32,
    block_dim: BlockDim,
    bpp: u32,
    mipmap_count: u32,
    layer_count: u32,
) -> (Vec<Vec<usize>>, usize) {
    let bw = block_dim.width.get();
    let bh = block_dim.height.get();
    let mut offsets = Vec::new();
    let mut cursor = 0usize;
    for _ in 0..layer_count {
        let mut layer = Vec::new();
        for mip in 0..mipmap_count {
            layer.push(cursor);
            let (w, h) = mip_dims(width, height, mip);
            let blocks_w = w.div_ceil(bw);
            let blocks_h = h.div_ceil(bh);
            cursor += blocks_w as usize * blocks_h as usize * bpp as usize;
        }
        offsets.push(layer);
    }
    (offsets, cursor)
}

fn apply_segments(tiled: &mut [u8], segments: &[WriteSegment]) {
    for segment in segments {
        let end = segment.offset + segment.data.len();
        tiled[segment.offset..end].copy_from_slice(&segment.data);
    }
}

fn covered_offsets(segments: &[WriteSegment]) -> BTreeSet<usize> {
    let mut covered = BTreeSet::new();
    for segment in segments {
        for offset in segment.offset..segment.offset + segment.data.len() {
            assert!(covered.insert(offset), "segments must not overlap");
        }
    }
    covered
}

fn assert_segments_sorted(segments: &[WriteSegment]) {
    for pair in segments.windows(2) {
        assert!(pair[0].offset < pair[1].offset);
        assert!(pair[0].offset + pair[0].data.len() <= pair[1].offset);
    }
}

fn diff_offsets(current: &[u8], next: &[u8]) -> BTreeSet<usize> {
    current
        .iter()
        .zip(next.iter())
        .enumerate()
        .filter(|(_, (a, b))| a != b)
        .map(|(offset, _)| offset)
        .collect()
}

fn full_swizzle(texture: &TextureInfo, linear: &[u8]) -> Vec<u8> {
    swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        linear,
        texture.block_dim,
        texture.block_height_mip0,
        texture.bytes_per_pixel,
        texture.mipmap_count,
        texture.layer_count,
    )
    .unwrap()
}

fn npot_texture() -> TextureInfo {
    // Same non power of two, two layer mip chain used by example/update.rs.
    TextureInfo {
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

// Copies a rectangle of independently laid out linear pixels (or blocks) into
// the packed linear mip buffer and returns the rectangle's own source bytes.
// The fill callback receives the byte's index and the byte currently stored
// at that position, so tests can guarantee the new value differs.
fn make_region_pixels(
    linear: &mut [u8],
    mip_offset: usize,
    mip_width_in_blocks: u32,
    bpp: u32,
    x: u32,
    y: u32,
    width: u32,
    height: u32,
    fill: impl Fn(usize, u8) -> u8,
) -> Vec<u8> {
    let row_bytes = width as usize * bpp as usize;
    let mip_pitch = mip_width_in_blocks as usize * bpp as usize;
    let mut source = vec![0u8; row_bytes * height as usize];
    for row in 0..height as usize {
        let dst = mip_offset + (y as usize + row) * mip_pitch + x as usize * bpp as usize;
        for column in 0..row_bytes {
            let index = row * row_bytes + column;
            source[index] = fill(index, linear[dst + column]);
        }
        linear[dst..dst + row_bytes]
            .copy_from_slice(&source[row * row_bytes..(row + 1) * row_bytes]);
    }
    source
}

#[test]
fn incremental_updates_match_full_swizzle_and_preserve_other_bytes() {
    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;
    let (offsets, linear_len) =
        linear_mip_offsets(19, 9, texture.block_dim, bpp, texture.mipmap_count, texture.layer_count);

    // Build the initial packed linear surface and tile it as the reference.
    let mut rng = Rng::new(0x5eed_1234);
    let mut linear = vec![0u8; linear_len];
    for byte in linear.iter_mut() {
        *byte = rng.next_byte();
    }
    let initial_tiled = full_swizzle(&texture, &linear);
    let mut tiled = initial_tiled.clone();

    // First update: a base mip rectangle in layer 0 that crosses both GOB
    // boundaries (the 64 byte / 16 pixel width boundary and the 8 row boundary).
    let base_source = make_region_pixels(
        &mut linear,
        offsets[0][0],
        19,
        bpp,
        8,
        4,
        11,
        5,
        |_, old| old ^ 0xA5,
    );
    let base_region = DirtyRegion::new(0, 0, 8, 4, 11, 5, &base_source);

    let base_segments = swizzle_update(&texture, &[base_region]).unwrap();
    assert!(!base_segments.is_empty());
    assert_segments_sorted(&base_segments);
    let base_covered = covered_offsets(&base_segments);

    let reference = full_swizzle(&texture, &linear);

    // The segment set is exactly the set of bytes a full re-swizzle changes.
    assert_eq!(base_covered, diff_offsets(&initial_tiled, &reference));
    apply_segments(&mut tiled, &base_segments);
    assert_eq!(tiled, reference);

    // Second update: the smallest mip in the other layer.
    let (small_w, small_h) = mip_dims(19, 9, 2);
    assert_eq!((4, 2), (small_w, small_h));
    let small_source = make_region_pixels(
        &mut linear,
        offsets[1][2],
        small_w,
        bpp,
        0,
        0,
        small_w,
        small_h,
        |_, old| old ^ 0x5A,
    );
    let small_region = DirtyRegion::new(1, 2, 0, 0, small_w, small_h, &small_source);

    let small_segments = swizzle_update(&texture, &[small_region]).unwrap();
    assert_segments_sorted(&small_segments);
    let small_covered = covered_offsets(&small_segments);
    assert!(
        base_covered.is_disjoint(&small_covered),
        "the two updates target different layer/mip storage"
    );

    let final_reference = full_swizzle(&texture, &linear);
    assert_eq!(small_covered, diff_offsets(&reference, &final_reference));
    apply_segments(&mut tiled, &small_segments);
    assert_eq!(tiled, final_reference);

    // Every byte outside both updates still holds the initial upload:
    // holes, alignment padding, untouched layers and mips are all preserved.
    let all_covered: BTreeSet<usize> = base_covered.union(&small_covered).copied().collect();
    for (offset, initial_byte) in initial_tiled.iter().enumerate() {
        if !all_covered.contains(&offset) {
            assert_eq!(tiled[offset], *initial_byte);
        }
    }

    // Untiling the incrementally updated texture recovers the linear data.
    let untiled = deswizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &tiled,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        texture.mipmap_count,
        texture.layer_count,
    )
    .unwrap();
    assert_eq!(untiled, linear);
}

#[test]
fn segments_stay_split_across_unwritten_padding() {
    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;

    // One rectangle lives in the first GOB and another in the second GOB.
    let first = vec![0x11u8; 4 * 4 * bpp as usize];
    let second = vec![0x22u8; 3 * 4 * bpp as usize];
    let regions = [
        DirtyRegion::new(0, 0, 0, 0, 4, 4, &first),
        DirtyRegion::new(0, 0, 16, 0, 3, 4, &second),
    ];

    let segments = swizzle_update(&texture, &regions).unwrap();
    assert!(segments.len() >= 2, "the GOB gap must not be swallowed");
    assert_segments_sorted(&segments);

    // The gap between the two GOBs contains no segment bytes.
    let covered = covered_offsets(&segments);
    let surface_size = tegra_swizzle::surface::swizzled_surface_size(
        texture.width,
        texture.height,
        texture.depth,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        1,
        1,
    );
    assert!(covered.len() < surface_size);

    // All segment data lands in the same place as a full swizzle.
    let mut linear = vec![0u8; 19 * 9 * bpp as usize];
    for row in 0..4 {
        let pitch = 19 * bpp as usize;
        linear[row * pitch..row * pitch + 4 * bpp as usize]
            .copy_from_slice(&first[row * 4 * bpp as usize..(row + 1) * 4 * bpp as usize]);
        linear[row * pitch + 16 * bpp as usize..row * pitch + 19 * bpp as usize]
            .copy_from_slice(&second[row * 3 * bpp as usize..(row + 1) * 3 * bpp as usize]);
    }
    let reference = swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &linear,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        1,
        1,
    )
    .unwrap();

    // Padding is zero in both the full swizzle and the zeroed target buffer.
    let mut tiled = vec![0u8; reference.len()];
    apply_segments(&mut tiled, &segments);
    for offset in covered {
        assert_eq!(tiled[offset], reference[offset]);
    }
}

#[test]
fn overlapping_regions_let_the_later_region_win() {
    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;
    let (offsets, _) = linear_mip_offsets(19, 9, texture.block_dim, bpp, 1, 1);

    let mut linear = vec![0u8; 19 * 9 * bpp as usize];
    let first = make_region_pixels(&mut linear, offsets[0][0], 19, bpp, 0, 0, 16, 8, |_, _| 0x11);
    // The second region overlaps the first in pixels x = 8..16, extends to the
    // right texture edge, and crosses the 16 pixel GOB boundary.
    let second = make_region_pixels(&mut linear, offsets[0][0], 19, bpp, 8, 4, 11, 4, |_, _| 0x22);

    let segments = swizzle_update(
        &texture,
        &[
            DirtyRegion::new(0, 0, 0, 0, 16, 8, &first),
            DirtyRegion::new(0, 0, 8, 4, 11, 4, &second),
        ],
    )
    .unwrap();
    assert_segments_sorted(&segments);

    let reference = swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &linear,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        1,
        1,
    )
    .unwrap();

    let mut tiled = vec![0u8; reference.len()];
    apply_segments(&mut tiled, &segments);
    assert_eq!(tiled, reference);

    // Every byte of the second region's own update carries its fill value,
    // proving it won the overlap against the earlier region.
    let overlap_segments =
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 8, 4, 11, 4, &second)]).unwrap();
    for segment in overlap_segments {
        for value in segment.data {
            assert_eq!(value, 0x22);
        }
    }
}

#[test]
fn padded_pitch_bytes_are_ignored() {
    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;

    let valid_row_bytes = 4 * bpp as usize;
    let pitch = valid_row_bytes + 12;
    let mut source = vec![0u8; pitch * 4];
    for row in 0..4 {
        for column in 0..valid_row_bytes {
            source[row * pitch + column] = 0x40 + ((column % 8) as u8);
        }
        for padding in 0..12 {
            source[row * pitch + valid_row_bytes + padding] = 0xEE;
        }
    }

    let region = DirtyRegion {
        layer: 0,
        mip: 0,
        x: 0,
        y: 0,
        width: 4,
        height: 4,
        pitch_in_bytes: Some(pitch),
        data: &source,
    };
    let segments = swizzle_update(&texture, &[region]).unwrap();
    for segment in &segments {
        assert!(!segment.data.contains(&0xEE), "row padding must never be uploaded");
    }

    let mut linear = vec![0u8; 19 * 9 * bpp as usize];
    for row in 0..4 {
        let start = row * 19 * bpp as usize;
        linear[start..start + valid_row_bytes]
            .copy_from_slice(&source[row * pitch..row * pitch + valid_row_bytes]);
    }
    let reference = swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &linear,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        1,
        1,
    )
    .unwrap();
    let mut tiled = vec![0u8; reference.len()];
    apply_segments(&mut tiled, &segments);
    for segment in &segments {
        let end = segment.offset + segment.data.len();
        assert_eq!(tiled[segment.offset..end], reference[segment.offset..end]);
    }
}

#[test]
fn compressed_block_alignment_and_texture_tails() {
    let texture = TextureInfo {
        width: 18,
        height: 18,
        depth: 1,
        block_dim: BlockDim::block_4x4(),
        block_height_mip0: None,
        bytes_per_pixel: 16,
        mipmap_count: 2,
        layer_count: 1,
    };

    // An interior rectangle must be aligned to the 4x4 block grid.
    let aligned = vec![0x33u8; 2 * 2 * 16];
    swizzle_update(&texture, &[DirtyRegion::new(0, 0, 4, 4, 8, 8, &aligned)]).unwrap();

    let bad_origin = vec![0u8; 16];
    assert!(matches!(
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 1, 0, 4, 4, &bad_origin)]),
        Err(UpdateError::MisalignedRegion { .. })
    ));

    let bad_width = vec![0u8; 2 * 16];
    assert!(matches!(
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 4, 0, 5, 4, &bad_width)]),
        Err(UpdateError::MisalignedRegion { .. })
    ));

    // The rightmost and bottommost tail may use a partial block.
    let tail = vec![0x44u8; 16];
    let tail_segments =
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 16, 16, 2, 2, &tail)]).unwrap();
    assert_eq!(16, tail_segments.iter().map(|s| s.data.len()).sum::<usize>());

    // A partial block is rejected when it does not sit on the texture edge.
    assert!(matches!(
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 8, 8, 2, 2, &tail)]),
        Err(UpdateError::MisalignedRegion { .. })
    ));

    // The edge exception also applies on a smaller mip level.
    let mip_tail = vec![0x55u8; 2 * 2 * 16];
    swizzle_update(&texture, &[DirtyRegion::new(0, 1, 4, 4, 5, 5, &mip_tail)]).unwrap();

    // An aligned compressed update matches a full swizzle of the surface.
    let (offsets, linear_len) =
        linear_mip_offsets(18, 18, texture.block_dim, 16, texture.mipmap_count, 1);
    let mut linear = vec![0u8; linear_len];
    let mut rng = Rng::new(0xbc_bc);
    for byte in linear.iter_mut() {
        *byte = rng.next_byte();
    }
    // Region in blocks (1, 1) with size 2x2 blocks, i.e. pixels (4, 4, 8, 8).
    let cross_source =
        make_region_pixels(&mut linear, offsets[0][0], 5, 16, 1, 1, 2, 2, |_, old| {
            old ^ 0x66
        });
    let segments =
        swizzle_update(&texture, &[DirtyRegion::new(0, 0, 4, 4, 8, 8, &cross_source)]).unwrap();

    let reference = swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &linear,
        texture.block_dim,
        texture.block_height_mip0,
        16,
        texture.mipmap_count,
        texture.layer_count,
    )
    .unwrap();
    let mut tiled = vec![0u8; reference.len()];
    apply_segments(&mut tiled, &segments);
    let covered = covered_offsets(&segments);
    for offset in covered {
        assert_eq!(tiled[offset], reference[offset]);
    }
}

#[test]
fn invalid_batches_are_rejected_before_any_output() {
    let texture = npot_texture();

    assert!(matches!(
        swizzle_update(
            &TextureInfo { depth: 2, ..texture },
            &[DirtyRegion::new(0, 0, 0, 0, 1, 1, &[0, 0, 0, 0])],
        ),
        Err(UpdateError::UnsupportedDepth { depth: 2 })
    ));

    let good_data = vec![0u8; 4 * 4 * 4];
    let good = DirtyRegion::new(0, 0, 0, 0, 4, 4, &good_data);
    let bad_layer = DirtyRegion::new(9, 0, 0, 0, 1, 1, &[0, 0, 0, 0]);
    assert!(matches!(
        swizzle_update(&texture, &[good, bad_layer]),
        Err(UpdateError::LayerOutOfBounds { layer: 9, .. })
    ));

    let bad_mip = DirtyRegion::new(0, 9, 0, 0, 1, 1, &[0, 0, 0, 0]);
    assert!(matches!(
        swizzle_update(&texture, &[good, bad_mip]),
        Err(UpdateError::MipOutOfBounds { mip: 9, .. })
    ));

    let oob_data = vec![0u8; 8 * 4 * 4];
    let out_of_bounds = DirtyRegion::new(0, 0, 16, 8, 8, 4, &oob_data);
    assert!(matches!(
        swizzle_update(&texture, &[out_of_bounds]),
        Err(UpdateError::RegionOutOfBounds { .. })
    ));

    let empty_data = vec![0u8; 16];
    let empty = DirtyRegion::new(0, 0, 0, 0, 0, 4, &empty_data);
    assert!(matches!(
        swizzle_update(&texture, &[empty]),
        Err(UpdateError::EmptyRegion { .. })
    ));

    let pitch_data = vec![0u8; 32];
    let bad_pitch = DirtyRegion {
        layer: 0,
        mip: 0,
        x: 0,
        y: 0,
        width: 4,
        height: 2,
        pitch_in_bytes: Some(8),
        data: &pitch_data,
    };
    assert!(matches!(
        swizzle_update(&texture, &[bad_pitch]),
        Err(UpdateError::InvalidPitch { .. })
    ));

    let short_buffer = vec![0u8; 4 * 4 * 4 - 1];
    let short_data = DirtyRegion::new(0, 0, 0, 0, 4, 4, &short_buffer);
    assert!(matches!(
        swizzle_update(&texture, &[short_data]),
        Err(UpdateError::NotEnoughData { .. })
    ));

    for field in ["width", "height", "bytes_per_pixel", "mipmap_count", "layer_count"] {
        let mut broken = texture;
        match field {
            "width" => broken.width = 0,
            "height" => broken.height = 0,
            "bytes_per_pixel" => broken.bytes_per_pixel = 0,
            "mipmap_count" => broken.mipmap_count = 0,
            "layer_count" => broken.layer_count = 0,
            _ => unreachable!(),
        }
        assert!(matches!(
            swizzle_update(
                &broken,
                &[DirtyRegion::new(0, 0, 0, 0, 1, 1, &[0, 0, 0, 0])],
            ),
            Err(UpdateError::InvalidTexture { field: actual, .. }) if actual == field
        ));
    }

    // An empty batch writes nothing and needs no source data.
    assert!(swizzle_update(&texture, &[]).unwrap().is_empty());
}

#[test]
fn full_mip_update_is_equivalent_to_tiling_that_mip() {
    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;

    // Updating every block of mip 0 must reproduce the tiled mip exactly.
    // Padding bytes are zero in both buffers because tiling never writes them.
    let mut rng = Rng::new(0x1234_abcd);
    let source: Vec<u8> = (0..19 * 9 * bpp).map(|_| rng.next_byte()).collect();
    let region = DirtyRegion::new(0, 0, 0, 0, 19, 9, &source);
    let segments = swizzle_update(&texture, &[region]).unwrap();

    let full_tiled = swizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &source,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        1,
        1,
    )
    .unwrap();

    let mut tiled = vec![0u8; full_tiled.len()];
    apply_segments(&mut tiled, &segments);
    assert_eq!(tiled, full_tiled);
}

#[test]
fn randomized_overlapping_batch_matches_full_swizzle() {
    struct PendingRegion {
        layer: u32,
        mip: u32,
        x: u32,
        y: u32,
        width: u32,
        height: u32,
        source: Vec<u8>,
    }

    let texture = npot_texture();
    let bpp = texture.bytes_per_pixel;
    let (offsets, linear_len) =
        linear_mip_offsets(19, 9, texture.block_dim, bpp, texture.mipmap_count, texture.layer_count);

    let mut rng = Rng::new(0xf00d_cafe);
    let mut linear = vec![0u8; linear_len];
    for byte in linear.iter_mut() {
        *byte = rng.next_byte();
    }
    let initial_tiled = full_swizzle(&texture, &linear);
    let mut tiled = initial_tiled.clone();

    // Build a batch of random rectangles spread over every layer and mip.
    // Rectangles deliberately overlap so later regions must win.
    let mut pending = Vec::new();
    for _ in 0..40 {
        let layer = rng.0 as u32 % texture.layer_count;
        let mip = rng.0 as u32 % texture.mipmap_count;
        let (mip_w, mip_h) = mip_dims(19, 9, mip);
        let width = 1 + rng.0 as u32 % mip_w;
        let height = 1 + rng.0 as u32 % mip_h;
        let x = rng.0 as u32 % (mip_w - width + 1);
        let y = rng.0 as u32 % (mip_h - height + 1);

        let source = make_region_pixels(
            &mut linear,
            offsets[layer as usize][mip as usize],
            mip_w,
            bpp,
            x,
            y,
            width,
            height,
            |_, old| old ^ 0x3c,
        );
        pending.push(PendingRegion {
            layer,
            mip,
            x,
            y,
            width,
            height,
            source,
        });
    }

    // Submit the whole batch at once, which exercises overlap resolution and
    // segment merging in a single call.
    let regions: Vec<DirtyRegion<'_>> = pending
        .iter()
        .map(|region| {
            DirtyRegion::new(
                region.layer,
                region.mip,
                region.x,
                region.y,
                region.width,
                region.height,
                &region.source,
            )
        })
        .collect();
    let segments = swizzle_update(&texture, &regions).unwrap();
    assert_segments_sorted(&segments);

    let covered = covered_offsets(&segments);
    apply_segments(&mut tiled, &segments);

    let reference = full_swizzle(&texture, &linear);
    assert_eq!(tiled, reference);

    // Everything outside the batch still holds the initial upload, including
    // padding, untouched layers and untouched mips.
    for (offset, initial_byte) in initial_tiled.iter().enumerate() {
        if !covered.contains(&offset) {
            assert_eq!(tiled[offset], *initial_byte);
        }
    }

    // Untiling still returns exactly the linear surface.
    let untiled = deswizzle_surface(
        texture.width,
        texture.height,
        texture.depth,
        &tiled,
        texture.block_dim,
        texture.block_height_mip0,
        bpp,
        texture.mipmap_count,
        texture.layer_count,
    )
    .unwrap();
    assert_eq!(untiled, linear);
}

//! End-to-end verification for incremental block-linear update segments.
//!
//! Builds with plain rustc and no external crates (see task_support/baseline.sh):
//!   rustc --edition=2018 --crate-name tegra_swizzle --crate-type rlib \
//!       --cfg 'feature="std"' src/lib.rs -o libtegra_swizzle.rlib
//!   rustc --edition=2018 example/update.rs \
//!       --extern tegra_swizzle=libtegra_swizzle.rlib -o update
//!
//! The program:
//!  1. Keeps the original full swizzle/deswizzle round trip for a two-layer,
//!     three-mip chain with non-power-of-two dimensions (19x9, 9x4, 4x2).
//!  2. Uploads the whole chain once with the full swizzle, then applies batches
//!     of incremental segments to the in-memory "video memory" image, first for
//!     the base mip and then for the smallest mip. Every patched image is
//!     compared byte-for-byte against a fresh full swizzle of the updated linear
//!     source, and deswizzled back to check the decoded contents.
//!  3. Checks exactly which bytes changed and that all bytes outside the
//!     returned segments (holes, alignment/padding, other mips and layers)
//!     stay identical to the initial upload.
//!  4. Exercises a cross-GOB rectangle with overlapping updates where the later
//!     write wins, plus adjacent-write merging and a gap that must not be
//!     swallowed.
//!  5. Checks compressed 4x4 block alignment rules including the right/bottom
//!     tail exception and all validation errors.

use tegra_swizzle::surface::{deswizzle_surface, swizzle_surface, BlockDim};
use tegra_swizzle::update::{
    build_update_segments, TextureDescription, UpdateError, UpdateRegion, WriteSegment,
};

const MIP_DIMS: [(u32, u32); 3] = [(19, 9), (9, 4), (4, 2)];

fn main() {
    full_roundtrip_smoke();
    main_chain_sequential_updates();
    cross_gob_overlap_and_merging();
    compressed_blocks_and_validation();
    error_cases();

    println!("ALL INCREMENTAL UPDATE CHECKS PASSED");
}

/// The original example's complete round trip for the two-layer mip chain.
fn full_roundtrip_smoke() {
    let mut source = Vec::new();
    for (w, h) in MIP_DIMS {
        source.extend((0..w * h * 4).map(|i| (i % 251) as u8));
    }
    let one_layer = source.clone();
    source.extend(one_layer.iter().map(|v| 251 - *v));

    let block = BlockDim::uncompressed();
    let tiled = swizzle_surface(19, 9, 1, &source, block, None, 4, 3, 2).unwrap();
    let restored = deswizzle_surface(19, 9, 1, &tiled, block, None, 4, 3, 2).unwrap();
    assert_eq!(restored, source);
    assert!(source.len() < tiled.len());
    println!(
        "smoke: layers=2 mips=3 linear_bytes={} tiled_bytes={}",
        source.len(),
        tiled.len()
    );
}

/// Deterministic payload for a rectangle with an explicit source pitch.
/// Only the effective row bytes carry the pattern; pitch slack is filled
/// with a sentinel so accidental over-reads would be visible.
fn make_rect_payload(width_px: u32, height_px: u32, bpp: u32, pitch: usize, seed: u8) -> Vec<u8> {
    let row_bytes = width_px as usize * bpp as usize;
    let mut data = vec![0xEEu8; (height_px as usize - 1) * pitch + row_bytes];
    for row in 0..height_px as usize {
        for col in 0..row_bytes {
            data[row * pitch + col] = seed
                .wrapping_add((row as u8).wrapping_mul(17))
                .wrapping_add((col as u8).wrapping_mul(3));
        }
    }
    data
}

/// Applies returned segments to a copy of the tiled video-memory image.
fn apply_segments(vram: &mut [u8], segments: &[WriteSegment]) {
    for segment in segments {
        let end = segment.offset + segment.data.len();
        assert!(end <= vram.len(), "segment {:?} out of VRAM", segment);
        vram[segment.offset..end].copy_from_slice(&segment.data);
    }
}

/// Byte offset of a mip inside the tightly packed linear surface used as
/// input to `swizzle_surface` (layer-major, mip-major, no tiling padding).
fn linear_mip_base(desc: &TextureDescription, layer: u32, mip: u32) -> usize {
    let bw = desc.block_dim.width.get();
    let bh = desc.block_dim.height.get();
    let mut offset = layer as usize * linear_layer_size(desc);
    for m in 0..mip {
        let mw = tegra_swizzle::div_round_up(desc.width >> m, bw).max(1);
        let mh = tegra_swizzle::div_round_up(desc.height >> m, bh).max(1);
        offset += mw as usize * mh as usize * desc.bytes_per_pixel as usize;
    }
    offset
}

fn linear_layer_size(desc: &TextureDescription) -> usize {
    let bw = desc.block_dim.width.get();
    let bh = desc.block_dim.height.get();
    let mut total = 0;
    for m in 0..desc.mipmap_count {
        let mw = tegra_swizzle::div_round_up(desc.width >> m, bw).max(1);
        let mh = tegra_swizzle::div_round_up(desc.height >> m, bh).max(1);
        total += mw as usize * mh as usize * desc.bytes_per_pixel as usize;
    }
    total
}

/// Writes a region's source bytes into the tightly packed linear reference
/// image using the same pixel->block conversion as the library planner.
fn place_linear_region(linear: &mut [u8], desc: &TextureDescription, r: &UpdateRegion<'_>) {
    let bw = desc.block_dim.width.get();
    let bh = desc.block_dim.height.get();
    let mip_w_px = desc.width >> r.mip;
    let mip_h_px = desc.height >> r.mip;
    let grid_w = tegra_swizzle::div_round_up(mip_w_px, bw).max(1);

    let block_x0 = r.x / bw;
    let block_y0 = r.y / bh;
    let block_x1 = tegra_swizzle::div_round_up(r.x + r.width, bw);
    let block_y1 = tegra_swizzle::div_round_up(r.y + r.height, bh);
    let row_bytes = (block_x1 - block_x0) as usize * desc.bytes_per_pixel as usize;
    let linear_row_stride = grid_w as usize * desc.bytes_per_pixel as usize;
    let mip_base = linear_mip_base(desc, r.layer, r.mip);

    for row in 0..(block_y1 - block_y0) {
        let dst = mip_base
            + (block_y0 + row) as usize * linear_row_stride
            + block_x0 as usize * desc.bytes_per_pixel as usize;
        let src = row as usize * r.pitch;
        linear[dst..dst + row_bytes].copy_from_slice(&r.data[src..src + row_bytes]);
    }
    let _ = mip_h_px;
}

/// Computes the set of tiled offsets that correspond to valid linear bytes
/// for one mip, using an independent copy of the Tegra address formula.
/// Used only by the test to report alignment/padding bytes.
fn valid_tiled_offsets(
    desc: &TextureDescription,
    mip: u32,
    layer_base: usize,
) -> (Vec<usize>, usize) {
    use tegra_swizzle::swizzle::swizzled_mip_size;
    let bw = desc.block_dim.width.get();
    let bh = desc.block_dim.height.get();
    let mip_w_px = desc.width >> mip;
    let mip_h_px = desc.height >> mip;
    let gw = tegra_swizzle::div_round_up(mip_w_px, bw).max(1);
    let gh = tegra_swizzle::div_round_up(mip_h_px, bh).max(1);
    let bh0 = desc
        .block_height_mip0
        .unwrap_or_else(|| tegra_swizzle::block_height_mip0(tegra_swizzle::div_round_up(desc.height, bh)));
    let mbh = tegra_swizzle::mip_block_height(gh, bh0);
    let mbh_u = mbh as u32;
    let width_in_gobs = tegra_swizzle::div_round_up(gw * desc.bytes_per_pixel, 64);
    let block_size = 512u32 * mbh_u;
    let block_height_bytes = 8u32 * mbh_u;
    let mip_rel_base = mip_relative_base(desc, mip);
    let mip_size = swizzled_mip_size(gw, gh, 1, mbh, desc.bytes_per_pixel);

    let mut offsets = Vec::new();
    for y in 0..gh {
        for xb in 0..(gw * desc.bytes_per_pixel) {
            let x0 = (xb / 64) * 64;
            let y0 = (y / 8) * 8;
            let offset_y = (y0 / block_height_bytes)
                * block_size
                * width_in_gobs
                + ((y0 % block_height_bytes) / 8) * 512;
            let offset_x = (x0 / 64) * block_size;
            let gob_base = offset_y + offset_x;
            let within = ((xb % 64) / 32) * 256
                + ((y % 8) / 2) * 64
                + ((xb % 32) / 16) * 32
                + (y % 2) * 16
                + (xb % 16);
            offsets.push(layer_base + mip_rel_base + gob_base as usize + within as usize);
        }
    }
    offsets.sort_unstable();
    offsets.dedup();
    (offsets, mip_size)
}

fn mip_relative_base(desc: &TextureDescription, mip: u32) -> usize {
    let bw = desc.block_dim.width.get();
    let bh = desc.block_dim.height.get();
    let bh0 = desc
        .block_height_mip0
        .unwrap_or_else(|| tegra_swizzle::block_height_mip0(tegra_swizzle::div_round_up(desc.height, bh)));
    let mut base = 0;
    for m in 0..mip {
        let mw = tegra_swizzle::div_round_up(desc.width >> m, bw).max(1);
        let mh = tegra_swizzle::div_round_up(desc.height >> m, bh).max(1);
        let mbh = tegra_swizzle::mip_block_height(mh, bh0);
        base += tegra_swizzle::swizzle::swizzled_mip_size(mw, mh, 1, mbh, desc.bytes_per_pixel);
    }
    base
}

/// Runs one batch against a live `(linear, vram)` chain, checks the segment
/// plan against a full re-swizzle reference, and reports byte-level stats.
fn run_batch(
    desc: &TextureDescription,
    linear: &mut Vec<u8>,
    vram: &mut Vec<u8>,
    batch: &[UpdateRegion<'_>],
    label: &str,
) -> Vec<WriteSegment> {
    let segments = build_update_segments(desc, batch).unwrap();

    // The reference linear image receives the batch in order, so later
    // overlapping regions overwrite earlier ones exactly as specified.
    for region in batch {
        place_linear_region(linear, desc, region);
    }
    let expected_tiled = swizzle_surface(
        desc.width,
        desc.height,
        desc.depth,
        linear,
        desc.block_dim,
        desc.block_height_mip0,
        desc.bytes_per_pixel,
        desc.mipmap_count,
        desc.layer_count,
    )
    .unwrap();

    let before = vram.clone();
    apply_segments(vram, &segments);

    assert_eq!(vram.len(), expected_tiled.len(), "{}: surface length", label);
    assert_eq!(*vram, expected_tiled, "{}: patched VRAM != full swizzle reference", label);

    // Deswizzling the patched image must recover the updated linear contents.
    let restored = deswizzle_surface(
        desc.width,
        desc.height,
        desc.depth,
        vram,
        desc.block_dim,
        desc.block_height_mip0,
        desc.bytes_per_pixel,
        desc.mipmap_count,
        desc.layer_count,
    )
    .unwrap();
    assert_eq!(&restored, linear, "{}: deswizzled content mismatch", label);

    // Segments must be sorted, disjoint and inside the surface.
    for pair in segments.windows(2) {
        assert!(
            pair[0].offset + pair[0].data.len() <= pair[1].offset,
            "{}: overlapping or unsorted segments",
            label
        );
        assert!(pair[0].offset + pair[0].data.len() <= vram.len());
    }
    if let Some(last) = segments.last() {
        assert!(last.offset + last.data.len() <= vram.len());
    }

    // Every byte outside segment coverage must be unchanged from the upload.
    let mut covered = vec![false; vram.len()];
    let mut covered_bytes = 0usize;
    for segment in &segments {
        for i in segment.offset..segment.offset + segment.data.len() {
            covered[i] = true;
        }
        covered_bytes += segment.data.len();
    }
    let mut changed = 0usize;
    for i in 0..vram.len() {
        if vram[i] != before[i] {
            changed += 1;
            assert!(covered[i], "{}: byte {} changed outside a returned segment", label, i);
        }
        if !covered[i] {
            assert_eq!(vram[i], before[i], "{}: uncovered byte {} was modified", label, i);
        }
    }

    println!(
        "[{label}] segments={} segment_bytes={} changed_bytes={} preserved_bytes={}",
        segments.len(),
        covered_bytes,
        changed,
        vram.len() - changed
    );

    segments
}

/// The requested two-layer non-power-of-two mip chain, updated in order:
/// base mip first, then the small 4x2 mip.
fn main_chain_sequential_updates() {
    let desc = TextureDescription {
        width: 19,
        height: 9,
        depth: 1,
        block_dim: BlockDim::uncompressed(),
        block_height_mip0: None,
        bytes_per_pixel: 4,
        mipmap_count: 3,
        layer_count: 2,
    };

    // Initial linear chain, identical to the original example's source.
    let mut linear = Vec::new();
    for (w, h) in MIP_DIMS {
        linear.extend((0..w * h * 4).map(|i| (i % 251) as u8));
    }
    let layer0 = linear.clone();
    linear.extend(layer0.iter().map(|v| 251 - *v));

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
    assert_eq!(vram.len(), 6144);

    // Independent map of the base mip's valid tiled offsets (layer 0).
    let (valid0, mip0_size) = valid_tiled_offsets(&desc, 0, 0);
    assert_eq!(mip0_size, 2048);
    let valid_set = std_collect_set(&valid0);

    // --- Batch 1: modify the base level of layer 0.
    // R1 covers the complete first 16x8-pixel GOB (all 512 bytes), with a
    // source pitch larger than the effective 64-byte row.
    let r1_data = make_rect_payload(16, 8, 4, 72, 0x10);
    let r1 = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 0,
        y: 0,
        width: 16,
        height: 8,
        pitch: 72,
        data: &r1_data,
    };
    // R2 covers the unaligned right-tail column of the 19-wide mip
    // (pixels x=16..18, rows y=0..7), i.e. the partial second GOB column.
    let r2_data = make_rect_payload(3, 8, 4, 18, 0x40);
    let r2 = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 16,
        y: 0,
        width: 3,
        height: 8,
        pitch: 18,
        data: &r2_data,
    };

    let segs1 = run_batch(&desc, &mut linear, &mut vram, &[r1, r2], "chain/base-mip");

    // R1 fills the complete first GOB [0,512). R2's y=0 tail row maps to
    // [512,524) inside GOB column 1, which is numerically adjacent, so the
    // merger combines them into one 524-byte segment at offset 0. The 4-byte
    // within-chunk tail padding at [524,528) is unwritten and breaks merging.
    let first_seg = segs1
        .iter()
        .find(|s| s.offset == 0)
        .expect("base mip update should produce a segment at offset 0");
    assert_eq!(first_seg.data.len(), 524, "adjacent GOB/tail writes must merge");
    assert_eq!(&first_seg.data[..512], &vram[0..512]);
    // R2's row 0 payload (pitch 18, effective 12 bytes) lands at [512,524).
    assert_eq!(&vram[512..524], &r2_data[0..12]);
    // R2's row 1 payload lands at the permuted chunk [528,540).
    assert_eq!(&vram[528..540], &r2_data[18..30]);

    // Total written bytes are exactly R1's 512 plus R2's 8 rows * 12 bytes.
    let segment_bytes: usize = segs1.iter().map(|s| s.data.len()).sum();
    assert_eq!(segment_bytes, 512 + 8 * 12);
    // The remaining seven tail rows stay separate 12-byte runs because the
    // permutation leaves padding gaps between their destination chunks.
    let tail_run_count = segs1
        .iter()
        .filter(|s| s.offset >= 524 && s.offset < 1024 && s.data.len() == 12)
        .count();
    assert_eq!(tail_run_count, 7, "seven remaining tail rows should be separate runs");

    // Alignment/padding bytes inside the partial tail GOB must be untouched.
    // gob_offset(x=20, y=0) within GOB column 1 is 36 -> absolute 512 + 36.
    let padding_offset = 512 + 36;
    assert!(!valid_set.contains(&padding_offset), "test setup: offset is padding");
    assert_eq!(vram[padding_offset], 0, "tail GOB padding byte must stay zero");
    // Every reported segment target is a valid surface byte; merging never
    // reaches into a padding byte.
    for s in &segs1 {
        for off in s.offset..s.offset + s.data.len() {
            assert!(
                valid_set.contains(&off),
                "segment wrote a non-valid offset {}",
                off
            );
        }
    }
    // The known padding gap [524,528) is covered by no segment.
    for s in &segs1 {
        assert!(
            s.offset + s.data.len() <= 524 || s.offset >= 528,
            "segment swallowed tail padding gap [524,528)"
        );
    }

    // The other mips and the whole second layer must still equal the initial
    // upload bytes (run_batch already checks uncovered bytes, but assert the
    // known layout boundaries explicitly).
    // mip1 @2048..2560, mip2 @2560..3072, layer1 @3072..6144.
    let initial = swizzle_surface(
        desc.width,
        desc.height,
        desc.depth,
        &build_initial_chain(),
        desc.block_dim,
        desc.block_height_mip0,
        desc.bytes_per_pixel,
        desc.mipmap_count,
        desc.layer_count,
    )
    .unwrap();
    assert_eq!(vram[2048..3072], initial[2048..3072], "mip1/mip2 changed during base update");
    assert_eq!(vram[3072..6144], initial[3072..6144], "layer 1 changed during layer-0 update");

    // --- Batch 2: update the smallest mip (4x2 RGBA8) of layer 0.
    // Its 16-byte-wide, 2-row rectangle maps to a contiguous 32-byte range
    // at mip2's base offset 2560.
    let mip2_data = make_rect_payload(4, 2, 4, 19, 0x77);
    let mip2_region = UpdateRegion {
        layer: 0,
        mip: 2,
        x: 0,
        y: 0,
        width: 4,
        height: 2,
        pitch: 19,
        data: &mip2_data,
    };
    let segs2 = run_batch(&desc, &mut linear, &mut vram, &[mip2_region], "chain/small-mip");
    assert_eq!(segs2.len(), 1, "small full mip should be one segment");
    assert_eq!(segs2[0].offset, 2560, "mip2 tiled base is 2560");
    assert_eq!(segs2[0].data.len(), 32);
    assert_eq!(&segs2[0].data[..], &vram[2560..2592]);
    // The remaining 480 bytes of mip2's GOB are alignment padding and stay.
    assert_eq!(vram[2592..3072], initial[2592..3072], "mip2 GOB padding changed");
    // Base mip patches from batch 1 survive the second batch.
    assert_eq!(&vram[0..512], &first_seg.data[..512]);
    // Layer 1 is still the original upload.
    assert_eq!(vram[3072..6144], initial[3072..6144]);

    // Explicit decoded-content check of the updated small mip.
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
    let mip2_linear_base = linear_mip_base(&desc, 0, 2);
    let expected_mip2 = &linear[mip2_linear_base..mip2_linear_base + 32];
    assert_eq!(&restored[mip2_linear_base..mip2_linear_base + 32], expected_mip2);
    assert_eq!(expected_mip2[0..4], mip2_data[0..4]);

    println!("chain scenario: changed offsets sample: {:?}", changed_sample(&vram, &initial, 8));
}

fn build_initial_chain() -> Vec<u8> {
    let mut source = Vec::new();
    for (w, h) in MIP_DIMS {
        source.extend((0..w * h * 4).map(|i| (i % 251) as u8));
    }
    let one_layer = source.clone();
    source.extend(one_layer.iter().map(|v| 251 - *v));
    source
}

fn std_collect_set(values: &[usize]) -> std::collections::HashSet<usize> {
    values.iter().copied().collect()
}

fn changed_sample(a: &[u8], b: &[u8], n: usize) -> Vec<usize> {
    a.iter()
        .zip(b.iter())
        .enumerate()
        .filter_map(|(i, (x, y))| if x != y { Some(i) } else { None })
        .take(n)
        .collect()
}

/// Cross-GOB rectangle with an overlapping later update, plus merge/gap
/// structural checks on a 40x9 RGBA8 single-mip texture.
fn cross_gob_overlap_and_merging() {
    let desc = TextureDescription {
        width: 40,
        height: 9,
        depth: 1,
        block_dim: BlockDim::uncompressed(),
        block_height_mip0: None, // inferred BlockHeight::One for height 9
        bytes_per_pixel: 4,
        mipmap_count: 1,
        layer_count: 1,
    };
    // Tiled size: 3 GOB columns x 2 GOB rows = 3072 bytes.
    let mut linear = vec![0u8; 40 * 9 * 4];
    for (i, b) in linear.iter_mut().enumerate() {
        *b = (i % 251) as u8;
    }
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
    assert_eq!(vram.len(), 3072);

    // A spans pixels x=12..23 (bytes 48..95), crossing the 64-byte GOB
    // boundary at pixel x=16; rows y=2..5.
    let data_a = make_rect_payload(12, 4, 4, 52, 0x11);
    let a = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 12,
        y: 2,
        width: 12,
        height: 4,
        pitch: 52,
        data: &data_a,
    };
    // B overlaps A on x=18..23, y=3..5 and must win there.
    let data_b = make_rect_payload(8, 3, 4, 36, 0x99);
    let b = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 18,
        y: 3,
        width: 8,
        height: 3,
        pitch: 36,
        data: &data_b,
    };

    let segs = run_batch(&desc, &mut linear, &mut vram, &[a, b], "cross-gob/overlap");

    // Decode and check overlap resolution at pixel level.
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
    let pixel = |x: u32, y: u32| -> [u8; 4] {
        let off = (y as usize * 40 + x as usize) * 4;
        [restored[off], restored[off + 1], restored[off + 2], restored[off + 3]]
    };
    // Overlap pixel (20,4): local B coords (2,1) with pitch 36.
    let b_off = 1 * 36 + 2 * 4;
    assert_eq!(&pixel(20, 4)[..], &data_b[b_off..b_off + 4], "later B must win overlap");
    // A-only pixel (14,3): local A coords (2,1) with pitch 52.
    let a_off = 1 * 52 + 2 * 4;
    assert_eq!(&pixel(14, 3)[..], &data_a[a_off..a_off + 4], "A-only pixel must keep A");
    // B-only pixel (25,5): local B coords (7,2).
    let b_only = 2 * 36 + 7 * 4;
    assert_eq!(&pixel(25, 5)[..], &data_b[b_only..b_only + 4], "B-only pixel must be B");
    // Untouched pixel (0,0) keeps the initial pattern.
    assert_eq!(pixel(0, 0), [(0 % 251) as u8, (1 % 251) as u8, (2 % 251) as u8, (3 % 251) as u8]);

    // Segment structure: every segment is within the surface and the covered
    // intervals are disjoint.
    let mut ranges: Vec<(usize, usize)> =
        segs.iter().map(|s| (s.offset, s.offset + s.data.len())).collect();
    ranges.sort();
    for w in ranges.windows(2) {
        assert!(w[0].1 <= w[1].0);
    }
    println!("cross-gob overlap segments: {:?}", ranges);

    // --- Adjacent full-GOB writes merge into one 1024-byte segment.
    let mut linear2 = vec![0u8; 40 * 9 * 4];
    for (i, b) in linear2.iter_mut().enumerate() {
        *b = (i.wrapping_mul(7) % 251) as u8;
    }
    let mut vram2 = swizzle_surface(
        desc.width,
        desc.height,
        desc.depth,
        &linear2,
        desc.block_dim,
        desc.block_height_mip0,
        desc.bytes_per_pixel,
        desc.mipmap_count,
        desc.layer_count,
    )
    .unwrap();
    let g0 = make_rect_payload(16, 8, 4, 64, 0x01); // GOB (gx=0,gy=0)
    let g1 = make_rect_payload(16, 8, 4, 64, 0x02); // GOB (gx=1,gy=0)
    let c0 = UpdateRegion { x: 0, y: 0, width: 16, height: 8, pitch: 64, data: &g0, ..a };
    let c1 = UpdateRegion { x: 16, y: 0, width: 16, height: 8, pitch: 64, data: &g1, ..a };
    let merged = run_batch(&desc, &mut linear2, &mut vram2, &[c0, c1], "adjacent-gob-merge");
    assert_eq!(merged.len(), 1, "two adjacent GOBs must merge into one segment");
    assert_eq!(merged[0].offset, 0);
    assert_eq!(merged[0].data.len(), 1024);
    assert_eq!(&merged[0].data[..], &vram2[0..1024]);

    // --- A write in GOB column 2 must not merge across unwritten GOB column 1.
    let mut linear3 = vec![1u8; 40 * 9 * 4];
    let mut vram3 = swizzle_surface(
        desc.width,
        desc.height,
        desc.depth,
        &linear3,
        desc.block_dim,
        desc.block_height_mip0,
        desc.bytes_per_pixel,
        desc.mipmap_count,
        desc.layer_count,
    )
    .unwrap();
    let initial3 = vram3.clone();
    let tail = make_rect_payload(8, 8, 4, 32, 0x55); // x=32..39 tail of GOB column 2
    let d = UpdateRegion { x: 32, y: 0, width: 8, height: 8, pitch: 32, data: &tail, ..a };
    let gap_segs = run_batch(&desc, &mut linear3, &mut vram3, &[d], "gob-gap-no-swallow");
    for s in &gap_segs {
        let lo = s.offset;
        let hi = s.offset + s.data.len();
        assert!(
            hi <= 512 || lo >= 1024,
            "segment {}..{} crossed unwritten GOB column 1 [512,1024)",
            lo,
            hi
        );
    }
    assert!(gap_segs.iter().any(|s| s.offset >= 1024), "tail GOB2 write must land at >=1024");
    // GOB column 1 stays exactly the initial upload bytes.
    assert_eq!(vram3[512..1024], initial3[512..1024], "gap GOB was swallowed");
}

/// Compressed BCn-style 4x4 blocks: aligned rects, tail exception, and
/// comparison against the full swizzle reference.
fn compressed_blocks_and_validation() {
    let desc = TextureDescription {
        width: 21,
        height: 11,
        depth: 1,
        block_dim: BlockDim::block_4x4(),
        block_height_mip0: None, // inferred BlockHeight::One (3 block rows)
        bytes_per_pixel: 16,     // one BC7 block
        mipmap_count: 1,
        layer_count: 1,
    };
    // 6x3 block grid = 18 blocks = 288 linear bytes.
    let mut linear = vec![0u8; 6 * 3 * 16];
    for (i, b) in linear.iter_mut().enumerate() {
        *b = ((i * 13 + 5) % 256) as u8;
    }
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
    assert_eq!(vram.len(), 1024); // 2 GOB columns x 1 GOB row

    // Interior block-aligned rect: pixels (4,4) 8x4 -> blocks (1,1)..(3,2).
    let interior = make_block_payload(2, 1, 16, 40, 0x33);
    let r1 = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 4,
        y: 4,
        width: 8,
        height: 4,
        pitch: 40,
        data: &interior,
    };
    let segs1 = run_batch(&desc, &mut linear, &mut vram, &[r1], "bc7/interior-blocks");
    assert!(!segs1.is_empty());

    // Right+bottom tail rect: pixels (16,8) 5x3 reaches both texture edges
    // (21x11); it covers block columns 4..6 and block row 2.
    let tail = make_block_payload(2, 1, 16, 48, 0x66);
    let r2 = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 16,
        y: 8,
        width: 5,
        height: 3,
        pitch: 48,
        data: &tail,
    };
    let segs2 = run_batch(&desc, &mut linear, &mut vram, &[r2], "bc7/right-bottom-tail");
    assert!(!segs2.is_empty());

    // The final patched image must deswizzle to the updated linear block data.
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
    assert_eq!(restored, linear);
    println!("bc7 case: segments interior={} tail={}", segs1.len(), segs2.len());
}

/// Payload for a rectangle counted in compressed blocks: `cols` block columns
/// by `rows` block rows, each block `block_bytes`; pitch is in bytes per row.
fn make_block_payload(cols: u32, rows: u32, block_bytes: u32, pitch: usize, seed: u8) -> Vec<u8> {
    let row_bytes = cols as usize * block_bytes as usize;
    let mut data = vec![0xEEu8; (rows as usize - 1) * pitch + row_bytes];
    for row in 0..rows as usize {
        for col in 0..row_bytes {
            data[row * pitch + col] = seed.wrapping_add((row as u8).wrapping_mul(13)).wrapping_add(col as u8);
        }
    }
    data
}

/// All error/validation paths must produce clear errors and no segments.
fn error_cases() {
    let desc = TextureDescription {
        width: 19,
        height: 9,
        depth: 1,
        block_dim: BlockDim::uncompressed(),
        block_height_mip0: None,
        bytes_per_pixel: 4,
        mipmap_count: 3,
        layer_count: 2,
    };
    let payload = vec![0u8; 1024];

    let expect_err = |res: Result<Vec<WriteSegment>, UpdateError>, tag: &str| {
        match res {
            Ok(segs) => panic!("{tag}: expected error but got {} segments", segs.len()),
            Err(e) => println!("error OK [{tag}]: {e}"),
        }
    };

    // depth > 1 is rejected even for an empty batch.
    let mut d3 = desc;
    d3.depth = 2;
    expect_err(build_update_segments(&d3, &[]), "depth-2");

    // Layer / mip out of range.
    let r = UpdateRegion {
        layer: 9,
        mip: 0,
        x: 0,
        y: 0,
        width: 1,
        height: 1,
        pitch: 4,
        data: &payload,
    };
    expect_err(build_update_segments(&desc, &[r]), "layer-range");
    let r = UpdateRegion { layer: 0, mip: 9, ..r };
    expect_err(build_update_segments(&desc, &[r]), "mip-range");

    // Rectangle outside the mip.
    let r = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 18,
        y: 0,
        width: 4,
        height: 1,
        pitch: 16,
        data: &payload,
    };
    expect_err(build_update_segments(&desc, &[r]), "rect-bounds");

    // Zero-size rectangle.
    let r = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 0,
        y: 0,
        width: 0,
        height: 4,
        pitch: 0,
        data: &payload,
    };
    expect_err(build_update_segments(&desc, &[r]), "empty-rect");

    // Compressed alignment violations with clear variants.
    let bc = TextureDescription {
        width: 21,
        height: 11,
        depth: 1,
        block_dim: BlockDim::block_4x4(),
        block_height_mip0: None,
        bytes_per_pixel: 16,
        mipmap_count: 1,
        layer_count: 1,
    };
    let bad_left = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 1,
        y: 0,
        width: 4,
        height: 4,
        pitch: 64,
        data: &payload,
    };
    match build_update_segments(&bc, &[bad_left]) {
        Err(UpdateError::MisalignedRectangle { edge: "left", .. }) => {}
        other => panic!("bad left alignment: {:?}", other),
    }
    let bad_right = UpdateRegion { x: 0, y: 0, width: 6, height: 4, ..bad_left };
    match build_update_segments(&bc, &[bad_right]) {
        Err(UpdateError::MisalignedRectangle { edge: "right", coordinate: 6, .. }) => {}
        other => panic!("bad right alignment: {:?}", other),
    }
    let bad_bottom = UpdateRegion { x: 0, y: 0, width: 4, height: 3, ..bad_left };
    match build_update_segments(&bc, &[bad_bottom]) {
        Err(UpdateError::MisalignedRectangle { edge: "bottom", coordinate: 3, .. }) => {}
        other => panic!("bad bottom alignment: {:?}", other),
    }

    // Pitch smaller than the effective row and short source data.
    let small_pitch = UpdateRegion {
        layer: 0,
        mip: 0,
        x: 0,
        y: 0,
        width: 16,
        height: 8,
        pitch: 32,
        data: &payload,
    };
    match build_update_segments(&desc, &[small_pitch]) {
        Err(UpdateError::PitchTooSmall { pitch: 32, required: 64 }) => {}
        other => panic!("pitch: {:?}", other),
    }
    let short_data = UpdateRegion {
        pitch: 64,
        data: &[0u8; 10],
        ..small_pitch
    };
    match build_update_segments(&desc, &[short_data]) {
        Err(UpdateError::NotEnoughSourceData { expected: 512, actual: 10 }) => {}
        other => panic!("short data: {:?}", other),
    }

    // A valid region followed by an invalid one must fail the whole batch
    // without producing segments.
    let good = UpdateRegion {
        layer: 0,
        mip: 2,
        x: 0,
        y: 0,
        width: 4,
        height: 2,
        pitch: 16,
        data: &payload,
    };
    let bad = UpdateRegion { layer: 0, mip: 0, x: 99, y: 0, width: 1, height: 1, pitch: 4, data: &payload };
    expect_err(build_update_segments(&desc, &[good, bad]), "atomic-batch-validation");

    // The flat convenience entry point agrees with the descriptor entry.
    let via_flat = tegra_swizzle::swizzle_update_segments(
        19, 9, 1, BlockDim::uncompressed(), None, 4, 3, 2, &[good],
    )
    .unwrap();
    let via_desc = build_update_segments(&desc, &[good]).unwrap();
    assert_eq!(via_flat, via_desc);
}

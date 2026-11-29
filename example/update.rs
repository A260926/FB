use tegra_swizzle::surface::{deswizzle_surface, swizzle_surface, BlockDim};

fn main() {
    let mut source = Vec::new();
    for (w, h) in [(19usize, 9usize), (9, 4), (4, 2)] {
        source.extend((0..w * h * 4).map(|i| (i % 251) as u8));
    }
    let one_layer = source.clone();
    source.extend(one_layer.iter().map(|v| 251 - *v));
    let block = BlockDim::uncompressed();
    let tiled = swizzle_surface(19, 9, 1, &source, block, None, 4, 3, 2).unwrap();
    let restored = deswizzle_surface(19, 9, 1, &tiled, block, None, 4, 3, 2).unwrap();
    assert_eq!(restored, source);
    assert!(source.len() < tiled.len());
    println!("tegra layers=2 mips=3 linear_bytes={} tiled_bytes={}", source.len(), tiled.len());
}

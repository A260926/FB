//! Times grayscale morphology on a synthetic image for a few structuring elements.
//!
//! Run with:
//! `cargo run --release --example grayscale_morphology`
use image::{GrayImage, Luma};
use imageproc::morphology::{Mask, grayscale_close, grayscale_dilate, grayscale_erode, grayscale_open};
use std::time::Instant;

fn synthetic(width: u32, height: u32) -> GrayImage {
    let mut state = 0x2545_f491_4f6c_dd1du64;
    GrayImage::from_fn(width, height, |x, y| {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        Luma([(((x * 5 + y * 3) % 256) as u64 / 2 + state % 64) as u8])
    })
}

fn line_mask(width: u32, height: u32) -> Mask {
    let img = GrayImage::from_pixel(width, height, Luma([255]));
    Mask::from_image(&img, (width / 2) as u8, (height / 2) as u8)
}

fn main() {
    let image = synthetic(1280, 960);
    let masks = [
        ("square r=1", Mask::square(1)),
        ("diamond r=3", Mask::diamond(3)),
        ("disk r=10", Mask::disk(10)),
        ("disk r=24", Mask::disk(24)),
        ("square r=16", Mask::square(16)),
        ("vertical 1x51", line_mask(1, 51)),
    ];
    type Op = fn(&GrayImage, &Mask) -> GrayImage;
    let ops: [(&str, Op); 4] = [
        ("dilate", grayscale_dilate),
        ("erode", grayscale_erode),
        ("open", grayscale_open),
        ("close", grayscale_close),
    ];
    println!("image {}x{}", image.width(), image.height());
    for (mask_name, mask) in &masks {
        for (op_name, op) in &ops {
            let start = Instant::now();
            let out = op(&image, mask);
            let ms = start.elapsed().as_secs_f64() * 1e3;
            let sum: u64 = out.as_raw().iter().map(|&v| v as u64).sum();
            println!("{mask_name:<14} {op_name:<6} {ms:9.2} ms  checksum {sum}");
        }
    }
}

#![no_main]
use libfuzzer_sys::fuzz_target;
use lzxd::{Lzxd, WindowSize};

fuzz_target!(|data: &[u8]| {
    const WINDOW_SIZES: &[WindowSize] = &[
        WindowSize::KB32,
        WindowSize::KB64,
        WindowSize::KB128,
        WindowSize::KB256,
        WindowSize::KB512,
        WindowSize::MB1,
        WindowSize::MB2,
        WindowSize::MB4,
        WindowSize::MB8,
        WindowSize::MB16,
        WindowSize::MB32,
    ];

    // Derive the output length from the input so the fuzzer can explore the chunk/block
    // boundary logic without a separate input channel.
    let (output_len, chunk) = match data.split_first() {
        Some((&len, rest)) => (usize::from(len), rest),
        None => (0, data),
    };

    for ws in WINDOW_SIZES {
        let mut lzxd = Lzxd::new(*ws);
        let _ = lzxd.decompress_next(chunk, output_len);
    }
});

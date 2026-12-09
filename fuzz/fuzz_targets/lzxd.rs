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

    // A chunk carries at most 32 KiB of uncompressed data; fuzz with the
    // maximum chunk size so every code path (including large block sizes and
    // all offset checks) is exercised. The decoder must never panic on any
    // input: malformed streams are reported as errors.
    for ws in WINDOW_SIZES {
        let mut lzxd = Lzxd::new(*ws);
        let _ = lzxd.decompress_next(data, lzxd::MAX_CHUNK_SIZE);
    }

    // Also exercise smaller requested output lengths, which change where the
    // decode loop stops relative to block boundaries.
    for output_len in [0usize, 1, 16, 256, 4096, 32 * 1024] {
        let mut lzxd = Lzxd::new(WindowSize::KB64);
        let _ = lzxd.decompress_next(data, output_len);
    }
});

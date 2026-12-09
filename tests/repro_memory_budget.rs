//! Regression tests for the memory-amplification incidents in `repro/`.
//!
//! Every shipped sample is a tiny frame that must be rejected with an error
//! before the decoder allocates in proportion to the lengths/counts declared
//! inside the frame. A counting global allocator measures the decoder-attributed
//! heap high-water mark inside a measurement window; the input bytes are read
//! before the baseline is snapshotted and therefore do not count against the
//! per-frame budget.
//!
//! This uses the `FrameDecoder` API with a `&[u8]` reader, which is available
//! in both the default `std` build and the `no_std` build of the library.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

/// The per-upload-frame extra-memory budget the ingestion layer allows.
const MEMORY_BUDGET: usize = 32 * 1024;

struct CountingAlloc;

static LIVE: AtomicUsize = AtomicUsize::new(0);
static BASELINE: AtomicUsize = AtomicUsize::new(0);
static PEAK_DELTA: AtomicUsize = AtomicUsize::new(0);

// SAFETY: the allocator delegates every allocation to the system allocator and
// only maintains atomically updated counters.
unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let ptr = System.alloc(layout);
        if !ptr.is_null() {
            LIVE.fetch_add(layout.size(), Ordering::Relaxed);
            let live = LIVE.load(Ordering::Relaxed);
            let delta = live.saturating_sub(BASELINE.load(Ordering::Relaxed));
            PEAK_DELTA.fetch_max(delta, Ordering::Relaxed);
        }
        ptr
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        LIVE.fetch_sub(layout.size(), Ordering::Relaxed);
        System.dealloc(ptr, layout);
    }
}

#[global_allocator]
static COUNTING_ALLOCATOR: CountingAlloc = CountingAlloc;

/// Runs `f` and returns the peak number of live bytes allocated during the
/// call, relative to the allocator state at entry (so buffers created before
/// the window, e.g. the input frame, are excluded).
fn peak_allocated<F: FnOnce()>(f: F) -> usize {
    BASELINE.store(LIVE.load(Ordering::Relaxed), Ordering::Relaxed);
    PEAK_DELTA.store(0, Ordering::Relaxed);
    f();
    PEAK_DELTA.load(Ordering::Relaxed)
}

fn repro_bytes(name: &str) -> Vec<u8> {
    let path = format!("{}/repro/{name}", env!("CARGO_MANIFEST_DIR"));
    std::fs::read(&path).expect("repro sample should exist")
}

#[test]
fn repro_frames_are_rejected_within_the_memory_budget() {
    use ruzstd::decoding::BlockDecodingStrategy;
    use ruzstd::decoding::FrameDecoder;

    for name in ["seqcount.zst", "truncated.zst", "blocks.zst"] {
        let data = repro_bytes(name);

        let peak = peak_allocated(|| {
            let mut decoder = FrameDecoder::new();
            // `&[u8]` implements the library's `Read` trait in both the std and
            // no_std configurations; the reborrow is consumed by reset().
            let mut source = data.as_slice();
            decoder
                .reset(&mut source)
                .unwrap_or_else(|e| panic!("{name}: frame header should parse: {e:?}"));
            let result = decoder.decode_blocks(&mut source, BlockDecodingStrategy::All);
            assert!(
                result.is_err(),
                "{name}: malformed frame must be rejected, got {result:?}"
            );
            // The 137-byte `blocks.zst` used to decode as ~29.7 MiB; a frame
            // that failed must never be reported as finished.
            assert!(!decoder.is_finished(), "{name}: rejected frame must not finish");
        });

        assert!(
            peak <= MEMORY_BUDGET,
            "{name}: decoder peak extra heap {peak} bytes exceeds the {MEMORY_BUDGET} byte budget"
        );
    }
}

//! Peak-heap bounds for adversarial `iCCP` chunks.
//!
//! These tests install a counting global allocator and measure the maximum
//! amount of live heap the decoder touches while decoding a single image.
//!
//! The acceptance criteria (from the task):
//! * A bad profile whose declared length is below 1 MiB, or whose declared
//!   length exceeds the default 64 MiB limit, must keep the whole single-image
//!   decode peak at or below 4 MiB.
//! * A legal multi-MiB profile is retained exactly; the decoder's additional
//!   heap usage on top of the profile itself must stay at or below 1 MiB.
//!
//! This file is a single test target with exactly one `#[test]` so that the
//! global allocator's counters are not shared with concurrently running tests.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

use std::io::Cursor;

use png::{Decoder, Reader};

struct CountingAlloc {
    live: AtomicUsize,
    peak: AtomicUsize,
}

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let ptr = unsafe { System.alloc(layout) };
        if !ptr.is_null() {
            let current = self.live.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
            self.peak.fetch_max(current, Ordering::Relaxed);
        }
        ptr
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        self.live.fetch_sub(layout.size(), Ordering::Relaxed);
        unsafe { System.dealloc(ptr, layout) };
    }
}

#[global_allocator]
static COUNTING_ALLOC: CountingAlloc = CountingAlloc {
    live: AtomicUsize::new(0),
    peak: AtomicUsize::new(0),
};

/// Starts a measurement window and returns the currently live bytes (the
/// persistent test-harness baseline).
fn begin_window() -> usize {
    COUNTING_ALLOC.peak.store(0, Ordering::Relaxed);
    COUNTING_ALLOC.live.load(Ordering::Relaxed)
}

/// Returns the peak number of *additional* live bytes observed during the
/// window (peak absolute live minus the baseline at window start).
fn end_window(baseline: usize) -> usize {
    COUNTING_ALLOC
        .peak
        .load(Ordering::Relaxed)
        .saturating_sub(baseline)
}

/// Decodes one ICC fixture (read info + one frame) and reports the decoder's
/// peak additional heap usage during the window.  The reader is returned so
/// the retained ICC profile can be inspected *after* the measurement window;
/// cloning the multi-MiB profile inside the window would distort the peak.
fn measure_decode(data: &'static [u8]) -> (usize, Reader<Cursor<&'static [u8]>>) {
    let baseline = begin_window();

    let decoder = Decoder::new(Cursor::new(data));
    let mut reader = decoder.read_info().expect("read_info");

    let mut buf = vec![0u8; reader.output_buffer_size().expect("output size")];
    reader.next_frame(&mut buf).expect("next_frame");

    // Drop the frame output buffer before closing the window; the reader
    // (which owns the retained profile) stays alive so the peak covers the
    // metadata retention point.
    drop(buf);

    let peak_extra = end_window(baseline);
    (peak_extra, reader)
}

#[test]
fn iccp_peak_heap_bounds() {
    const FOUR_MIB: usize = 4 * 1024 * 1024;
    const ONE_MIB: usize = 1024 * 1024;
    const GOOD_PROFILE_LEN: usize = 3 * 1024 * 1024;

    // Bad profiles in the two memory-critical regimes.
    let bad_fixtures: &[(&str, &[u8])] = &[
        (
            "zero-decl 30 MiB zero bomb",
            include_bytes!("iccp/bad_iccp_zero_decl.png"),
        ),
        (
            "declared length 0xFFFFFFFF (> 64 MiB limit)",
            include_bytes!("iccp/bad_iccp_decl_huge.png"),
        ),
        (
            "declared 1000 vs 4096 actual",
            include_bytes!("iccp/bad_iccp_length_mismatch.png"),
        ),
        (
            "declared 3000 vs 5000 actual (trusted range)",
            include_bytes!("iccp/bad_iccp_trusted_mismatch.png"),
        ),
        (
            "corrupt compressed stream",
            include_bytes!("iccp/bad_iccp_corrupt_stream.png"),
        ),
        (
            "truncated zlib stream (shipped fixture)",
            include_bytes!("iccp/broken_iccp.png"),
        ),
    ];

    for (name, data) in bad_fixtures {
        let (peak, reader) = measure_decode(data);
        assert!(
            reader.info().icc_profile.is_none(),
            "{name}: bad profile must be discarded"
        );
        assert!(
            peak <= FOUR_MIB,
            "{name}: peak extra heap {peak} bytes exceeds 4 MiB"
        );
        println!("{name}: peak extra heap = {peak} bytes");
        drop(reader);
    }

    // A legal 3 MiB profile must be retained exactly, with at most 1 MiB of
    // additional decoder heap on top of the profile itself.
    let good = include_bytes!("iccp/valid_iccp_large.png");
    let (peak, reader) = measure_decode(good);
    let profile = reader
        .info()
        .icc_profile
        .as_ref()
        .expect("valid large ICC profile retained");
    assert_eq!(profile.len(), GOOD_PROFILE_LEN);
    let mut expected = vec![0u8; GOOD_PROFILE_LEN];
    expected[0..4].copy_from_slice(&(GOOD_PROFILE_LEN as u32).to_be_bytes());
    assert_eq!(&**profile, expected.as_slice());

    // The profile allocation itself is part of the measured window; the
    // remaining decoder overhead must be within 1 MiB.
    let overhead = peak.saturating_sub(GOOD_PROFILE_LEN);
    assert!(
        overhead <= ONE_MIB,
        "valid 3 MiB ICC: peak extra heap {peak}, overhead beyond profile {overhead} > 1 MiB"
    );
    println!("valid 3 MiB ICC: peak extra heap = {peak}, overhead = {overhead}");
    drop(reader);
    drop(expected);
}

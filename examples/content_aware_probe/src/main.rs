//! Print working and retained heap while planning the seams of a synthetic preview.
use image::RgbImage;
use imageproc::seam_carving::find_vertical_seams;
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

struct Sampler;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn add(size: usize) {
    let new = LIVE.fetch_add(size, Relaxed) + size;
    PEAK.fetch_max(new, Relaxed);
}

unsafe impl GlobalAlloc for Sampler {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let result = unsafe { System.alloc(layout) };
        if !result.is_null() {
            add(layout.size());
        }
        result
    }

    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        let result = unsafe { System.alloc_zeroed(layout) };
        if !result.is_null() {
            add(layout.size());
        }
        result
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        LIVE.fetch_sub(layout.size(), Relaxed);
        unsafe { System.dealloc(ptr, layout) };
    }
}

#[global_allocator]
static SAMPLER: Sampler = Sampler;

fn main() {
    let image = RgbImage::from_fn(480, 256, |x, y| {
        let r = (3 * x + 5 * y + 8 * (x ^ y)) as u8;
        image::Rgb([r, (x + y * y) as u8, (x * y) as u8])
    });
    let baseline = LIVE.load(Relaxed);
    PEAK.store(baseline, Relaxed);
    let plan = find_vertical_seams(&image);
    let peak = PEAK.load(Relaxed) - baseline;
    let retained = LIVE.load(Relaxed) - baseline;
    println!("planning heap {peak} retained heap {retained}");
    println!("seams {}", plan.seam_energies().len());
}

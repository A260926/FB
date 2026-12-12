use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
use tiny_skia::*;

struct Allocations;
static COUNT: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Allocations {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        COUNT.fetch_add(1, Relaxed);
        System.alloc(layout)
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        System.dealloc(ptr, layout)
    }
}

#[global_allocator]
static ALLOCATOR: Allocations = Allocations;

fn main() {
    let mut dst = Pixmap::new(336, 288).unwrap();
    let rect = Rect::from_xywh(0.0, 0.0, 12.0, 9.0).unwrap();
    let mut paint = Paint::default();
    paint.set_color_rgba8(89, 101, 224, 220);
    COUNT.store(0, Relaxed);
    for i in 0..180 {
        let x = ((i * 13) % 258) as f32;
        let y = ((i * 17) % 218) as f32;
        let t = Transform::from_row(2.0, 0.0, 0.0, 2.0, x, y);
        dst.fill_rect(rect, &paint, t, None);
    }
    let allocations = COUNT.load(Relaxed);
    println!("180 visible rectangles: {allocations} allocations");
    COUNT.store(0, Relaxed);
    for i in 0..180 {
        let y = i as f32;
        let t = Transform::from_row(1.0, 0.13, 0.0, 1.0, 590.0, y);
        dst.fill_rect(rect, &paint, t, None);
    }
    let allocations = COUNT.load(Relaxed);
    let checksum: u64 = dst.data().iter().map(|&v| v as u64).sum();
    println!("180 outside rectangles: {allocations} allocations, checksum={checksum}");
}

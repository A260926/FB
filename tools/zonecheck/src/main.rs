//! Batch district assignment for trip tracks and GPS pings.
//!
//! Reads `districts.wkt`, `tracks.wkt` and `pings.wkt` (one WKT geometry per line) from the
//! directory given on the command line (default: `tools/zonecheck/data`).
//!
//! * every district is prepared once, then each track is related to every district and
//!   classified as within / crossing / touching / disjoint;
//! * every district is indexed once for point lookup, and each ping is located with the index;
//!   the index answers are cross-checked against the plain `MultiPolygon` predicates.

use geo::indexed::IntervalTreeMultiPolygon;
use geo::{Contains, Geometry, Intersects, MultiPolygon, PreparedGeometry, Relate};
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::Instant;
use wkt::TryFromWkt;

struct CountingAlloc;
static ALLOC_BYTES: AtomicU64 = AtomicU64::new(0);
static ALLOC_CALLS: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOC_BYTES.fetch_add(layout.size() as u64, Ordering::Relaxed);
        ALLOC_CALLS.fetch_add(1, Ordering::Relaxed);
        unsafe { System.alloc(layout) }
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOC_BYTES.fetch_add(new_size as u64, Ordering::Relaxed);
        ALLOC_CALLS.fetch_add(1, Ordering::Relaxed);
        unsafe { System.realloc(ptr, layout, new_size) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

fn alloc_snapshot() -> (u64, u64) {
    (
        ALLOC_BYTES.load(Ordering::Relaxed),
        ALLOC_CALLS.load(Ordering::Relaxed),
    )
}

fn load(path: &std::path::Path) -> Vec<Geometry<f64>> {
    let text = std::fs::read_to_string(path)
        .unwrap_or_else(|e| panic!("cannot read {}: {e}", path.display()));
    text.lines()
        .filter(|l| !l.trim().is_empty())
        .enumerate()
        .map(|(i, l)| {
            Geometry::<f64>::try_from_wkt_str(l)
                .unwrap_or_else(|e| panic!("{}:{}: bad WKT: {e}", path.display(), i + 1))
        })
        .collect()
}

fn to_multi(g: &Geometry<f64>) -> MultiPolygon<f64> {
    match g {
        Geometry::Polygon(p) => MultiPolygon::new(vec![p.clone()]),
        Geometry::MultiPolygon(m) => m.clone(),
        other => panic!("district is not areal: {other:?}"),
    }
}

fn vertex_count(g: &Geometry<f64>) -> usize {
    use geo::CoordsIter;
    g.coords_count()
}

fn main() {
    let dir = std::env::args()
        .nth(1)
        .unwrap_or_else(|| "tools/zonecheck/data".to_string());
    let dir = std::path::Path::new(&dir);
    let districts = load(&dir.join("districts.wkt"));
    let tracks = load(&dir.join("tracks.wkt"));
    let pings = load(&dir.join("pings.wkt"));
    println!(
        "{} districts, {} tracks, {} pings",
        districts.len(),
        tracks.len(),
        pings.len()
    );

    // ---- tracks against prepared districts
    let t = Instant::now();
    let prepared: Vec<PreparedGeometry<'static, Geometry<f64>>> = districts
        .iter()
        .cloned()
        .map(PreparedGeometry::from)
        .collect();
    println!("prepare districts: {:.1} ms", t.elapsed().as_secs_f64() * 1e3);

    for (di, d) in prepared.iter().enumerate() {
        let (mut within, mut crosses, mut touches, mut disjoint, mut other) = (0, 0, 0, 0, 0);
        let (b0, c0) = alloc_snapshot();
        let t = Instant::now();
        for track in &tracks {
            let im = track.relate(d);
            if im.is_within() {
                within += 1;
            } else if im.is_crosses() {
                crosses += 1;
            } else if im.is_touches() {
                touches += 1;
            } else if im.is_disjoint() {
                disjoint += 1;
            } else {
                other += 1;
            }
        }
        let el = t.elapsed().as_secs_f64();
        let (b1, c1) = alloc_snapshot();
        let n = tracks.len() as f64;
        println!(
            "district {di} ({} vertices): within {within}, crosses {crosses}, touches {touches}, disjoint {disjoint}, other {other} | {:.1} us/track, {:.1} KiB and {:.0} allocations per track",
            vertex_count(&districts[di]),
            el * 1e6 / n,
            (b1 - b0) as f64 / n / 1024.0,
            (c1 - c0) as f64 / n
        );
    }

    // ---- pings against indexed districts, cross-checked with the plain predicates
    for (di, d) in districts.iter().enumerate() {
        let mp = to_multi(d);
        let index = IntervalTreeMultiPolygon::new(&mp);
        let (mut inside, mut on_edge, mut disagree) = (0, 0, 0);
        let t = Instant::now();
        let mut answers = Vec::with_capacity(pings.len());
        for p in &pings {
            let Geometry::Point(p) = p else {
                panic!("ping is not a POINT")
            };
            let c = index.contains(p);
            let i = index.intersects(p);
            inside += c as usize;
            on_edge += (i && !c) as usize;
            answers.push((c, i));
        }
        let el = t.elapsed().as_secs_f64();
        let mut first = None;
        for (p, (c, i)) in pings.iter().zip(&answers) {
            let Geometry::Point(p) = p else { unreachable!() };
            if mp.contains(p) != *c || mp.intersects(p) != *i {
                disagree += 1;
                first.get_or_insert(*p);
            }
        }
        println!(
            "district {di}: pings inside {inside}, on boundary {on_edge} | {:.2} us/ping | index vs plain disagreements: {disagree}{}",
            el * 1e6 / pings.len() as f64,
            first
                .map(|p| format!(" (first at {:?})", p.0))
                .unwrap_or_default()
        );
    }
}

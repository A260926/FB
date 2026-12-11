//! Compares query cost of the street-vertex index against a scattered point set of the
//! same size. The street index is built the way the survey service builds it: the nightly
//! snapshot is bulk loaded, the day's survey updates are inserted one by one.
//!
//! Usage: cargo run --release -p street-report [-- <points> <queries>]

use rstar::{PointDistance, RTree, RTreeObject, AABB};
use std::cell::Cell;
use std::time::Instant;

thread_local! {
    static ENVELOPES: Cell<u64> = const { Cell::new(0) };
}

#[derive(Clone, Copy, Debug, PartialEq)]
struct Vertex {
    pos: [f64; 2],
    id: u32,
}

impl RTreeObject for Vertex {
    type Envelope = AABB<[f64; 2]>;
    fn envelope(&self) -> Self::Envelope {
        ENVELOPES.with(|c| c.set(c.get() + 1));
        AABB::from_point(self.pos)
    }
}

impl PointDistance for Vertex {
    fn distance_2(&self, p: &[f64; 2]) -> f64 {
        let dx = self.pos[0] - p[0];
        let dy = self.pos[1] - p[1];
        dx * dx + dy * dy
    }
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
}

const CITY: f64 = 8000.0;
const AVENUES: usize = 20;

/// A survey vertex on one of the city's streets and avenues.
fn street_vertex(rng: &mut Rng) -> [f64; 2] {
    let along = (rng.next() * CITY * 10.0).round() / 10.0;
    let street = (rng.next() * AVENUES as f64) as usize as f64 * (CITY / AVENUES as f64) + 200.0;
    if rng.next() < 0.5 {
        [along, street]
    } else {
        [street, along]
    }
}

fn scattered(rng: &mut Rng) -> [f64; 2] {
    [rng.next() * CITY, rng.next() * CITY]
}

fn build(points: &[[f64; 2]]) -> RTree<Vertex> {
    let vertices: Vec<Vertex> = points
        .iter()
        .enumerate()
        .map(|(id, &pos)| Vertex { pos, id: id as u32 })
        .collect();
    let half = vertices.len() / 2;
    let mut tree = RTree::bulk_load(vertices[..half].to_vec());
    for v in &vertices[half..] {
        tree.insert(*v);
    }
    tree
}

struct Cost {
    envelopes: u64,
    millis: f64,
    checksum: u64,
}

fn run_queries(tree: &RTree<Vertex>, queries: &[[f64; 2]]) -> Cost {
    ENVELOPES.with(|c| c.set(0));
    let start = Instant::now();
    let mut checksum = 0u64;
    for q in queries {
        if let Some(v) = tree.nearest_neighbor(*q) {
            checksum = checksum.wrapping_add(v.id as u64);
        }
        let window = AABB::from_corners([q[0] - 15.0, q[1] - 15.0], [q[0] + 15.0, q[1] + 15.0]);
        checksum = checksum.wrapping_add(tree.locate_in_envelope_intersecting(window).count() as u64);
    }
    Cost {
        envelopes: ENVELOPES.with(|c| c.get()),
        millis: start.elapsed().as_secs_f64() * 1e3,
        checksum,
    }
}

fn main() {
    let args: Vec<usize> = std::env::args().skip(1).filter_map(|a| a.parse().ok()).collect();
    let n = args.first().copied().unwrap_or(150_000);
    let nq = args.get(1).copied().unwrap_or(3_000);

    let mut rng = Rng(0x9E37_79B9_7F4A_7C15);
    let streets: Vec<_> = (0..n).map(|_| street_vertex(&mut rng)).collect();
    let street_queries: Vec<_> = (0..nq).map(|_| street_vertex(&mut rng)).collect();
    let spread: Vec<_> = (0..n).map(|_| scattered(&mut rng)).collect();
    let spread_queries: Vec<_> = (0..nq).map(|_| scattered(&mut rng)).collect();

    let street_tree = build(&streets);
    let spread_tree = build(&spread);
    let s = run_queries(&street_tree, &street_queries);
    let r = run_queries(&spread_tree, &spread_queries);

    println!("points={n} queries={nq} (nearest neighbour + 30 m window per query)");
    println!(
        "street vertices : {:>8.1} leaf envelopes/query {:>9.2} ms  checksum {}",
        s.envelopes as f64 / nq as f64,
        s.millis,
        s.checksum
    );
    println!(
        "scattered points: {:>8.1} leaf envelopes/query {:>9.2} ms  checksum {}",
        r.envelopes as f64 / nq as f64,
        r.millis,
        r.checksum
    );
    println!(
        "street / scattered: {:.1}x envelopes, {:.1}x time",
        s.envelopes as f64 / r.envelopes as f64,
        s.millis / r.millis
    );
}

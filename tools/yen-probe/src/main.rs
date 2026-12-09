//! Route-planning workload for `yen`: k alternative routes on a road-like network.
//!
//! Prints, for each query, how many routes were found, the cost of the best and
//! worst one, how many heap allocations the call made and how long it ran.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::time::Instant;

use pathfinding::prelude::yen;

struct Counting;
static ALLOCS: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        ALLOCS.fetch_add(1, Relaxed);
        unsafe { System.alloc(l) }
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        unsafe { System.dealloc(p, l) }
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        ALLOCS.fetch_add(1, Relaxed);
        unsafe { System.realloc(p, l, n) }
    }
}
#[global_allocator]
static GA: Counting = Counting;

fn next(state: &mut u64) -> u64 {
    *state ^= *state << 13;
    *state ^= *state >> 7;
    *state ^= *state << 17;
    *state
}

/// Junctions joined by one-way streets, with a ring road so everything is reachable.
fn network(n: u32, extra: u32, seed: u64) -> Vec<Vec<(u32, u64)>> {
    let mut s = seed;
    let mut adj = vec![Vec::new(); n as usize];
    for a in 0..n {
        adj[a as usize].push(((a + 1) % n, 1 + next(&mut s) % 100_000));
        for _ in 0..extra {
            let b = (next(&mut s) % u64::from(n)) as u32;
            if b != a {
                adj[a as usize].push((b, 1 + next(&mut s) % 100_000));
            }
        }
    }
    adj
}

fn main() {
    let queries: &[(u32, u32, u64, u32, u32, usize)] = &[
        // (junctions, extra streets per junction, seed, from, to, k)
        (2_000, 2, 7, 1, 1_234, 10),
        (20_000, 2, 8, 5, 12_345, 20),
    ];
    for &(n, extra, seed, from, to, k) in queries {
        let adj = network(n, extra, seed);
        let before = ALLOCS.load(Relaxed);
        let t = Instant::now();
        let routes = yen(&from, |&j: &u32| adj[j as usize].iter().copied(), |&j| j == to, k);
        let elapsed = t.elapsed();
        let allocs = ALLOCS.load(Relaxed) - before;
        println!(
            "junctions={n:>6} k={k:>3} routes={:>3} best={:>8} worst={:>8} allocations={allocs:>8} time={:>8.1}ms",
            routes.len(),
            routes.first().map_or(0, |r| r.1),
            routes.last().map_or(0, |r| r.1),
            elapsed.as_secs_f64() * 1e3
        );
    }
}

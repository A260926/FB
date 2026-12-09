//! Per-endpoint latency sampling across worker threads, merged at report time.
//!
//! Each worker keeps one `SampleUnstable` per endpoint; the reporter merges the
//! workers' reservoirs per endpoint and estimates the endpoint's mean latency
//! from the merged sample.
//!
//!     cargo run --release --example endpoint_latency

use rand::{rngs::SmallRng, Rng, SeedableRng};
use std::{
	alloc::{GlobalAlloc, Layout, System}, panic, sync::atomic::{AtomicUsize, Ordering::Relaxed}
};
use streaming_algorithms::SampleUnstable;

struct Counting;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);
unsafe impl GlobalAlloc for Counting {
	unsafe fn alloc(&self, l: Layout) -> *mut u8 {
		let now = LIVE.fetch_add(l.size(), Relaxed) + l.size();
		PEAK.fetch_max(now, Relaxed);
		System.alloc(l)
	}
	unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
		LIVE.fetch_sub(l.size(), Relaxed);
		System.dealloc(p, l)
	}
}
#[global_allocator]
static GA: Counting = Counting;

const SAMPLES: usize = 32;

/// Requests handled by each worker for the busy endpoint, and the worker's typical latency (ms).
const WORKERS: [(usize, f64); 5] = [(4000, 12.0), (2500, 15.0), (1200, 40.0), (5300, 11.0), (900, 25.0)];

fn busy_endpoint(run: u64) -> f64 {
	let mut rng = SmallRng::seed_from_u64(run);
	let shards: Vec<SampleUnstable<f64>> = WORKERS
		.iter()
		.map(|&(requests, typical)| {
			let mut s = SampleUnstable::new(SAMPLES);
			for _ in 0..requests {
				let jitter: f64 = rng.gen_range(0.5, 1.5);
				s.push(typical * jitter, &mut rng);
			}
			s
		})
		.collect();
	let merged: SampleUnstable<f64> = shards.into_iter().sum();
	let v: Vec<f64> = merged.into_iter().collect();
	v.iter().sum::<f64>() / v.len() as f64
}

fn main() {
	let total: usize = WORKERS.iter().map(|w| w.0).sum();
	let truth = WORKERS.iter().map(|&(r, t)| r as f64 * t).sum::<f64>() / total as f64;
	let runs = 400;
	let est: Vec<f64> = (0..runs).map(busy_endpoint).collect();
	let mean = est.iter().sum::<f64>() / runs as f64;
	let sd = (est.iter().map(|e| (e - mean) * (e - mean)).sum::<f64>() / (runs - 1) as f64).sqrt();
	println!("busy endpoint, {} requests over {} workers, {} samples kept", total, WORKERS.len(), SAMPLES);
	println!("  true mean latency           {:8.3} ms", truth);
	println!("  mean of {} estimates       {:8.3} ms  (run-to-run sd {:.3}, standard error {:.3})", runs, mean, sd, sd / (runs as f64).sqrt());

	// Sparse endpoints: a handful of requests spread over the workers.
	panic::set_hook(Box::new(|_| {}));
	let mut rng = SmallRng::seed_from_u64(7);
	let mut crashed = 0;
	let endpoints = 200;
	for _ in 0..endpoints {
		let shards: Vec<SampleUnstable<f64>> = (0..WORKERS.len())
			.map(|_| {
				let mut s = SampleUnstable::new(SAMPLES);
				for _ in 0..rng.gen_range(0, 4) {
					s.push(rng.gen_range(5.0, 50.0), &mut rng);
				}
				s
			})
			.collect();
		if panic::catch_unwind(move || shards.into_iter().sum::<SampleUnstable<f64>>().into_iter().count()).is_err() {
			crashed += 1;
		}
	}
	let _ = panic::take_hook();
	println!("sparse endpoints: {} of {} merges panicked", crashed, endpoints);

	// A snapshot copy of a quiet endpoint, then more traffic arrives.
	let mut quiet = SampleUnstable::new(SAMPLES);
	for _ in 0..5 {
		quiet.push(rng.gen_range(5.0, 50.0), &mut rng);
	}
	let mut copy = quiet.clone();
	for _ in 0..1000 {
		let x = rng.gen_range(5.0, 50.0);
		copy.push(x, &mut rng);
		quiet.push(x, &mut rng);
	}
	println!("quiet endpoint after 1005 requests: original keeps {} samples, snapshot copy keeps {}", quiet.into_iter().count(), copy.into_iter().count());

	// Memory: many mostly idle endpoints on one worker.
	let base = LIVE.load(Relaxed);
	PEAK.store(base, Relaxed);
	let mut table: Vec<SampleUnstable<f64>> = Vec::with_capacity(0);
	let mut recorded = 0usize;
	for e in 0..50_000 {
		let mut s = SampleUnstable::new(SAMPLES);
		let n = if e % 200 == 0 { 400 } else { 1 + e % 3 };
		for _ in 0..n {
			s.push(rng.gen_range(5.0, 50.0), &mut rng);
		}
		recorded += n;
		table.push(s);
	}
	let peak = PEAK.load(Relaxed) - base;
	println!("50000 endpoints, {} latencies recorded: peak heap {:.1} MiB ({:.1} bytes per recorded latency)", recorded, peak as f64 / 1048576.0, peak as f64 / recorded as f64);
	drop(table);
}

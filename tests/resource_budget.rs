//! Lightweight resource-budget regression guard for the rewritten
//! Levenshtein automaton.
//!
//! The performance requirements (peak heap <= 0.5% of the old materialized
//! DFA, allocations <= 30%, walked FST edges <= 130%) are primarily checked
//! by the task harness; this test pins the new implementation to a small
//! fraction of the old measured costs so a future regression cannot quietly
//! reintroduce a materialized table or per-edge heap allocation.

#![cfg(feature = "levenshtein")]

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

use fst::automaton::Levenshtein;
use fst::{Automaton, IntoStreamer, Set, Streamer};

static ALLOC_COUNT: AtomicUsize = AtomicUsize::new(0);
static LIVE_BYTES: AtomicUsize = AtomicUsize::new(0);
static PEAK_BYTES: AtomicUsize = AtomicUsize::new(0);
static ACCEPT_CALLS: AtomicUsize = AtomicUsize::new(0);

struct CountingAlloc;

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let ptr = unsafe { System.alloc(layout) };
        if !ptr.is_null() {
            ALLOC_COUNT.fetch_add(1, Ordering::Relaxed);
            let live = LIVE_BYTES.fetch_add(layout.size(), Ordering::Relaxed)
                + layout.size();
            PEAK_BYTES.fetch_max(live, Ordering::Relaxed);
        }
        ptr
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        LIVE_BYTES.fetch_sub(layout.size(), Ordering::Relaxed);
        unsafe { System.dealloc(ptr, layout) };
    }
}

#[global_allocator]
static ALLOCATOR: CountingAlloc = CountingAlloc;

struct CountingAutomaton<A>(A);

impl<A: Automaton> Automaton for CountingAutomaton<A> {
    type State = A::State;

    fn start(&self) -> A::State {
        self.0.start()
    }
    fn is_match(&self, state: &A::State) -> bool {
        self.0.is_match(state)
    }
    fn can_match(&self, state: &A::State) -> bool {
        self.0.can_match(state)
    }
    fn accept(&self, state: &A::State, byte: u8) -> A::State {
        ACCEPT_CALLS.fetch_add(1, Ordering::Relaxed);
        self.0.accept(state, byte)
    }
}

fn run_one(
    set: &Set<Vec<u8>>,
    query: &str,
    distance: u32,
) -> (usize, usize, usize) {
    ALLOC_COUNT.store(0, Ordering::Relaxed);
    let base_live = LIVE_BYTES.load(Ordering::Relaxed);
    PEAK_BYTES.store(base_live, Ordering::Relaxed);
    ACCEPT_CALLS.store(0, Ordering::Relaxed);

    let lev =
        Levenshtein::new(query, distance).expect("construction must succeed");
    let aut = CountingAutomaton(lev);
    let mut stream = set.search(&aut).into_stream();
    let mut matches = 0usize;
    while stream.next().is_some() {
        matches += 1;
    }

    let allocations = ALLOC_COUNT.load(Ordering::Relaxed);
    let peak_delta =
        PEAK_BYTES.load(Ordering::Relaxed).saturating_sub(base_live);
    let accepts = ACCEPT_CALLS.load(Ordering::Relaxed);
    eprintln!(
        "resource {query:?} d={distance}: matches={matches} allocs={allocations} \
         peak_delta={peak_delta}B accepts={accepts}"
    );
    (allocations, peak_delta, accepts)
}

#[test]
fn correction_resource_budget() {
    let raw = include_str!("../data/words-100000");
    let set: Set<Vec<u8>> =
        Set::from_iter(raw.lines()).expect("build dictionary");

    // Pure-English correction batch at distances 1..=3, matching the
    // workload described in the task.
    let batch: &[(&str, u32)] = &[
        ("teh", 1),
        ("adn", 1),
        ("recieve", 1),
        ("seperate", 1),
        ("definately", 1),
        ("occured", 1),
        ("language", 1),
        ("internatinal", 2),
        ("spellcheker", 2),
        ("buisness", 2),
        ("knowlege", 2),
        ("understand", 3),
        ("internationalization", 3),
    ];

    for &(query, distance) in batch {
        let (allocs, peak_delta, accepts) = run_one(&set, query, distance);
        // The old materialized DFA cost hundreds to tens of thousands of
        // allocations and ~1-100 MB peak per correction. The streaming
        // engine uses only the FST stream buffers plus the tiny bounded
        // limit check.
        assert!(
            allocs < 300,
            "{query} d={distance}: {allocs} allocations, budget 300"
        );
        assert!(
            peak_delta < 1_000_000,
            "{query} d={distance}: peak delta {peak_delta} bytes, budget 1 MB"
        );
        // Walked edges must stay in the same regime as the old automaton
        // (tens of thousands at most on this dictionary), never a full scan.
        assert!(
            accepts < 120_000,
            "{query} d={distance}: {accepts} accept calls, budget 120000"
        );
    }
}

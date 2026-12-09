//! Screens a handful of 2x2 count tables (carriers / non-carriers in cases
//! and controls) with Fisher's exact test, the way the nightly association
//! report does, and prints each table next to its column-swapped twin.
//!
//!     cargo run --release --example contingency_report

use statrs::stats_tests::{fishers_exact, Alternative};
use std::time::Instant;

fn main() {
    let tables: [(&str, [u64; 4]); 7] = [
        ("small pilot", [3, 1, 1, 3]),
        ("rare variant", [20, 0, 0, 20]),
        ("strong effect", [90, 10, 10, 90]),
        ("panel A", [200, 800, 800, 200]),
        ("biobank slice", [5000, 95000, 4000, 96000]),
        ("biobank slice, mirrored", [95000, 5000, 96000, 4000]),
        ("whole cohort", [260000, 240000, 240000, 260000]),
    ];
    println!("{:<26} {:>30} {:>14} {:>14} {:>12}", "label", "table", "p(two-sided)", "p(col-swap)", "time");
    for (label, t) in tables {
        let swapped = [t[1], t[0], t[3], t[2]];
        let start = Instant::now();
        let p = fishers_exact(&t, Alternative::TwoSided).unwrap();
        let elapsed = start.elapsed();
        let q = fishers_exact(&swapped, Alternative::TwoSided).unwrap();
        println!("{:<26} {:>30} {:>14.6e} {:>14.6e} {:>12.3?}", label, format!("{:?}", t), p, q, elapsed);
    }
    let t = [5000u64, 95000, 4000, 96000];
    let less = fishers_exact(&t, Alternative::Less).unwrap();
    let greater = fishers_exact(&t, Alternative::Greater).unwrap();
    println!("one-sided for {:?}: less={:.6e} greater={:.6e}", t, less, greater);
}

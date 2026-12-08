//! Overwrite-heavy soak with concurrent snapshot readers.
//!
//! One writer keeps rewriting (and occasionally deleting) a fixed key space while
//! other threads run short read-only lookups and hold longer-lived snapshots
//! across background flush/compaction. Every snapshot is checked against the
//! state that was committed when it was opened.
//!
//! Usage: cargo run --release --example snapshot_soak -- [keys] [rounds] [seed]

use std::{
    collections::HashMap,
    env,
    sync::{
        atomic::{AtomicBool, AtomicU64, Ordering},
        mpsc, Arc,
    },
    thread,
    time::{Duration, Instant},
};

use agatedb::{Agate, AgateOptions, Error};
use bytes::Bytes;

/// Keeps a hard link to every table file the store creates so that its final
/// size can be counted even after compaction removes it.
struct TableTap {
    seen: std::collections::HashSet<String>,
    shadow: std::path::PathBuf,
}

impl TableTap {
    fn poll(&mut self, dir: &std::path::Path) {
        if let Ok(rd) = std::fs::read_dir(dir) {
            for e in rd.flatten() {
                let name = e.file_name().to_string_lossy().to_string();
                if name.ends_with(".sst") && !self.seen.contains(&name) {
                    if std::fs::hard_link(e.path(), self.shadow.join(&name)).is_ok() {
                        self.seen.insert(name);
                    }
                }
            }
        }
    }

    /// (total bytes, files seen, ids missing from the sequence)
    fn total(&self) -> (u64, usize, usize) {
        let mut bytes = 0;
        let mut ids = vec![];
        for name in &self.seen {
            bytes += std::fs::metadata(self.shadow.join(name)).map(|m| m.len()).unwrap_or(0);
            if let Ok(id) = name.trim_end_matches(".sst").parse::<u64>() {
                ids.push(id);
            }
        }
        ids.sort_unstable();
        let missing = match (ids.first(), ids.last()) {
            (Some(a), Some(b)) => (b - a + 1) as usize - ids.len(),
            _ => 0,
        };
        (bytes, self.seen.len(), missing)
    }
}

struct Lcg(u64);
impl Lcg {
    fn next(&mut self) -> u64 {
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        self.0 >> 33
    }
}

fn key_of(i: usize) -> Bytes {
    Bytes::from(format!("user/{:07}", i))
}

fn value_of(i: usize, round: usize) -> Bytes {
    let mut v = format!("{}:{}:", i, round);
    while v.len() < 96 {
        v.push((b'a' + ((i * 31 + round * 7 + v.len()) % 26) as u8) as char);
    }
    Bytes::from(v)
}

type Model = Vec<Option<usize>>;
type SnapMsg<T> = (T, Arc<Model>, Duration);

fn snapshot_channel<T>(
    _open: impl Fn(&Agate) -> T,
) -> (mpsc::SyncSender<SnapMsg<T>>, mpsc::Receiver<SnapMsg<T>>) {
    mpsc::sync_channel(1)
}

fn main() {
    let args: Vec<String> = env::args().collect();
    let keys: usize = args.get(1).map(|s| s.parse().unwrap()).unwrap_or(2000);
    let rounds: usize = args.get(2).map(|s| s.parse().unwrap()).unwrap_or(60);
    let seed: u64 = args.get(3).map(|s| s.parse().unwrap()).unwrap_or(7);

    let root = tempfile::tempdir().unwrap();
    let dir = root.path().join("db");
    let shadow = root.path().join("tables");
    std::fs::create_dir_all(&shadow).unwrap();
    let mut opts = AgateOptions {
        dir: dir.clone(),
        value_dir: dir.clone(),
        mem_table_size: 256 << 10,
        base_table_size: 64 << 10,
        base_level_size: 256 << 10,
        level_size_multiplier: 4,
        num_level_zero_tables: 2,
        num_level_zero_tables_stall: 8,
        num_compactors: 2,
        value_threshold: 4096,
        ..Default::default()
    };
    let db = Arc::new(opts.open().unwrap());

    let stop = Arc::new(AtomicBool::new(false));
    let tap_stop = Arc::new(AtomicBool::new(false));
    let tap = {
        let dir = dir.clone();
        let tap_stop = tap_stop.clone();
        thread::spawn(move || {
            let mut tap = TableTap { seen: Default::default(), shadow };
            while !tap_stop.load(Ordering::Relaxed) {
                tap.poll(&dir);
                thread::sleep(Duration::from_micros(200));
            }
            tap.poll(&dir);
            tap
        })
    };
    let lookups = Arc::new(AtomicU64::new(0));

    // Short read-only lookups running the whole time.
    let mut short_readers = vec![];
    for t in 0..2u64 {
        let db = db.clone();
        let stop = stop.clone();
        let lookups = lookups.clone();
        short_readers.push(thread::spawn(move || {
            let mut rng = Lcg(seed ^ (t + 1) * 0x9e37);
            while !stop.load(Ordering::Relaxed) {
                db.view(|txn| {
                    let k = key_of(rng.next() as usize % keys);
                    match txn.get(&k) {
                        Ok(item) => {
                            let _ = item.value();
                        }
                        Err(Error::KeyNotFound(())) => {}
                        Err(e) => panic!("{:?}", e),
                    }
                    Ok(())
                })
                .unwrap();
                lookups.fetch_add(1, Ordering::Relaxed);
            }
        }));
    }

    // Snapshot checkers: each receives an open read-only txn plus the committed
    // state it must observe, keeps it open for a while, then verifies every key.
    let (snap_tx, snap_rx) = snapshot_channel(|db: &Agate| db.new_transaction(false));
    let snap_rx = Arc::new(std::sync::Mutex::new(snap_rx));
    let lost = Arc::new(AtomicU64::new(0));
    let resurrected = Arc::new(AtomicU64::new(0));
    let stale = Arc::new(AtomicU64::new(0));
    let checked = Arc::new(AtomicU64::new(0));
    let mut checkers = vec![];
    for _ in 0..3 {
        let rx = snap_rx.clone();
        let (lost, resurrected, stale, checked) = (
            lost.clone(),
            resurrected.clone(),
            stale.clone(),
            checked.clone(),
        );
        checkers.push(thread::spawn(move || loop {
            let msg = rx.lock().unwrap().recv();
            let (txn, model, hold) = match msg {
                Ok(m) => m,
                Err(_) => break,
            };
            thread::sleep(hold);
            for (i, want) in model.iter().enumerate() {
                let got = match txn.get(&key_of(i)) {
                    Ok(item) => Some(item.value()),
                    Err(Error::KeyNotFound(())) => None,
                    Err(e) => panic!("{:?}", e),
                };
                match (want, got) {
                    (Some(r), Some(v)) => {
                        if v != value_of(i, *r) {
                            stale.fetch_add(1, Ordering::Relaxed);
                        }
                    }
                    (Some(_), None) => {
                        lost.fetch_add(1, Ordering::Relaxed);
                    }
                    (None, Some(_)) => {
                        resurrected.fetch_add(1, Ordering::Relaxed);
                    }
                    (None, None) => {}
                }
            }
            checked.fetch_add(1, Ordering::Relaxed);
        }));
    }

    let mut model: Model = vec![None; keys];
    let mut user_bytes: u64 = 0;
    let mut rng = Lcg(seed);
    let start = Instant::now();
    let batch = 64;
    let mut snapshots = 0;
    for round in 0..rounds {
        let mut order: Vec<usize> = (0..keys).collect();
        for i in (1..order.len()).rev() {
            let j = rng.next() as usize % (i + 1);
            order.swap(i, j);
        }
        for (b, chunk) in order.chunks(batch).enumerate() {
            let mut changes = HashMap::new();
            db.update(|txn| {
                for &i in chunk {
                    if (i + round) % 11 == 0 && round > 0 {
                        txn.delete(key_of(i))?;
                        changes.insert(i, None);
                    } else {
                        let k = key_of(i);
                        let v = value_of(i, round);
                        user_bytes += (k.len() + v.len()) as u64;
                        txn.set(k, v)?;
                        changes.insert(i, Some(round));
                    }
                }
                Ok(())
            })
            .unwrap();
            for (i, c) in changes {
                model[i] = c;
            }
            if b % 9 == 4 {
                let txn = db.new_transaction(false);
                let hold = Duration::from_millis(20 + rng.next() % 60);
                snap_tx.send((txn, Arc::new(model.clone()), hold)).unwrap();
                snapshots += 1;
            }
        }
    }
    drop(snap_tx);
    for c in checkers {
        c.join().unwrap();
    }
    stop.store(true, Ordering::Relaxed);
    for r in short_readers {
        r.join().unwrap();
    }

    // Final state must match the last committed state.
    let mut final_bad = 0u64;
    db.view(|txn| {
        for (i, want) in model.iter().enumerate() {
            let got = match txn.get(&key_of(i)) {
                Ok(item) => Some(item.value()),
                Err(Error::KeyNotFound(())) => None,
                Err(e) => panic!("{:?}", e),
            };
            let ok = match (want, &got) {
                (Some(r), Some(v)) => *v == value_of(i, *r),
                (None, None) => true,
                _ => false,
            };
            if !ok {
                final_bad += 1;
            }
        }
        Ok(())
    })
    .unwrap();
    let elapsed = start.elapsed();
    drop(db);
    tap_stop.store(true, Ordering::Relaxed);
    let (written, files, missing) = tap.join().unwrap().total();
    let live: u64 = std::fs::read_dir(&dir)
        .unwrap()
        .flatten()
        .filter(|e| e.file_name().to_string_lossy().ends_with(".sst"))
        .map(|e| e.metadata().map(|m| m.len()).unwrap_or(0))
        .sum();

    println!("keys={} rounds={} seed={}", keys, rounds, seed);
    println!("user_bytes={}", user_bytes);
    println!("table_bytes_written={} table_files={} untracked_files={}", written, files, missing);
    println!("write_amplification={:.2}", written as f64 / user_bytes as f64);
    println!("live_table_bytes={}", live);
    println!(
        "snapshots={} checked={} lost={} resurrected={} stale={} final_mismatch={}",
        snapshots,
        checked.load(Ordering::Relaxed),
        lost.load(Ordering::Relaxed),
        resurrected.load(Ordering::Relaxed),
        stale.load(Ordering::Relaxed),
        final_bad
    );
    println!(
        "lookups={} elapsed_ms={}",
        lookups.load(Ordering::Relaxed),
        elapsed.as_millis()
    );
}


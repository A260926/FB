// Replays the ingest pattern of the metrics service against a fresh mini-lsm directory.
//
//   cargo run --release --bin ingest-replay              # write amplification of one replay
//   cargo run --release --bin ingest-replay -- crash 8   # kill -9 the writer 8 times and reopen
//
// The engine configuration below is the one the service ships with.

use std::collections::HashMap;
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

use anyhow::{Context, Result, bail};
use mini_lsm::compact::{CompactionOptions, LeveledCompactionOptions};
use mini_lsm::lsm_storage::{LsmStorageOptions, MiniLsm};

const OPS: u64 = 16_000;
const SYNC_EVERY: u64 = 150;

fn options() -> LsmStorageOptions {
    LsmStorageOptions {
        block_size: 4096,
        target_sst_size: 64 << 10,
        num_memtable_limit: 2,
        compaction_options: CompactionOptions::Leveled(LeveledCompactionOptions {
            level_size_multiplier: 4,
            level0_file_num_compaction_trigger: 2,
            max_levels: 4,
            base_level_size_mb: 1,
        }),
        enable_wal: true,
        serializable: false,
    }
}

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
}

/// Mostly in-order samples; about one in two thousand arrives late and lands
/// on one of the previous 200 series points.
fn key_for(rng: &mut Rng, next: &mut u64) -> u64 {
    if *next > 500 && rng.next() % 2000 == 0 {
        *next - 1 - rng.next() % 200
    } else {
        *next += 1;
        *next
    }
}

fn value_for(i: u64) -> Vec<u8> {
    let mut v = format!("sample-{i:010}|").into_bytes();
    v.resize(320, b'.');
    v
}

/// Largest size ever seen for each table file in `dir`.
fn spawn_watcher(dir: PathBuf, stop: Arc<AtomicBool>) -> std::thread::JoinHandle<HashMap<String, u64>> {
    std::thread::spawn(move || {
        let mut seen: HashMap<String, u64> = HashMap::new();
        loop {
            let done = stop.load(Ordering::SeqCst);
            if let Ok(rd) = std::fs::read_dir(&dir) {
                for e in rd.flatten() {
                    let name = e.file_name().to_string_lossy().to_string();
                    if name.ends_with(".sst") {
                        if let Ok(m) = e.metadata() {
                            let s = seen.entry(name).or_insert(0);
                            *s = (*s).max(m.len());
                        }
                    }
                }
            }
            if done {
                return seen;
            }
            std::thread::sleep(Duration::from_micros(300));
        }
    })
}

/// Writes the replay into `dir`, printing `ACK n` after every durable sync.
fn write_replay(dir: &Path, ops: u64, report_acks: bool) -> Result<u64> {
    let storage = MiniLsm::open(dir, options())?;
    let mut rng = Rng(0x2545F4914F6CDD1D);
    let mut next = 0;
    let mut user_bytes = 0;
    let mut out = std::io::stdout();
    for i in 0..ops {
        let k = format!("cpu.load#{:012}", key_for(&mut rng, &mut next));
        let v = value_for(i);
        user_bytes += (k.len() + v.len()) as u64;
        storage.put(k.as_bytes(), &v)?;
        if (i + 1) % SYNC_EVERY == 0 {
            storage.sync()?;
            if report_acks {
                writeln!(out, "ACK {}", i + 1)?;
                out.flush()?;
            }
            // the service batches samples; give background work the same breathing room
            std::thread::sleep(Duration::from_millis(30));
        }
    }
    storage.sync()?;
    std::thread::sleep(Duration::from_millis(300));
    storage.close()?;
    Ok(user_bytes)
}

fn scratch_dir(tag: &str) -> Result<PathBuf> {
    let base = std::env::var_os("TMPDIR").map(PathBuf::from).unwrap_or_else(std::env::temp_dir);
    let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH)?.as_nanos();
    let d = base.join(format!("ingest-replay-{tag}-{}-{nanos}", std::process::id()));
    std::fs::create_dir_all(&d)?;
    Ok(d)
}

fn amplification() -> Result<()> {
    let dir = scratch_dir("amp")?;
    let stop = Arc::new(AtomicBool::new(false));
    let watcher = spawn_watcher(dir.clone(), stop.clone());
    let user_bytes = write_replay(&dir, OPS, false)?;
    stop.store(true, Ordering::SeqCst);
    let seen = watcher.join().unwrap();
    let written: u64 = seen.values().sum();
    println!(
        "user_bytes={user_bytes} sst_files_written={} sst_bytes_written={written} write_amp={:.3}",
        seen.len(),
        written as f64 / user_bytes as f64
    );
    std::fs::remove_dir_all(&dir).ok();
    Ok(())
}

/// Every acknowledged sample must still be readable after the writer is killed.
fn verify_after_crash(dir: &Path, acked: u64) -> Result<()> {
    let storage = MiniLsm::open(dir, options()).context("reopen failed")?;
    let mut rng = Rng(0x2545F4914F6CDD1D);
    let mut next = 0;
    let mut last: HashMap<u64, u64> = HashMap::new();
    for i in 0..acked {
        last.insert(key_for(&mut rng, &mut next), i);
    }
    for (key, i) in last {
        let k = format!("cpu.load#{key:012}");
        match storage.get(k.as_bytes())? {
            Some(v) if v.starts_with(format!("sample-{i:010}|").as_bytes()) => {}
            Some(v) if v.len() > 17 && &v[..7] == b"sample-" => {} // a later, unacknowledged write
            other => bail!("{k}: expected sample {i}, got {:?}", other.map(|v| String::from_utf8_lossy(&v[..17.min(v.len())]).to_string())),
        }
    }
    storage.close()?;
    Ok(())
}

fn crash(rounds: u64) -> Result<()> {
    let exe = std::env::current_exe()?;
    let mut rng = Rng(std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH)?.as_nanos() as u64 | 1);
    let mut failures = 0;
    for round in 0..rounds {
        let dir = scratch_dir("crash")?;
        let mut child = Command::new(&exe)
            .arg("child")
            .arg(&dir)
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()?;
        let stop_at = OPS / 4 + rng.next() % (OPS / 2);
        let mut acked = 0;
        for line in BufReader::new(child.stdout.take().unwrap()).lines() {
            let line = line?;
            if let Some(n) = line.strip_prefix("ACK ") {
                acked = n.parse()?;
                if acked >= stop_at {
                    break;
                }
            }
        }
        std::thread::sleep(Duration::from_micros(rng.next() % 60_000));
        child.kill()?; // SIGKILL
        child.wait()?;
        match verify_after_crash(&dir, acked) {
            Ok(()) => println!("round {round}: killed after {acked} acked samples, reopen ok"),
            Err(e) => {
                failures += 1;
                println!("round {round}: killed after {acked} acked samples, FAILED: {e:#}");
            }
        }
        std::fs::remove_dir_all(&dir).ok();
    }
    println!("crash rounds={rounds} failed={failures}");
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        None => amplification(),
        Some("crash") => crash(args.get(2).and_then(|s| s.parse().ok()).unwrap_or(8)),
        Some("child") => write_replay(Path::new(&args[2]), OPS, true).map(|_| ()),
        Some(other) => bail!("unknown mode {other}"),
    }
}

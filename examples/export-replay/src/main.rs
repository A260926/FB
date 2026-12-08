//! Replays a mixed read/write workload with long-lived snapshots against a
//! fresh database and reports snapshot consistency plus table write volume.
//!
//! Usage: export-replay [--key=value ...]
//!   --dir=PATH            database directory (wiped first), default ./export-replay-db
//!   --ops=N               number of write operations, default 30000
//!   --keys=N              key space size, default 4000
//!   --hot-keys=N          size of the hot subset, default 200
//!   --hot-pct=P           percentage of writes going to hot keys, default 70
//!   --del-pct=P           percentage of writes that are deletions, default 5
//!   --value-size=N        value size in bytes, default 100
//!   --scans-per-write=N   short iterator scans issued after each write, default 0
//!   --pin-every=N         take a long-lived snapshot every N writes, default 1000
//!   --pin-hold=N          keep each long-lived snapshot for N writes, default 4000
//!   --pin-stop=N          stop taking long-lived snapshots after N writes, default 0 (never)
//!   --block-size=N        table block size in bytes, default 4096
//!   --seed=N              RNG seed, default 1

use rand::rngs::StdRng;
use rand::{Rng, SeedableRng};
use rusty_leveldb::env::{Env, FileLock, Logger, RandomAccess};
use rusty_leveldb::{LdbIterator, Options, PosixDiskEnv, Result, DB};

use std::cell::Cell;
use std::collections::{BTreeMap, VecDeque};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::rc::Rc;

/// Env wrapper that counts bytes written into table files.
struct CountingEnv {
    inner: PosixDiskEnv,
    table_bytes: Rc<Cell<u64>>,
}

struct CountingWriter {
    inner: Box<dyn Write>,
    counter: Option<Rc<Cell<u64>>>,
}

impl Write for CountingWriter {
    fn write(&mut self, buf: &[u8]) -> std::io::Result<usize> {
        let n = self.inner.write(buf)?;
        if let Some(c) = &self.counter {
            c.set(c.get() + n as u64);
        }
        Ok(n)
    }
    fn flush(&mut self) -> std::io::Result<()> {
        self.inner.flush()
    }
}

impl CountingEnv {
    fn wrap(&self, p: &Path, w: Box<dyn Write>) -> Box<dyn Write> {
        let is_table = p
            .extension()
            .map(|e| e == "ldb" || e == "sst")
            .unwrap_or(false);
        Box::new(CountingWriter {
            inner: w,
            counter: if is_table {
                Some(self.table_bytes.clone())
            } else {
                None
            },
        })
    }
}

impl Env for CountingEnv {
    fn open_sequential_file(&self, p: &Path) -> Result<Box<dyn Read>> {
        self.inner.open_sequential_file(p)
    }
    fn open_random_access_file(&self, p: &Path) -> Result<Box<dyn RandomAccess>> {
        self.inner.open_random_access_file(p)
    }
    fn open_writable_file(&self, p: &Path) -> Result<Box<dyn Write>> {
        let w = self.inner.open_writable_file(p)?;
        Ok(self.wrap(p, w))
    }
    fn open_appendable_file(&self, p: &Path) -> Result<Box<dyn Write>> {
        let w = self.inner.open_appendable_file(p)?;
        Ok(self.wrap(p, w))
    }
    fn exists(&self, p: &Path) -> Result<bool> {
        self.inner.exists(p)
    }
    fn children(&self, p: &Path) -> Result<Vec<PathBuf>> {
        self.inner.children(p)
    }
    fn size_of(&self, p: &Path) -> Result<usize> {
        self.inner.size_of(p)
    }
    fn delete(&self, p: &Path) -> Result<()> {
        self.inner.delete(p)
    }
    fn mkdir(&self, p: &Path) -> Result<()> {
        self.inner.mkdir(p)
    }
    fn rmdir(&self, p: &Path) -> Result<()> {
        self.inner.rmdir(p)
    }
    fn rename(&self, a: &Path, b: &Path) -> Result<()> {
        self.inner.rename(a, b)
    }
    fn lock(&self, p: &Path) -> Result<FileLock> {
        self.inner.lock(p)
    }
    fn unlock(&self, l: FileLock) -> Result<()> {
        self.inner.unlock(l)
    }
    fn new_logger(&self, p: &Path) -> Result<Logger> {
        self.inner.new_logger(p)
    }
    fn micros(&self) -> u64 {
        self.inner.micros()
    }
    fn sleep_for(&self, micros: u32) {
        self.inner.sleep_for(micros)
    }
}

struct Cfg {
    dir: String,
    ops: u64,
    keys: u64,
    hot_keys: u64,
    hot_pct: u32,
    del_pct: u32,
    value_size: usize,
    scans_per_write: u32,
    pin_every: u64,
    pin_hold: u64,
    pin_stop: u64,
    block_size: usize,
    seed: u64,
}

fn parse_args() -> Cfg {
    let mut c = Cfg {
        dir: "export-replay-db".into(),
        ops: 30000,
        keys: 4000,
        hot_keys: 200,
        hot_pct: 70,
        del_pct: 5,
        value_size: 100,
        scans_per_write: 0,
        pin_every: 1000,
        pin_hold: 4000,
        pin_stop: 0,
        block_size: 4096,
        seed: 1,
    };
    for a in std::env::args().skip(1) {
        let (k, v) = match a.trim_start_matches("--").split_once('=') {
            Some(kv) => kv,
            None => panic!("bad argument {}", a),
        };
        let n = || v.parse::<u64>().expect("numeric argument");
        match k {
            "dir" => c.dir = v.to_string(),
            "ops" => c.ops = n(),
            "keys" => c.keys = n(),
            "hot-keys" => c.hot_keys = n(),
            "hot-pct" => c.hot_pct = n() as u32,
            "del-pct" => c.del_pct = n() as u32,
            "value-size" => c.value_size = n() as usize,
            "scans-per-write" => c.scans_per_write = n() as u32,
            "pin-every" => c.pin_every = n(),
            "pin-hold" => c.pin_hold = n(),
            "pin-stop" => c.pin_stop = n(),
            "block-size" => c.block_size = n() as usize,
            "seed" => c.seed = n(),
            _ => panic!("unknown argument {}", k),
        }
    }
    c
}

type Model = BTreeMap<Vec<u8>, Vec<u8>>;

/// Compares the full contents visible at snapshot `$snap` with `$model`; evaluates to the
/// number of differing keys.
macro_rules! check_view {
    ($db:expr, $snap:expr, $model:expr) => {{
        let db: &mut DB = $db;
        let model: &Model = $model;
        let mut seen: Model = BTreeMap::new();
        let mut it = db.new_iter_at($snap.clone()).expect("iterator");
        while let Some((k, v)) = it.next() {
            seen.insert(k.to_vec(), v.to_vec());
        }
        drop(it);
        let mut bad = 0usize;
        for (k, v) in model {
            match seen.get(k) {
                Some(x) if x == v => {}
                o => { bad += 1; if std::env::var("REPLAY_VERBOSE").is_ok() { eprintln!("  {} want {} got {:?}", String::from_utf8_lossy(k), String::from_utf8_lossy(&v[..20]), o.map(|x| String::from_utf8_lossy(&x[..20]).to_string())); } }
            }
        }
        for k in seen.keys().filter(|k| !model.contains_key(*k)) { bad += 1; if std::env::var("REPLAY_VERBOSE").is_ok() { eprintln!("  {} resurrected {}", String::from_utf8_lossy(k), String::from_utf8_lossy(&seen[k][..20])); } }
        // Point reads must agree with the iterator view.
        for (k, v) in model.iter() {
            match db.get_at(&$snap, k) {
                Ok(Some(x)) if x.as_ref() == v.as_slice() => {}
                o => { bad += 1; if std::env::var("REPLAY_VERBOSE").is_ok() { eprintln!("  get {} want {} got {:?}", String::from_utf8_lossy(k), String::from_utf8_lossy(&v[..20]), o.map(|x| x.map(|x| String::from_utf8_lossy(&x[..20]).to_string()))); } }
            }
        }
        bad
    }};
}

fn key_of(i: u64) -> Vec<u8> {
    format!("user{:08}", i).into_bytes()
}

fn main() {
    let c = parse_args();
    let _ = std::fs::remove_dir_all(&c.dir);

    let counter = Rc::new(Cell::new(0u64));
    let env = CountingEnv {
        inner: PosixDiskEnv::new(),
        table_bytes: counter.clone(),
    };
    let opt = Options {
        env: Rc::new(Box::new(env)),
        create_if_missing: true,
        write_buffer_size: 64 << 10,
        max_file_size: 64 << 10,
        compressor: 0,
        block_size: c.block_size,
        ..Default::default()
    };
    let mut db = DB::open(&c.dir, opt).expect("open");
    let mut rng = StdRng::seed_from_u64(c.seed);
    let mut model: Model = BTreeMap::new();
    let mut pins = VecDeque::new();
    let mut user_bytes = 0u64;
    let (mut pins_checked, mut pins_bad, mut keys_bad) = (0u64, 0u64, 0u64);
    let mut scans = 0u64;

    for i in 0..c.ops {
        let k = if rng.gen_range(0..100) < c.hot_pct {
            rng.gen_range(0..c.hot_keys)
        } else {
            rng.gen_range(0..c.keys)
        };
        let key = key_of(k);
        if rng.gen_range(0..100) < c.del_pct {
            db.delete(&key).expect("delete");
            model.remove(&key);
            user_bytes += key.len() as u64;
        } else {
            let mut v = format!("{}@{}:", k, i).into_bytes();
            while v.len() < c.value_size {
                v.push(b'a' + rng.gen_range(0..26u8));
            }
            db.put(&key, &v).expect("put");
            user_bytes += (key.len() + v.len()) as u64;
            model.insert(key, v);
        }

        for _ in 0..c.scans_per_write {
            let start = key_of(rng.gen_range(0..c.keys));
            let mut it = db.new_iter().expect("iterator");
            it.seek(&start);
            let mut n = 0;
            while it.valid() && n < 4 {
                it.advance();
                n += 1;
            }
            scans += 1;
        }

        if c.pin_every > 0
            && i % c.pin_every == c.pin_every - 1
            && (c.pin_stop == 0 || i < c.pin_stop)
        {
            pins.push_back((i, db.get_snapshot(), model.clone()));
        }
        for p in pins.iter() {
            if i - p.0 == c.pin_hold / 2 {
                let bad = check_view!(&mut db, p.1, &p.2);
                pins_checked += 1;
                if bad > 0 {
                    pins_bad += 1;
                    keys_bad += bad as u64;
                    eprintln!("snapshot taken after write #{}: {} keys differ", p.0, bad);
                }
            }
        }
        while let Some(p) = pins.front() {
            if i - p.0 < c.pin_hold {
                break;
            }
            let p = pins.pop_front().unwrap();
            let bad = check_view!(&mut db, p.1, &p.2);
            pins_checked += 1;
            if bad > 0 {
                pins_bad += 1;
                keys_bad += bad as u64;
                eprintln!("snapshot taken after write #{}: {} keys differ", p.0, bad);
            }
        }
    }
    while let Some(p) = pins.pop_front() {
        let bad = check_view!(&mut db, p.1, &p.2);
        pins_checked += 1;
        if bad > 0 {
            pins_bad += 1;
            keys_bad += bad as u64;
            eprintln!("snapshot taken after write #{}: {} keys differ", p.0, bad);
        }
    }
    let cur = db.get_snapshot();
    let live_bad = check_view!(&mut db, cur, &model);
    drop(cur);
    db.close().expect("close");

    let wa = counter.get() as f64 / user_bytes as f64;
    println!("writes={} scans={} pins_checked={}", c.ops, scans, pins_checked);
    println!("pins_inconsistent={} keys_inconsistent={} live_inconsistent={}", pins_bad, keys_bad, live_bad);
    println!("user_bytes={} table_bytes_written={}", user_bytes, counter.get());
    println!("write_amp={:.3}", wa);
}

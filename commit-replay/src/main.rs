//! commit-replay: synchronous-commit traffic against an object store with
//! per-PUT latency, optionally cutting power mid-run and reopening.
//!
//!   cargo run --release -p commit-replay -- bench [clients] [seconds]
//!   cargo run --release -p commit-replay -- crash [rounds]
//!
//! `bench` reports commits per second and WAL objects written per commit.
//! `crash` reports acknowledged keys that are missing after reopen.
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use async_trait::async_trait;
use futures::stream::BoxStream;
use object_store::memory::InMemory;
use object_store::path::Path;
use object_store::{
    CopyOptions, GetOptions, GetResult, ListResult, MultipartUpload, ObjectMeta, ObjectStore,
    PutMultipartOptions, PutOptions, PutPayload, PutResult, RenameOptions,
};
use slatedb::config::Settings;
use slatedb::{Db, WriteBatch};

fn mix(mut x: u64) -> u64 {
    x ^= x >> 33;
    x = x.wrapping_mul(0xff51afd7ed558ccd);
    x ^= x >> 33;
    x = x.wrapping_mul(0xc4ceb9fe1a85ec53);
    x ^ (x >> 33)
}

#[derive(Debug)]
struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e3779b97f4a7c15);
        mix(self.0)
    }
    fn range(&mut self, lo: u64, hi: u64) -> u64 {
        if hi <= lo {
            lo
        } else {
            lo + self.next() % (hi - lo + 1)
        }
    }
}

fn value_for(key: &str) -> Vec<u8> {
    let mut h = 1469598103934665603u64;
    for b in key.bytes() {
        h = (h ^ b as u64).wrapping_mul(1099511628211);
    }
    let len = 40 + (mix(h) % 180) as usize;
    (0..len).map(|i| (mix(h ^ i as u64) & 0xff) as u8).collect()
}

#[derive(Debug)]
struct SlowStore {
    inner: Arc<dyn ObjectStore>,
    lat_min: u64,
    lat_max: u64,
    crashed: Arc<AtomicBool>,
    rng: Mutex<Rng>,
    puts: AtomicU64,
    wal_puts: AtomicU64,
}

impl SlowStore {
    fn new(inner: Arc<dyn ObjectStore>, lat_min: u64, lat_max: u64, seed: u64) -> Self {
        Self {
            inner,
            lat_min,
            lat_max,
            crashed: Arc::new(AtomicBool::new(false)),
            rng: Mutex::new(Rng(seed)),
            puts: AtomicU64::new(0),
            wal_puts: AtomicU64::new(0),
        }
    }
    fn delay(&self) -> Duration {
        Duration::from_micros(self.rng.lock().unwrap().range(self.lat_min, self.lat_max))
    }
    async fn gate(&self) {
        if self.crashed.load(Ordering::SeqCst) {
            futures::future::pending::<()>().await;
        }
    }
}

impl std::fmt::Display for SlowStore {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "SlowStore({})", self.inner)
    }
}

#[async_trait]
impl ObjectStore for SlowStore {
    async fn put_opts(
        &self,
        location: &Path,
        payload: PutPayload,
        opts: PutOptions,
    ) -> object_store::Result<PutResult> {
        self.gate().await;
        tokio::time::sleep(self.delay()).await;
        self.gate().await;
        self.puts.fetch_add(1, Ordering::Relaxed);
        if location.as_ref().contains("/wal/") {
            self.wal_puts.fetch_add(1, Ordering::Relaxed);
        }
        self.inner.put_opts(location, payload, opts).await
    }

    async fn put_multipart_opts(
        &self,
        location: &Path,
        opts: PutMultipartOptions,
    ) -> object_store::Result<Box<dyn MultipartUpload>> {
        self.gate().await;
        self.inner.put_multipart_opts(location, opts).await
    }

    async fn get_opts(
        &self,
        location: &Path,
        options: GetOptions,
    ) -> object_store::Result<GetResult> {
        self.inner.get_opts(location, options).await
    }

    fn delete_stream(
        &self,
        locations: BoxStream<'static, object_store::Result<Path>>,
    ) -> BoxStream<'static, object_store::Result<Path>> {
        self.inner.delete_stream(locations)
    }

    fn list(&self, prefix: Option<&Path>) -> BoxStream<'static, object_store::Result<ObjectMeta>> {
        self.inner.list(prefix)
    }

    fn list_with_offset(
        &self,
        prefix: Option<&Path>,
        offset: &Path,
    ) -> BoxStream<'static, object_store::Result<ObjectMeta>> {
        self.inner.list_with_offset(prefix, offset)
    }

    async fn list_with_delimiter(&self, prefix: Option<&Path>) -> object_store::Result<ListResult> {
        self.inner.list_with_delimiter(prefix).await
    }

    async fn copy_opts(
        &self,
        from: &Path,
        to: &Path,
        options: CopyOptions,
    ) -> object_store::Result<()> {
        self.gate().await;
        self.inner.copy_opts(from, to, options).await
    }

    async fn rename_opts(
        &self,
        from: &Path,
        to: &Path,
        options: RenameOptions,
    ) -> object_store::Result<()> {
        self.gate().await;
        self.inner.rename_opts(from, to, options).await
    }
}

fn settings(small_l0: bool) -> Settings {
    let mut s = Settings::default();
    s.flush_interval = Some(Duration::from_millis(20));
    s.compactor_options = None;
    s.garbage_collector_options = None;
    if small_l0 {
        s.l0_sst_size_bytes = 256 * 1024;
    }
    s
}

async fn open(store: Arc<dyn ObjectStore>, small_l0: bool, seed: u64) -> Db {
    Db::builder("db", store)
        .with_settings(settings(small_l0))
        .with_seed(seed)
        .build()
        .await
        .expect("open db")
}

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    Flush,
    Durable,
    Batch,
}

type Acked = Arc<Mutex<Vec<String>>>;

async fn client(
    db: Arc<Db>,
    kind: Kind,
    id: usize,
    tag: String,
    stop: Arc<AtomicBool>,
    acked: Acked,
    errors: Arc<AtomicU64>,
) {
    let mut j = 0u64;
    while !stop.load(Ordering::Relaxed) {
        let keys: Vec<String> = match kind {
            Kind::Batch => (0..3).map(|k| format!("{tag}-b{id:02}-{j:06}-{k}")).collect(),
            Kind::Flush => vec![format!("{tag}-f{id:02}-{j:06}")],
            Kind::Durable => vec![format!("{tag}-d{id:02}-{j:06}")],
        };
        let ok = match kind {
            Kind::Flush => match db.put(keys[0].as_bytes(), value_for(&keys[0])).await {
                Ok(_) => db.flush().await.is_ok(),
                Err(_) => false,
            },
            Kind::Durable => match db.put(keys[0].as_bytes(), value_for(&keys[0])).await {
                Ok(h) => h.await_durable().await.is_ok(),
                Err(_) => false,
            },
            Kind::Batch => {
                let mut b = WriteBatch::new();
                for k in &keys {
                    b.put(k.as_bytes(), value_for(k));
                }
                match db.write(b).await {
                    Ok(_) => db.flush().await.is_ok(),
                    Err(_) => false,
                }
            }
        };
        if ok {
            acked.lock().unwrap().extend(keys);
        } else if !stop.load(Ordering::Relaxed) {
            errors.fetch_add(1, Ordering::Relaxed);
        }
        j += 1;
    }
}

fn runtime() -> tokio::runtime::Runtime {
    tokio::runtime::Builder::new_multi_thread()
        .worker_threads(4)
        .enable_all()
        .build()
        .unwrap()
}

const LAT_MIN_US: u64 = 4000;
const LAT_MAX_US: u64 = 6000;

fn bench_once(clients: usize, secs: f64) -> (f64, f64) {
    let rt = runtime();
    let inner: Arc<dyn ObjectStore> = Arc::new(InMemory::new());
    let store = Arc::new(SlowStore::new(inner, LAT_MIN_US, LAT_MAX_US, 42));
    let acked: Acked = Arc::new(Mutex::new(Vec::new()));
    let errors = Arc::new(AtomicU64::new(0));
    let out = rt.block_on(async {
        let db = Arc::new(open(store.clone(), false, 42).await);
        let stop = Arc::new(AtomicBool::new(false));
        let w0 = store.wal_puts.load(Ordering::Relaxed);
        let start = Instant::now();
        for i in 0..clients {
            tokio::spawn(client(db.clone(), Kind::Flush, i, "k".into(), stop.clone(), acked.clone(), errors.clone()));
        }
        tokio::time::sleep(Duration::from_secs_f64(secs)).await;
        let n = acked.lock().unwrap().len() as f64;
        let el = start.elapsed().as_secs_f64();
        let wal = (store.wal_puts.load(Ordering::Relaxed) - w0) as f64;
        stop.store(true, Ordering::Relaxed);
        (n / el, wal / n.max(1.0))
    });
    rt.shutdown_background();
    out
}

fn crash(rounds: u64) -> usize {
    let inner: Arc<dyn ObjectStore> = Arc::new(InMemory::new());
    let mut acked_all: Vec<String> = Vec::new();
    let mut missing = 0;
    for r in 0..rounds {
        let store = Arc::new(SlowStore::new(inner.clone(), LAT_MIN_US, LAT_MAX_US, 7 + r));
        let crashed = store.crashed.clone();
        let acked: Acked = Arc::new(Mutex::new(Vec::new()));
        let errors = Arc::new(AtomicU64::new(0));
        let rt = runtime();
        {
            let acked = acked.clone();
            rt.block_on(async move {
                let db = Arc::new(open(store, r % 2 == 1, r).await);
                let stop = Arc::new(AtomicBool::new(false));
                let tag = format!("r{r}");
                for i in 0..8 {
                    let kind = if i % 2 == 0 { Kind::Flush } else { Kind::Durable };
                    tokio::spawn(client(db.clone(), kind, i, tag.clone(), stop.clone(), acked.clone(), errors.clone()));
                }
                tokio::spawn(client(db.clone(), Kind::Batch, 0, tag.clone(), stop.clone(), acked.clone(), errors.clone()));
                tokio::time::sleep(Duration::from_millis(250)).await;
                crashed.store(true, Ordering::SeqCst);
                tokio::time::sleep(Duration::from_millis(20)).await;
            });
        }
        rt.shutdown_background();
        acked_all.extend(acked.lock().unwrap().iter().cloned());
        let rt = runtime();
        let plain = Arc::new(SlowStore::new(inner.clone(), 0, 0, 1));
        let lost = rt.block_on(async {
            let db = open(plain, false, 100 + r).await;
            let mut lost = Vec::new();
            for k in &acked_all {
                match db.get(k.as_bytes()).await {
                    Ok(Some(v)) if v.as_ref() == value_for(k).as_slice() => {}
                    _ => lost.push(k.clone()),
                }
            }
            let _ = db.close().await;
            lost
        });
        rt.shutdown_background();
        println!(
            "round {r}: {} acknowledged so far, {} missing after reopen{}",
            acked_all.len(),
            lost.len(),
            lost.first().map(|k| format!(" (e.g. {k})")).unwrap_or_default()
        );
        missing += lost.len();
        acked_all.retain(|k| !lost.contains(k));
    }
    missing
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("bench") => {
            let clients: usize = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(32);
            let secs: f64 = args.get(3).and_then(|s| s.parse().ok()).unwrap_or(2.0);
            for n in [1, clients] {
                let (tput, wal_per) = bench_once(n, secs);
                println!("{n:>3} clients: {tput:>8.0} commits/s, {wal_per:.2} WAL objects per commit");
            }
        }
        Some("crash") => {
            let rounds = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(6);
            let missing = crash(rounds);
            println!("missing acknowledged keys: {missing}");
            if missing > 0 {
                std::process::exit(1);
            }
        }
        _ => {
            eprintln!("usage: commit-replay bench [clients] [seconds] | crash [rounds]");
            std::process::exit(2);
        }
    }
}

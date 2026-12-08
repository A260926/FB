// Replays an overwrite-heavy workload against a leveled tree while readers
// hold snapshots open, and cross-checks every snapshot against an in-memory
// model after each flush/compaction round.
//
//   cargo run --offline --release --example snapshot_soak -- [--seed N] [--ops N] [-v]

use lsm_tree::{
    compaction::Leveled, get_tmp_folder, AbstractTree, AnyTree, Config, Guard, SeqNo,
    SequenceNumberCounter,
};
use std::collections::{BTreeMap, HashSet};
use std::sync::Arc;

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
}

/// key -> list of (seqno, value) in write order; `None` is a delete
type Model = BTreeMap<Vec<u8>, Vec<(SeqNo, Option<Vec<u8>>)>>;

fn model_get(model: &Model, key: &[u8], snap: SeqNo) -> Option<Vec<u8>> {
    model
        .get(key)?
        .iter()
        .rev()
        .find(|(s, _)| *s < snap)
        .and_then(|(_, v)| v.clone())
}

fn key_of(i: u64) -> Vec<u8> {
    format!("user:{i:06}").into_bytes()
}

struct Stats {
    point_checks: u64,
    point_bad: u64,
    range_checks: u64,
    range_bad: u64,
    first: Vec<String>,
}

fn check_snapshot(
    tree: &AnyTree,
    model: &Model,
    snap: SeqNo,
    keys: u64,
    rng: &mut Rng,
    st: &mut Stats,
) -> lsm_tree::Result<()> {
    for _ in 0..64 {
        let k = key_of(rng.below(keys));
        let got = tree.get(&k, snap)?.map(|v| v.to_vec());
        let want = model_get(model, &k, snap);
        st.point_checks += 1;
        if got != want {
            st.point_bad += 1;
            if st.first.len() < 8 {
                st.first.push(format!(
                    "get {} @snapshot {snap}: got {:?} want {:?}",
                    String::from_utf8_lossy(&k),
                    got.as_deref().map(|v| String::from_utf8_lossy(&v[..v.len().min(24)]).to_string()),
                    want.as_deref().map(|v| String::from_utf8_lossy(&v[..v.len().min(24)]).to_string()),
                ));
            }
        }
    }

    let lo = rng.below(keys.saturating_sub(40).max(1));
    let (a, b) = (key_of(lo), key_of(lo + 40));
    let got: Vec<(Vec<u8>, Vec<u8>)> = tree
        .range(a.clone()..b.clone(), snap, None)
        .map(|g| g.into_inner().map(|(k, v)| (k.to_vec(), v.to_vec())))
        .collect::<lsm_tree::Result<_>>()?;
    let want: Vec<(Vec<u8>, Vec<u8>)> = model
        .range(a..b)
        .filter_map(|(k, _)| model_get(model, k, snap).map(|v| (k.clone(), v)))
        .collect();
    st.range_checks += 1;
    if got != want {
        st.range_bad += 1;
        if st.first.len() < 8 {
            st.first.push(format!(
                "range from {} @snapshot {snap}: got {} rows, want {}",
                String::from_utf8_lossy(&key_of(lo)),
                got.len(),
                want.len()
            ));
        }
    }
    Ok(())
}

/// Sums the size of every table file that appeared since the last call.
fn table_bytes(dir: &std::path::Path, seen: &mut HashSet<String>) -> u64 {
    let mut add = 0;
    if let Ok(rd) = std::fs::read_dir(dir.join("tables")) {
        for e in rd.flatten() {
            let name = e.file_name().to_string_lossy().to_string();
            if seen.insert(name) {
                add += e.metadata().map(|m| m.len()).unwrap_or(0);
            }
        }
    }
    add
}

fn main() -> lsm_tree::Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let arg = |name: &str, def: u64| -> u64 {
        args.iter()
            .position(|a| a == name)
            .and_then(|i| args.get(i + 1))
            .and_then(|v| v.parse().ok())
            .unwrap_or(def)
    };
    let verbose = args.iter().any(|a| a == "-v");
    let seed = arg("--seed", 7);
    let ops = arg("--ops", 40_000);
    let keys = arg("--keys", 2_000);

    let folder = get_tmp_folder();
    let dir = folder.path().to_path_buf();
    let seqno = SequenceNumberCounter::default();
    let visible = SequenceNumberCounter::default();
    let tree = Config::new(&dir, seqno.clone(), visible.clone()).open()?;
    let strategy = Arc::new(
        Leveled::default()
            .with_l0_threshold(4)
            .with_table_target_size(64 * 1024),
    );

    let mut rng = Rng(0x9E37_79B9_7F4A_7C15 ^ seed.wrapping_mul(0x2545_F491_4F6C_DD1D));
    let mut model: Model = BTreeMap::new();
    let mut snapshots: Vec<(SeqNo, u64)> = Vec::new(); // (seqno, release at op)
    let mut st = Stats { point_checks: 0, point_bad: 0, range_checks: 0, range_bad: 0, first: vec![] };
    let mut seen = HashSet::new();
    let (mut user_bytes, mut written) = (0u64, 0u64);
    let hot = (keys / 10).max(1);

    for op in 0..ops {
        // one long-running reader (e.g. a backup) plus short readers
        if op == ops / 8 {
            snapshots.push((seqno.get(), ops * 7 / 8));
        }
        if op % 600 == 0 {
            snapshots.push((seqno.get(), op + 1_500 + rng.below(1_500)));
        }
        snapshots.retain(|(_, until)| *until > op);

        let k = if rng.below(100) < 80 { rng.below(hot) * 10 } else { rng.below(keys) };
        let key = key_of(k);
        let s = seqno.next();
        if rng.below(100) < 6 {
            tree.remove(key.clone(), s);
            model.entry(key).or_default().push((s, None));
        } else {
            let mut v = format!("v{s:010}-k{k:06}-").into_bytes();
            v.resize(160, b'x');
            user_bytes += (key.len() + v.len()) as u64;
            tree.insert(key.clone(), v.clone(), s);
            model.entry(key).or_default().push((s, Some(v)));
        }
        visible.fetch_max(s + 1);

        if op % 1_000 == 999 {
            let watermark = snapshots.iter().map(|x| x.0).min().unwrap_or_else(|| seqno.get());
            tree.flush_active_memtable(watermark)?;
            written += table_bytes(&dir, &mut seen);
            for _ in 0..8 {
                let before = tree.current_version().id();
                tree.compact(strategy.clone(), watermark)?;
                written += table_bytes(&dir, &mut seen);
                if tree.current_version().id() == before {
                    break;
                }
            }
            let live: Vec<SeqNo> = snapshots.iter().map(|x| x.0).collect();
            for snap in live.into_iter().chain(std::iter::once(seqno.get())) {
                check_snapshot(&tree, &model, snap, keys, &mut rng, &mut st)?;
            }
        }
    }

    // all readers gone: settle the tree, reopen it and compare the latest state
    let watermark = seqno.get();
    tree.flush_active_memtable(watermark)?;
    written += table_bytes(&dir, &mut seen);
    for _ in 0..16 {
        let before = tree.current_version().id();
        tree.compact(strategy.clone(), watermark)?;
        written += table_bytes(&dir, &mut seen);
        if tree.current_version().id() == before {
            break;
        }
    }
    drop(tree);
    let tree = Config::new(&dir, seqno.clone(), visible.clone()).open()?;
    let mut reopen_bad = 0u64;
    for (k, _) in &model {
        if tree.get(k, SeqNo::MAX)?.map(|v| v.to_vec()) != model_get(&model, k, SeqNo::MAX) {
            reopen_bad += 1;
        }
    }

    if verbose {
        for line in &st.first {
            println!("  {line}");
        }
    }
    println!(
        "ops={ops} point_checks={} point_mismatch={} range_checks={} range_mismatch={} reopen_mismatch={reopen_bad}",
        st.point_checks, st.point_bad, st.range_checks, st.range_bad
    );
    println!(
        "user_bytes={user_bytes} table_bytes_written={written} write_amp={:.2}",
        written as f64 / user_bytes as f64
    );
    Ok(())
}

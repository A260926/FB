use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

struct Counting;

static PEAK: AtomicUsize = AtomicUsize::new(0);
static CURRENT: AtomicUsize = AtomicUsize::new(0);
static TOTAL: AtomicUsize = AtomicUsize::new(0);
static ALLOCS: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let p = unsafe { System.alloc(layout) };
        if !p.is_null() {
            ALLOCS.fetch_add(1, Ordering::Relaxed);
            TOTAL.fetch_add(layout.size(), Ordering::Relaxed);
            let prev = CURRENT.fetch_add(layout.size(), Ordering::Relaxed);
            PEAK.fetch_max(prev.saturating_add(layout.size()), Ordering::Relaxed);
        }
        p
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        CURRENT.fetch_sub(layout.size(), Ordering::Relaxed);
        unsafe { System.dealloc(ptr, layout) }
    }
}

#[global_allocator]
static ALLOCATOR: Counting = Counting;

// ---------- minimal hand-rolled binary plist writer ----------

struct Bplist {
    objects: Vec<Vec<u8>>,
}

impl Bplist {
    fn new() -> Self {
        Bplist { objects: Vec::new() }
    }
    fn add(&mut self, bytes: Vec<u8>) -> usize {
        let i = self.objects.len();
        self.objects.push(bytes);
        i
    }
    fn bool_obj(&mut self, v: bool) -> usize {
        self.add(vec![if v { 0x09 } else { 0x08 }])
    }
    fn short_ascii(&mut self, s: &str) -> usize {
        let b = s.as_bytes();
        assert!(b.len() < 15);
        let mut o = vec![0x50 | b.len() as u8];
        o.extend_from_slice(b);
        self.add(o)
    }
    fn ascii_obj(&mut self, s: &str) -> usize {
        let b = s.as_bytes();
        let mut o = vec![];
        if b.len() < 15 {
            o.push(0x50 | b.len() as u8);
        } else {
            o.push(0x5f);
            push_lenint(&mut o, b.len() as u64);
        }
        o.extend_from_slice(b);
        self.add(o)
    }
    fn data_obj(&mut self, data: &[u8]) -> usize {
        let mut o = vec![];
        if data.len() < 15 {
            o.push(0x40 | data.len() as u8);
        } else {
            o.push(0x4f);
            push_lenint(&mut o, data.len() as u64);
        }
        o.extend_from_slice(data);
        self.add(o)
    }
    fn array_obj(&mut self, refs: &[u64], ref_size: u8) -> usize {
        let mut o = vec![];
        if refs.len() < 15 {
            o.push(0xa0 | refs.len() as u8);
        } else {
            o.push(0xaf);
            push_lenint(&mut o, refs.len() as u64);
        }
        for r in refs {
            push_uint(&mut o, *r, ref_size);
        }
        self.add(o)
    }
    fn dict_obj(&mut self, key_refs: &[u64], val_refs: &[u64], ref_size: u8) -> usize {
        assert_eq!(key_refs.len(), val_refs.len());
        let mut o = vec![];
        let n = key_refs.len();
        if n < 15 {
            o.push(0xd0 | n as u8);
        } else {
            o.push(0xdf);
            push_lenint(&mut o, n as u64);
        }
        for r in key_refs {
            push_uint(&mut o, *r, ref_size);
        }
        for r in val_refs {
            push_uint(&mut o, *r, ref_size);
        }
        self.add(o)
    }
    fn build(self, root: usize, offset_size: u8, ref_size: u8) -> Vec<u8> {
        let n = self.objects.len();
        let mut out = b"bplist00".to_vec();
        let mut offsets = Vec::new();
        for o in &self.objects {
            offsets.push(out.len() as u64);
            out.extend_from_slice(o);
        }
        let table_offset = out.len() as u64;
        // Auto-grow the offset size if the caller's choice cannot address the body.
        let mut osz = offset_size;
        let max_off = *offsets.iter().max().unwrap_or(&0);
        while capacity_of(osz) <= max_off {
            osz = match osz {
                1 => 2,
                2 => 3,
                3 => 4,
                _ => 8,
            };
        }
        for off in &offsets {
            push_uint(&mut out, *off, osz);
        }
        out.extend([0u8; 6]);
        out.push(osz);
        out.push(ref_size);
        out.extend((n as u64).to_be_bytes());
        out.extend((root as u64).to_be_bytes());
        out.extend(table_offset.to_be_bytes());
        out
    }
}

fn push_lenint(out: &mut Vec<u8>, v: u64) {
    if v <= u8::MAX as u64 {
        out.push(0x10);
        out.push(v as u8);
    } else if v <= u16::MAX as u64 {
        out.push(0x11);
        out.extend((v as u16).to_be_bytes());
    } else if v <= u32::MAX as u64 {
        out.push(0x12);
        out.extend((v as u32).to_be_bytes());
    } else {
        out.push(0x13);
        out.extend(v.to_be_bytes());
    }
}

fn push_uint(out: &mut Vec<u8>, v: u64, size: u8) {
    match size {
        1 => out.push(v as u8),
        2 => out.extend((v as u16).to_be_bytes()),
        3 => out.extend((v as u32).to_be_bytes()[1..].iter().copied()),
        4 => out.extend((v as u32).to_be_bytes()),
        8 => out.extend(v.to_be_bytes()),
        _ => panic!("bad size"),
    }
}

fn ref_size_for(n: u64) -> u8 {
    if n <= 0xff {
        1
    } else if n <= 0xffff {
        2
    } else if n <= 0xffffffff {
        4
    } else {
        8
    }
}

fn capacity_of(size: u8) -> u64 {
    match size {
        1 => u8::MAX as u64,
        2 => u16::MAX as u64,
        3 => (1u64 << 24) - 1,
        4 => u32::MAX as u64,
        _ => u64::MAX,
    }
}

fn measure(name: &str, data: &[u8]) {
    PEAK.store(0, Ordering::Relaxed);
    CURRENT.store(0, Ordering::Relaxed);
    TOTAL.store(0, Ordering::Relaxed);
    ALLOCS.store(0, Ordering::Relaxed);
    let start = std::time::Instant::now();
    let res = plist::Value::from_reader(std::io::Cursor::new(data));
    let elapsed = start.elapsed();
    let peak = PEAK.load(Ordering::Relaxed);
    let total = TOTAL.load(Ordering::Relaxed);
    let allocs = ALLOCS.load(Ordering::Relaxed);
    match res {
        Ok(v) => {
            let desc = describe(&v);
            println!(
                "{name}: OK  input={}B peak_heap={}B ({:.1} MiB) total_alloc={}B allocs={} time={elapsed:?} result={desc}",
                data.len(),
                peak,
                peak as f64 / 1048576.0,
                total,
                allocs
            );
        }
        Err(e) => {
            println!(
                "{name}: ERR input={}B peak_heap={}B ({:.1} MiB) total_alloc={}B allocs={} time={elapsed:?} is_io={} kind={e:?}",
                data.len(),
                peak,
                peak as f64 / 1048576.0,
                total,
                allocs,
                e.is_io()
            );
        }
    }
}

fn describe(v: &plist::Value) -> String {
    match v {
        plist::Value::Array(a) => format!("array(len={})", a.len()),
        plist::Value::Dictionary(d) => format!("dict(len={})", d.len()),
        plist::Value::String(s) => format!("string(len={})", s.len()),
        plist::Value::Data(d) => format!("data(len={})", d.len()),
        other => format!("{other:?}"),
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    match args[1].as_str() {
        "fuzz" => {
            let n_iters: u64 = args[2].parse().unwrap();
            let seeds: Vec<Vec<u8>> = args[3..]
                .iter()
                .map(|p| std::fs::read(p).unwrap())
                .collect();
            let mut rng = 0x1234_5678_9abc_def0u64;
            let mut next = || {
                rng ^= rng << 13;
                rng ^= rng >> 7;
                rng ^= rng << 17;
                rng
            };
            let mut panics = 0usize;
            let mut io_errors = 0usize;
            let mut io_examples: Vec<String> = Vec::new();
            let mut successes = 0usize;
            let mut format_errors = 0usize;
            let mut max_peak = 0usize;
            let mut max_peak_input: Vec<u8> = Vec::new();
            let mut slowest = std::time::Duration::ZERO;
            for _ in 0..n_iters {
                let seed = &seeds[(next() as usize) % seeds.len()];
                let mut data = seed.clone();
                let mutations = 1 + (next() % 6);
                for _ in 0..mutations {
                    match next() % 5 {
                        0 if !data.is_empty() => {
                            let i = (next() as usize) % data.len();
                            data[i] ^= 1 << (next() % 8);
                        }
                        1 if data.len() > 1 => {
                            let cut = (next() as usize) % data.len();
                            data.truncate(cut.max(1));
                        }
                        2 if data.len() < 100_000 => {
                            let i = (next() as usize) % (data.len() + 1);
                            let ins = (next() % 8) as usize;
                            let chunk: Vec<u8> = (0..ins).map(|_| next() as u8).collect();
                            data.splice(i..i, chunk);
                        }
                        3 if data.len() > 2 => {
                            let i = (next() as usize) % (data.len() - 1);
                            let j = i + 1 + (next() as usize) % (data.len() - i);
                            let chunk = data[i..j].to_vec();
                            data.splice(i..i, chunk);
                        }
                        _ => {
                            if !data.is_empty() {
                                let i = (next() as usize) % data.len();
                                data[i] = next() as u8;
                            }
                        }
                    }
                }
                if data.len() > 100_000 {
                    data.truncate(100_000);
                }
                PEAK.store(0, Ordering::Relaxed);
                let start = std::time::Instant::now();
                let outcome = std::panic::catch_unwind(|| {
                    plist::Value::from_reader(std::io::Cursor::new(data.clone()))
                });
                let elapsed = start.elapsed();
                slowest = slowest.max(elapsed);
                let peak = PEAK.load(Ordering::Relaxed);
                if peak > max_peak {
                    max_peak = peak;
                    max_peak_input = data.clone();
                }
                match outcome {
                    Ok(Ok(_)) => successes += 1,
                    Ok(Err(e)) => {
                        if e.is_io() {
                            io_errors += 1;
                            if io_examples.len() < 8 {
                                let magic_ok = data.len() >= 8 && &data[..8] == b"bplist00";
                                io_examples
                                    .push(format!("len={} magic_bplist00={magic_ok} {e:?}", data.len()));
                            }
                        } else {
                            format_errors += 1;
                        }
                    }
                    Err(_) => panics += 1,
                }
            }
            println!(
                "iters={n_iters} ok={successes} format_err={format_errors} io_err={io_errors} panics={panics}"
            );
            println!(
                "max_peak={max_peak}B ({:.1} MiB) on {}B input; slowest={slowest:?}",
                max_peak as f64 / 1048576.0,
                max_peak_input.len()
            );
            if panics > 0 || io_errors > 0 {
                println!("io error examples:");
                for ex in &io_examples {
                    println!("  {ex}");
                }
                println!("FAILURE: panic or io error observed");
            }
        }
        "fuzzdirect" => {
            // Exercises BinaryReader only: the 8-byte magic is never mutated, so every input is
            // dispatched to the binary parser.
            let n_iters: u64 = args[2].parse().unwrap();
            let seeds: Vec<Vec<u8>> = args[3..]
                .iter()
                .map(|p| std::fs::read(p).unwrap())
                .filter(|d| d.len() >= 8 && &d[..8] == b"bplist00")
                .collect();
            let mut rng = 0x0f0f_f0f0_aaaa_5555u64;
            let mut next = || {
                rng ^= rng << 13;
                rng ^= rng >> 7;
                rng ^= rng << 17;
                rng
            };
            let mut panics = 0usize;
            let mut io_errors = 0usize;
            let mut successes = 0usize;
            let mut format_errors = 0usize;
            let mut max_peak = 0usize;
            let mut slowest = std::time::Duration::ZERO;
            for _ in 0..n_iters {
                let seed = &seeds[(next() as usize) % seeds.len()];
                let mut data = seed.clone();
                let mutations = 1 + (next() % 6);
                for _ in 0..mutations {
                    if data.len() <= 8 {
                        break;
                    }
                    let i = 8 + (next() as usize) % (data.len() - 8);
                    match next() % 3 {
                        0 => data[i] ^= 1 << (next() % 8),
                        1 => data[i] = next() as u8,
                        _ => {
                            if data.len() > 9 {
                                let cut = 8 + (next() as usize) % (data.len() - 8);
                                data.truncate(cut);
                            }
                        }
                    }
                }
                if data.len() > 100_000 {
                    data.truncate(100_000);
                }
                PEAK.store(0, Ordering::Relaxed);
                let start = std::time::Instant::now();
                let outcome = std::panic::catch_unwind(|| {
                    let reader = plist::stream::BinaryReader::new(std::io::Cursor::new(data.clone()));
                    plist::Value::from_events(reader)
                });
                let elapsed = start.elapsed();
                slowest = slowest.max(elapsed);
                max_peak = max_peak.max(PEAK.load(Ordering::Relaxed));
                match outcome {
                    Ok(Ok(_)) => successes += 1,
                    Ok(Err(e)) => {
                        if e.is_io() {
                            io_errors += 1;
                        } else {
                            format_errors += 1;
                        }
                    }
                    Err(_) => panics += 1,
                }
            }
            println!(
                "direct iters={n_iters} ok={successes} format_err={format_errors} io_err={io_errors} panics={panics}"
            );
            println!(
                "max_peak={:.1} MiB slowest={slowest:?}",
                max_peak as f64 / 1048576.0
            );
        }
        "rewrite" => {
            let src = &args[2];
            let dst = &args[3];
            let v = plist::Value::from_reader(std::io::Cursor::new(std::fs::read(src).unwrap())).unwrap();
            let mut out = Vec::new();
            v.to_writer_binary(&mut out).unwrap();
            std::fs::write(dst, &out).unwrap();
            println!("rewrote {} -> {} ({} bytes)", src, dst, out.len());
        }
        "inspect" => {
            for path in &args[2..] {
                let d = std::fs::read(path).unwrap();
                if d.len() < 40 || &d[..8] != b"bplist00" {
                    continue;
                }
                let trailer = &d[d.len() - 32..];
                let osz = trailer[6] as usize;
                let rsz = trailer[7] as usize;
                let nobj = u64::from_be_bytes(trailer[8..16].try_into().unwrap());
                let root = u64::from_be_bytes(trailer[16..24].try_into().unwrap());
                let offtab = u64::from_be_bytes(trailer[24..32].try_into().unwrap()) as usize;
                let mut offs = Vec::new();
                for i in 0..nobj as usize {
                    let start = offtab + i * osz;
                    let mut v = 0u64;
                    for b in &d[start..start + osz] {
                        v = (v << 8) | *b as u64;
                    }
                    offs.push(v as usize);
                }
                let mono = offs.windows(2).all(|w| w[0] < w[1]);
                let inrange = offs.iter().all(|&o| o >= 8 && o < d.len() - 32);
                let table_fits = offtab + nobj as usize * osz <= d.len() - 32;
                println!(
                    "{:45} n={:7} osz={} rsz={} root={} monotonic={} in_bounds={} table_fits={}",
                    path.split('/').last().unwrap(),
                    nobj, osz, rsz, root, mono, inrange, table_fits
                );
            }
        }
        "parse" => {
            for path in &args[2..] {
                let data = std::fs::read(path).unwrap();
                measure(path, &data);
            }
        }
        "gen" => {
            let kind = &args[2];
            let out = &args[args.len() - 1];
            let data = match kind.as_str() {
                // dict with n entries, all keys and values referencing the same two objects
                "dictdup" => {
                    let n: u64 = args[3].parse().unwrap();
                    let rs = ref_size_for(3);
                    let mut b = Bplist::new();
                    let k = b.short_ascii("k");
                    let v = b.short_ascii("v");
                    let root = b.dict_obj(
                        &vec![k as u64; n as usize],
                        &vec![v as u64; n as usize],
                        rs,
                    );
                    b.build(root, 1, rs)
                }
                // array of n refs all to the same object
                "arraydup" => {
                    let n: u64 = args[3].parse().unwrap();
                    let rs = ref_size_for(2);
                    let mut b = Bplist::new();
                    let s = b.short_ascii("x");
                    let root = b.array_obj(&vec![s as u64; n as usize], rs);
                    b.build(root, 2, rs)
                }
                // legit-looking dict with n unique 1-char keys / bool values
                "legitdict" => {
                    let n: usize = args[3].parse().unwrap();
                    let rs = ref_size_for((2 * n + 1) as u64);
                    let mut b = Bplist::new();
                    let mut keys = vec![];
                    let mut vals = vec![];
                    for i in 0..n {
                        let c = (b'a' + (i % 26) as u8) as char;
                        keys.push(b.ascii_obj(&c.to_string()) as u64);
                        vals.push(b.bool_obj(i % 2 == 0) as u64);
                    }
                    let root = b.dict_obj(&keys, &vals, rs);
                    b.build(root, 2, rs)
                }
                // array of n unique small integer objects
                "legitarray" => {
                    let n: u64 = args[3].parse().unwrap();
                    let rs = ref_size_for(n + 1);
                    let mut b = Bplist::new();
                    let mut refs = vec![];
                    for i in 0..n {
                        let idx = b.add(vec![0x10, (i % 256) as u8]);
                        refs.push(idx as u64);
                    }
                    let root = b.array_obj(&refs, rs);
                    b.build(root, 2, rs)
                }
                // one big ascii string of n bytes
                "bigstring" => {
                    let n: usize = args[3].parse().unwrap();
                    let mut b = Bplist::new();
                    let s: String = std::iter::repeat('a').take(n).collect();
                    let root = b.ascii_obj(&s);
                    b.build(root, 1, 1)
                }
                // one big data object of n bytes
                "bigdata" => {
                    let n: usize = args[3].parse().unwrap();
                    let mut b = Bplist::new();
                    let root = b.data_obj(&vec![7u8; n]);
                    b.build(root, 1, 1)
                }
                // contradictory: the sole object's offset points at the magic bytes
                "magicref" => {
                    let mut out = b"bplist00".to_vec();
                    // object region: one harmless bool (never referenced because table is wrong)
                    out.push(0x09);
                    let table_offset = out.len() as u64;
                    out.push(0u8); // offset 0 -> magic
                    out.extend([0u8; 6]);
                    out.push(1);
                    out.push(1);
                    out.extend(1u64.to_be_bytes());
                    out.extend(0u64.to_be_bytes());
                    out.extend(table_offset.to_be_bytes());
                    out
                }
                // contradictory: string declares a longer length than its object extent, so a
                // naive parser reads bytes belonging to following objects / the file tail
                "overrun" => {
                    let mut out = b"bplist00".to_vec();
                    // object 0: claims 10 ASCII bytes but only 3 follow before object 1
                    let o0 = out.len() as u64;
                    out.extend([0x5au8, b'a', b'b', b'c']); // token says len 10
                    // object 1: a bool whose bytes the overrun would otherwise swallow
                    let o1 = out.len() as u64;
                    out.push(0x09);
                    let table = out.len() as u64;
                    push_uint(&mut out, o0, 2);
                    push_uint(&mut out, o1, 2);
                    out.extend([0u8; 6]);
                    out.push(2);
                    out.push(1);
                    out.extend(2u64.to_be_bytes());
                    out.extend(0u64.to_be_bytes());
                    out.extend(table.to_be_bytes());
                    out
                }
                // contradictory: two objects share one offset
                "dupoffset" => {
                    let mut out = b"bplist00".to_vec();
                    let o0 = out.len() as u64;
                    out.push(0x09);
                    let table = out.len() as u64;
                    push_uint(&mut out, o0, 2);
                    push_uint(&mut out, o0, 2);
                    out.extend([0u8; 6]);
                    out.push(2);
                    out.push(1);
                    out.extend(2u64.to_be_bytes());
                    out.extend(0u64.to_be_bytes());
                    out.extend(table.to_be_bytes());
                    out
                }
                // truncated: trailer claims an object but the body is cut short
                "truncated" => {
                    let mut out = b"bplist00".to_vec();
                    let o0 = out.len() as u64;
                    out.extend([0x5f, 0x10, 0x40]); // 64-byte ASCII string, no payload
                    let table = out.len() as u64;
                    push_uint(&mut out, o0, 2);
                    out.extend([0u8; 6]);
                    out.push(2);
                    out.push(1);
                    out.extend(1u64.to_be_bytes());
                    out.extend(0u64.to_be_bytes());
                    out.extend(table.to_be_bytes());
                    out
                }
                // truncated trailer itself
                "shorttrailer" => b"bplist00\x00\x00\x00".to_vec(),
                // exponential DAG: each level is an array referencing the next-level object
                // `width` times. Emits width^depth events from depth+1 small objects.
                "dagbomb" => {
                    let width: u64 = args[3].parse().unwrap();
                    let depth: u64 = args[4].parse().unwrap();
                    let nobj = depth + 2;
                    let rs = ref_size_for(nobj);
                    let mut b = Bplist::new();
                    let leaf = b.bool_obj(true);
                    let mut child = leaf;
                    for _ in 0..depth {
                        child = b.array_obj(&vec![child as u64; width as usize], rs);
                    }
                    b.build(child, 2, rs)
                }
                // linearly nested arrays, `depth` deep (tests the explicit stack / depth limit)
                "deepnest" => {
                    let depth: u64 = args[3].parse().unwrap();
                    let nobj = depth + 2;
                    let rs = ref_size_for(nobj);
                    let mut b = Bplist::new();
                    let leaf = b.bool_obj(true);
                    let mut child = leaf;
                    for _ in 0..depth {
                        child = b.array_obj(&[child as u64], rs);
                    }
                    b.build(child, 2, rs)
                }
                // exponential DAG of dictionaries, each with `width` entries pointing one level down
                "dictbomb" => {
                    let width: u64 = args[3].parse().unwrap();
                    let depth: u64 = args[4].parse().unwrap();
                    let nobj = depth + 3;
                    let rs = ref_size_for(nobj);
                    let mut b = Bplist::new();
                    let key = b.short_ascii("k");
                    let leaf = b.bool_obj(true);
                    let mut child = leaf;
                    for _ in 0..depth {
                        child = b.dict_obj(
                            &vec![key as u64; width as usize],
                            &vec![child as u64; width as usize],
                            rs,
                        );
                    }
                    b.build(child, 2, rs)
                }
                // realistic shared-structure file: n small arrays each referencing the same pool
                "realistic" => {
                    let n: u64 = args[3].parse().unwrap();
                    let rs = 4u8;
                    let mut b = Bplist::new();
                    let pool: Vec<u64> = (0..12).map(|i| b.ascii_obj(&format!("key{i}")) as u64).collect();
                    let mut outer = vec![];
                    for i in 0..n {
                        let refs = [
                            pool[(i as usize) % pool.len()],
                            pool[(i as usize + 1) % pool.len()],
                            pool[(i as usize + 2) % pool.len()],
                        ];
                        outer.push(b.array_obj(&refs, rs) as u64);
                    }
                    let root = b.array_obj(&outer, rs);
                    b.build(root, 4, rs)
                }
                other => panic!("unknown kind {other}"),
            };
            std::fs::write(out, data).unwrap();
            println!("wrote {out} ({} bytes)", std::fs::metadata(out).unwrap().len());
        }
        _ => panic!("usage: parse <files> | gen <kind> <n> <out>"),
    }
}

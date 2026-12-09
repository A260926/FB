mod chan; mod command; mod error; mod message; mod mode; mod prefix; mod response;
mod fast;
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering::Relaxed};
struct C;
static ON: AtomicBool = AtomicBool::new(false);
static B: AtomicU64 = AtomicU64::new(0);
static A: AtomicU64 = AtomicU64::new(0);
unsafe impl GlobalAlloc for C {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 { if ON.load(Relaxed) { A.fetch_add(1,Relaxed); B.fetch_add(l.size() as u64,Relaxed);} System.alloc(l) }
    unsafe fn dealloc(&self,p:*mut u8,l:Layout){System.dealloc(p,l)}
    unsafe fn realloc(&self,p:*mut u8,l:Layout,n:usize)->*mut u8{ if ON.load(Relaxed){A.fetch_add(1,Relaxed);B.fetch_add(n as u64,Relaxed);} System.realloc(p,l,n)}
}
#[global_allocator] static G: C = C;

fn measure<F: Fn(&str) -> Result<message::Message, error::ProtocolError>>(label: &str, data: &[u8], f: F) {
  let mut bytes=0u64; let mut allocs=0u64; let mut n=0; let mut bad=0; let mut mism=0;
  let mut expected = Vec::new();
  for l in data.split_inclusive(|b| *b == b'\n') {
    match std::str::from_utf8(l) { Ok(s)=> expected.push(Some(s.parse::<message::Message>())), Err(_)=>expected.push(None) }
  }
  for (i,l) in data.split_inclusive(|b| *b == b'\n').enumerate() {
    let s = match std::str::from_utf8(l) { Ok(s)=>s, Err(_)=>{bad+=1; continue;} };
    A.store(0,Relaxed); B.store(0,Relaxed); ON.store(true,Relaxed);
    let r = f(s);
    ON.store(false,Relaxed);
    bytes += B.load(Relaxed); allocs += A.load(Relaxed);
    n+=1;
    let same = match (&expected[i], &r) {
      (Some(Ok(m)), Ok(m2)) => m == m2,
      (Some(Err(_)), Err(_)) => true,
      (None, Err(_)) => true,
      _ => false,
    };
    if !same { mism+=1; if mism<4 { println!("  MISMATCH line {}: {:?}", i+1, s); } }
  }
  println!("{label}: lines={n} allocs={allocs} bytes={bytes} ratio={:.3} mismatch={mism}", bytes as f64/data.len() as f64);
}

fn main(){
  let path = std::env::args().nth(1).unwrap();
  let data = std::fs::read(path).unwrap();
  measure("std parse", &data, |s| s.parse::<message::Message>());
  let mut compare_ok = true;
  let mut cmps = 0;
  for l in data.split_inclusive(|b| *b == b'\n') {
    if let Ok(s) = std::str::from_utf8(l) {
      let a = s.parse::<message::Message>();
      let b = fast::parse_fast(s);
      let same_msg = match (&a, &b) {
        (Ok(x), Ok(y)) => x == y,
        (Err(x), Err(y)) => format!("{:?}", x) == format!("{:?}", y),
        _ => false,
      };
      if !same_msg {
        compare_ok = false;
        if cmps < 8 { println!("fast mismatch: {:?}\n  std={:?}\n  fast={:?}", s, a, b); }
        cmps += 1;
      }
    }
  }
  println!("fast equals std for all utf8 lines: {compare_ok} ({cmps} mismatches)");
  measure("fast parse", &data, |s| fast::parse_fast(s));
}

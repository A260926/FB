extern crate xml;
use std::time::Instant;
fn main(){
    // Extract text-ish buffers from a chat doc-like string
    let s = "<m>hello &amp; 日本 🐉 &#128512; text &quot;x&quot;</m>".repeat(1);
    let unit = "hello &amp; 日本 🐉 &#128512; text &quot;x&quot; ";
    let n = 3_000_000usize;
    let start=Instant::now();
    let mut total=0usize;
    for _ in 0..n {
        total += xml::unescape(unit).unwrap().len();
    }
    eprintln!("public unescape: {:.3}s total={}", start.elapsed().as_secs_f64(), total);
    let _ = s;
}

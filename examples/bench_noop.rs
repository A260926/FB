extern crate xml;
use std::fs;
use std::time::Instant;
fn main(){
    let p = std::env::args().nth(1).unwrap();
    let input = fs::read(&p).unwrap();
    let mut parser = xml::Parser::new();
    let mut n=0usize;
    let start=Instant::now();
    let mut pos=0;
    while pos<input.len(){ let e=(pos+8192).min(input.len()); parser.feed_bytes(&input[pos..e]); pos=e;
        if let Some(_ev) = parser.next() { n+=1; } }
    let secs=start.elapsed().as_secs_f64();
    eprintln!("{} events {:.3}s {:.1} MB/s",n,secs,input.len() as f64/1e6/secs);
}

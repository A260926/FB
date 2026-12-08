extern crate xml;
use std::fs;
use std::time::Instant;
fn main(){
    let p = std::env::args().nth(1).unwrap();
    let input = fs::read(&p).unwrap();
    let mut parser = xml::Parser::new();
    let mut events=0usize;
    let start=Instant::now();
    let mut pos=0;
    while pos<input.len(){ let e=(pos+8192).min(input.len()); parser.feed_bytes(&input[pos..e]); pos=e;
        for _ev in &mut parser { events+=1; std::hint::black_box(&_ev); } }
    let secs=start.elapsed().as_secs_f64();
    eprintln!("{} events {:.3}s {:.1} MB/s",events,secs,input.len() as f64/1e6/secs);
}

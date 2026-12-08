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
        while let Some(_ev)=parser.next(){ n+=1; std::hint::black_box(&_ev); } }
    eprintln!("{} ev {:.3}s", n, start.elapsed().as_secs_f64());
}

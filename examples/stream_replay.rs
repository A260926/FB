//! Replays a diff file through `PatchStream` with several chunk sizes and
//! compares the result with parsing the whole file at once.
//!
//! ```console
//! $ cargo run --release --example stream_replay -- data/sample.diff
//! $ cargo run --release --example stream_replay -- data/sample.diff 1460 64 1
//! ```

use std::time::Instant;

use diffy::patch_set::FilePatch;
use diffy::patch_set::ParseOptions;
use diffy::patch_set::PatchSet;
use diffy::patch_set::PatchSetParseError;
use diffy::patch_set::PatchStream;

fn render(item: Result<FilePatch<'_, [u8]>, PatchSetParseError>) -> String {
    match item {
        Ok(patch) => format!("{patch:?}"),
        Err(e) => format!("error: {e}"),
    }
}

fn stream(input: &[u8], chunk: usize) -> (Vec<String>, f64) {
    let mut out = Vec::new();
    let start = Instant::now();
    let mut s = PatchStream::new();
    for piece in input.chunks(chunk) {
        s.feed(piece, |p| out.push(render(p)));
    }
    s.finish(|p| out.push(render(p)));
    (out, start.elapsed().as_secs_f64())
}

fn main() {
    let mut args = std::env::args().skip(1);
    let path = args.next().unwrap_or_else(|| "data/sample.diff".to_owned());
    let mut chunks: Vec<usize> = args.map(|a| a.parse().expect("chunk size")).collect();
    if chunks.is_empty() {
        chunks = vec![65536, 4096, 1460, 64, 7, 1];
    }
    let input = std::fs::read(&path).expect("read diff");
    let mb = input.len() as f64 / (1024.0 * 1024.0);

    let start = Instant::now();
    let whole: Vec<String> = PatchSet::parse_bytes(&input, ParseOptions::unidiff())
        .map(render)
        .collect();
    let t = start.elapsed().as_secs_f64();
    println!(
        "{path}: {} bytes, {} file patches, whole-buffer parse {:.1} MB/s",
        input.len(),
        whole.len(),
        mb / t
    );

    let mut bad = 0;
    for chunk in chunks {
        let (got, t) = stream(&input, chunk);
        let first = got
            .iter()
            .zip(whole.iter())
            .position(|(a, b)| a != b)
            .or((got.len() != whole.len()).then(|| got.len().min(whole.len())));
        let status = match first {
            None => "same as whole-buffer".to_owned(),
            Some(i) => {
                bad += 1;
                format!(
                    "DIFFERENT ({} file patches vs {}, first difference at #{i})",
                    got.len(),
                    whole.len()
                )
            }
        };
        println!("chunk {chunk:>6}: {:>9.1} MB/s  {status}", mb / t);
    }
    if bad > 0 {
        std::process::exit(1);
    }
}

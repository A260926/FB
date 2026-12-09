//! Open uploaded archives the way the upload service does and print what was found.
//!
//! ```sh
//! cargo run --release --example upload_scan -- examples/uploads/*.zip
//! ```

use std::cell::Cell;
use std::fs::File;
use std::rc::Rc;
use std::io::{Read, Seek, SeekFrom};
use std::time::Instant;

struct Tally<R> {
    inner: R,
    bytes: Rc<Cell<u64>>,
}

impl<R: Read> Read for Tally<R> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.inner.read(buf)?;
        self.bytes.set(self.bytes.get() + n as u64);
        Ok(n)
    }
}

impl<R: Seek> Seek for Tally<R> {
    fn seek(&mut self, pos: SeekFrom) -> std::io::Result<u64> {
        self.inner.seek(pos)
    }
}

fn main() -> Result<(), Box<dyn core::error::Error>> {
    let paths: Vec<String> = std::env::args().skip(1).collect();
    if paths.is_empty() {
        return Err("usage: upload_scan <archive>...".into());
    }
    for path in paths {
        let file = File::open(&path)?;
        let size = file.metadata()?.len();
        let bytes = Rc::new(Cell::new(0));
        let reader = Tally { inner: file, bytes: Rc::clone(&bytes) };
        let started = Instant::now();
        let result = zip::ZipArchive::new(reader);
        let elapsed = started.elapsed();
        let read = bytes.get();
        match result {
            Ok(mut archive) => {
                println!(
                    "{path}: {} entries, comment {} bytes, read {read} of {size} bytes in {elapsed:?}",
                    archive.len(),
                    archive.comment().len()
                );
                for i in 0..archive.len() {
                    let entry = archive.by_index(i)?;
                    println!("  {} ({} bytes)", entry.name()?, entry.size());
                }
            }
            Err(e) => println!("{path}: error: {e} (read {read} of {size} bytes in {elapsed:?})"),
        }
    }
    Ok(())
}

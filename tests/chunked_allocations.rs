// Guards the resource side of the chunked-input fix: the number of heap
// allocations must not grow with the number of arriving pieces, and the peak
// heap use must stay close to that of a single-buffer read.

use std::alloc::{GlobalAlloc, Layout, System};
use std::io::{self, Read};
use std::sync::atomic::{AtomicUsize, Ordering};

use needletail::parse_fastx_reader;

struct Counting;

static ALLOCS: AtomicUsize = AtomicUsize::new(0);
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        let live = LIVE.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
        PEAK.fetch_max(live, Ordering::Relaxed);
        System.alloc(layout)
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        LIVE.fetch_sub(layout.size(), Ordering::Relaxed);
        System.dealloc(ptr, layout)
    }

    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        let live = LIVE.fetch_add(new_size, Ordering::Relaxed) + new_size;
        PEAK.fetch_max(live, Ordering::Relaxed);
        LIVE.fetch_sub(layout.size(), Ordering::Relaxed);
        System.realloc(ptr, layout, new_size)
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

struct Pieces<'a> {
    data: &'a [u8],
    chunk: usize,
}

impl Read for Pieces<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() {
            return Ok(0);
        }
        let n = self.chunk.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn measure<R: Read + Send>(reader: R) -> (usize, usize, usize) {
    ALLOCS.store(0, Ordering::Relaxed);
    PEAK.store(LIVE.load(Ordering::Relaxed), Ordering::Relaxed);
    let mut bases = 0;
    let mut records = 0;
    let mut reader = parse_fastx_reader(reader).expect("valid input");
    while let Some(rec) = reader.next() {
        let rec = rec.expect("valid record");
        records += 1;
        bases += rec.num_bases();
    }
    (
        ALLOCS.load(Ordering::Relaxed),
        PEAK.load(Ordering::Relaxed),
        records * 2 + bases,
    )
}

fn synthetic_fastq() -> Vec<u8> {
    let mut data = Vec::new();
    for (i, len) in [150usize, 1_200_000, 300, 300, 800_000, 150]
        .iter()
        .enumerate()
    {
        data.extend_from_slice(format!("@read{i}\n").as_bytes());
        data.extend(std::iter::repeat(b'A').take(*len));
        data.extend_from_slice(b"\n+\n");
        data.extend(std::iter::repeat(b'I').take(*len));
        data.push(b'\n');
    }
    data
}

fn synthetic_fasta() -> Vec<u8> {
    let mut data = Vec::new();
    for (i, len) in [500usize, 1_500_000, 2_000].iter().enumerate() {
        data.extend_from_slice(format!(">contig{i}\n").as_bytes());
        for _ in 0..*len / 60 {
            data.extend_from_slice(&[b'A'; 60]);
            data.push(b'\n');
        }
    }
    data
}

#[test]
fn allocations_do_not_grow_with_chunk_count() {
    for (name, data) in [("fastq", synthetic_fastq()), ("fasta", synthetic_fasta())] {
        let (whole_allocs, whole_peak, fingerprint) = measure(&data[..]);
        assert!(
            whole_allocs <= 100,
            "{name}: whole-buffer allocs {whole_allocs}"
        );

        for chunk in [1usize, 2, 3, 64, 1024] {
            let (allocs, peak, chunked) = measure(Pieces { data: &data, chunk });
            assert_eq!(
                fingerprint, chunked,
                "{name} chunk {chunk} record data differs"
            );
            // One allocation per piece would be thousands here; allow the
            // buffer to double a handful of times plus record iteration.
            assert!(
                allocs <= whole_allocs * 2,
                "{name} chunk {chunk}: {allocs} allocations vs {whole_allocs} whole-buffer"
            );
            assert!(
                peak <= whole_peak * 2,
                "{name} chunk {chunk}: peak {peak} vs {whole_peak} whole-buffer"
            );
        }
    }
}

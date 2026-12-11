//! Replays a small IMAP client transcript through the `Fragmentizer`, once in one piece and once
//! per read size, and reports where the produced fragments differ. Afterwards an oversized
//! `APPEND` is streamed in socket-sized reads and the peak heap usage is reported.

use std::{
    alloc::{GlobalAlloc, Layout, System},
    sync::atomic::{AtomicUsize, Ordering},
};

use imap_codec::fragmentizer::{FragmentInfo, Fragmentizer};

struct Tracking;

static CURRENT: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let ptr = unsafe { System.alloc(layout) };
        if !ptr.is_null() {
            let now = CURRENT.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
            PEAK.fetch_max(now, Ordering::Relaxed);
        }
        ptr
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) };
        CURRENT.fetch_sub(layout.size(), Ordering::Relaxed);
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

const TRANSCRIPT: &[u8] = b"A1 CAPABILITY\r\n\
A2 LOGIN {5}\r\nalice {8}\r\nwonder{}\r\n\
A3 SELECT INBOX\r\n\
A4 APPEND INBOX (\\Seen) {34+}\r\nSubject: hello\r\n\r\nsee you at {9}\r\n\r\n\
A5 APPEND Drafts {14}\r\nline1\r\nline2\r\n\r\n\
A6 LOGOUT\r\n";

type Message = (Vec<(FragmentInfo, Vec<u8>)>, Vec<u8>);

fn replay(input: &[u8], read_size: usize) -> Vec<Message> {
    let mut fragmentizer = Fragmentizer::new(64 * 1024);
    let mut messages = Vec::new();
    let mut fragments = Vec::new();
    let mut reads = input.chunks(read_size);

    loop {
        match fragmentizer.progress() {
            Some(fragment_info) => {
                fragments.push((
                    fragment_info,
                    fragmentizer.fragment_bytes(fragment_info).to_vec(),
                ));
                if fragmentizer.is_message_complete() {
                    messages.push((
                        std::mem::take(&mut fragments),
                        fragmentizer.message_bytes().to_vec(),
                    ));
                }
            }
            None => match reads.next() {
                Some(read) => fragmentizer.enqueue_bytes(read),
                None => break,
            },
        }
    }

    messages
}

fn main() {
    let reference = replay(TRANSCRIPT, TRANSCRIPT.len());
    println!("reference: {} messages", reference.len());

    for read_size in 1..=16 {
        let messages = replay(TRANSCRIPT, read_size);
        if messages == reference {
            println!("read size {read_size:>2}: identical");
            continue;
        }
        let first = reference
            .iter()
            .zip(messages.iter())
            .position(|(a, b)| a != b)
            .unwrap_or(reference.len().min(messages.len()));
        println!(
            "read size {read_size:>2}: DIFFERENT ({} messages, first difference at message #{first})",
            messages.len()
        );
    }

    // Oversized APPEND streamed in 4 KiB reads against a 64 KiB message limit.
    let literal_len: usize = 16 << 20;
    let head = format!("A7 APPEND INBOX {{{literal_len}}}\r\n");
    let tail = b"\r\nA8 NOOP\r\n";
    let read = vec![b'x'; 4096];

    let base = CURRENT.load(Ordering::Relaxed);
    PEAK.store(base, Ordering::Relaxed);

    let mut fragmentizer = Fragmentizer::new(64 * 1024);
    let mut completed = Vec::new();
    fragmentizer.enqueue_bytes(head.as_bytes());
    let mut sent = 0;
    loop {
        while fragmentizer.progress().is_some() {
            if fragmentizer.is_message_complete() {
                completed.push(fragmentizer.is_max_message_size_exceeded());
            }
        }
        if sent < literal_len {
            let n = read.len().min(literal_len - sent);
            fragmentizer.enqueue_bytes(&read[..n]);
            sent += n;
        } else if sent == literal_len {
            fragmentizer.enqueue_bytes(tail);
            sent += 1;
        } else {
            break;
        }
    }

    println!(
        "oversized APPEND ({} MiB literal, 64 KiB limit, 4 KiB reads): {} messages, peak heap {:.1} MiB",
        literal_len >> 20,
        completed.len(),
        (PEAK.load(Ordering::Relaxed) - base) as f64 / (1024.0 * 1024.0)
    );
}

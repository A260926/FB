// Opens each AIFF/AIFC/WAV file given on the command line, decodes the default audio track, and
// prints a one-line summary: decoded sample count, number of tags and chapters, attachments, and
// how much heap the open + decode + metadata pass requested.
//
// cargo run --release -p symphonia --features aiff,wav --example riff-inspect -- <files...>

use std::alloc::{GlobalAlloc, Layout, System};
use std::fs::File;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

use symphonia::core::codecs::audio::AudioDecoderOptions;
use symphonia::core::errors::Error;
use symphonia::core::formats::probe::Hint;
use symphonia::core::formats::{FormatOptions, TrackType};
use symphonia::core::io::MediaSourceStream;
use symphonia::core::meta::MetadataOptions;

struct CountingAlloc;

static REQUESTED: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        REQUESTED.fetch_add(l.size() as u64, Relaxed);
        unsafe { System.alloc(l) }
    }
    unsafe fn alloc_zeroed(&self, l: Layout) -> *mut u8 {
        REQUESTED.fetch_add(l.size() as u64, Relaxed);
        unsafe { System.alloc_zeroed(l) }
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        unsafe { System.dealloc(p, l) }
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        REQUESTED.fetch_add(n as u64, Relaxed);
        unsafe { System.realloc(p, l, n) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

fn inspect(path: &str) -> Result<String, Error> {
    let mss = MediaSourceStream::new(Box::new(File::open(path)?), Default::default());

    let mut format = symphonia::default::get_probe().probe(
        &Hint::new(),
        mss,
        FormatOptions::default(),
        MetadataOptions::default(),
    )?;

    let track = format.default_track(TrackType::Audio).ok_or(Error::Unsupported("no audio track"))?;
    let params = track.codec_params.as_ref().and_then(|p| p.audio()).ok_or(Error::Unsupported("no params"))?;
    let track_id = track.id;
    let mut decoder =
        symphonia::default::get_codecs().make_audio_decoder(params, &AudioDecoderOptions::default())?;

    let mut samples = 0usize;
    loop {
        let packet = match format.next_packet() {
            Ok(Some(packet)) => packet,
            Ok(None) => break,
            Err(Error::IoError(e)) if e.kind() == std::io::ErrorKind::UnexpectedEof => break,
            Err(e) => return Err(e),
        };
        if packet.track_id != track_id {
            continue;
        }
        samples += decoder.decode(&packet)?.samples_interleaved();
    }

    let mut tags = 0;
    let mut metadata = format.metadata();
    loop {
        if let Some(rev) = metadata.current() {
            tags += rev.media.tags.len();
        }
        if metadata.pop().is_none() {
            break;
        }
    }
    let chapters = format.chapters().map(|c| c.items.len()).unwrap_or(0);

    Ok(format!(
        "samples={} tags={} chapters={} attachments={}",
        samples,
        tags,
        chapters,
        format.attachments().len()
    ))
}

fn main() {
    for path in std::env::args().skip(1) {
        let size = std::fs::metadata(&path).map(|m| m.len()).unwrap_or(0);
        REQUESTED.store(0, Relaxed);
        let summary = match inspect(&path) {
            Ok(s) => s,
            Err(e) => format!("error: {e}"),
        };
        println!(
            "{path}: {summary} | file {size} B, heap requested {} B",
            REQUESTED.load(Relaxed)
        );
    }
}

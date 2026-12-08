use crate::{EventIter, Result as MidlyResult, TrackEvent};
use std::{fs, path::Path, time::Instant};

/// Open and read the content of a file.
macro_rules! open {
    {$name:ident : $file:expr} => {
        let $name = fs::read(AsRef::<Path>::as_ref("test-asset").join($file)).unwrap();
    };
    {$name:ident : [$parse:ident] $file:expr} => {
        let $name = match $parse::Smf::parse(&$file[..]) {
            Ok(smf) => smf,
            Err(err) => {
                eprintln!("failed to parse test file: {:?}", err);
                panic!()
            },
        };
    };
}

/// Macro for parsing a MIDI file.
macro_rules! test {
    {$file:expr => $parse_method:ident} => {{
        let counts = time(&$file.to_string(), ||->Vec<_> {
            open!{file: $file};
            open!{smf: [$parse_method] file};
            smf.tracks.into_iter().map(|track| $parse_method::len(&file[..], track)).collect()
        });
        for (i,count) in counts.iter().enumerate() {
            println!("track {} has {} events", i, count);
        }
    }};
}

#[cfg(not(feature = "alloc"))]
impl crate::io::Write for Vec<u8> {
    type Error = &'static str;
    type Seekable = crate::io::NotSeekable<Self>;
    fn write(&mut self, buf: &[u8]) -> Result<(), &'static str> {
        self.extend_from_slice(buf);
        Ok(())
    }
    fn invalid_input(msg: &'static str) -> &'static str {
        msg
    }
}

fn test_rewrite(filename: &str) {
    println!("parsing...");
    open! {smf: filename};
    open! {smf: [parse_collect] smf};
    println!("rewriting...");
    let mut file = Vec::with_capacity(16 * 1024);
    time(&format!("{} (rewrite)", filename), || {
        smf.write(&mut file).expect("failed to rewrite midi file");
    });
    println!("reparsing...");
    let clone_smf = time(&format!("{} (reparse)", filename), || {
        parse_collect::Smf::parse(&file).expect("failed to reparse midi file")
    });
    assert_eq!(
        smf, clone_smf,
        "reparsed midi file is not identical to the original"
    );
}

mod parse_collect {
    use super::*;
    #[cfg(feature = "alloc")]
    pub use crate::Smf;
    #[cfg(not(feature = "alloc"))]
    #[derive(Clone, PartialEq, Eq, Debug)]
    pub struct Smf<'a> {
        pub header: crate::Header,
        pub tracks: Vec<Vec<TrackEvent<'a>>>,
    }
    #[cfg(not(feature = "alloc"))]
    impl<'a> Smf<'a> {
        pub fn parse(raw: &[u8]) -> MidlyResult<Smf> {
            let (header, tracks) = crate::parse(raw)?;
            Ok(Smf {
                header,
                tracks: tracks
                    .map(|events| events.and_then(|evs| evs.collect::<MidlyResult<Vec<_>>>()))
                    .collect::<MidlyResult<Vec<_>>>()?,
            })
        }
        pub fn write<W: crate::io::Write>(&self, out: &mut W) -> Result<(), W::Error> {
            crate::write(&self.header, self.tracks.iter(), out)
        }
    }
    pub fn len(_raw: &[u8], track: Vec<TrackEvent>) -> usize {
        track.len()
    }
}
mod parse_bytemap {
    use super::*;
    #[cfg(feature = "alloc")]
    pub use crate::SmfBytemap as Smf;
    #[cfg(not(feature = "alloc"))]
    #[derive(Clone, PartialEq, Eq, Debug)]
    pub struct Smf<'a> {
        pub header: crate::Header,
        pub tracks: Vec<Vec<(&'a [u8], TrackEvent<'a>)>>,
    }
    #[cfg(not(feature = "alloc"))]
    impl<'a> Smf<'a> {
        pub fn parse(raw: &[u8]) -> MidlyResult<Smf> {
            let (header, tracks) = crate::parse(raw)?;
            Ok(Smf {
                header,
                tracks: tracks
                    .map(|events| {
                        events.and_then(|evs| evs.bytemapped().collect::<MidlyResult<Vec<_>>>())
                    })
                    .collect::<MidlyResult<Vec<_>>>()?,
            })
        }
    }
    pub fn len(mut raw: &[u8], track: Vec<(&[u8], TrackEvent)>) -> usize {
        //Quick and dirty test to make sure events bytes are present in the source in order, and
        //NOT consecutive (because delta times must interrupt every single event)
        for (bytes, _ev) in track.iter() {
            let mut advanced = false;
            while !raw.starts_with(*bytes) {
                advanced = true;
                match raw.get(1..) {
                    Some(new_raw) => raw = new_raw,
                    None => panic!("event bytes are not present in the raw bytes"),
                }
            }
            assert!(advanced, "event bytes cannot be consecutive");
            raw = &raw[bytes.len()..];
        }
        track.len()
    }
}
mod parse_lazy {
    use super::*;
    pub struct Smf<'a> {
        pub header: crate::Header,
        pub tracks: crate::TrackIter<'a>,
    }
    impl Smf<'_> {
        pub fn parse(raw: &[u8]) -> MidlyResult<Smf> {
            let (header, tracks) = crate::parse(raw)?;
            Ok(Smf { header, tracks })
        }
    }
    pub fn len(_raw: &[u8], track: MidlyResult<EventIter>) -> usize {
        match track {
            Ok(track) => track.count(),
            Err(err) => panic!("failed to parse track: {}", err),
        }
    }
}

/// Take note of how long it takes to parse.
fn time<F: FnOnce() -> R, R>(activity: &str, op: F) -> R {
    let start = Instant::now();
    let result = op();
    let took = Instant::now() - start;
    println!("{}: {}ms", activity, (took * 1000).as_secs());
    result
}

fn test_live_api(file: &str) {
    open! {file: file};
    open! {smf: [parse_bytemap] file};
    #[cfg(feature = "alloc")]
    let arena = crate::Arena::new();
    for (bytes, ev) in smf.tracks.iter().flat_map(|track| track.iter()) {
        use crate::{
            live::{LiveEvent, SystemCommon},
            num::u7,
            TrackEventKind,
        };
        match ev.kind {
            TrackEventKind::Midi { channel, message } => {
                let mut raw_bytes;
                let stream_ev = if bytes.first().map(|&b| b < 0x80).unwrap_or(true) {
                    raw_bytes = vec![message.status_nibble() << 4 | channel.as_int()];
                    raw_bytes.extend_from_slice(bytes);
                    LiveEvent::parse(&raw_bytes[..]).unwrap()
                } else {
                    LiveEvent::parse(bytes).unwrap()
                };
                assert_eq!(stream_ev, LiveEvent::Midi { channel, message });
                #[cfg(feature = "alloc")]
                assert_eq!(
                    ev.kind.as_live_event().unwrap().as_track_event(&arena),
                    ev.kind
                );
            }
            TrackEventKind::SysEx(sysex_bytes) => {
                assert!(
                    sysex_bytes.last() == Some(&0xF7),
                    "cannot test fragmented sysex with event api"
                );
                assert!(
                    sysex_bytes[..sysex_bytes.len() - 1]
                        .iter()
                        .all(|&b| b < 0x80),
                    "sysex byte with top bit set"
                );
                let mut raw_bytes = vec![0xF0];
                raw_bytes.extend_from_slice(sysex_bytes);
                let stream_ev = LiveEvent::parse(&raw_bytes).unwrap();
                assert_eq!(
                    stream_ev,
                    LiveEvent::Common(SystemCommon::SysEx(u7::slice_from_int(sysex_bytes)))
                );
                #[cfg(feature = "alloc")]
                assert_eq!(
                    ev.kind.as_live_event().unwrap().as_track_event(&arena),
                    ev.kind
                );
            }
            TrackEventKind::Escape(_) => {
                panic!("cannot test arbitrary escaped with event api");
            }
            TrackEventKind::Meta(_) => {}
        }
    }
}

#[test]
fn live_trailing_bytes() {
    // Make sure that the live API allows trailing bytes
    use crate::{live::LiveEvent, MidiMessage};

    assert_eq!(
        LiveEvent::parse(&[0x93, 0x7F, 0x7F, 0x34]).unwrap(),
        LiveEvent::Midi {
            channel: 3.into(),
            message: MidiMessage::NoteOn {
                key: 0x7F.into(),
                vel: 0x7F.into()
            }
        }
    );
    assert_eq!(
        LiveEvent::parse(&[0x93, 0x7F, 0x7F, 0x80, 0xFF]).unwrap(),
        LiveEvent::Midi {
            channel: 3.into(),
            message: MidiMessage::NoteOn {
                key: 0x7F.into(),
                vel: 0x7F.into()
            }
        }
    );
}

#[test]
fn live_system() {
    use crate::{
        live::{LiveEvent, MtcQuarterFrameMessage, SystemCommon, SystemRealtime},
        num::u7,
    };

    // System common
    assert_eq!(
        LiveEvent::parse(&[0xF0, b'h', b'e', b'l', b'l', b'o', 0xF7]).unwrap(),
        LiveEvent::Common(SystemCommon::SysEx(u7::slice_from_int(b"hello")))
    );
    assert_eq!(
        LiveEvent::parse(&[0xF1, 0x36]).unwrap(),
        LiveEvent::Common(SystemCommon::MidiTimeCodeQuarterFrame(
            MtcQuarterFrameMessage::SecondsHigh,
            6.into()
        ))
    );
    assert_eq!(
        LiveEvent::parse(&[0xF2, 0x08, 0x01]).unwrap(),
        LiveEvent::Common(SystemCommon::SongPosition(136.into()))
    );
    assert_eq!(
        LiveEvent::parse(&[0xF3, 0x01]).unwrap(),
        LiveEvent::Common(SystemCommon::SongSelect(1.into()))
    );
    assert_eq!(
        LiveEvent::parse(&[0xF6]).unwrap(),
        LiveEvent::Common(SystemCommon::TuneRequest)
    );

    // System realtime
    assert_eq!(
        LiveEvent::parse(&[0xF8]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::TimingClock)
    );
    assert_eq!(
        LiveEvent::parse(&[0xFA]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::Start)
    );
    assert_eq!(
        LiveEvent::parse(&[0xFB]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::Continue)
    );
    assert_eq!(
        LiveEvent::parse(&[0xFC]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::Stop)
    );
    assert_eq!(
        LiveEvent::parse(&[0xFE]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::ActiveSensing)
    );
    assert_eq!(
        LiveEvent::parse(&[0xFF]).unwrap(),
        LiveEvent::Realtime(SystemRealtime::Reset)
    );
}

fn test_stream_api(file: &str) {
    use crate::{
        live::{LiveEvent, SystemCommon, SystemRealtime},
        num::u7,
        stream::MidiStream,
        TrackEventKind,
    };

    #[derive(Debug)]
    struct EventData<'a> {
        fired_at: usize,
        event: Result<LiveEvent<'a>, (usize, usize)>,
    }

    open! {file: file};
    open! {smf: [parse_bytemap] file};
    //Holds data bytes for sysex expected events
    let mut sysex_bytes = Vec::new();
    //Holds expected events
    let mut expected_evs = Vec::new();
    //Holds the raw reconstructed bytes to be re-parsed
    let mut byte_stream = Vec::new();
    for (bytes, ev) in smf.tracks.iter().flat_map(|track| track.iter()) {
        match ev.kind {
            TrackEventKind::Midi { channel, message } => {
                //Write down the message bytes, directly from the source bytes
                byte_stream.extend_from_slice(bytes);
                //Add an expected event
                expected_evs.push(EventData {
                    //Midi messages are fired as soon as the last data byte arrives, therefore the
                    //length-1
                    fired_at: byte_stream.len() - 1,
                    event: Ok(LiveEvent::Midi { channel, message }),
                });
            }
            TrackEventKind::SysEx(data) => {
                assert!(
                    data.iter()
                        .enumerate()
                        .all(|(i, &b)| (i == data.len() - 1 && b == 0xF7) || b < 0x80),
                    "sysex byte with top bit set"
                );
                byte_stream.push(0xF0);
                byte_stream.extend_from_slice(data);
                let data_start = sysex_bytes.len();
                sysex_bytes.extend_from_slice(data);
                let data_end = sysex_bytes.len();
                expected_evs.push(EventData {
                    fired_at: byte_stream.len(),
                    event: Err((data_start, data_end)),
                });
            }
            TrackEventKind::Escape(data) => {
                if let Some(EventData {
                    fired_at,
                    event: Err((_data_start, data_end)),
                }) = expected_evs.last_mut()
                {
                    assert!(
                        sysex_bytes.last() != Some(&0xF7),
                        "escape cannot continue finished sysex"
                    );
                    assert!(
                        data.iter()
                            .enumerate()
                            .all(|(i, &b)| (i == data.len() - 1 && b == 0xF7) || b < 0x80),
                        "sysex byte with top bit set"
                    );
                    sysex_bytes.extend_from_slice(data);
                    byte_stream.extend_from_slice(data);
                    *data_end = sysex_bytes.len();
                    *fired_at = byte_stream.len();
                } else {
                    panic!("cannot test arbitrary escape events");
                }
            }
            TrackEventKind::Meta(_) => {}
        }
    }
    //Sprinkle bytestream with system realtime events
    {
        let mut next_idx = 3;
        let mut next_byte = 0xFF;
        let mut stride = 1;
        let mut event_idx = 0;
        let mut inserted_bytes = 0;
        let orig_len = byte_stream.len();
        while next_idx <= orig_len {
            while expected_evs
                .get(event_idx)
                .map(|ev| ev.fired_at < next_idx)
                .unwrap_or(false)
            {
                event_idx += 1;
            }
            byte_stream.insert(next_idx + inserted_bytes, next_byte);
            inserted_bytes += 1;
            expected_evs.insert(
                event_idx,
                EventData {
                    fired_at: byte_stream.len() - 1,
                    event: Ok(LiveEvent::Realtime(SystemRealtime::new(next_byte))),
                },
            );
            event_idx += 1;
            //Advance pseudorandomly
            next_idx += stride;
            stride = (stride + 5) % 8;
            next_byte = (next_byte - 0xF8 + 3) % 8 + 0xF8;
        }
    }
    //Resolve sysex byte indices to actual byte slices
    let mut expected_evs = expected_evs.into_iter().map(|ev| match ev {
        EventData { event: Ok(ev), .. } => ev,
        EventData {
            event: Err((data_start, data_end)),
            ..
        } => LiveEvent::Common(SystemCommon::SysEx(u7::slice_from_int(
            &sysex_bytes[data_start..data_end],
        ))),
    });
    //Parse the bytestream, comparing any events that fire to the expected events list
    let mut stream = MidiStream::new();
    let mut handle_ev = |ev: LiveEvent| {
        let expected = expected_evs.next().expect("stream produced excess events");
        assert_eq!(ev, expected);
    };
    let mut chunk_size = 1;
    let mut byte_stream = &byte_stream[..];
    while !byte_stream.is_empty() {
        //Take a pseudo-randomly sized chunk and feed it to the stream parser
        use crate::primitive::SplitChecked;
        chunk_size = chunk_size % 5 + 1;
        let chunk = match byte_stream.split_checked(chunk_size) {
            Some(chunk) => chunk,
            None => {
                let chunk = byte_stream;
                byte_stream = &[];
                chunk
            }
        };
        stream.feed(chunk, &mut handle_ev);
    }
    //Flush any pending event
    stream.flush(handle_ev);
    //Make sure all expected events were fired
    assert_eq!(
        expected_evs.next(),
        None,
        "stream produced too little events"
    );
}

/// Feeds `bytes` to a fresh stream in the given chunk sizes (cycling through them), returning
/// all events including those produced by the final `flush`.
fn collect_stream(bytes: &[u8], chunks: &[usize]) -> Vec<String> {
    use crate::stream::MidiStream;
    let mut out = Vec::new();
    {
        let mut stream = MidiStream::new();
        let mut handle = |ev: crate::live::LiveEvent| out.push(format!("{:?}", ev));
        let mut taken = 0;
        let mut chunk_idx = 0;
        while taken < bytes.len() {
            let len = chunks[chunk_idx % chunks.len()].min(bytes.len() - taken);
            chunk_idx += 1;
            stream.feed(&bytes[taken..taken + len], &mut handle);
            taken += len;
        }
        stream.flush(handle);
    }
    out
}

/// Assert that the stream produces the same events no matter how the input is split.
fn assert_split_invariant(bytes: &[u8], splits: &[&[usize]]) {
    let whole = collect_stream(bytes, &[bytes.len().max(1)]);
    for chunks in splits {
        let split = collect_stream(bytes, chunks);
        assert_eq!(whole, split, "splitting with chunks {:?} changed the events", chunks);
    }
    //Feeding byte by byte is the strongest possible split
    let byte = collect_stream(bytes, &[1]);
    assert_eq!(whole, byte, "feeding byte by byte changed the events");
}

#[test]
fn stream_split_invariance() {
    let cases: &[&[u8]] = &[
        //Channel message split across all possible boundaries
        &[0x90, 0x3F, 0x72],
        &[0x90, 0x3F, 0x72, 0x3F, 0x24, 0x80, 0x10],
        //Running status, with and without realtime interleaved
        &[0x90, 0x3F, 0x72, 0x09, 0x05],
        &[0x90, 0x3F, 0xF8, 0x72, 0xF8, 0x09, 0xF8, 0x05],
        //SysEx terminated by a status byte
        &[0xF0, b'h', b'e', b'l', b'l', b'o', 0xF7],
        &[0xF0, b'h', b'e', 0xF8, b'l', b'l', b'o', 0xF7],
        //SysEx cut short by a channel status (delivered at the cut)
        &[0xF0, 1, 2, 3, 0x90, 0x10, 0x20],
        //SysEx terminated by another SysEx status, after realtime bytes
        &[0xF0, 1, 2, 0xF8, 0xF0, 3, 4, 0xF7],
        //Bare SysEx with no data (still an event)
        &[0xF0, 0x90, 1, 2],
        //Lone end-of-exclusive
        &[0xF7, 0x90, 1, 2],
        &[0xF0, 1, 2, 0xF7, 0xF7, 0x90, 1, 2],
        //Fixed-length system common messages
        &[0xF1, 0x36, 0xF2, 0x08, 0x01, 0xF3, 0x05, 0xF6, 0x90, 1, 2],
        &[0xF1, 0xF8, 0x36, 0xF2, 0x08, 0xF8, 0x01, 0xF6],
        //Truncated fixed-length system common message
        &[0xF2, 0x08, 0x90, 1, 2],
        &[0xF1, 0xF1, 0x36],
        //Undefined system common messages
        &[0xF4, 1, 2, 3, 0xF5, 4, 0xF7, 0x90, 1, 2],
        &[0xF4, 0xF8, 1, 0xF5, 0x90, 1, 2],
        //A long sysex with many realtime bytes sprinkled in
        &[0xF0, 0x01, 0xF8, 0x02, 0xFA, 0x03, 0xF0, 0x04, 0xFC, 0x05, 0x06, 0x07, 0xF7],
        //Realtime bytes alone and leading stray data bytes
        &[0xF8, 0xF8, 0x01, 0x02, 0x90, 0x10, 0x20, 0xFF],
    ];
    for bytes in cases {
        assert_split_invariant(bytes, &[&[1], &[2], &[3], &[4], &[5], &[1, 7, 2, 3]]);
    }
}

#[test]
fn stream_truncated_message_is_dropped() {
    use crate::stream::MidiStream;
    //A channel message cut short by a new status byte must not be delivered
    let mut out = Vec::new();
    {
        let mut stream = MidiStream::new();
        stream.feed(&[0x90, 0x10], |ev| out.push(format!("{:?}", ev)));
        stream.feed(&[0x91, 0x20, 0x30], |ev| out.push(format!("{:?}", ev)));
    }
    assert_eq!(
        out,
        vec!["Midi { channel: u4(1), message: NoteOn { key: u7(32), vel: u7(48) } }"]
    );
}

#[test]
fn stream_flush_only_finishes_open_ended() {
    use crate::stream::MidiStream;
    //A pending SysEx is delivered on flush
    let mut out = Vec::new();
    {
        let mut stream = MidiStream::new();
        stream.feed(&[0xF0, 1, 2], |ev| out.push(format!("{:?}", ev)));
        stream.flush(|ev| out.push(format!("{:?}", ev)));
    }
    assert_eq!(out, vec!["Common(SysEx([u7(1), u7(2)]))"]);

    //An incomplete fixed-length message is not
    let mut out = Vec::new();
    {
        let mut stream = MidiStream::new();
        stream.feed(&[0x90, 0x10], |ev| out.push(format!("{:?}", ev)));
        stream.flush(|ev| out.push(format!("{:?}", ev)));
    }
    assert!(out.is_empty(), "incomplete message must not be delivered: {:?}", out);
}

#[test]
fn stream_overflowed_sysex_is_dropped() {
    use crate::stream::MidiStream;
    //A SysEx longer than the buffer capacity is dropped as a whole, but later messages still work
    let bytes: Vec<u8> = std::iter::once(0xF0)
        .chain(std::iter::repeat(0x01).take(1024 * 1024 + 16))
        .chain(std::iter::once(0x90))
        .chain(std::iter::once(0x10))
        .chain(std::iter::once(0x20))
        .collect();
    let events = collect_stream(&bytes, &[1, 2, 3, 7, 64]);
    assert_eq!(
        events,
        vec!["Midi { channel: u4(0), message: NoteOn { key: u7(16), vel: u7(32) } }"]
    );
    let whole = collect_stream(&bytes, &[bytes.len()]);
    assert_eq!(events, whole, "splitting changed the events around an overflow");
}

/// A simple, obviously-correct reference decoder for the byte-level semantics documented on
/// `MidiStream`, used to check the incremental parser against an independent model.
mod reference_stream {
    use crate::live::LiveEvent;

    /// Decode a raw MIDI byte stream according to the semantics documented on `MidiStream`.
    pub fn decode(bytes: &[u8]) -> Vec<String> {
        let mut out = Vec::new();
        //The status of the message currently able to accept data bytes
        let mut running: Option<u8> = None;
        let mut data: Vec<u8> = Vec::new();
        let emit = |out: &mut Vec<String>, status: u8, data: &[u8]| {
            if let Ok(ev) = LiveEvent::read(status, crate::num::u7::slice_from_int(data)) {
                out.push(format!("{:?}", ev));
            }
        };
        let fixed_len = |status: u8| match status {
            0x80..=0xEF => crate::event::MidiMessage::msg_length(status),
            0xF1 | 0xF3 => 1,
            0xF2 => 2,
            0xF6 => 0,
            _ => usize::MAX,
        };
        for &b in bytes {
            if b >= 0xF8 {
                //Realtime, delivered immediately and not affecting running status
                emit(&mut out, b, &[]);
            } else if b >= 0x80 {
                //A status byte terminates the previous message. Open-ended messages are delivered
                //when terminated; a truncated fixed-length message is simply dropped.
                if let Some(prev) = running {
                    if prev >= 0xF0 && fixed_len(prev) == usize::MAX {
                        emit(&mut out, prev, &data);
                    }
                }
                data.clear();
                running = Some(b);
                if b == 0xF6 {
                    emit(&mut out, b, &[]);
                    running = None;
                }
            } else if let Some(status) = running {
                data.push(b);
                let len = fixed_len(status);
                if data.len() == len {
                    emit(&mut out, status, &data);
                    data.clear();
                    if status >= 0xF0 {
                        running = None;
                    }
                }
            }
            //A data byte with no running status is ignored
        }
        //Flush delivers the open-ended message left unfinished by the end of the input. As
        //documented on `MidiStream`, only SysEx and undefined System Common messages are
        //finished off this way.
        if let Some(status) = running {
            if let 0xF0 | 0xF4 | 0xF5 = status {
                emit(&mut out, status, &data);
            }
        }
        out
    }
}

#[test]
fn stream_matches_reference_on_random_data() {
    //Pseudo-random mixes of status, realtime and data bytes, including long sysex dumps
    let mut x: u32 = 0x9E37_79B9;
    let mut next = move || {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        x
    };
    for case in 0..64 {
        let bytes: Vec<u8> = (0..(100 + (next() % 400) as usize))
            .map(|_| match next() % 10 {
                0..=3 => 0x80 + (next() % 0x78) as u8,
                4..=5 => 0xF8 + (next() % 8) as u8,
                //Occasionally start a long sysex dump, terminated later by a status byte
                6 if case % 8 == 0 => 0xF0,
                _ => (next() % 0x80) as u8,
            })
            .collect();
        let expected = reference_stream::decode(&bytes);
        assert_eq!(
            collect_stream(&bytes, &[bytes.len()]),
            expected,
            "one-shot decode of case {} differs from the reference model",
            case
        );
        for chunks in [&[1][..], &[2][..], &[3][..], &[7][..], &[13][..], &[1, 5, 2, 9][..]] {
            assert_eq!(
                collect_stream(&bytes, chunks),
                expected,
                "split decode of case {} with chunks {:?} differs from the reference model",
                case,
                chunks
            );
        }
    }
}

macro_rules! def_tests {
    ($(
        $(#[$attr:meta])*
        fn $testname:ident() { $filename:expr }
    )*) => {$(
        mod $testname {
            use super::*;

            $(#[$attr])*
            fn parse_lazy() {
                test!($filename => parse_lazy);
            }
            $(#[$attr])*
            fn parse() {
                test!($filename => parse_collect);
            }
            $(#[$attr])*
            fn parse_bytemap() {
                test!($filename => parse_bytemap);
            }
            $(#[$attr])*
            fn live_api() {
                test_live_api($filename);
            }
            $(#[$attr])*
            fn stream_api() {
                test_stream_api($filename);
            }
            $(#[$attr])*
            fn rewrite() {
                test_rewrite($filename);
            }
        }
    )*}
}

/// Test the MIDI parser on several files.
mod parse {
    use super::*;

    def_tests! {
        #[test]
        fn clementi() {"Clementi.mid"}

        #[test]
        fn sandstorm() {"Sandstorm.mid"}

        #[test]
        #[cfg_attr(feature = "strict", should_panic)]
        fn pidamaged() {"PiDamaged.mid"}

        #[test]
        fn levels() {"Levels.mid"}

        #[test]
        fn beethoven() {"Beethoven.rmi"}

        #[test]
        fn sysex() {"SysExTest.mid"}
    }

    #[test]
    fn not_midi() {
        open! {file: "colorlist.txt"};
        let result = parse_collect::Smf::parse(&file);
        match result {
            Ok(_) => panic!("parsed an invalid midi file"),
            Err(err) => match err.kind() {
                crate::ErrorKind::Invalid(_) => {}
                crate::ErrorKind::Malformed(_) => {
                    panic!("invalid midi file produced a malformed (not invalid) errorkind")
                }
            },
        }
    }

    #[test]
    fn default_buf() {
        use crate::{
            num::u7,
            stream::{Buffer, DefaultBuffer},
        };
        let mut buf = DefaultBuffer::default();
        buf.push(u7::slice_from_int(&[123, 143])).unwrap();
        buf.push(&[]).unwrap();
        buf.push(u7::slice_from_int(&[15])).unwrap();
        assert_eq!(buf.as_slice(), u7::slice_from_int(&[123, 15]));
        buf.clear();
        buf.push(u7::slice_from_int(&[14])).unwrap();
        assert_eq!(buf.as_slice(), &[u7::from(14)]);
        let buf_copy = buf.clone();
        assert_eq!(buf.push(u7::slice_from_int(&vec![0; 1024 * 1024])), Err(()));
        assert_eq!(buf.as_slice(), buf_copy.as_slice());
        assert_eq!(format!("{:?}", buf), format!("{:?}", buf_copy));
    }

    #[test]
    fn stack_buf() {
        use crate::{num::u7, stack_buffer, stream::Buffer};
        stack_buffer! {
            struct Buf([u8; 16 * 1024]);
        }
        let mut buf = Buf::new();
        buf.push(u7::slice_from_int(&[123, 143])).unwrap();
        buf.push(&[]).unwrap();
        buf.push(u7::slice_from_int(&[15])).unwrap();
        assert_eq!(buf.as_slice(), u7::slice_from_int(&[123, 15]));
        buf.clear();
        buf.push(u7::slice_from_int(&[14])).unwrap();
        assert_eq!(buf.as_slice(), &[u7::from(14)]);
        let buf_copy = buf.clone();
        assert_eq!(buf.push(u7::slice_from_int(&vec![0; 16 * 1024])), Err(()));
        assert_eq!(buf.as_slice(), buf_copy.as_slice());
        assert_eq!(format!("{:?}", buf), format!("{:?}", buf_copy));
    }

    #[cfg(feature = "alloc")]
    #[test]
    fn stable_arena() {
        let arena = crate::Arena::new();
        let mut string = String::new();
        string.push_str("hello");
        let hello = arena.add(string.as_bytes());
        string.push_str(" world");
        let helloworld = arena.add(string.as_bytes());
        string.truncate(4);
        string.push_str("fire");
        let hellfire = arena.add(string.as_bytes());
        let hellsung = arena.add(string.as_bytes());
        hellsung.copy_from_slice(b"hellsung");
        drop(string);
        println!("hello: \"{}\"", String::from_utf8_lossy(hello));
        println!("helloworld: \"{}\"", String::from_utf8_lossy(helloworld));
        println!("hellfire: \"{}\"", String::from_utf8_lossy(hellfire));
        println!("hellsung: \"{}\"", String::from_utf8_lossy(hellsung));
        drop(arena);
    }

    #[cfg(feature = "alloc")]
    #[test]
    fn arena_is_send() {
        fn assert_send<T: Send>() {}
        assert_send::<crate::Arena>();
    }
}

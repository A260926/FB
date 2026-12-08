#[cfg(not(feature = "std"))]
use alloc::string::{FromUtf8Error, String, ToString};

#[cfg(feature = "std")]
use std::string::FromUtf8Error;

use crate::event::Event;
use crate::parser::{is_lf, parse_line, RawEventLine};
use crate::utf8_stream::{Utf8Stream, Utf8StreamError};
use core::fmt;
use core::pin::Pin;
use core::time::Duration;
use futures_core::stream::Stream;
use futures_core::task::{Context, Poll};
use nom::error::Error as NomError;
use pin_project_lite::pin_project;

#[derive(Default, Debug)]
struct EventBuilder {
    event: Event,
    is_complete: bool,
}

impl EventBuilder {
    /// From the HTML spec
    ///
    /// -> If the field name is "event"
    ///    Set the event type buffer to field value.
    ///
    /// -> If the field name is "data"
    ///    Append the field value to the data buffer, then append a single U+000A LINE FEED (LF)
    ///    character to the data buffer.
    ///
    /// -> If the field name is "id"
    ///    If the field value does not contain U+0000 NULL, then set the last event ID buffer
    ///    to the field value. Otherwise, ignore the field.
    ///
    /// -> If the field name is "retry"
    ///    If the field value consists of only ASCII digits, then interpret the field value as
    ///    an integer in base ten, and set the event stream's reconnection time to that integer.
    ///    Otherwise, ignore the field.
    ///
    /// -> Otherwise
    ///    The field is ignored.
    fn add(&mut self, line: RawEventLine) {
        match line {
            RawEventLine::Field(field, val) => {
                let val = val.unwrap_or("");
                match field {
                    "event" => {
                        self.event.event = val.to_string();
                    }
                    "data" => {
                        self.event.data.push_str(val);
                        self.event.data.push('\u{000A}');
                    }
                    "id" => {
                        if !val.contains('\u{0000}') {
                            self.event.id = val.to_string()
                        }
                    }
                    "retry" => {
                        if let Ok(val) = val.parse::<u64>() {
                            self.event.retry = Some(Duration::from_millis(val))
                        }
                    }
                    _ => {}
                }
            }
            RawEventLine::Comment(_) => {}
            RawEventLine::Empty => self.is_complete = true,
        }
    }

    /// From the HTML spec
    ///
    /// 1. Set the last event ID string of the event source to the value of the last event ID
    /// buffer. The buffer does not get reset, so the last event ID string of the event source
    /// remains set to this value until the next time it is set by the server.
    /// 2. If the data buffer is an empty string, set the data buffer and the event type buffer
    /// to the empty string and return.
    /// 3. If the data buffer's last character is a U+000A LINE FEED (LF) character, then remove
    /// the last character from the data buffer.
    /// 4. Let event be the result of creating an event using MessageEvent, in the relevant Realm
    /// of the EventSource object.
    /// 5. Initialize event's type attribute to message, its data attribute to data, its origin
    /// attribute to the serialization of the origin of the event stream's final URL (i.e., the
    /// URL after redirects), and its lastEventId attribute to the last event ID string of the
    /// event source.
    /// 6. If the event type buffer has a value other than the empty string, change the type of
    /// the newly created event to equal the value of the event type buffer.
    /// 7. Set the data buffer and the event type buffer to the empty string.
    /// 8. Queue a task which, if the readyState attribute is set to a value other than CLOSED,
    /// dispatches the newly created event at the EventSource object.
    fn dispatch(&mut self) -> Option<Event> {
        let builder = core::mem::take(self);
        let mut event = builder.event;
        self.event.id = event.id.clone();

        if event.data.is_empty() {
            return None;
        }

        if is_lf(event.data.chars().next_back().unwrap()) {
            event.data.pop();
        }

        if event.event.is_empty() {
            event.event = "message".to_string();
        }

        Some(event)
    }
}

#[derive(Debug, Clone, Copy)]
pub enum EventStreamState {
    NotStarted,
    Started,
    Terminated,
}

impl EventStreamState {
    fn is_terminated(self) -> bool {
        matches!(self, Self::Terminated)
    }
    fn is_started(self) -> bool {
        matches!(self, Self::Started)
    }
}

pin_project! {
/// A Stream of events
pub struct EventStream<S> {
    #[pin]
    stream: Utf8Stream<S>,
    // Bytes that have been decoded but not yet consumed by the line parser.
    // Everything before `start` has already been consumed, so the live
    // window is `buffer[start..]`: at most one unterminated line plus the
    // part of the current chunk that has not been scanned yet. Consumed
    // bytes are dropped lazily (see `parse_buffered` and `poll_next`), so
    // the allocation stays bounded no matter how much data backs up behind
    // a slow consumer.
    buffer: String,
    // `buffer[..start]` has been fully parsed and can be discarded.
    start: usize,
    // `buffer[start..scanned]` is known to contain no end-of-line byte, so
    // the scan for the next line can resume at `scanned` instead of
    // re-scanning the whole buffer every time more data arrives.
    scanned: usize,
    builder: EventBuilder,
    state: EventStreamState,
    last_event_id: String,
}
}

impl<S> EventStream<S> {
    /// Initialize the EventStream with a Stream
    pub fn new(stream: S) -> Self {
        Self {
            stream: Utf8Stream::new(stream),
            buffer: String::new(),
            start: 0,
            scanned: 0,
            builder: EventBuilder::default(),
            state: EventStreamState::NotStarted,
            last_event_id: String::new(),
        }
    }

    /// Set the last event ID of the stream. Useful for initializing the stream with a previous
    /// last event ID
    pub fn set_last_event_id(&mut self, id: impl Into<String>) {
        self.last_event_id = id.into();
    }

    /// Get the last event ID of the stream
    pub fn last_event_id(&self) -> &str {
        &self.last_event_id
    }
}

/// Error thrown while parsing an event line
#[derive(Debug, PartialEq)]
pub enum EventStreamError<E> {
    /// Source stream is not valid UTF8
    Utf8(FromUtf8Error),
    /// Source stream is not a valid EventStream
    Parser(NomError<String>),
    /// Underlying source stream error
    Transport(E),
}

impl<E> From<Utf8StreamError<E>> for EventStreamError<E> {
    fn from(err: Utf8StreamError<E>) -> Self {
        match err {
            Utf8StreamError::Utf8(err) => Self::Utf8(err),
            Utf8StreamError::Transport(err) => Self::Transport(err),
        }
    }
}

impl<E> From<NomError<&str>> for EventStreamError<E> {
    fn from(err: NomError<&str>) -> Self {
        EventStreamError::Parser(NomError::new(err.input.to_string(), err.code))
    }
}

impl<E> fmt::Display for EventStreamError<E>
where
    E: fmt::Display,
{
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Utf8(err) => f.write_fmt(format_args!("UTF8 error: {}", err)),
            Self::Parser(err) => f.write_fmt(format_args!("Parse error: {}", err)),
            Self::Transport(err) => f.write_fmt(format_args!("Transport error: {}", err)),
        }
    }
}

#[cfg(feature = "std")]
impl<E> std::error::Error for EventStreamError<E> where E: fmt::Display + fmt::Debug + Send + Sync {}

/// Feed every complete line held in `buffer[start..]` to the event builder,
/// returning the next event as soon as one is dispatched.
///
/// Only the bytes at and after `*scanned` are searched for an end-of-line,
/// so feeding one more byte of a long line costs O(1) instead of re-scanning
/// the whole line. Consumed bytes are not copied out per line; `*start` just
/// moves forward and the spent prefix is dropped once it is fully used.
fn parse_buffered(
    buffer: &mut String,
    start: &mut usize,
    scanned: &mut usize,
    builder: &mut EventBuilder,
) -> Option<Event> {
    let mut event = None;
    {
        let bytes = buffer.as_bytes();
        let len = bytes.len();
        loop {
            // Find the next CR or LF. Bytes before `*scanned` are known not
            // to contain one.
            let mut i = *scanned;
            while i < len && bytes[i] != b'\r' && bytes[i] != b'\n' {
                i += 1;
            }
            if i == len {
                *scanned = len;
                break;
            }
            let eol_end = if bytes[i] == b'\r' {
                if i + 1 == len {
                    // A CR at the end of the buffer may still turn out to be
                    // the first half of a CRLF, so wait for one more byte.
                    *scanned = i;
                    break;
                }
                if bytes[i + 1] == b'\n' {
                    i + 2
                } else {
                    i + 1
                }
            } else {
                i + 1
            };
            builder.add(parse_line(&buffer[*start..i]));
            *start = eol_end;
            *scanned = eol_end;
            if builder.is_complete {
                if let Some(next) = builder.dispatch() {
                    event = Some(next);
                    break;
                }
            }
        }
    }
    if *start == buffer.len() {
        // Everything was consumed; reset the window without moving memory.
        buffer.clear();
        *start = 0;
        *scanned = 0;
    }
    event
}

impl<S, B, E> Stream for EventStream<S>
where
    S: Stream<Item = Result<B, E>>,
    B: AsRef<[u8]>,
{
    type Item = Result<Event, EventStreamError<E>>;

    fn poll_next(self: Pin<&mut Self>, cx: &mut Context) -> Poll<Option<Self::Item>> {
        let mut this = self.project();

        // Finish parsing whatever is still buffered from previous chunks
        // before asking the source for more data.
        if let Some(event) = parse_buffered(this.buffer, this.start, this.scanned, this.builder) {
            *this.last_event_id = event.id.clone();
            return Poll::Ready(Some(Ok(event)));
        }

        loop {
            if this.state.is_terminated() {
                return Poll::Ready(None);
            }
            match this.stream.as_mut().poll_next(cx) {
                Poll::Ready(Some(Ok(string))) => {
                    if string.is_empty() {
                        continue;
                    }

                    let slice = if this.state.is_started() {
                        string.as_str()
                    } else {
                        *this.state = EventStreamState::Started;
                        // A single U+FEFF BYTE ORDER MARK at the very start
                        // of the stream is ignored, per the SSE spec.
                        string
                            .strip_prefix('\u{feff}')
                            .unwrap_or(string.as_str())
                    };

                    // Drop the spent prefix before appending so the buffer
                    // never holds more than one unterminated line plus one
                    // incoming chunk.
                    if *this.start > 0 {
                        let start = *this.start;
                        drop(this.buffer.drain(..start));
                        *this.scanned -= start;
                        *this.start = 0;
                    }
                    this.buffer.push_str(slice);

                    if let Some(event) =
                        parse_buffered(this.buffer, this.start, this.scanned, this.builder)
                    {
                        *this.last_event_id = event.id.clone();
                        return Poll::Ready(Some(Ok(event)));
                    }
                }
                Poll::Ready(Some(Err(err))) => return Poll::Ready(Some(Err(err.into()))),
                Poll::Ready(None) => {
                    *this.state = EventStreamState::Terminated;
                    // An unterminated line left in the buffer is dropped,
                    // matching the behaviour of the streaming parser.
                    return Poll::Ready(None);
                }
                Poll::Pending => return Poll::Pending,
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use futures::prelude::*;

    #[tokio::test]
    async fn valid_data_fields() {
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: Hello, world!\n\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![Event {
                event: "message".to_string(),
                data: "Hello, world!".to_string(),
                ..Default::default()
            }]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![
                Ok::<_, ()>("data: Hello,"),
                Ok::<_, ()>(" world!\n\n")
            ]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![Event {
                event: "message".to_string(),
                data: "Hello, world!".to_string(),
                ..Default::default()
            }]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![
                Ok::<_, ()>("data: Hello,"),
                Ok::<_, ()>(""),
                Ok::<_, ()>(" world!\n\n")
            ]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![Event {
                event: "message".to_string(),
                data: "Hello, world!".to_string(),
                ..Default::default()
            }]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: Hello, world!\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: Hello,\ndata: world!\n\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![Event {
                event: "message".to_string(),
                data: "Hello,\nworld!".to_string(),
                ..Default::default()
            }]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: Hello,\n\ndata: world!\n\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "message".to_string(),
                    data: "Hello,".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "world!".to_string(),
                    ..Default::default()
                }
            ]
        );
    }

    #[tokio::test]
    async fn spec_examples() {
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: This is the first message.

data: This is the second message, it
data: has two lines.

data: This is the third message.

"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "message".to_string(),
                    data: "This is the first message.".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "This is the second message, it\nhas two lines.".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "This is the third message.".to_string(),
                    ..Default::default()
                }
            ]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "event: add
data: 73857293

event: remove
data: 2153

event: add
data: 113411

"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "add".to_string(),
                    data: "73857293".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "remove".to_string(),
                    data: "2153".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "add".to_string(),
                    data: "113411".to_string(),
                    ..Default::default()
                }
            ]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: YHOO
data: +2
data: 10

"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![Event {
                event: "message".to_string(),
                data: "YHOO\n+2\n10".to_string(),
                ..Default::default()
            },]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                ": test stream

data: first event
id: 1

data:second event
id

data:  third event

"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "message".to_string(),
                    id: "1".to_string(),
                    data: "first event".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "second event".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: " third event".to_string(),
                    ..Default::default()
                }
            ]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data

data
data

data:
"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "message".to_string(),
                    data: "".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "\n".to_string(),
                    ..Default::default()
                },
            ]
        );
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data:test

data: test

"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![
                Event {
                    event: "message".to_string(),
                    data: "test".to_string(),
                    ..Default::default()
                },
                Event {
                    event: "message".to_string(),
                    data: "test".to_string(),
                    ..Default::default()
                },
            ]
        );
    }

    #[tokio::test]
    async fn bom_is_ignored() {
        let event = Event {
            event: "message".to_string(),
            data: "hello".to_string(),
            ..Default::default()
        };
        // BOM at the start of the first chunk
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "\u{feff}data: hello\n\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![event.clone()]
        );
        // BOM arriving as its own chunk
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![
                Ok::<_, ()>("\u{feff}"),
                Ok::<_, ()>("data: hello\n\n")
            ]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![event.clone()]
        );
        // BOM bytes split across chunks
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![
                Ok::<_, ()>(vec![0xEFu8]),
                Ok::<_, ()>(vec![0xBBu8, 0xBFu8]),
                Ok::<_, ()>(b"data: hello\n\n".to_vec()),
            ]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![event.clone()]
        );
        // a stream containing only a BOM
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>("\u{feff}")]))
                .try_collect::<Vec<_>>()
                .await
                .unwrap(),
            vec![]
        );
        // a BOM that is not at the very start of the stream is data, and is
        // not stripped
        assert_eq!(
            EventStream::new(futures::stream::iter(vec![Ok::<_, ()>(
                "data: hello\n\n\u{feff}data: ignored\n\n"
            )]))
            .try_collect::<Vec<_>>()
            .await
            .unwrap(),
            vec![event.clone()]
        );
    }

    #[tokio::test]
    async fn invalid_utf8() {
        // An invalid byte discards the rest of the stream and yields a single
        // UTF8 error once the source stream ends. Events that were already
        // complete are delivered before the error is known.
        let results = EventStream::new(futures::stream::iter(vec![
            Ok::<_, ()>(b"data: x\n\n".to_vec()),
            Ok::<_, ()>(vec![0xFFu8]),
            Ok::<_, ()>(b"data: y\n\n".to_vec()),
        ]))
        .collect::<Vec<_>>()
        .await;
        assert_eq!(results.len(), 2);
        assert_eq!(
            results[0],
            Ok(Event {
                event: "message".to_string(),
                data: "x".to_string(),
                ..Default::default()
            })
        );
        assert!(matches!(results[1], Err(EventStreamError::Utf8(_))));
    }

    #[tokio::test]
    async fn events_are_delivered_as_soon_as_complete() {
        use futures::task::noop_waker;

        // A source that yields one packet and then stays pending forever.
        struct OnePacket(Option<&'static str>);
        impl Stream for OnePacket {
            type Item = Result<&'static str, ()>;
            fn poll_next(
                mut self: Pin<&mut Self>,
                _cx: &mut Context,
            ) -> Poll<Option<Self::Item>> {
                match self.0.take() {
                    Some(packet) => Poll::Ready(Some(Ok(packet))),
                    None => Poll::Pending,
                }
            }
        }

        let waker = noop_waker();
        let mut cx = Context::from_waker(&waker);
        let mut stream = EventStream::new(OnePacket(Some("data: hello\n\n")));
        match Pin::new(&mut stream).poll_next(&mut cx) {
            Poll::Ready(Some(Ok(event))) => assert_eq!(event.data, "hello"),
            other => panic!(
                "expected the event without waiting for more input, got {:?}",
                other
            ),
        }
    }

    async fn collect_events(chunks: Vec<Vec<u8>>) -> Vec<Result<Event, EventStreamError<()>>> {
        EventStream::new(futures::stream::iter(chunks.into_iter().map(Ok::<_, ()>)))
            .collect::<Vec<_>>()
            .await
    }

    #[tokio::test]
    async fn chunking_invariance() {
        let inputs: Vec<Vec<u8>> = vec![
            b"data: hello\n\n".to_vec(),
            b"data: hello".to_vec(),
            b"data: hello\r".to_vec(),
            b"data: a\r\n\r\ndata: b\r\rdata: c\n\n".to_vec(),
            b": comment\n\n:another\r\ndata: x\n\n".to_vec(),
            b"event: add\ndata: 1\nid: 7\nretry: 500\n\n".to_vec(),
            b"data\n\ndata\ndata\n\ndata:\n".to_vec(),
            b"data:  x\n\ndata:x\n\ndata: a:b\n\n".to_vec(),
            "data: 多字节 🙂 回答\n\n".as_bytes().to_vec(),
            "dätä: x\n\ndata: y\n\n".as_bytes().to_vec(),
            b"\xef\xbb\xbfdata: bom\n\n".to_vec(),
            b"\xef\xbb\xbf".to_vec(),
            b"\xef\xbb\xbf\xef\xbb\xbfdata: bom\n\n".to_vec(),
            b"data: x\n\n\xef\xbb\xbfdata: y\n\n".to_vec(),
            b"data: x\n\n\xffdata: y\n\n".to_vec(),
            b"\xffdata: x\n\n".to_vec(),
            b"data: x\n\n\xf0\x9f".to_vec(),
            b"data: \x80x\n\n".to_vec(),
            b"\n\n\n".to_vec(),
            b"".to_vec(),
        ];
        for input in inputs {
            let whole = collect_events(vec![input.clone()]).await;
            // every two-way split
            for k in 0..=input.len() {
                let split =
                    collect_events(vec![input[..k].to_vec(), input[k..].to_vec()]).await;
                assert_eq!(whole, split, "two-way split at {} of {:?}", k, input);
            }
            // one byte at a time
            let bytewise = collect_events(input.iter().map(|b| vec![*b]).collect()).await;
            assert_eq!(whole, bytewise, "bytewise of {:?}", input);
            // deterministic pseudo-random pieces
            let mut state = 0x9e3779b97f4a7c15u64;
            for _ in 0..4 {
                let mut chunks = Vec::new();
                let mut i = 0;
                while i < input.len() {
                    state ^= state << 13;
                    state ^= state >> 7;
                    state ^= state << 17;
                    let n = (1 + (state % 7) as usize).min(input.len() - i);
                    chunks.push(input[i..i + n].to_vec());
                    i += n;
                }
                let split = collect_events(chunks).await;
                assert_eq!(whole, split, "random split of {:?}", input);
            }
        }
    }
}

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
    #[allow(dead_code)]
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
    /// The bytes of the line currently being received; complete lines are consumed out of
    /// it as they are found.
    buffer: String,
    /// Index into `buffer` of the first byte that has not been consumed yet.
    start: usize,
    /// Index into `buffer` up to which line terminators have already been searched for.
    /// Not searching the same bytes twice is what keeps a long line arriving one byte at
    /// a time linear rather than quadratic.
    scan: usize,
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
            scan: 0,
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

/// Find the end of the next complete line, starting the search at `scan`.
///
/// Returns the index one past the line terminator. A CR that is the last byte seen so far is
/// not a terminator yet: it may be the first half of a CRLF, so resolution waits for one more
/// byte. That single-byte wait is the only case where a line that has arrived is held back,
/// and it matches a whole-buffer parse, which also cannot resolve a trailing CR.
fn next_line_end(bytes: &[u8], start: usize, scan: &mut usize) -> Option<usize> {
    let mut i = (*scan).max(start);
    while i < bytes.len() {
        match bytes[i] {
            b'\n' => return Some(i + 1),
            b'\r' => {
                if i + 1 == bytes.len() {
                    *scan = i;
                    return None;
                }
                return Some(if bytes[i + 1] == b'\n' { i + 2 } else { i + 1 });
            }
            _ => i += 1,
        }
    }
    *scan = bytes.len();
    None
}

/// Consume every complete line currently in the buffer, feeding the builder.
///
/// Returns an event as soon as one is dispatched, or a parse error. Consumed bytes are
/// dropped, so the buffer only ever holds the current unterminated line.
fn parse_event<E>(
    buffer: &mut String,
    start: &mut usize,
    scan: &mut usize,
    builder: &mut EventBuilder,
) -> Result<Option<Event>, EventStreamError<E>> {
    loop {
        let bytes = buffer.as_bytes();
        let end = match next_line_end(bytes, *start, scan) {
            Some(end) => end,
            None => return Ok(None),
        };
        let line_end = if bytes[end - 1] == b'\n' {
            if end - 1 > *start && bytes[end - 2] == b'\r' {
                end - 2
            } else {
                end - 1
            }
        } else {
            end - 1
        };
        builder.add(parse_line(&buffer[*start..line_end]));
        *start = end;
        if *start == buffer.len() {
            buffer.clear();
            *start = 0;
            *scan = 0;
        }
        if builder.is_complete {
            if let Some(event) = builder.dispatch() {
                return Ok(Some(event));
            }
        }
    }
}

fn dispatch<E>(
    buffer: &mut String,
    start: &mut usize,
    scan: &mut usize,
    builder: &mut EventBuilder,
) -> Option<Result<Event, EventStreamError<E>>> {
    match parse_event(buffer, start, scan, builder) {
        Ok(Some(event)) => Some(Ok(event)),
        Err(err) => Some(Err(err)),
        Ok(None) => None,
    }
}

/// Strip a leading byte order mark.
///
/// `Utf8Stream` only ever emits whole characters: the three bytes of a U+FEFF that is
/// split across input chunks are held back and delivered together with the rest of the
/// character. So the BOM is at most a single leading char here, never a partial encoding.
fn strip_bom_prefix(incoming: &str) -> &str {
    incoming.strip_prefix('\u{feff}').unwrap_or(incoming)
}

impl<S, B, E> Stream for EventStream<S>
where
    S: Stream<Item = Result<B, E>>,
    B: AsRef<[u8]>,
{
    type Item = Result<Event, EventStreamError<E>>;

    fn poll_next(self: Pin<&mut Self>, cx: &mut Context) -> Poll<Option<Self::Item>> {
        let mut this = self.project();

        if let Some(result) = dispatch(&mut *this.buffer, this.start, this.scan, this.builder) {
            if let Ok(event) = &result {
                *this.last_event_id = event.id.clone();
            }
            return Poll::Ready(Some(result));
        }

        loop {
            match this.stream.as_mut().poll_next(cx) {
                Poll::Ready(Some(Ok(string))) => {
                    if string.is_empty() {
                        // `Utf8Stream` can yield nothing while it holds an incomplete
                        // character (e.g. a BOM split across input chunks); the stream has
                        // not started yet in the sense that matters here.
                        continue;
                    }
                    let slice = if this.state.is_started() {
                        &string[..]
                    } else {
                        *this.state = EventStreamState::Started;
                        // Per the SSE spec, a byte order mark at the very start of the
                        // stream is skipped. `Utf8Stream` yields whole characters, so the
                        // BOM is never split across two of its outputs.
                        strip_bom_prefix(&string)
                    };
                    this.buffer.push_str(slice);
                    if let Some(result) =
                        dispatch(&mut *this.buffer, this.start, this.scan, this.builder)
                    {
                        if let Ok(event) = &result {
                            *this.last_event_id = event.id.clone();
                        }
                        return Poll::Ready(Some(result));
                    }
                }
                Poll::Ready(Some(Err(err))) => return Poll::Ready(Some(Err(err.into()))),
                Poll::Ready(None) => {
                    *this.state = EventStreamState::Terminated;
                    // An unterminated trailing line is not an event: it is left undelivered,
                    // exactly as a whole-buffer parse would (only a terminated line can
                    // dispatch).
                    this.buffer.clear();
                    *this.start = 0;
                    *this.scan = 0;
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

    async fn collect_bytes(chunks: Vec<Vec<u8>>, network: bool) -> Vec<Event> {
        EventStream::new(TestSource {
            chunks: chunks.into_iter(),
            network,
            parked: false,
        })
        .try_collect::<Vec<_>>()
        .await
        .unwrap()
    }

    /// A byte source that optionally returns `Pending` before every chunk, as a socket
    /// does between packets.
    struct TestSource {
        chunks: std::vec::IntoIter<Vec<u8>>,
        network: bool,
        parked: bool,
    }

    impl Stream for TestSource {
        type Item = Result<Vec<u8>, ()>;

        fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
            if self.network && !self.parked {
                self.parked = true;
                cx.waker().wake_by_ref();
                return Poll::Pending;
            }
            self.parked = false;
            Poll::Ready(self.chunks.next().map(Ok))
        }
    }

    #[tokio::test]
    async fn leading_bom_is_skipped() {
        let data = b"\xef\xbb\xbfdata: hi\n\n".to_vec();
        assert_eq!(
            collect_bytes(vec![data.clone()], false).await,
            vec![Event {
                event: "message".to_string(),
                data: "hi".to_string(),
                ..Default::default()
            }]
        );
        // The BOM is three bytes and can be split across chunks at any position.
        for n in 1..=data.len() {
            assert_eq!(
                collect_bytes(data.chunks(n).map(|c| c.to_vec()).collect(), false).await,
                collect_bytes(vec![data.clone()], false).await,
                "chunk size {}",
                n
            );
        }
    }

    #[tokio::test]
    async fn arbitrary_splits_match_whole_input() {
        // CRLF split across chunks, a multi-byte character split across chunks, and a
        // BOM at the start.
        let data = "\u{feff}event: x\r\nid: 1\r\ndata: 流式🙂\r\n\r\n: ping\r\ndata: two\n\ndata: \n\n"
            .as_bytes()
            .to_vec();
        let whole = collect_bytes(vec![data.clone()], false).await;
        for n in 1..=data.len() {
            assert_eq!(
                collect_bytes(data.chunks(n).map(|c| c.to_vec()).collect(), false).await,
                whole,
                "chunk size {}",
                n
            );
        }
        // Same sequence when a `Pending` separates every packet.
        assert_eq!(
            collect_bytes(data.chunks(3).map(|c| c.to_vec()).collect(), true).await,
            whole
        );
    }

    #[tokio::test]
    async fn invalid_utf8_matches_whole_input() {
        let data = [b"data: ok\n\ndata: ".as_ref(), &[0xff], b"rest\n\n"].concat();
        let whole = EventStream::new(TestSource {
            chunks: vec![data.clone()].into_iter(),
            network: false,
            parked: false,
        })
        .collect::<Vec<_>>()
        .await;
        for n in 1..=data.len() {
            let split = EventStream::new(TestSource {
                chunks: data.chunks(n).map(|c| c.to_vec()).collect::<Vec<_>>().into_iter(),
                network: false,
                parked: false,
            })
            .collect::<Vec<_>>()
            .await;
            assert_eq!(split.len(), whole.len(), "chunk size {}", n);
            for (a, b) in split.iter().zip(&whole) {
                match (a, b) {
                    (Ok(a), Ok(b)) => assert_eq!(a, b),
                    (Err(a), Err(b)) => assert_eq!(format!("{:?}", a), format!("{:?}", b)),
                    _ => panic!("different item kind at chunk size {}", n),
                }
            }
        }
    }
}

use bytes::Bytes;
use futures_util::{stream, Stream};
use multer::{Constraints, Multipart, SizeLimit};
use std::pin::Pin;
use std::task::{Context, Poll};

fn str_stream(string: &'static str) -> impl Stream<Item = multer::Result<Bytes>> {
    stream::iter(
        string
            .chars()
            .map(|ch| ch.to_string())
            .map(|part| Ok(Bytes::copy_from_slice(part.as_bytes()))),
    )
}

#[tokio::test]
async fn test_multipart_basic() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);
    let mut m = Multipart::new(stream, "X-BOUNDARY");

    while let Some((idx, field)) = m.next_field_with_idx().await.unwrap() {
        if idx == 0 {
            assert_eq!(field.name(), Some("my_text_field"));
            assert_eq!(field.file_name(), None);
            assert_eq!(field.content_type(), None);
            assert_eq!(field.index(), 0);

            assert_eq!(field.text().await, Ok("abcd".to_owned()));
        } else if idx == 1 {
            assert_eq!(field.name(), Some("my_file_field"));
            assert_eq!(field.file_name(), Some("a-text-file.txt"));
            assert_eq!(field.content_type(), Some(&mime::TEXT_PLAIN));
            assert_eq!(field.index(), 1);

            assert_eq!(field.text().await, Ok("Hello world\nHello\r\nWorld\rAgain".to_owned()));
        }
    }
}

#[tokio::test]
async fn test_multipart_empty() {
    let data = "--X-BOUNDARY--\r\n";
    let stream = str_stream(data);
    let mut m = Multipart::new(stream, "X-BOUNDARY");

    assert!(m.next_field().await.unwrap().is_none());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multipart_clean_field() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let mut m = Multipart::new(stream, "X-BOUNDARY");

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multipart_transport_padding() {
    let data = "--X-BOUNDARY \t \r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY     \r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\t\t\t\t\t\r\n";
    let stream = str_stream(data);

    let mut m = Multipart::new(stream, "X-BOUNDARY");

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());

    let bad_data = "--X-BOUNDARY \t \r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARYzz     \r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\t\t\t\t\t\r\n";
    let bad_stream = str_stream(bad_data);
    let mut m = Multipart::new(bad_stream, "X-BOUNDARY");
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.is_err());
}

#[tokio::test]
async fn test_multipart_header() {
    let should_pass = [
        "ignored header\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY--\r\n",
        "\r\nignored header\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY--\r\n",
        "\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY--\r\n",
        "\r\n\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY--\r\n",
    ];

    for data in should_pass.iter() {
        let stream = str_stream(data);
        let mut m = Multipart::new(stream, "X-BOUNDARY");

        assert_eq!(
            m.next_field().await.unwrap().unwrap().text().await.unwrap(),
            "abcd".to_owned()
        );
    }
}

#[tokio::test]
async fn test_multipart_constraint_allowed_fields_normal() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new().allowed_fields(vec!["my_text_field", "my_file_field"]);
    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "abcd".to_owned()
    );
    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "Hello world\nHello\r\nWorld\rAgain".to_owned()
    );
}

#[tokio::test]
#[should_panic]
async fn test_multipart_constraint_allowed_fields_unknown_field() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new().allowed_fields(vec!["my_text_field"]);
    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multipart_constraint_size_limit_whole_stream() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(SizeLimit::new().whole_stream(248));

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "abcd".to_owned()
    );
    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "Hello world\nHello\r\nWorld\rAgain".to_owned()
    );
}

#[tokio::test]
#[should_panic]
async fn test_multipart_constraint_size_limit_whole_stream_size_exceeded() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(SizeLimit::new().whole_stream(100));

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multipart_constraint_size_limit_per_field() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(SizeLimit::new().whole_stream(248).per_field(100));

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "abcd".to_owned()
    );
    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "Hello world\nHello\r\nWorld\rAgain".to_owned()
    );
}

#[tokio::test]
#[should_panic]
async fn test_multipart_constraint_size_limit_per_field_size_exceeded() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(SizeLimit::new().whole_stream(248).per_field(10));

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multipart_constraint_size_limit_for_field() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(
            SizeLimit::new()
                .whole_stream(248)
                .per_field(100)
                .for_field("my_text_field", 4)
                .for_field("my_file_field", 30),
        );

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "abcd".to_owned()
    );
    assert_eq!(
        m.next_field().await.unwrap().unwrap().text().await.unwrap(),
        "Hello world\nHello\r\nWorld\rAgain".to_owned()
    );
}

#[tokio::test]
#[should_panic]
async fn test_multipart_constraint_size_limit_for_field_size_exceeded() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);

    let constraints = Constraints::new()
        .allowed_fields(vec!["my_text_field", "my_file_field"])
        .size_limit(
            SizeLimit::new()
                .whole_stream(248)
                .per_field(100)
                .for_field("my_text_field", 4)
                .for_field("my_file_field", 10),
        );

    let mut m = Multipart::with_constraints(stream, "X-BOUNDARY", constraints);

    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_some());
    assert!(m.next_field().await.unwrap().is_none());
}

#[tokio::test]
async fn test_multiaccess_caught() {
    let data = "--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_text_field\"\r\n\r\nabcd\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"my_file_field\"; filename=\"a-text-file.txt\"\r\nContent-Type: text/plain\r\n\r\nHello world\nHello\r\nWorld\rAgain\r\n--X-BOUNDARY--\r\n";
    let stream = str_stream(data);
    let mut m = Multipart::new(stream, "X-BOUNDARY");

    let field1 = m.next_field().await;
    let field2 = m.next_field().await;

    assert!(matches!(field2.unwrap_err(), multer::Error::LockFailure));
    assert!(field1.is_ok());
}

// --- Regression coverage for arbitrary stream segmentation ---------------

#[derive(Clone, Copy, PartialEq, Eq)]
enum ReadyMode {
    /// Every poll is immediately `Ready` (local-file-style stream).
    AlwaysReady,
    /// The stream reports `Pending` (and wakes the task) before each item,
    /// socket-style.
    PendingBeforeEach,
}

/// A stream that yields fixed chunks, optionally reporting `Pending` between
/// them, and optionally delaying the end-of-stream signal by one poll.
struct Segmented {
    chunks: Vec<Bytes>,
    idx: usize,
    mode: ReadyMode,
    ready: bool,
    late_eof: bool,
    late_eof_sent: bool,
    finished: bool,
}

impl Segmented {
    fn new(chunks: Vec<Bytes>, mode: ReadyMode, late_eof: bool) -> Self {
        Segmented {
            chunks,
            idx: 0,
            mode,
            ready: mode == ReadyMode::AlwaysReady,
            late_eof,
            late_eof_sent: false,
            finished: false,
        }
    }
}

impl Stream for Segmented {
    type Item = Result<Bytes, std::io::Error>;

    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        if self.finished {
            return Poll::Ready(None);
        }

        if self.mode == ReadyMode::PendingBeforeEach && !self.ready {
            self.ready = true;
            cx.waker().wake_by_ref();
            return Poll::Pending;
        }

        if self.idx < self.chunks.len() {
            let chunk = self.chunks[self.idx].clone();
            self.idx += 1;
            self.ready = false;
            return Poll::Ready(Some(Ok(chunk)));
        }

        if self.late_eof && !self.late_eof_sent {
            self.late_eof_sent = true;
            cx.waker().wake_by_ref();
            return Poll::Pending;
        }

        self.finished = true;
        Poll::Ready(None)
    }
}

#[derive(Debug, PartialEq, Eq, Clone)]
struct Recorded {
    name: Option<String>,
    file_name: Option<String>,
    data: Vec<u8>,
}

async fn collect_all(mut m: Multipart<'_>) -> multer::Result<Vec<Recorded>> {
    let mut out = Vec::new();
    while let Some(mut field) = m.next_field().await? {
        let mut data = Vec::new();
        while let Some(chunk) = field.chunk().await? {
            data.extend_from_slice(&chunk);
        }
        out.push(Recorded {
            name: field.name().map(str::to_owned),
            file_name: field.file_name().map(str::to_owned),
            data,
        });
    }
    Ok(out)
}

/// Build a multipart body that stresses boundary detection: text and binary
/// fields, data that both does and does not end in CRLF, and bytes that look
/// like partial boundary delimiters.
fn tricky_form() -> (String, Vec<u8>, Vec<Recorded>) {
    let boundary = "B".to_owned();
    let parts = vec![
        Recorded {
            name: Some("t1".to_owned()),
            file_name: None,
            data: b"line1\r\nline2\r\n".to_vec(),
        },
        Recorded {
            name: Some("f1".to_owned()),
            file_name: Some("a.bin".to_owned()),
            // Partial delimiter fragments and near-misses, but never the full
            // `\r\n--B` sequence (which would be unrepresentable in multipart).
            data: b"\r--X\r\n-\r\n--\r\n--X\r\n\x00\x01\x02".to_vec(),
        },
        Recorded {
            name: Some("t2".to_owned()),
            file_name: None,
            data: b"plain".to_vec(),
        },
    ];

    let mut body = Vec::new();
    for part in &parts {
        body.extend_from_slice(format!("--{}\r\n", boundary).as_bytes());
        match &part.file_name {
            Some(file_name) => body.extend_from_slice(
                format!(
                    "Content-Disposition: form-data; name=\"{}\"; filename=\"{}\"\r\nContent-Type: application/octet-stream\r\n\r\n",
                    part.name.as_ref().unwrap(),
                    file_name
                )
                .as_bytes(),
            ),
            None => body.extend_from_slice(
                format!(
                    "Content-Disposition: form-data; name=\"{}\"\r\n\r\n",
                    part.name.as_ref().unwrap()
                )
                .as_bytes(),
            ),
        }
        body.extend_from_slice(&part.data);
        body.extend_from_slice(b"\r\n");
    }
    body.extend_from_slice(format!("--{}--\r\n", boundary).as_bytes());

    (boundary, body, parts)
}

fn split_at(body: &[u8], cut: usize) -> Vec<Bytes> {
    vec![Bytes::copy_from_slice(&body[..cut]), Bytes::copy_from_slice(&body[cut..])]
}

#[tokio::test]
async fn test_whole_parse_matches_constructed_form() {
    let (boundary, body, expected) = tricky_form();
    let stream = stream::once(async move { Ok::<_, std::io::Error>(Bytes::from(body)) });
    let m = Multipart::new(stream, boundary);
    assert_eq!(collect_all(m).await.unwrap(), expected);
}

#[tokio::test]
async fn test_every_single_cut_matches_whole_parse() {
    let (boundary, body, expected) = tricky_form();
    let whole_stream = stream::iter(vec![Ok(Bytes::from(body.clone()))]);
    let whole = collect_all(Multipart::new(whole_stream, boundary.clone())).await.unwrap();
    assert_eq!(whole, expected);

    for cut in 1..body.len() {
        for mode in [ReadyMode::AlwaysReady, ReadyMode::PendingBeforeEach] {
            for late_eof in [false, true] {
                let chunks = split_at(&body, cut);
                let m = Multipart::new(Segmented::new(chunks, mode, late_eof), boundary.clone());
                let got = collect_all(m)
                    .await
                    .unwrap_or_else(|e| panic!("cut {} mode {:?} late_eof {}: {}", cut, mode, late_eof, e));
                assert_eq!(got, expected, "cut {} mode {:?} late_eof {}", cut, mode, late_eof);
            }
        }
    }
}

#[tokio::test]
async fn test_byte_at_a_time_matches_whole_parse() {
    let (boundary, body, expected) = tricky_form();
    let chunks = body.iter().map(|b| Bytes::copy_from_slice(std::slice::from_ref(b))).collect();
    for mode in [ReadyMode::AlwaysReady, ReadyMode::PendingBeforeEach] {
        let m = Multipart::new(Segmented::new(chunks.clone(), mode, true), boundary.clone());
        assert_eq!(collect_all(m).await.unwrap(), expected);
    }
}

#[tokio::test]
async fn test_random_small_chunks_match_whole_parse() {
    let (boundary, body, expected) = tricky_form();

    // Deterministic pseudo-random segmentation so the test is reproducible.
    let mut state = 0x1234_5678u32;
    let mut next = || {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        state
    };

    for _ in 0..50 {
        let mut chunks = Vec::new();
        let mut pos = 0;
        while pos < body.len() {
            let n = (1 + (next() % 9) as usize).min(body.len() - pos);
            chunks.push(Bytes::copy_from_slice(&body[pos..pos + n]));
            pos += n;
        }
        let m = Multipart::new(Segmented::new(chunks, ReadyMode::PendingBeforeEach, false), boundary.clone());
        assert_eq!(collect_all(m).await.unwrap(), expected);
    }
}

#[tokio::test]
async fn test_truncated_body_always_errors() {
    let (boundary, body, _) = tricky_form();
    let marker = format!("--{}--", boundary).into_bytes();
    let complete_from = body.windows(marker.len()).position(|w| w == marker).unwrap() + marker.len();

    for cut in 0..complete_from {
        let partial = body[..cut].to_vec();
        for mode in [ReadyMode::AlwaysReady, ReadyMode::PendingBeforeEach] {
            let chunks = vec![Bytes::from(partial.clone())];
            let m = Multipart::new(Segmented::new(chunks, mode, true), boundary.clone());
            assert!(collect_all(m).await.is_err(), "truncation at {} parsed ok ({:?})", cut, mode);
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum DropStyle {
    ZeroReads,
    OneChunk,
}

async fn collect_with_drops(mut m: Multipart<'_>, style: DropStyle) -> multer::Result<Vec<Recorded>> {
    let mut out = Vec::new();
    while let Some(mut field) = m.next_field().await? {
        let mut data = Vec::new();
        if style == DropStyle::OneChunk {
            if let Some(chunk) = field.chunk().await? {
                data.extend_from_slice(&chunk);
            }
        }
        // Drop the field here, possibly without consuming it at all.
        out.push(Recorded {
            name: field.name().map(str::to_owned),
            file_name: field.file_name().map(str::to_owned),
            data,
        });
    }
    Ok(out)
}

#[tokio::test]
async fn test_dropped_field_does_not_break_later_fields() {
    let (boundary, body, expected) = tricky_form();
    for style in [DropStyle::ZeroReads, DropStyle::OneChunk] {
        for mode in [ReadyMode::AlwaysReady, ReadyMode::PendingBeforeEach] {
            for late_eof in [false, true] {
                let chunks = body
                    .chunks(7)
                    .map(Bytes::copy_from_slice)
                    .collect::<Vec<_>>();
                let m = Multipart::new(Segmented::new(chunks, mode, late_eof), boundary.clone());
                let got = collect_with_drops(m, style)
                    .await
                    .unwrap_or_else(|e| panic!("style {:?} mode {:?}: {}", style, mode, e));
                assert_eq!(got.len(), expected.len());
                for (got, expected) in got.iter().zip(expected.iter()) {
                    assert_eq!(got.name, expected.name);
                    assert_eq!(got.file_name, expected.file_name);
                }
            }
        }
    }
}

#[tokio::test]
async fn test_field_size_limit_enforced_under_segmentation() {
    let (boundary, body, _) = tricky_form();

    for mode in [ReadyMode::AlwaysReady, ReadyMode::PendingBeforeEach] {
        let constraints = Constraints::new().size_limit(SizeLimit::new().per_field(3));
        let chunks = body.chunks(5).map(Bytes::copy_from_slice).collect::<Vec<_>>();
        let m = Multipart::with_constraints(Segmented::new(chunks, mode, true), boundary.clone(), constraints);
        match collect_all(m).await {
            Err(multer::Error::FieldSizeExceeded { .. }) => {}
            other => panic!("expected FieldSizeExceeded, got {:?}", other.map(|v| v.len())),
        }
    }
}

#[tokio::test]
async fn test_whole_stream_limit_enforced_under_segmentation() {
    let (boundary, body, _) = tricky_form();
    let constraints = Constraints::new().size_limit(SizeLimit::new().whole_stream(10));
    let chunks = body.chunks(3).map(Bytes::copy_from_slice).collect::<Vec<_>>();
    let m = Multipart::with_constraints(
        Segmented::new(chunks, ReadyMode::PendingBeforeEach, false),
        boundary,
        constraints,
    );
    assert!(matches!(collect_all(m).await, Err(multer::Error::StreamSizeExceeded { .. })));
}

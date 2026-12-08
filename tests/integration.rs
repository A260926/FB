use bytes::Bytes;
use futures_util::{stream, Stream};
use multer::{Constraints, Multipart, SizeLimit};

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

// ---------------------------------------------------------------------------
// Streaming correctness: arbitrary segmenting must match a whole-buffer parse.
// ---------------------------------------------------------------------------

use std::collections::VecDeque;
use std::convert::Infallible;
use std::pin::Pin;
use std::task::{Context, Poll};

/// A network-style stream. It can report `Pending` once before every segment
/// (waking itself immediately), and optionally delay the end-of-stream signal
/// by one extra `Pending`.
struct SegmentedStream {
    segs: VecDeque<Bytes>,
    pending_before_segment: bool,
    segment_armed: bool,
    late_eof: bool,
    eof_armed: bool,
}

impl Stream for SegmentedStream {
    type Item = Result<Bytes, Infallible>;

    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        if self.segs.is_empty() {
            if self.late_eof && !self.eof_armed {
                self.eof_armed = true;
                cx.waker().wake_by_ref();
                return Poll::Pending;
            }
            return Poll::Ready(None);
        }

        if self.pending_before_segment && !self.segment_armed {
            self.segment_armed = true;
            cx.waker().wake_by_ref();
            return Poll::Pending;
        }

        self.segment_armed = false;
        Poll::Ready(Some(Ok(self.segs.pop_front().expect("queued segment"))))
    }
}

#[derive(Debug, PartialEq)]
struct Part {
    name: Option<String>,
    file_name: Option<String>,
    data: Vec<u8>,
}

async fn collect_parts(
    segs: Vec<Bytes>,
    boundary: &str,
    pending_before_segment: bool,
    late_eof: bool,
) -> multer::Result<Vec<Part>> {
    let stream = SegmentedStream {
        segs: segs.into_iter().collect(),
        pending_before_segment,
        segment_armed: false,
        late_eof,
        eof_armed: false,
    };
    let mut multipart = Multipart::new(stream, boundary);
    let mut out = Vec::new();

    while let Some(mut field) = multipart.next_field().await? {
        let name = field.name().map(str::to_owned);
        let file_name = field.file_name().map(str::to_owned);
        let mut data = Vec::new();
        while let Some(chunk) = field.chunk().await? {
            data.extend_from_slice(&chunk);
        }
        out.push(Part { name, file_name, data });
    }

    Ok(out)
}

struct Rng(u64);

impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }

    fn below(&mut self, n: u64) -> usize {
        (self.next() % n) as usize
    }
}

fn random_segments(body: &[u8], rng: &mut Rng, max_segment: usize) -> Vec<Bytes> {
    let mut segs = Vec::new();
    let mut pos = 0;
    while pos < body.len() {
        let n = (1 + rng.below(max_segment as u64)).min(body.len() - pos);
        segs.push(Bytes::copy_from_slice(&body[pos..pos + n]));
        pos += n;
    }
    segs
}

fn byte_segments(body: &[u8]) -> Vec<Bytes> {
    body.iter()
        .map(|b| Bytes::copy_from_slice(std::slice::from_ref(b)))
        .collect()
}

const FORM_BOUNDARY: &str = "X-BOUNDARY";

fn sample_form() -> Vec<u8> {
    let mut body = Vec::new();
    body.extend_from_slice(b"--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"text\"\r\n\r\n");
    // Ends without a trailing CRLF and contains delimiter fragments.
    body.extend_from_slice(b"line one\r\n--X\r\n--\r\n-fragment");
    body.extend_from_slice(b"\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"file\"; filename=\"a.bin\"\r\nContent-Type: application/octet-stream\r\n\r\n");
    body.extend_from_slice(&[0u8, 1, 2, b'\r', b'\n', b'-', b'-', 255, 13, 10]);
    body.extend_from_slice(b"\r\n--X-BOUNDARY\r\nContent-Disposition: form-data; name=\"empty\"\r\n\r\n");
    body.extend_from_slice(b"\r\n--X-BOUNDARY--\r\n");
    body
}

#[tokio::test]
async fn test_whole_parse_baseline() {
    let body = sample_form();
    let whole = collect_parts(vec![Bytes::copy_from_slice(&body)], FORM_BOUNDARY, false, false)
        .await
        .unwrap();
    assert_eq!(whole.len(), 3);
    assert_eq!(whole[0].name.as_deref(), Some("text"));
    assert_eq!(whole[0].data, b"line one\r\n--X\r\n--\r\n-fragment");
    assert_eq!(whole[1].name.as_deref(), Some("file"));
    assert_eq!(whole[1].file_name.as_deref(), Some("a.bin"));
    assert_eq!(whole[1].data, [0u8, 1, 2, b'\r', b'\n', b'-', b'-', 255, 13, 10]);
    assert_eq!(whole[2].name.as_deref(), Some("empty"));
    assert!(whole[2].data.is_empty());
}

#[tokio::test]
async fn test_byte_by_byte_splits_match_whole_parse() {
    let body = sample_form();
    let whole = collect_parts(vec![Bytes::copy_from_slice(&body)], FORM_BOUNDARY, false, false)
        .await
        .unwrap();

    for pending_before_segment in [false, true] {
        for late_eof in [false, true] {
            let split = collect_parts(byte_segments(&body), FORM_BOUNDARY, pending_before_segment, late_eof)
                .await
                .unwrap();
            assert_eq!(split, whole);
        }
    }
}

#[tokio::test]
async fn test_random_splits_match_whole_parse() {
    let body = sample_form();
    let whole = collect_parts(vec![Bytes::copy_from_slice(&body)], FORM_BOUNDARY, false, false)
        .await
        .unwrap();

    let mut rng = Rng(0xCAFE_BABE);
    for _ in 0..200 {
        let max_segment = 1 + rng.below(64);
        let segs = random_segments(&body, &mut rng, max_segment);
        let pending_before_segment = rng.next() % 2 == 0;
        let late_eof = rng.next() % 2 == 0;
        let split = collect_parts(segs, FORM_BOUNDARY, pending_before_segment, late_eof)
            .await
            .unwrap();
        assert_eq!(split, whole);
    }
}

#[tokio::test]
async fn test_delimiter_split_at_every_offset() {
    // Short boundary so the derived delimiter (`\r\n--B`) is small and gets
    // split across the two segments at many offsets. Payload holds only
    // partial fragments, never a full delimiter.
    let boundary = "B";
    let mut body = Vec::new();
    body.extend_from_slice(b"--B\r\nContent-Disposition: form-data; name=\"f\"\r\n\r\n");
    body.extend_from_slice(b"abc\r\n--X\r\n--\r\n-");
    body.extend_from_slice(b"\r\n--B--\r\n");
    let whole = collect_parts(vec![Bytes::copy_from_slice(&body)], boundary, false, false)
        .await
        .unwrap();

    for cut in 0..=body.len() {
        let segs = vec![
            Bytes::copy_from_slice(&body[..cut]),
            Bytes::copy_from_slice(&body[cut..]),
        ];
        for pending_before_segment in [false, true] {
            let split = collect_parts(segs.clone(), boundary, pending_before_segment, true)
                .await
                .unwrap();
            assert_eq!(
                split, whole,
                "mismatch at cut {} (pending {})",
                cut, pending_before_segment
            );
        }
    }
}

#[tokio::test]
async fn test_truncated_body_errors_under_split() {
    let body = sample_form();
    let suffix_len = b"--X-BOUNDARY--\r\n".len();

    // Every cut that lands on or inside the closing marker but before the
    // complete `--b--` must surface an error.
    for cut in (body.len() - suffix_len)..(body.len() - 2) {
        let truncated = &body[..cut];
        let segs = random_segments(truncated, &mut Rng(cut as u64 | 1), 17);
        let result = collect_parts(segs, FORM_BOUNDARY, true, false).await;
        assert!(result.is_err(), "truncated body at cut {} was accepted", cut);
    }
}

#[tokio::test]
async fn test_field_size_limit_enforced_under_split() {
    let body = sample_form();
    let text_len = b"line one\r\n--X\r\n--\r\n-fragment".len() as u64;

    // Per-field limit just below the first field's size trips even when the
    // data arrives one byte at a time with `Pending` between bytes.
    let constraints = Constraints::new().size_limit(SizeLimit::new().per_field(text_len - 1));
    let stream = SegmentedStream {
        segs: byte_segments(&body).into_iter().collect(),
        pending_before_segment: true,
        segment_armed: false,
        late_eof: false,
        eof_armed: false,
    };
    let mut multipart = Multipart::with_constraints(stream, FORM_BOUNDARY, constraints);
    let mut field = multipart.next_field().await.unwrap().unwrap();
    let err = drain_until_error(&mut field).await;
    assert!(matches!(err, multer::Error::FieldSizeExceeded { .. }));

    // A limit equal to the field size does not trip (counter > limit).
    let constraints = Constraints::new().size_limit(SizeLimit::new().per_field(text_len));
    let whole = collect_parts_with_constraints(vec![Bytes::copy_from_slice(&body)], FORM_BOUNDARY, constraints)
        .await
        .unwrap();
    assert_eq!(whole.len(), 3);

    // A field-specific limit is honoured too.
    let constraints = Constraints::new().size_limit(SizeLimit::new().for_field("text", text_len - 1));
    let segs = random_segments(&body, &mut Rng(7), 9);
    let stream = SegmentedStream {
        segs: segs.into_iter().collect(),
        pending_before_segment: false,
        segment_armed: false,
        late_eof: true,
        eof_armed: false,
    };
    let mut multipart = Multipart::with_constraints(stream, FORM_BOUNDARY, constraints);
    let mut field = multipart.next_field().await.unwrap().unwrap();
    let err = drain_until_error(&mut field).await;
    assert!(matches!(err, multer::Error::FieldSizeExceeded { .. }));
}

/// Reads a field to completion, returning the first error (a size limit is
/// only reached once enough bytes have accumulated, which may take several
/// chunks).
async fn drain_until_error(field: &mut multer::Field<'_>) -> multer::Error {
    loop {
        match field.chunk().await {
            Ok(Some(_)) => continue,
            Ok(None) => panic!("field ended without tripping the limit"),
            Err(err) => return err,
        }
    }
}

async fn collect_parts_with_constraints(
    segs: Vec<Bytes>,
    boundary: &str,
    constraints: Constraints,
) -> multer::Result<Vec<Part>> {
    let stream = SegmentedStream {
        segs: segs.into_iter().collect(),
        pending_before_segment: false,
        segment_armed: false,
        late_eof: false,
        eof_armed: false,
    };
    let mut multipart = Multipart::with_constraints(stream, boundary, constraints);
    let mut out = Vec::new();
    while let Some(mut field) = multipart.next_field().await? {
        let name = field.name().map(str::to_owned);
        let file_name = field.file_name().map(str::to_owned);
        let mut data = Vec::new();
        while let Some(chunk) = field.chunk().await? {
            data.extend_from_slice(&chunk);
        }
        out.push(Part { name, file_name, data });
    }
    Ok(out)
}

#[tokio::test]
async fn test_dropping_field_early_keeps_later_fields() {
    let body = sample_form();

    for read_chunks in 0..=1usize {
        for pending_before_segment in [false, true] {
            let segs = random_segments(&body, &mut Rng(0x1000 + read_chunks as u64), 5);
            let stream = SegmentedStream {
                segs: segs.into_iter().collect(),
                pending_before_segment,
                segment_armed: false,
                late_eof: true,
                eof_armed: false,
            };
            let mut multipart = Multipart::new(stream, FORM_BOUNDARY);

            // First field: read at most one chunk, then drop it.
            let first = multipart.next_field().await.unwrap().unwrap();
            assert_eq!(first.name(), Some("text"));
            let mut first = first;
            for _ in 0..read_chunks {
                let _ = first.chunk().await.unwrap();
            }
            drop(first);

            // Remaining fields must still parse completely, no hang.
            let second = multipart.next_field().await.unwrap().unwrap();
            assert_eq!(second.name(), Some("file"));
            assert_eq!(second.file_name(), Some("a.bin"));
            drop(second);

            let third = multipart.next_field().await.unwrap().unwrap();
            assert_eq!(third.name(), Some("empty"));
            drop(third);

            assert!(multipart.next_field().await.unwrap().is_none());
        }
    }
}

#[tokio::test]
async fn test_large_field_chunked_like_file_stream() {
    // 512 KiB payload delivered in ready 64 KiB chunks, like a spooled upload.
    let boundary = "BIG";
    let payload: Vec<u8> = (0..512 * 1024).map(|i| (i % 251) as u8).collect();
    let mut body = Vec::new();
    body.extend_from_slice(b"--BIG\r\nContent-Disposition: form-data; name=\"blob\"; filename=\"blob.bin\"\r\nContent-Type: application/octet-stream\r\n\r\n");
    body.extend_from_slice(&payload);
    body.extend_from_slice(b"\r\n--BIG--\r\n");

    let mut segs = Vec::new();
    let mut pos = 0;
    while pos < body.len() {
        let n = (64 * 1024).min(body.len() - pos);
        segs.push(Bytes::copy_from_slice(&body[pos..pos + n]));
        pos += n;
    }

    let parts = collect_parts(segs, boundary, false, false).await.unwrap();
    assert_eq!(parts.len(), 1);
    assert_eq!(parts[0].name.as_deref(), Some("blob"));
    assert_eq!(parts[0].data, payload);
}

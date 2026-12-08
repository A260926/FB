//! Regression tests for fragmented text streams with arbitrary read chunking.
//!
//! These exercise the public `WebSocket::read` path with an in-memory reader
//! that hands out the recording in fixed-size chunks (including one byte at a
//! time) and both roles: the client reads unmasked frames, the server reads
//! masked frames.

use std::io::{self, Read, Write};

use tungstenite::protocol::Role;
use tungstenite::{Bytes, Error, Message, WebSocket};

/// Reader that returns at most `max_read` bytes per `read` call.
/// `max_read == 0` means "everything available in one call".
struct ChunkedReader {
    data: Vec<u8>,
    pos: usize,
    max_read: usize,
}

impl ChunkedReader {
    fn new(data: Vec<u8>, max_read: usize) -> Self {
        ChunkedReader { data, pos: 0, max_read }
    }
}

impl Read for ChunkedReader {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let left = self.data.len() - self.pos;
        if left == 0 || buf.is_empty() {
            return Ok(0);
        }
        let want = if self.max_read == 0 { left } else { self.max_read };
        let n = want.min(left).min(buf.len());
        buf[..n].copy_from_slice(&self.data[self.pos..self.pos + n]);
        self.pos += n;
        Ok(n)
    }
}

impl Write for ChunkedReader {
    // Auto-generated pong/close replies are discarded by this mock.
    fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
        Ok(buf.len())
    }
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

/// Deterministic xorshift mask-key generator.
struct MaskRng(u32);

impl MaskRng {
    fn new(seed: u32) -> Self {
        MaskRng(seed ^ 0x9e37_79b9)
    }
    fn next_key(&mut self) -> [u8; 4] {
        let mut x = self.0;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        self.0 = x;
        x.to_be_bytes()
    }
}

#[allow(clippy::too_many_arguments)]
fn push_frame(
    out: &mut Vec<u8>,
    fin: bool,
    opcode: u8,
    payload: &[u8],
    masked: bool,
    rng: &mut MaskRng,
) {
    out.push(if fin { 0x80 } else { 0 } | opcode);
    let mask_bit = if masked { 0x80 } else { 0 };
    let n = payload.len();
    if n < 126 {
        out.push(mask_bit | n as u8);
    } else if n <= u16::MAX as usize {
        out.push(mask_bit | 126);
        out.extend_from_slice(&(n as u16).to_be_bytes());
    } else {
        out.push(mask_bit | 127);
        out.extend_from_slice(&(n as u64).to_be_bytes());
    }
    if masked {
        let key = rng.next_key();
        out.extend_from_slice(&key);
        out.extend(payload.iter().enumerate().map(|(i, b)| b ^ key[i & 3]));
    } else {
        out.extend_from_slice(payload);
    }
}

/// Byte-level cut points that frequently split multi-byte characters.
fn byte_cuts(text: &str, chunk: usize) -> Vec<usize> {
    let bytes = text.as_bytes();
    let mut cuts = Vec::new();
    let mut pos = 0;
    while pos < bytes.len() {
        pos = (pos + chunk).min(bytes.len());
        cuts.push(pos);
    }
    cuts
}

/// Build a conversation of fragmented unicode answers, an interleaved ping and
/// a binary attachment. Returns the wire bytes and the expected message order.
fn build_conversation(masked: bool) -> (Vec<u8>, Vec<Message>) {
    let mut wire = Vec::new();
    let mut expected = Vec::new();
    let mut rng = MaskRng::new(0x1234_5678);

    let answers = [
        "模型返回：\"上海\"，温度是 23℃，🌤️ 明天有雨 ☔ 😀🚀，日本語テキスト 한국어",
        "代码如下：\nfn 处理(输入: &str) -> Option<u32> { /* 注释 */ éß naïve café }",
        "𝔘𝔫𝔦𝔠𝔬𝔡𝔢 字符：👨‍👩‍👧‍👦 🇨🇳 🌍，结束。",
    ];

    for (ai, text) in answers.iter().enumerate() {
        let cuts = byte_cuts(text, 1 + ai % 4);
        let b = text.as_bytes();
        let mut i = 0;
        let mut first = true;
        for (fi, &j) in cuts.iter().enumerate() {
            let fin = fi + 1 == cuts.len();
            push_frame(&mut wire, fin, if first { 0x1 } else { 0x0 }, &b[i..j], masked, &mut rng);
            first = false;
            i = j;
            // Insert a ping after the first fragment of the first answer.
            if ai == 0 && fi == 1 {
                push_frame(&mut wire, true, 0x9, b"ping!", masked, &mut rng);
                expected.push(Message::Ping(Bytes::from_static(b"ping!")));
            }
        }
        expected.push(Message::text(*text));
    }

    let attachment: Vec<u8> = (0..200u32).map(|i| (i.wrapping_mul(37) % 256) as u8).collect();
    push_frame(&mut wire, true, 0x2, &attachment, masked, &mut rng);
    expected.push(Message::Binary(attachment.into()));

    (wire, expected)
}

fn replay(wire: Vec<u8>, expected: &[Message], role: Role, max_read: usize) {
    let mut ws = WebSocket::from_raw_socket(ChunkedReader::new(wire, max_read), role, None);
    for (idx, want) in expected.iter().enumerate() {
        let got = ws.read().unwrap_or_else(|e| panic!("read message #{idx} failed: {e}"));
        assert_eq!(&got, want, "message #{idx} mismatch at max_read={max_read} role={role:?}");
    }
}

#[test]
fn fragmented_conversation_matches_oneshot_for_every_read_chunk() {
    for masked in [false, true] {
        let role = if masked { Role::Server } else { Role::Client };
        let (wire, expected) = build_conversation(masked);
        // Reference: the whole recording handed over in one read per call.
        replay(wire.clone(), &expected, role, 0);
        // Every small read granularity must yield the identical sequence.
        for &max_read in &[1usize, 2, 3, 5, 7, 16, 64, 128] {
            replay(wire.clone(), &expected, role, max_read);
        }
    }
}

#[test]
fn every_byte_frame_with_one_byte_reads_is_identical() {
    let text = "上海，温度 23℃ 🌤️😀🚀 𝔘𝔫𝔦𝔠𝔬𝔡𝔢 日本語のテキスト 한국어";
    for masked in [false, true] {
        let role = if masked { Role::Server } else { Role::Client };
        let mut wire = Vec::new();
        let mut rng = MaskRng::new(42);
        for (i, byte) in text.as_bytes().iter().enumerate() {
            let fin = i + 1 == text.len();
            push_frame(&mut wire, fin, if i == 0 { 0x1 } else { 0x0 }, &[*byte], masked, &mut rng);
        }
        let expected = vec![Message::text(text)];
        replay(wire, &expected, role, 1);
    }
}

#[test]
fn long_length_header_split_byte_by_byte() {
    // Payload >= 126 forces the 16-bit length encoding; with one-byte reads
    // the length extension (and, for the server, the mask) is split across
    // many reads. The header parser must wait for the full field instead of
    // decoding a truncated length.
    let text = "温度是 23℃，上海明天有雨☔🌤️，代码 println!(\"结果\"); ".repeat(6);
    assert!(text.len() >= 126);
    for masked in [false, true] {
        let role = if masked { Role::Server } else { Role::Client };
        let mut wire = Vec::new();
        let mut rng = MaskRng::new(7);
        push_frame(&mut wire, true, 0x1, text.as_bytes(), masked, &mut rng);
        let expected = vec![Message::text(text.clone())];
        replay(wire, &expected, role, 1);
    }
}

#[test]
fn invalid_utf8_in_fragment_reports_utf8_error() {
    for masked in [false, true] {
        let role = if masked { Role::Server } else { Role::Client };
        let mut wire = Vec::new();
        let mut rng = MaskRng::new(1);
        // Valid first fragment, then a continuation carrying 0xFF (never UTF-8).
        push_frame(&mut wire, false, 0x1, b"hello ", masked, &mut rng);
        push_frame(&mut wire, false, 0x0, b"\xff\xfe", masked, &mut rng);
        push_frame(&mut wire, true, 0x0, b"world", masked, &mut rng);

        let mut ws = WebSocket::from_raw_socket(ChunkedReader::new(wire, 1), role, None);
        let err = ws.read().expect_err("invalid UTF-8 must error");
        assert!(matches!(err, Error::Utf8(_)), "expected Error::Utf8, got {err:?}");
    }
}

#[test]
fn trailing_incomplete_multibyte_sequence_errors() {
    for masked in [false, true] {
        let role = if masked { Role::Server } else { Role::Client };
        let mut wire = Vec::new();
        let mut rng = MaskRng::new(2);
        push_frame(&mut wire, false, 0x1, b"abc", masked, &mut rng);
        // Truncated "上" (E4 B8 8A) in the final continuation frame.
        push_frame(&mut wire, true, 0x0, b"\xe4\xb8", masked, &mut rng);

        let mut ws = WebSocket::from_raw_socket(ChunkedReader::new(wire, 3), role, None);
        let err = ws.read().expect_err("truncated trailing char must error");
        assert!(matches!(err, Error::Utf8(_)), "expected Error::Utf8, got {err:?}");
    }
}

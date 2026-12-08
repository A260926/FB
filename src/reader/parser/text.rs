use std::io::Read;
use std::str;

use crate::common::{is_whitespace_char, XmlVersion};
use crate::util::utf8_width;

use super::inside_reference::numeric_reference;
use super::{PullParser, Result};

/// Longest entity name resolved without going through the lexer
const MAX_REFERENCE_LEN: usize = 32;

#[inline]
fn is_reference_byte(b: u8) -> bool {
    b.is_ascii_alphanumeric() || matches!(b, b'#' | b'_' | b'-' | b'.' | b':')
}

impl PullParser {
    /// Character data between tags, taken straight from the read buffer instead of
    /// going through the lexer one char at a time. Stops at markup and at anything
    /// that needs the full state machine; the lexer continues from there.
    pub(super) fn take_text<R: Read>(&mut self, r: &mut R) -> Option<Result> {
        let xml11 = self.data.version == Some(XmlVersion::Version11);
        let replace_unknown = self.config.replace_unknown_entity_references;
        let mut head = self.lexer.head_position();
        let mut first_pos = None;
        let mut has_text = false;

        loop {
            let limit = self.config.max_data_length.saturating_sub(self.buf.len());
            let bytes = match self.lexer.text_buffer(r) {
                Ok(avail) => avail,
                Err(_) => break, // the lexer will report it
            };
            let len = bytes.len().min(limit);
            let mut i = 0;
            let mut run = 0; // start of the literal run not yet copied to buf
            let mut stop = false;
            // Whether this text event has produced anything yet. The event's position
            // is taken from its first character, so this is what the `buf.is_empty()`
            // checks in the loop below are really about.
            let mut first = first_pos.is_none() && self.buf.is_empty();
            while i < len {
                let b = bytes[i];
                // Take a whole run of plain ASCII characters at once. Whitespace-only
                // runs get no position of their own (the event's position comes from
                // the first non-whitespace character), so batch them too.
                if b >= 0x20 && b < 0x7F && !matches!(b, b'<' | b'&' | b']' | b';') {
                    let start = i;
                    let mut nonspace = b != b' ';
                    loop {
                        i += 1;
                        if i >= len {
                            break;
                        }
                        let nb = bytes[i];
                        if !(nb >= 0x20 && nb < 0x7F) || matches!(nb, b'<' | b'&' | b']' | b';') {
                            break;
                        }
                        if nb != b' ' {
                            nonspace = true;
                        }
                    }
                    if first && run == start {
                        first_pos = Some(head);
                        first = false;
                    }
                    if nonspace {
                        has_text = true;
                    }
                    let mut left = i - start;
                    while left > 0 {
                        let step = left.min(255);
                        head.advance(step as u8);
                        left -= step;
                    }
                    continue;
                }
                if b < 0x80 {
                    match b {
                        b'<' | b']' | b'\r' => { stop = true; break },
                        b'&' => {
                            let name_start = i + 1;
                            let name_len = bytes[name_start..].iter().take(MAX_REFERENCE_LEN + 1)
                                .position(|&b| !is_reference_byte(b)).unwrap_or(bytes.len() - name_start);
                            match bytes.get(name_start + name_len) {
                                Some(b';') if name_len > 0 && name_len <= MAX_REFERENCE_LEN => {},
                                _ => {
                                    // Not ours to handle: either the reference continues past
                                    // the end of the buffer (the lexer reads across that
                                    // boundary), or it's one we don't expand here. Consume the
                                    // literal run before it and leave the '&' for the lexer,
                                    // so the result doesn't depend on where a read() happened
                                    // to end.
                                    self.buf.push_str(ascii_str(&bytes[run..i]));
                                    run = i;
                                    stop = true;
                                    break;
                                },
                            }
                            let name = &bytes[name_start..name_start + name_len];
                            let value = match name {
                                b"lt" => '<',
                                b"gt" => '>',
                                b"amp" => '&',
                                b"apos" => '\'',
                                b"quot" => '"',
                                [b'#', num @ ..] => match numeric_reference(str::from_utf8(num).unwrap_or_default(), xml11, replace_unknown) {
                                    Ok(c) => c,
                                    Err(_) => { stop = true; break },
                                },
                                _ => { stop = true; break },
                            };
                            // flush the literal run before the reference
                            push_ascii(&mut self.buf, &bytes[run..i]);
                            push_char(&mut self.buf, value);
                            if !is_whitespace_char(value) {
                                has_text = true;
                            }
                            first = false;
                            head.advance((name_len + 2) as u8);
                            i = name_start + name_len + 1;
                            run = i;
                        },
                        b';' if run == i && first => { stop = true; break },
                        b'\n' => {
                            if run == i && first { first_pos = Some(head); first = false; }
                            head.new_line();
                            i += 1;
                        },
                        b'\t' | b' ' => {
                            if run == i && first { first_pos = Some(head); first = false; }
                            head.advance(1);
                            i += 1;
                        },
                        0..=0x1F | 0x7F => { stop = true; break },
                        _ => {
                            if run == i && first { first_pos = Some(head); first = false; }
                            has_text = true;
                            head.advance(1);
                            i += 1;
                        },
                    }
                } else {
                    let width = utf8_width(b);
                    let c = match bytes.get(i..i + width).and_then(plain_utf8_char) {
                        Some(c) => c,
                        // invalid, special, or continues in the next block: the lexer handles it
                        None => { stop = true; break },
                    };
                    if run == i && first { first_pos = Some(head); first = false; }
                    push_ascii(&mut self.buf, &bytes[run..i]);
                    push_char(&mut self.buf, c);
                    has_text = true;
                    head.advance(1);
                    i += width;
                    run = i;
                }
            }
            if i == len && len < bytes.len() {
                stop = true; // data limit
            }
            self.buf.push_str(ascii_str(&bytes[run..i]));
            self.lexer.text_consumed(i, head);
            if stop || i == 0 {
                break;
            }
        }

        if has_text {
            self.inside_whitespace = false;
        }
        if let Some(pos) = first_pos {
            self.lexer.set_token_position(pos);
            self.push_pos();
        }
        None
    }
}

/// Runs between non-ASCII chars and references are plain ASCII
#[inline]
fn ascii_str(bytes: &[u8]) -> &str {
    str::from_utf8(bytes).unwrap_or_default()
}

/// Appends bytes that only contain ASCII characters (so no re-encoding is needed)
#[inline]
fn push_ascii(out: &mut String, bytes: &[u8]) {
    match str::from_utf8(bytes) {
        Ok(s) => out.push_str(s),
        Err(e) => out.push_str(str::from_utf8(&bytes[..e.valid_up_to()]).unwrap_or_default()),
    }
}

/// Appends one decoded character
#[inline]
fn push_char(out: &mut String, c: char) {
    let mut tmp = [0u8; 4];
    out.push_str(c.encode_utf8(&mut tmp));
}

/// Decodes a well-formed UTF-8 sequence of a char that is allowed in text in both XML 1.0 and 1.1
#[inline]
fn plain_utf8_char(s: &[u8]) -> Option<char> {
    let cont = |b: u8| (0x80..=0xBF).contains(&b);
    let ok = match *s {
        [0xC2, b1] => (0xA0..=0xBF).contains(&b1), // no C1 controls
        [_, b1] => cont(b1),
        [0xE0, b1, b2] => (0xA0..=0xBF).contains(&b1) && cont(b2),
        [0xED, b1, b2] => (0x80..=0x9F).contains(&b1) && cont(b2),
        [0xEF, 0xBF, b2] => (0x80..=0xBD).contains(&b2), // not U+FFFE, U+FFFF
        [_, b1, b2] => cont(b1) && cont(b2),
        [0xF0, b1, b2, b3] => (0x90..=0xBF).contains(&b1) && cont(b2) && cont(b3),
        [0xF4, b1, b2, b3] => (0x80..=0x8F).contains(&b1) && cont(b2) && cont(b3),
        [_, b1, b2, b3] => cont(b1) && cont(b2) && cont(b3),
        _ => false,
    };
    if !ok {
        return None;
    }
    let v = match *s {
        [b0, b1] => (u32::from(b0 & 0x1F) << 6) | u32::from(b1 & 0x3F),
        [b0, b1, b2] => (u32::from(b0 & 0x0F) << 12) | (u32::from(b1 & 0x3F) << 6) | u32::from(b2 & 0x3F),
        [b0, b1, b2, b3] => (u32::from(b0 & 0x07) << 18) | (u32::from(b1 & 0x3F) << 12) | (u32::from(b2 & 0x3F) << 6) | u32::from(b3 & 0x3F),
        _ => return None,
    };
    char::from_u32(v)
}

//! ABNF definition from the HTML spec
//!
//! stream        = [ bom ] *event
//! event         = *( comment / field ) end-of-line
//! comment       = colon *any-char end-of-line
//! field         = 1*name-char [ colon [ space ] *any-char ] end-of-line
//! end-of-line   = ( cr lf / cr / lf )
//!
//! ; characters
//! lf            = %x000A ; U+000A LINE FEED (LF)
//! cr            = %x000D ; U+000D CARRIAGE RETURN (CR)
//! space         = %x0020 ; U+0020 SPACE
//! colon         = %x003A ; U+003A COLON (:)
//! bom           = %xFEFF ; U+FEFF BYTE ORDER MARK
//! name-char     = %x0000-0009 / %x000B-000C / %x000E-0039 / %x003B-10FFFF
//!                 ; a scalar value other than U+000A LINE FEED (LF), U+000D CARRIAGE RETURN (CR), or U+003A COLON (:)
//! any-char      = %x0000-0009 / %x000B-000C / %x000E-10FFFF
//!                 ; a scalar value other than U+000A LINE FEED (LF) or U+000D CARRIAGE RETURN (CR)

/// A single, complete SSE line with its terminator already removed.
///
/// Whether a line is complete is decided by the caller: a line is only complete once a CR or LF
/// has actually been seen, and a trailing CR (which may be the first half of CRLF) has to wait
/// for the next byte before it can be resolved.
#[derive(Debug)]
pub enum RawEventLine<'a> {
    /// The comment text; comments have no effect on the event being accumulated.
    Comment(#[allow(dead_code)] &'a str),
    Field(&'a str, Option<&'a str>),
    Empty,
}

/// Classify one complete logical line.
///
/// This mirrors the grammar above without re-scanning. The line contains no CR/LF by
/// construction, so a line starting with `:` is a comment, an empty line terminates an event,
/// and everything else is a field whose name ends at the first colon.
#[inline]
pub fn parse_line(line: &str) -> RawEventLine<'_> {
    if line.is_empty() {
        return RawEventLine::Empty;
    }
    if let Some(comment) = line.strip_prefix(':') {
        return RawEventLine::Comment(comment);
    }
    match line.find(':') {
        Some(colon) => {
            let value = &line[colon + 1..];
            // A field may have exactly one optional space after the colon.
            let value = value.strip_prefix(' ').unwrap_or(value);
            RawEventLine::Field(&line[..colon], Some(value))
        }
        None => RawEventLine::Field(line, None),
    }
}

#[inline]
pub fn is_lf(c: char) -> bool {
    c == '\u{000A}'
}

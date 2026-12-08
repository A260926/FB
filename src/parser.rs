/// ; ABNF definition from HTML spec
///
/// stream        = [ bom ] *event
/// event         = *( comment / field ) end-of-line
/// comment       = colon *any-char end-of-line
/// field         = 1*name-char [ colon [ space ] *any-char ] end-of-line
/// end-of-line   = ( cr lf / cr / lf )
///
/// ; characters
/// lf            = %x000A ; U+000A LINE FEED (LF)
/// cr            = %x000D ; U+000D CARRIAGE RETURN (CR)
/// space         = %x0020 ; U+0020 SPACE
/// colon         = %x003A ; U+003A COLON (:)
/// bom           = %xFEFF ; U+FEFF BYTE ORDER MARK
/// name-char     = %x0000-0009 / %x000B-000C / %x000E-0039 / %x003B-10FFFF
///                 ; a scalar value other than U+000A LINE FEED (LF), U+000D CARRIAGE RETURN (CR), or U+003A COLON (:)
/// any-char      = %x0000-0009 / %x000B-000C / %x000E-10FFFF
///                 ; a scalar value other than U+000A LINE FEED (LF) or U+000D CARRIAGE RETURN (CR)

#[derive(Debug)]
pub enum RawEventLine<'a> {
    Comment(&'a str),
    Field(&'a str, Option<&'a str>),
    Empty,
}

#[inline]
pub fn is_lf(c: char) -> bool {
    c == '\u{000A}'
}

/// Parse one line of the event stream, without its terminating end-of-line,
/// following the `comment / field / empty` productions of the ABNF above.
///
/// Lines are split off the input byte stream before this is called, so the
/// line is always complete and there is no need to wait for more data.
#[inline]
pub fn parse_line(line: &str) -> RawEventLine<'_> {
    if line.is_empty() {
        // empty = end-of-line
        RawEventLine::Empty
    } else if line.starts_with('\u{003A}') {
        // comment = colon *any-char end-of-line
        RawEventLine::Comment(&line[1..])
    } else {
        // field = 1*name-char [ colon [ space ] *any-char ] end-of-line
        //
        // A name char is any scalar value other than LF, CR or colon, so the
        // field name runs up to the first colon (or to the end of the line)
        // and the value is everything after the colon with at most one
        // leading space removed.
        match line.find('\u{003A}') {
            Some(colon) => {
                let value = &line[colon + 1..];
                let value = value.strip_prefix('\u{0020}').unwrap_or(value);
                RawEventLine::Field(&line[..colon], Some(value))
            }
            None => RawEventLine::Field(line, None),
        }
    }
}

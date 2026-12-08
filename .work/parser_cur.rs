// RustyXML
// Copyright 2013-2016 RustyXML developers
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.
//
// The parser herein is derived from OFXMLParser as included with
// ObjFW, Copyright (c) 2008-2013 Jonathan Schleifer.
// Permission to license this derived work under MIT license has been granted by ObjFW's author.

use crate::{unescape, AttrMap, EndTag, StartTag};
use std::collections::HashMap;
use std::error::Error;
use std::fmt;
use std::iter::Iterator;
use std::mem;
use std::str;
pub static mut FAST_HITS: u64 = 0;
pub static mut ATTR_CALLS: u64 = 0;
pub static mut TAG_CALLS: u64 = 0;
pub static mut ATTR_DISPATCH: u64 = 0;


#[derive(PartialEq, Eq, Debug)]
/// Events returned by the `Parser`
pub enum Event {
    /// Event indicating processing information was found
    PI(String),
    /// Event indicating a start tag was found
    ElementStart(StartTag),
    /// Event indicating a end tag was found
    ElementEnd(EndTag),
    /// Event indicating character data was found
    Characters(String),
    /// Event indicating CDATA was found
    CDATA(String),
    /// Event indicating a comment was found
    Comment(String),
}

#[derive(PartialEq, Debug, Clone)]
#[allow(missing_copy_implementations)]
/// The structure returned, when erroneous XML is read
pub struct ParserError {
    /// The line number at which the error occurred
    pub line: u32,
    /// The column number at which the error occurred
    pub col: u32,
    /// The kind of error encountered
    pub kind: ParserErrorKind,
}

impl Error for ParserError {}

impl fmt::Display for ParserError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "Parse error; Line: {}, Column: {}, Reason: {}",
            self.line, self.col, self.kind,
        )
    }
}

#[derive(PartialEq, Debug, Copy, Clone)]
#[non_exhaustive]
pub enum ParserErrorKind {
    UnboundNsPrefixInTagName,
    UnboundNsPrefixInAttributeName,
    SpaceInAttributeName,
    DuplicateAttribute,
    UndelimitedAttribute,
    InvalidEntity,
    InvalidCdataStart,
    InvalidCommentStart,
    InvalidCommentContent,
    InvalidDoctype,
    ExpectedTagClose,
    ExpectedLwsOrTagClose,
    MalformedXml,
}

impl fmt::Display for ParserErrorKind {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let msg = match *self {
            ParserErrorKind::UnboundNsPrefixInTagName => "Unbound namespace prefix in tag name",
            ParserErrorKind::UnboundNsPrefixInAttributeName => {
                "Unbound namespace prefix in attribute name"
            }
            ParserErrorKind::SpaceInAttributeName => "Space occured in attribute name",
            ParserErrorKind::DuplicateAttribute => "Duplicate attribute",
            ParserErrorKind::UndelimitedAttribute => "Attribute value not enclosed in ' or \"",
            ParserErrorKind::InvalidEntity => "Found invalid entity",
            ParserErrorKind::InvalidCdataStart => "Invalid CDATA opening sequence",
            ParserErrorKind::InvalidCommentContent => {
                "No more than one adjacent '-' allowed in a comment"
            }
            ParserErrorKind::InvalidDoctype => "Invalid DOCTYPE",
            ParserErrorKind::InvalidCommentStart => "Expected 2nd '-' to start comment",
            ParserErrorKind::ExpectedTagClose => "Expected '>' to close tag",
            ParserErrorKind::ExpectedLwsOrTagClose => "Expected '>' to close tag, or LWS",
            ParserErrorKind::MalformedXml => "Malformed XML",
        };
        msg.fmt(f)
    }
}

// Event based parser
#[derive(Clone, Copy, PartialEq, Eq)]
enum State {
    OutsideTag,
    TagOpened,
    InProcessingInstructions,
    InTagName,
    InCloseTagName,
    InTag,
    InAttrName,
    InAttrValue,
    ExpectDelimiter,
    ExpectClose,
    ExpectSpaceOrClose,
    InExclamationMark,
    InCDATAOpening,
    InCDATA,
    InCommentOpening,
    InComment1,
    InComment2,
    InDoctype,
}

/// A streaming XML parser
///
/// Data is fed to the parser using the `feed_str()` method.
/// The `Event`s, and `ParserError`s generated while parsing the string
/// can be requested by iterating over the parser
///
/// ~~~
/// use xml::Parser;
///
/// let mut p = Parser::new();
/// p.feed_str("<a href='http://rust-lang.org'>Rust</a>");
/// for event in p {
///     match event {
///        // [...]
///        _ => ()
///     }
/// }
/// ~~~
pub struct Parser {
    line: u32,
    col: u32,
    has_error: bool,
    // Valid UTF-8 bytes that have been fed but not parsed yet, plus a cursor
    // into them. Keeping the queue as bytes avoids encoding each character
    // into a `VecDeque<char>`; the state machine consumes whole runs of
    // "plain" bytes at a time and only decodes individual characters at
    // syntax-significant positions.
    data: Vec<u8>,
    pos: usize,
    // Trailing bytes of an incomplete UTF-8 sequence, carried over between
    // `feed_bytes` calls.
    partial: Vec<u8>,
    // Accumulator for the text of the event currently being parsed.
    buf: Vec<u8>,
    namespaces: Vec<HashMap<String, String>>,
    attributes: Vec<(String, Option<String>, String)>,
    st: State,
    name: Option<(Option<String>, String)>,
    attr: Option<(Option<String>, String)>,
    delim: Option<char>,
    level: u8,
    // Event produced by the handler for the character just parsed. Handlers
    // return only a small status so the per-character dispatch does not have
    // to move a large `Result` around; `next` takes the event from here.
    pending_event: Option<Event>,
    // A second event (e.g. the end tag of `<x/>`) ready to be returned before
    // any further input is parsed.
    queued_event: Option<Event>,
}

impl Parser {
    /// Returns a new `Parser`
    pub fn new() -> Parser {
        let mut ns = HashMap::with_capacity(2);
        // Add standard namespaces
        ns.insert(
            "xml".to_owned(),
            "http://www.w3.org/XML/1998/namespace".to_owned(),
        );
        ns.insert(
            "xmlns".to_owned(),
            "http://www.w3.org/2000/xmlns/".to_owned(),
        );

        Parser {
            line: 1,
            col: 0,
            has_error: false,
            data: Vec::with_capacity(4096),
            pos: 0,
            partial: Vec::new(),
            buf: Vec::new(),
            namespaces: vec![ns],
            attributes: Vec::with_capacity(8),
            st: State::OutsideTag,
            name: None,
            attr: None,
            delim: None,
            level: 0,
            pending_event: None,
            queued_event: None,
        }
    }

    /// Feeds a string slice to the parser
    pub fn feed_str(&mut self, data: &str) {
        self.compact_pending();
        self.pending_bytes_extend(data.as_bytes());
    }
    /// Feeds raw UTF-8 encoded bytes to the parser
    ///
    /// The data may be split at arbitrary byte positions, e.g. as it is read
    /// from a socket. A multi-byte sequence that is cut off at the end of
    /// `data` is completed by the following call.
    pub fn feed_bytes(&mut self, data: &[u8]) {
        self.compact_pending();
        if self.partial.is_empty() {
            self.pending_bytes_extend(data);
        } else {
            // Stitch the held-back bytes to the new data and decode the
            // combined sequence, so the replacement-character behaviour is the
            // same no matter where the input was split.
            let mut seq = mem::take(&mut self.partial);
            seq.extend_from_slice(data);
            self.pending_bytes_extend(&seq);
        }
    }

    // Discards the already-consumed prefix of the pending data. Without this
    // the buffer would keep growing for the lifetime of a long stream and
    // every append would copy more than it needs to.
    fn compact_pending(&mut self) {
        if self.pos == 0 {
            return;
        }
        // A large consumed prefix is not worth shifting; start over instead.
        if self.pos >= 64 || self.pos >= self.data.len() / 2 {
            self.data.drain(..self.pos);
            self.pos = 0;
        }
    }

    // Appends valid UTF-8 bytes to the pending queue, holding back a trailing
    // incomplete sequence until the next call. Invalid sequences are replaced
    // by U+FFFD in a way that does not depend on how the stream was split.
    fn pending_bytes_extend(&mut self, data: &[u8]) {
        let mut rest = data;
        loop {
            match str::from_utf8(rest) {
                Ok(_) => {
                    self.pending_append(rest);
                    return;
                }
                Err(e) => {
                    let valid = e.valid_up_to();
                    self.pending_append(&rest[..valid]);
                    match e.error_len() {
                        Some(len) => {
                            // Bytes that cannot be repaired into valid UTF-8
                            // become a replacement character (U+FFFD), exactly
                            // as `from_utf8_lossy` would do it.
                            self.data.extend_from_slice(
                                char::REPLACEMENT_CHARACTER.encode_utf8(&mut [0; 4]).as_bytes(),
                            );
                            rest = &rest[valid + len..];
                        }
                        None => {
                            // The tail might be completed by a later call.
                            self.partial.extend_from_slice(&rest[valid..]);
                            return;
                        }
                    }
                }
            }
        }
    }

    fn pending_append(&mut self, data: &[u8]) {
        self.data.extend_from_slice(data);
    }
}

impl Iterator for Parser {
    type Item = Result<Event, ParserError>;

    fn next(&mut self) -> Option<Result<Event, ParserError>> {
        if self.has_error {
            return None;
        }
        if let Some(event) = self.queued_event.take() {
            return Some(Ok(event));
        }

        loop {
            // Fast path: try to parse a complete start tag in one go. The
            // character-at-a-time state machine below is correct for every
            // input but is overkill for the overwhelmingly common case of a
            // tag made of plain ASCII names and quoted values. Anything this
            // scanner does not understand is handed back to the state machine
            // (the cursor is not advanced unless the whole tag was accepted).
            let mut fast_incomplete = false;
            // The fast path may run when the cursor is at a `<` that the state
            // machine would treat as the start of a tag, or in the `TagOpened`
            // state (where the `<` has already been consumed).
            let at_tag_start = (self.st == State::OutsideTag
                && self.buf.is_empty()
                && self.data.get(self.pos) == Some(&b'<'))
                || self.st == State::TagOpened;
            if at_tag_start {
                if let Some(result) = self.try_parse_tag() {
                    match result {
                        Ok(Some(event)) => return Some(Ok(event)),
                        // The tag is not complete yet. The state machine must
                        // not consume it (it might not have all its bytes);
                        // the whole pending input is exhausted, so stop until
                        // more data is fed.
                        Ok(None) => {
                            fast_incomplete = true;
                        }
                        Err(e) => {
                            self.has_error = true;
                            return Some(Err(e));
                        }
                    }
                }
            }
            if fast_incomplete {
                return None;
            }

            // Try to consume a whole run of ordinary bytes at once. The state
            // machine below would push them to `buf` and update the column
            // counter one character at a time; doing it in bulk is where most
            // of the throughput comes from. Each state's terminator decides
            // where the run ends. Bytes of multi-byte UTF-8 sequences are just
            // data in every state (no syntax byte is non-ASCII), so runs may
            // include them; the column counter still counts characters, not
            // bytes.
            //
            // A run can only start on a byte that the current state treats as
            // ordinary data, so the scanner itself decides whether this
            // position starts one. A cheap pre-check for bytes that are
            // structural in at least one run-friendly state avoids paying for
            // a scanner call on almost every byte of event-dense documents.
            // (Bytes such as `&`, `!` or `[` are deliberately absent: they are
            // ordinary character data in every state that takes a run.)
            if let Some(&b) = self.data.get(self.pos) {
                if !run_maybe_starts(b) {
                    if let Some((end, newlines, col_after)) = self.plain_run() {
                        let start = self.pos;
                        self.buf.extend_from_slice(&self.data[start..end]);
                        self.pos = end;
                        if newlines > 0 {
                            self.line += newlines;
                            self.col = col_after;
                        } else {
                            self.col += col_after;
                        }
                        continue;
                    }
                }
            }

            let b = match self.data.get(self.pos) {
                Some(&b) => b,
                None => return None,
            };

            if b == b'\n' {
                self.line += 1;
                self.col = 0;
            } else {
                self.col += 1;
            }
            self.pos += 1;

            let c = self.decode_char(b);
            match self.parse_character(c) {
                Ok(()) => {
                    if let Some(event) = self.pending_event.take() {
                        return Some(Ok(event));
                    }
                    continue;
                }
                Err(e) => {
                    self.has_error = true;
                    return Some(Err(e));
                }
            }
        }
    }
}

// A speculative whole-tag scanner. It mirrors the state machine for the
// common case of plain ASCII names and quoted attribute values, and commits
// (updates the parser state and returns the event) only when the whole
// construct was parsed. If the input does not match the simple form, or is not
// complete yet, it returns `None` and leaves the parser untouched for the
// state machine.
impl Parser {
    fn try_parse_tag(&mut self) -> Option<Result<Option<Event>, ParserError>> {
        let data = &self.data[..];
        let len = data.len();
        let start = self.pos;
        // Where the '<' is relative to `pos`.
        let (lt, mut i) = if self.st == State::TagOpened {
            // `<` was already consumed by the state machine.
            (start.wrapping_sub(1), start)
        } else {
            if start >= len || data[start] != b'<' {
                return None;
            }
            (start, start + 1)
        };
        // Column of the '<' itself. In `TagOpened` the '<' has been counted
        // already (and `pos` points just past it).
        let lt_col = if self.st == State::TagOpened {
            self.col.saturating_sub(1)
        } else {
            self.col
        };
        if i >= len {
            return Some(Ok(None));
        }
        if data[i] == b'!' || data[i] == b'?' {
            return None;
        }

        if data[i] == b'/' {
            // Closing tag: "</name>". Only the bare form is handled here; a
            // trailing-delimiter form is left to the state machine so it can
            // report the same errors and positions.
            i += 1;
            let name_start = i;
            while i < len {
                let b = data[i];
                if is_ws(b) || b == b'/' || b == b'>' {
                    break;
                }
                if !is_plain_name_byte(b) {
                    return None;
                }
                i += 1;
            }
            if i >= len {
                return Some(Ok(None));
            }
            if i == name_start || data[i] != b'>' {
                return None;
            }
            let name = unsafe { str::from_utf8_unchecked(&data[name_start..i]) };
            let (prefix, local) = split_qname(name);
            let ns = match prefix {
                None => self.namespace_for_prefix(""),
                Some(pre) => match self.namespace_for_prefix(pre) {
                    None => return Some(self.err_at(lt, lt_col, i, ParserErrorKind::UnboundNsPrefixInTagName)),
                    ns => ns,
                },
            };
            self.col = lt_col + (i + 1 - lt) as u32;
            self.pos = i + 1;
            self.namespaces.pop();
            self.st = State::OutsideTag;
            return Some(Ok(Some(Event::ElementEnd(EndTag {
                name: local.to_owned(),
                ns,
                prefix: prefix.map(|p| p.to_owned()),
            }))));
        }

        // Opening tag name.
        let name_start = i;
        while i < len {
            let b = data[i];
            if is_ws(b) || b == b'/' || b == b'>' {
                break;
            }
            if !is_plain_name_byte(b) {
                return None;
            }
            i += 1;
        }
        if i >= len {
            return Some(Ok(None));
        }
        if i == name_start {
            return None;
        }
        let name = unsafe { str::from_utf8_unchecked(&data[name_start..i]) };

        if data[i] == b'/' || data[i] == b'>' {
            // Tag without attributes.
            if data[i] == b'/' {
                if i + 1 >= len {
                    return Some(Ok(None));
                }
                if data[i + 1] != b'>' {
                    return None;
                }
            }
            let empty = data[i] == b'/';
            let (prefix, local) = split_qname(name);
            let ns = match prefix {
                None => self.namespace_for_prefix(""),
                Some(pre) => match self.namespace_for_prefix(pre) {
                    None => return Some(self.err_at(lt, lt_col, i, ParserErrorKind::UnboundNsPrefixInTagName)),
                    ns => ns,
                },
            };
            let advance = if empty { i + 2 } else { i + 1 };
            self.col = lt_col + (advance - lt) as u32;
            self.pos = advance;
            self.namespaces.push(HashMap::new());
            self.st = State::OutsideTag;
            if empty {
                // The state machine pushes a frame for the element and pops it
                // when the tag closes, so the stack is unchanged, but it emits
                // both a start and an end event.
                self.namespaces.pop();
                self.queued_event = Some(Event::ElementEnd(EndTag {
                    name: local.to_owned(),
                    ns: ns.clone(),
                    prefix: prefix.map(|p| p.to_owned()),
                }));
            }
            return Some(Ok(Some(Event::ElementStart(StartTag {
                name: local.to_owned(),
                ns,
                prefix: prefix.map(|p| p.to_owned()),
                attributes: AttrMap::new(),
            }))));
        }

        unsafe { ATTR_DISPATCH += 1; }
        let name = name.to_owned();
        self.try_parse_tag_with_attrs(lt, lt_col, i, &name)
    }

    // Whole-tag scanner for `<name attr='...'>`, `<name attr='...'/>` and
    // `<name ...>` variants. Returns `None` (parser untouched) when the tag
    // is not fully present or uses syntax this simple scanner does not
    // support, so the general state machine can handle it.
    fn try_parse_tag_with_attrs(
        &mut self,
        lt: usize,
        lt_col: u32,
        name_end: usize,
        name: &str,
    ) -> Option<Result<Option<Event>, ParserError>> {
        unsafe { ATTR_CALLS += 1; }
        let (prefix, local) = split_qname(name);
        let mut i = name_end;
        // Raw (name, prefix, quoted value) triples, extracted as owned strings
        // so the borrow of `self.data` can end before the parser state is
        // updated.
        let mut raw: Vec<(String, Option<String>, String)> = Vec::new();
        let (empty, advance);
        {
            let data = &self.data[..];
            let len = data.len();
            loop {
                while i < len && is_ws(data[i]) {
                    i += 1;
                }
                if i >= len {
                    return Some(Ok(None));
                }
                let is_empty = data[i] == b'/';
                if data[i] == b'>' || (is_empty && i + 1 < len && data[i + 1] == b'>') {
                    if is_empty && i + 1 >= len {
                        return Some(Ok(None));
                    }
                    empty = is_empty;
                    advance = if is_empty { i + 2 } else { i + 1 };
                    break;
                }
                if is_empty {
                    return None;
                }
                let attr_name_start = i;
                while i < len {
                    let b = data[i];
                    if is_ws(b) || b == b'=' {
                        break;
                    }
                    if !is_plain_name_byte(b) {
                        return None;
                    }
                    i += 1;
                }
                if i >= len {
                    return Some(Ok(None));
                }
                if i == attr_name_start {
                    return None;
                }
                let attr_name = &data[attr_name_start..i];
                while i < len && is_ws(data[i]) {
                    i += 1;
                }
                if i >= len {
                    return Some(Ok(None));
                }
                if data[i] != b'=' {
                    return None;
                }
                i += 1;
                while i < len && is_ws(data[i]) {
                    i += 1;
                }
                if i >= len {
                    return Some(Ok(None));
                }
                let quote = data[i];
                if quote != b'"' && quote != b'\'' {
                    return None;
                }
                i += 1;
                let value_start = i;
                while i < len && data[i] != quote {
                    if data[i] == b'<' {
                        return None;
                    }
                    i += 1;
                }
                if i >= len {
                    return Some(Ok(None));
                }
                let attr_name = unsafe { str::from_utf8_unchecked(attr_name) };
                let value = unsafe { str::from_utf8_unchecked(&data[value_start..i]) };
                let (attr_prefix, attr_local) = split_qname(attr_name);
                raw.push((
                    attr_local.to_owned(),
                    attr_prefix.map(|p| p.to_owned()),
                    value.to_owned(),
                ));
                i += 1;
            }
        }

        unsafe { FAST_HITS += 1; }
        // The tag is complete. Mirror the state machine: push a fresh
        // namespace frame, apply this tag's `xmlns` declarations, then resolve
        // the element and attribute prefixes against that frame.
        self.namespaces.push(HashMap::new());

        let mut values: Vec<(String, Option<String>, String)> = Vec::with_capacity(raw.len());
        for (attr_local, attr_prefix, raw_value) in raw {
            let value = match unescape_owned(raw_value) {
                Ok(v) => v,
                Err(_) => {
                    self.namespaces.pop();
                    return Some(Err(ParserError {
                        line: self.line,
                        col: lt_col + (i - lt) as u32,
                        kind: ParserErrorKind::InvalidEntity,
                    }));
                }
            };
            let is_default_xmlns = attr_prefix.is_none() && attr_local == "xmlns";
            let is_prefix_xmlns = attr_prefix.as_deref() == Some("xmlns");
            let last = self.namespaces.last_mut().expect("namespace frame");
            if is_default_xmlns {
                last.insert(String::new(), value.clone());
            } else if is_prefix_xmlns {
                last.insert(attr_local.clone(), value.clone());
            }
            values.push((attr_local, attr_prefix, value));
        }

        let element_ns = match prefix {
            None => self.namespace_for_prefix(""),
            Some(pre) => match self.namespace_for_prefix(pre) {
                None => {
                    self.namespaces.pop();
                    return Some(self.err_at(lt, lt_col, name_end, ParserErrorKind::UnboundNsPrefixInTagName));
                }
                ns => ns,
            },
        };

        let mut map: AttrMap<(String, Option<String>), String> = AttrMap::new();
        if !values.is_empty() {
            map.reserve(values.len());
        }
        for (attr_local, attr_prefix, value) in values {
            let ns = match attr_prefix {
                None => None,
                Some(ref pre) => match self.namespace_for_prefix(pre) {
                    None => {
                        self.namespaces.pop();
                        return Some(Err(ParserError {
                            line: self.line,
                            col: lt_col + (i - lt) as u32,
                            kind: ParserErrorKind::UnboundNsPrefixInAttributeName,
                        }));
                    }
                    ns => ns,
                },
            };
            if map.insert((attr_local, ns), value).is_some() {
                self.namespaces.pop();
                return Some(Err(ParserError {
                    line: self.line,
                    col: lt_col + (i - lt) as u32,
                    kind: ParserErrorKind::DuplicateAttribute,
                }));
            }
        }

        if empty {
            self.namespaces.pop();
            self.queued_event = Some(Event::ElementEnd(EndTag {
                name: local.to_owned(),
                ns: element_ns.clone(),
                prefix: prefix.map(|p| p.to_owned()),
            }));
        }
        self.col = lt_col + (advance - lt) as u32;
        self.pos = advance;
        self.st = State::OutsideTag;
        Some(Ok(Some(Event::ElementStart(StartTag {
            name: local.to_owned(),
            ns: element_ns,
            prefix: prefix.map(|p| p.to_owned()),
            attributes: map,
        }))))
    }

    // Build a ParserError positioned at byte `i` of the pending data, which is
    // `(i - lt)` characters past the column of the '<' that began this tag.
    fn err_at(
        &self,
        lt: usize,
        lt_col: u32,
        i: usize,
        kind: ParserErrorKind,
    ) -> Result<Option<Event>, ParserError> {
        Err(ParserError {
            line: self.line,
            col: lt_col + (i - lt) as u32,
            kind,
        })
    }
}

// If the parser is in a state where a plain run can be consumed, returns the
// index just past the run, the number of line feeds in it, and the column
// after its last line feed (i.e. the number of characters following it, or the
// whole character count when there is none). `None` means the next byte has
// to be looked at individually (either the state is not run-friendly, the run
// is empty, or it would require decoding).
impl Parser {
    #[inline]
    fn plain_run(&self) -> Option<(usize, u32, u32)> {
        // Only states that treat every ordinary byte uniformly can take a run.
        let data = &self.data[self.pos..];
        macro_rules! run {
            ($term:expr) => {{
                let (n, newlines, col_after) = scan_run(data, $term);
                if n == 0 {
                    return None;
                }
                return Some((n + self.pos, newlines, col_after));
            }};
        }
        match self.st {
            State::OutsideTag => run!(is_lt),
            State::InProcessingInstructions => {
                if self.level == 1 {
                    run!(is_q_or_gt)
                } else {
                    run!(is_q)
                }
            }
            State::InTagName | State::InCloseTagName => run!(is_ws_or_tag_end),
            State::InAttrName if self.level == 0 => run!(is_ws_or_eq),
            State::InAttrValue => {
                let d = self.delim.unwrap_or('\0') as u8;
                run!(|b| b == d)
            }
            State::InCDATA if self.level == 0 => run!(is_rbracket),
            State::InComment1 if self.level == 0 => run!(is_dash),
            _ => None,
        }
    }

    // Decodes the character at `pos`, which the caller has established is
    // either a syntactically significant ASCII byte or the first byte of a
    // multi-byte sequence (a run would have consumed anything else), and
    // advances past it.
    #[inline]
    fn decode_char(&mut self, b: u8) -> char {
        if b < 0x80 {
            return b as char;
        }
        // `pos` already points past `b`; find the start of the UTF-8 sequence
        // that contains it and decode the whole sequence.
        let mut idx = self.pos - 1;
        while idx > 0 && self.data[idx] & 0xC0 == 0x80 {
            idx -= 1;
        }
        let end = (idx + 4).min(self.data.len());
        match str::from_utf8(&self.data[idx..end]) {
            Ok(s) => {
                let c = s.chars().next().unwrap_or(char::REPLACEMENT_CHARACTER);
                self.pos = idx + c.len_utf8();
                c
            }
            Err(e) => {
                let n = e.valid_up_to();
                let c = str::from_utf8(&self.data[idx..idx + n])
                    .ok()
                    .and_then(|s| s.chars().next())
                    .unwrap_or(char::REPLACEMENT_CHARACTER);
                self.pos = idx + c.len_utf8();
                c
            }
        }
    }
}

// Returns the length of the run prefix of `data`, the number of line feeds in
// it, and the column after the last line feed (or the character count when
// the run has none). `term` recognizes the bytes that end the run.
#[inline]
fn scan_run<F: Fn(u8) -> bool>(data: &[u8], term: F) -> (usize, u32, u32) {
    let mut i = 0;
    let mut newlines = 0u32;
    let mut col_after = 0u32;
    while i < data.len() {
        let b = data[i];
        if term(b) {
            break;
        }
        if b == b'\n' {
            newlines += 1;
            col_after = 0;
        } else if b & 0xC0 != 0x80 {
            // Continuation bytes belong to the preceding character.
            col_after += 1;
        }
        i += 1;
    }
    (i, newlines, col_after)
}

// Number of U+000A bytes in `data`.
#[inline]
fn count_newlines(data: &[u8]) -> u32 {
    let mut n = 0u32;
    for &b in data {
        n += (b == b'\n') as u32;
    }
    n
}

// Number of characters in `data`, i.e. bytes that are not UTF-8 continuation
// bytes.
#[inline]
fn count_chars(data: &[u8]) -> u32 {
    let mut n = 0u32;
    let mut chunks = data.chunks_exact(8);
    for c in &mut chunks {
        let v = u64::from_le_bytes([c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7]]);
        // High bits of each byte: 1 for continuation bytes (10xxxxxx), 0 for
        // every byte that starts a character.
        let cont = v & 0x8080_8080_8080_8080;
        n += 8 - (cont.count_ones() as u32);
    }
    for &b in chunks.remainder() {
        n += (b & 0xC0 != 0x80) as u32;
    }
    n
}

// Bytes allowed in the simple whole-tag scanner's names: ASCII, excluding
// whitespace and the structural characters. Non-ASCII bytes and anything the
// state machine could treat specially force a fallback.
#[inline]
fn is_plain_name_byte(b: u8) -> bool {
    b != b'<' && b != b'>' && b != b'/' && b != b'=' && b.is_ascii() && !is_ws(b)
}

// Splits a QName into optional prefix and local part.
#[inline]
fn split_qname(name: &str) -> (Option<&str>, &str) {
    match name.find(':') {
        Some(i) => (Some(&name[..i]), &name[i + 1..]),
        None => (None, name),
    }
}

#[inline]
fn is_ws(b: u8) -> bool {
    matches!(b, b' ' | b'\t' | b'\r' | b'\n')
}

#[inline]
fn is_ws_or_tag_end(b: u8) -> bool {
    is_ws(b) || b == b'>' || b == b'/'
}

#[inline]
fn is_ws_or_eq(b: u8) -> bool {
    is_ws(b) || b == b'='
}

#[inline]
fn is_lt(b: u8) -> bool {
    b == b'<'
}

#[inline]
fn is_q(b: u8) -> bool {
    b == b'?'
}

#[inline]
fn is_q_or_gt(b: u8) -> bool {
    b == b'?' || b == b'>'
}

#[inline]
fn is_rbracket(b: u8) -> bool {
    b == b']'
}

#[inline]
fn is_dash(b: u8) -> bool {
    b == b'-'
}

// Bytes that are terminator/structural in at least one run-friendly state.
// Any other byte is ordinary data there, so it can never begin a run.
#[inline]
fn run_maybe_starts(b: u8) -> bool {
    matches!(
        b,
        b'<' | b'>' | b'/' | b'=' | b'?' | b']' | b'-' | b' ' | b'\t' | b'\r' | b'\n'
    )
}

// Parse a QName to get Prefix and LocalPart
#[inline]
fn parse_qname(mut qname: String) -> (Option<String>, String) {
    if let Some(i) = qname.find(':') {
        let local = qname.split_off(i + 1);
        qname.pop();
        (Some(qname), local)
    } else {
        (None, qname)
    }
}

fn unescape_owned(input: String) -> Result<String, String> {
    match input.find('&') {
        None => Ok(input),
        Some(_) => unescape_in_place(input),
    }
}

// Equivalent to `crate::unescape`, but decodes within the input's own
// allocation: every escape sequence is replaced by a strictly shorter
// character sequence (or, for numeric references, by at most four bytes), and
// the reader is always ahead of the writer, so compacting in place is safe.
//
// Like `crate::unescape`, the input is considered as segments separated by
// '&'; entity syntax is only interpreted within such a segment, and a segment
// without a terminating ';' is an error.
fn unescape_in_place(mut s: String) -> Result<String, String> {
    let len = s.len();
    // The input is valid UTF-8; work on the raw bytes of its buffer.
    let bytes = unsafe { s.as_bytes_mut() };
    let mut read = 0usize;
    let mut write = 0usize;
    while read < len {
        if bytes[read] != b'&' {
            bytes[write] = bytes[read];
            write += 1;
            read += 1;
            continue;
        }
        // The entity segment runs to the next '&' (or the end of the input).
        let seg_start = read + 1;
        let seg_end = bytes[seg_start..]
            .iter()
            .position(|&b| b == b'&')
            .map_or(len, |off| seg_start + off);
        let semi = match bytes[seg_start..seg_end]
            .iter()
            .position(|&b| b == b';')
        {
            Some(off) => seg_start + off,
            None => {
                return Err(format!("&{}", unsafe {
                    str::from_utf8_unchecked(&bytes[seg_start..seg_end])
                }));
            }
        };
        let ent = unsafe { str::from_utf8_unchecked(&bytes[seg_start..semi]) };
        let mut decoded: [u8; 4] = [0; 4];
        let decoded_len = match ent {
            "quot" => {
                decoded[0] = b'"';
                1
            }
            "apos" => {
                decoded[0] = b'\'';
                1
            }
            "gt" => {
                decoded[0] = b'>';
                1
            }
            "lt" => {
                decoded[0] = b'<';
                1
            }
            "amp" => {
                decoded[0] = b'&';
                1
            }
            ent => {
                let code = if let Some(hex) = ent.strip_prefix("#x") {
                    u32::from_str_radix(hex, 16).ok()
                } else if let Some(dec) = ent.strip_prefix('#') {
                    u32::from_str_radix(dec, 10).ok()
                } else {
                    None
                };
                match code.and_then(char::from_u32) {
                    Some(c) => c.encode_utf8(&mut decoded).len(),
                    None => return Err(format!("&{};", ent)),
                }
            }
        };
        bytes[write..write + decoded_len].copy_from_slice(&decoded[..decoded_len]);
        write += decoded_len;
        read = semi + 1;
    }
    // The output consists solely of complete characters (copied raw input
    // bytes or encoded `char`s), so `write` is a character boundary.
    unsafe { s.as_mut_vec().set_len(write) };
    Ok(s)
}

impl Parser {
    // Get the namespace currently bound to a prefix.
    // Bindings are stored as a stack of HashMaps, we start searching in the top most HashMap
    // and traverse down until the prefix is found.
    fn namespace_for_prefix(&self, prefix: &str) -> Option<String> {
        // Fully qualified names are the common case; resolve the default
        // namespace straight from the top frame instead of walking the stack.
        if prefix.is_empty() {
            if let Some(namespace) = self.namespaces.last().and_then(|ns| ns.get("")) {
                return if namespace.is_empty() {
                    None
                } else {
                    Some(namespace.clone())
                };
            }
        }
        for ns in self.namespaces.iter().rev() {
            if let Some(namespace) = ns.get(prefix) {
                if namespace.is_empty() {
                    return None;
                }
                return Some(namespace.clone());
            }
        }
        None
    }

    fn take_buf(&mut self) -> String {
        // The pending bytes are always valid UTF-8, so the unchecked
        // conversion is sound. `split_off(0)` leaves `self.buf` with its
        // capacity intact, so repeated names/values/text runs reuse the same
        // allocation chain instead of growing a fresh buffer every time.
        let bytes = self.buf.split_off(0);
        unsafe { String::from_utf8_unchecked(bytes) }
    }

    #[inline]
    fn buf_push(&mut self, c: char) {
        if (c as u32) < 0x80 {
            self.buf.push(c as u8);
        } else {
            let mut tmp = [0u8; 4];
            self.buf.extend_from_slice(c.encode_utf8(&mut tmp).as_bytes());
        }
    }

    fn error(&self, kind: ParserErrorKind) -> Result<(), ParserError> {
        Err(ParserError {
            line: self.line,
            col: self.col,
            kind,
        })
    }

    #[inline]
    fn parse_character(&mut self, c: char) -> Result<(), ParserError> {
        // println(fmt!("Now in state: %?", self.st));
        match self.st {
            State::OutsideTag => self.outside_tag(c),
            State::TagOpened => self.tag_opened(c),
            State::InProcessingInstructions => self.in_processing_instructions(c),
            State::InTagName => self.in_tag_name(c),
            State::InCloseTagName => self.in_close_tag_name(c),
            State::InTag => self.in_tag(c),
            State::InAttrName => self.in_attr_name(c),
            State::InAttrValue => self.in_attr_value(c),
            State::ExpectDelimiter => self.expect_delimiter(c),
            State::ExpectClose => self.expect_close(c),
            State::ExpectSpaceOrClose => self.expect_space_or_close(c),
            State::InExclamationMark => self.in_exclamation_mark(c),
            State::InCDATAOpening => self.in_cdata_opening(c),
            State::InCDATA => self.in_cdata(c),
            State::InCommentOpening => self.in_comment_opening(c),
            State::InComment1 => self.in_comment1(c),
            State::InComment2 => self.in_comment2(c),
            State::InDoctype => self.in_doctype(c),
        }
    }

    // Outside any tag, or other construct
    // '<' => TagOpened, producing Event::Characters
    #[inline]
    fn outside_tag(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '<' if self.buf.is_empty() => self.st = State::TagOpened,
            '<' => {
                self.st = State::TagOpened;
                let buf = match unescape_owned(self.take_buf()) {
                    Ok(unescaped) => unescaped,
                    Err(_) => return self.error(ParserErrorKind::InvalidEntity),
                };
                self.pending_event = Some(Event::Characters(buf));
                return Ok(());
            }
            _ => self.buf_push(c),
        }
        Ok(())
    }

    // Character following a '<', starting a tag or other construct
    // '?' => InProcessingInstructions
    // '!' => InExclamationMark
    // '/' => InCloseTagName
    //  _  => InTagName
    #[inline(always)]
    fn tag_opened(&mut self, c: char) -> Result<(), ParserError> {
        self.st = match c {
            '?' => State::InProcessingInstructions,
            '!' => State::InExclamationMark,
            '/' => State::InCloseTagName,
            _ => {
                self.buf_push(c);
                State::InTagName
            }
        };
        Ok(())
    }

    // Inside a processing instruction
    // '?' '>' => OutsideTag, producing PI
    #[inline(never)]
    fn in_processing_instructions(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '?' => {
                self.level = 1;
                self.buf_push(c);
            }
            '>' if self.level == 1 => {
                self.level = 0;
                self.st = State::OutsideTag;
                let _ = self.buf.pop();
                let buf = self.take_buf();
                self.pending_event = Some(Event::PI(buf));
                return Ok(());
            }
            _ => self.buf_push(c),
        }
        Ok(())
    }

    // Inside a tag name (opening tag)
    // '/' => ExpectClose, producing Event::ElementStart
    // '>' => OutsideTag, producing Event::ElementStart
    // ' ' or '\t' or '\r' or '\n' => InTag
    #[inline(always)]
    fn in_tag_name(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '/' | '>' => {
                let (prefix, name) = parse_qname(self.take_buf());
                let ns = match prefix {
                    None => self.namespace_for_prefix(""),
                    Some(ref pre) => match self.namespace_for_prefix(pre) {
                        None => return self.error(ParserErrorKind::UnboundNsPrefixInTagName),
                        ns => ns,
                    },
                };

                self.namespaces.push(HashMap::new());
                self.st = if c == '/' {
                    self.name = Some((prefix.clone(), name.clone()));
                    State::ExpectClose
                } else {
                    State::OutsideTag
                };

                self.pending_event = Some(Event::ElementStart(StartTag {
                    name,
                    ns,
                    prefix,
                    attributes: AttrMap::new(),
                }));
                return Ok(());
            }
            ' ' | '\t' | '\r' | '\n' => {
                self.namespaces.push(HashMap::new());
                self.name = Some(parse_qname(self.take_buf()));
                self.st = State::InTag;
            }
            _ => self.buf_push(c),
        }
        Ok(())
    }

    // Inside a tag name (closing tag)
    // '>' => OutsideTag, producing ElementEnd
    // ' ' or '\t' or '\r' or '\n' => ExpectSpaceOrClose, producing ElementEnd
    #[inline(always)]
    fn in_close_tag_name(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            ' ' | '\t' | '\r' | '\n' | '>' => {
                let (prefix, name) = parse_qname(self.take_buf());

                let ns = match prefix {
                    None => self.namespace_for_prefix(""),
                    Some(ref pre) => match self.namespace_for_prefix(pre) {
                        None => return self.error(ParserErrorKind::UnboundNsPrefixInTagName),
                        ns => ns,
                    },
                };

                self.namespaces.pop();
                self.st = if c == '>' {
                    State::OutsideTag
                } else {
                    State::ExpectSpaceOrClose
                };

                self.pending_event = Some(Event::ElementEnd(EndTag { name, ns, prefix }));
                Ok(())
            }
            _ => {
                self.buf_push(c);
                Ok(())
            }
        }
    }

    // Inside a tag, parsing attributes
    // '/' => ExpectClose, producing StartTag
    // '>' => OutsideTag, producing StartTag
    // ' ' or '\t' or '\r' or '\n' => InAttrName
    #[inline(always)]
    fn in_tag(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '/' | '>' => {
                // Drain the staged attributes, keeping the vector's capacity so
                // the next element does not have to grow it again.
                let mut attributes = mem::replace(&mut self.attributes, Vec::new());
                let attributes_len = attributes.len();
                let (prefix, name) = self
                    .name
                    .take()
                    .expect("Internal error: No element name set");
                let ns = match prefix {
                    None => self.namespace_for_prefix(""),
                    Some(ref pre) => match self.namespace_for_prefix(pre) {
                        None => return self.error(ParserErrorKind::UnboundNsPrefixInTagName),
                        ns => ns,
                    },
                };

                let mut attributes_map: AttrMap<(String, Option<String>), String> = AttrMap::new();
                if attributes_len != 0 {
                    attributes_map.reserve(attributes_len);
                }

                // At this point attribute namespaces are really just prefixes,
                // map them to the actual namespace
                for (name, ns, value) in attributes.drain(..) {
                    let ns = match ns {
                        None => None,
                        Some(ref prefix) => match self.namespace_for_prefix(prefix) {
                            None => {
                                return self.error(ParserErrorKind::UnboundNsPrefixInAttributeName)
                            }
                            ns => ns,
                        },
                    };
                    if attributes_map.insert((name, ns), value).is_some() {
                        return self.error(ParserErrorKind::DuplicateAttribute);
                    }
                }

                self.st = if c == '/' {
                    self.name = Some((prefix.clone(), name.clone()));
                    State::ExpectClose
                } else {
                    State::OutsideTag
                };

                self.pending_event = Some(Event::ElementStart(StartTag {
                    name,
                    ns,
                    prefix,
                    attributes: attributes_map,
                }));
                return Ok(());
            }
            ' ' | '\t' | '\r' | '\n' => (),
            _ => {
                self.buf_push(c);
                self.st = State::InAttrName;
            }
        }
        Ok(())
    }

    // Inside an attribute name
    // '=' => ExpectDelimiter
    #[inline]
    fn in_attr_name(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '=' => {
                self.level = 0;
                self.attr = Some(parse_qname(self.take_buf()));
                self.st = State::ExpectDelimiter;
            }
            ' ' | '\t' | '\r' | '\n' => self.level = 1,
            _ if self.level == 0 => self.buf_push(c),
            _ => return self.error(ParserErrorKind::SpaceInAttributeName),
        }
        Ok(())
    }

    // Inside an attribute value
    // delimiter => InTag, adds attribute
    #[inline]
    fn in_attr_value(&mut self, c: char) -> Result<(), ParserError> {
        if c == self
            .delim
            .expect("Internal error: In attribute value, but no delimiter set")
        {
            self.delim = None;
            self.st = State::InTag;
            let attr = self.attr.take();
            let (prefix, name) =
                attr.expect("Internal error: In attribute value, but no attribute name set");
            let value = match unescape_owned(self.take_buf()) {
                Ok(unescaped) => unescaped,
                Err(_) => return self.error(ParserErrorKind::InvalidEntity),
            };

            // Bind `xmlns`/`xmlns:prefix` before the value moves into the
            // attribute list; a clone would be needed if we did it afterwards.
            let last = self
                .namespaces
                .last_mut()
                .expect("Internal error: Empty namespace stack");
            match prefix {
                None if name == "xmlns" => {
                    last.insert(String::new(), value.clone());
                }
                Some(ref prefix) if prefix == "xmlns" => {
                    last.insert(name.clone(), value.clone());
                }
                _ => (),
            }

            self.attributes.push((name, prefix, value));
        } else {
            self.buf_push(c);
        }
        Ok(())
    }

    // Looking for an attribute value delimiter
    // '"' or '\'' => InAttrValue, sets delimiter
    #[inline(never)]
    fn expect_delimiter(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '"' | '\'' => {
                self.delim = Some(c);
                self.st = State::InAttrValue;
            }
            ' ' | '\t' | '\r' | '\n' => (),
            _ => return self.error(ParserErrorKind::UndelimitedAttribute),
        }
        Ok(())
    }

    // Expect closing '>' of an empty-element tag (no whitespace allowed)
    // '>' => OutsideTag
    #[inline]
    fn expect_close(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            '>' => {
                self.st = State::OutsideTag;
                let (prefix, name) = self
                    .name
                    .take()
                    .expect("Internal error: No element name set");
                let ns = match prefix {
                    None => self.namespace_for_prefix(""),
                    Some(ref pre) => match self.namespace_for_prefix(pre) {
                        None => return self.error(ParserErrorKind::UnboundNsPrefixInTagName),
                        ns => ns,
                    },
                };
                self.namespaces.pop();
                self.pending_event = Some(Event::ElementEnd(EndTag { name, ns, prefix }));
            Ok(())
            }
            _ => self.error(ParserErrorKind::ExpectedTagClose),
        }
    }

    // Expect closing '>' of a start tag
    // '>' => OutsideTag
    #[inline]
    fn expect_space_or_close(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            ' ' | '\t' | '\r' | '\n' => Ok(()),
            '>' => {
                self.st = State::OutsideTag;
                Ok(())
            }
            _ => self.error(ParserErrorKind::ExpectedLwsOrTagClose),
        }
    }

    // After an '!' trying to determine the type of the following construct
    // '-' => InCommentOpening
    // '[' => InCDATAOpening
    // 'D' => InDoctype
    #[inline(never)]
    fn in_exclamation_mark(&mut self, c: char) -> Result<(), ParserError> {
        self.st = match c {
            '-' => State::InCommentOpening,
            '[' => State::InCDATAOpening,
            'D' => State::InDoctype,
            _ => return self.error(ParserErrorKind::MalformedXml),
        };
        Ok(())
    }

    // Opening sequence of Event::CDATA
    // 'C' 'D' 'A' 'T' 'A' '[' => InCDATA
    #[inline(never)]
    fn in_cdata_opening(&mut self, c: char) -> Result<(), ParserError> {
        static CDATA_PATTERN: [char; 6] = ['C', 'D', 'A', 'T', 'A', '['];
        if c == CDATA_PATTERN[self.level as usize] {
            self.level += 1;
        } else {
            return self.error(ParserErrorKind::InvalidCdataStart);
        }

        if self.level == 6 {
            self.level = 0;
            self.st = State::InCDATA;
        }
        Ok(())
    }

    // Inside CDATA
    // ']' ']' '>' => OutsideTag, producing Event::CDATA
    #[inline(never)]
    fn in_cdata(&mut self, c: char) -> Result<(), ParserError> {
        match c {
            ']' => {
                self.buf_push(c);
                self.level += 1;
            }
            '>' if self.level >= 2 => {
                self.st = State::OutsideTag;
                self.level = 0;
                let len = self.buf.len();
                self.buf.truncate(len - 2);
                let buf = self.take_buf();
                self.pending_event = Some(Event::CDATA(buf));
                return Ok(());
            }
            _ => {
                self.buf_push(c);
                self.level = 0;
            }
        }
        Ok(())
    }

    // Opening sequence of a comment
    // '-' => InComment1
    #[inline(never)]
    fn in_comment_opening(&mut self, c: char) -> Result<(), ParserError> {
        if c == '-' {
            self.st = State::InComment1;
            self.level = 0;
            Ok(())
        } else {
            self.error(ParserErrorKind::InvalidCommentStart)
        }
    }

    // Inside a comment
    // '-' '-' => InComment2
    #[inline(never)]
    fn in_comment1(&mut self, c: char) -> Result<(), ParserError> {
        if c == '-' {
            self.level += 1;
        } else {
            self.level = 0;
        }

        if self.level == 2 {
            self.level = 0;
            self.st = State::InComment2;
        }

        self.buf_push(c);

        Ok(())
    }

    // Closing a comment
    // '>' => OutsideTag, producing Comment
    #[inline(never)]
    fn in_comment2(&mut self, c: char) -> Result<(), ParserError> {
        if c != '>' {
            self.error(ParserErrorKind::InvalidCommentContent)
        } else {
            self.st = State::OutsideTag;
            let len = self.buf.len();
            self.buf.truncate(len - 2);
            let buf = self.take_buf();
            self.pending_event = Some(Event::Comment(buf));
            Ok(())
        }
    }

    // Inside a doctype
    // '>' after appropriate opening => OutsideTag
    #[inline(never)]
    fn in_doctype(&mut self, c: char) -> Result<(), ParserError> {
        static DOCTYPE_PATTERN: [char; 6] = ['O', 'C', 'T', 'Y', 'P', 'E'];
        match self.level {
            0..=5 => {
                if c == DOCTYPE_PATTERN[self.level as usize] {
                    self.level += 1;
                } else {
                    return self.error(ParserErrorKind::InvalidDoctype);
                }
            }
            6 => {
                match c {
                    ' ' | '\t' | '\r' | '\n' => (),
                    _ => return self.error(ParserErrorKind::InvalidDoctype),
                }
                self.level += 1;
            }
            _ if c == '>' => {
                self.level = 0;
                self.st = State::OutsideTag;
            }
            _ => (),
        }
        Ok(())
    }
}

#[cfg(test)]
mod parser_tests {
    use super::Parser;
    use crate::{AttrMap, EndTag, Event, ParserError, StartTag};

    #[test]
    fn test_start_tag() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<a>");
        for event in p {
            i += 1;
            assert_eq!(
                event,
                Ok(Event::ElementStart(StartTag {
                    name: "a".to_owned(),
                    ns: None,
                    prefix: None,
                    attributes: AttrMap::new()
                })),
            );
        }
        assert_eq!(i, 1u8);
    }

    #[test]
    fn test_end_tag() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("</a>");
        for event in p {
            i += 1;
            assert_eq!(
                event,
                Ok(Event::ElementEnd(EndTag {
                    name: "a".to_owned(),
                    ns: None,
                    prefix: None
                })),
            );
        }
        assert_eq!(i, 1u8);
    }

    #[test]
    fn test_self_closing_with_space() {
        let mut p = Parser::new();
        p.feed_str("<register />");

        let v: Vec<Result<Event, ParserError>> = p.collect();
        assert_eq!(
            v,
            vec![
                Ok(Event::ElementStart(StartTag {
                    name: "register".to_owned(),
                    ns: None,
                    prefix: None,
                    attributes: AttrMap::new()
                })),
                Ok(Event::ElementEnd(EndTag {
                    name: "register".to_owned(),
                    ns: None,
                    prefix: None,
                }))
            ],
        );
    }

    #[test]
    fn test_self_closing_without_space() {
        let mut p = Parser::new();
        p.feed_str("<register/>");

        let v: Vec<Result<Event, ParserError>> = p.collect();
        assert_eq!(
            v,
            vec![
                Ok(Event::ElementStart(StartTag {
                    name: "register".to_owned(),
                    ns: None,
                    prefix: None,
                    attributes: AttrMap::new()
                })),
                Ok(Event::ElementEnd(EndTag {
                    name: "register".to_owned(),
                    ns: None,
                    prefix: None,
                }))
            ],
        );
    }

    #[test]
    fn test_self_closing_namespace() {
        let mut p = Parser::new();
        p.feed_str("<foo:a xmlns:foo='urn:foo'/>");

        let v: Vec<Result<Event, ParserError>> = p.collect();
        let mut attr: AttrMap<(String, Option<String>), String> = AttrMap::new();
        attr.insert(
            (
                "foo".to_owned(),
                Some("http://www.w3.org/2000/xmlns/".to_owned()),
            ),
            "urn:foo".to_owned(),
        );
        assert_eq!(
            v,
            vec![
                Ok(Event::ElementStart(StartTag {
                    name: "a".to_owned(),
                    ns: Some("urn:foo".to_owned()),
                    prefix: Some("foo".to_owned()),
                    attributes: attr,
                })),
                Ok(Event::ElementEnd(EndTag {
                    name: "a".to_owned(),
                    ns: Some("urn:foo".to_owned()),
                    prefix: Some("foo".to_owned()),
                }))
            ],
        );
    }

    #[test]
    fn test_pi() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<?xml version='1.0' encoding='utf-8'?>");
        for event in p {
            i += 1;
            assert_eq!(
                event,
                Ok(Event::PI("xml version='1.0' encoding='utf-8'".to_owned())),
            );
        }
        assert_eq!(i, 1u8);
    }

    #[test]
    fn test_comment() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<!--Nothing to see-->");
        for event in p {
            i += 1;
            assert_eq!(event, Ok(Event::Comment("Nothing to see".to_owned())));
        }
        assert_eq!(i, 1u8);
    }
    #[test]
    fn test_cdata() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<![CDATA[<html><head><title>x</title></head><body/></html>]]>");
        for event in p {
            i += 1;
            assert_eq!(
                event,
                Ok(Event::CDATA(
                    "<html><head><title>x</title></head><body/></html>".to_owned()
                )),
            );
        }
        assert_eq!(i, 1u8);
    }

    #[test]
    fn test_characters() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<text>Hello World, it&apos;s a nice day</text>");
        for event in p {
            i += 1;
            if i == 2 {
                assert_eq!(
                    event,
                    Ok(Event::Characters("Hello World, it's a nice day".to_owned())),
                );
            }
        }
        assert_eq!(i, 3u8);
    }

    #[test]
    fn test_doctype() {
        let mut p = Parser::new();
        let mut i = 0u8;
        p.feed_str("<!DOCTYPE html>");
        for _ in p {
            i += 1;
        }
        assert_eq!(i, 0u8);
    }

    #[test]
    #[cfg(feature = "ordered_attrs")]
    fn test_attribute_order() {
        let input = "<a href='/' title='Home' target='_blank'>";
        let expected_attributes = vec![
            (("href".to_owned(), None), "/".to_owned()),
            (("title".to_owned(), None), "Home".to_owned()),
            (("target".to_owned(), None), "_blank".to_owned()),
        ];

        // Run this 5 times to make it unlikely this test succeeds at random
        for _ in 0..5 {
            let mut p = Parser::new();
            p.feed_str(input);
            if let Some(Ok(Event::ElementStart(tag))) = p.next() {
                for (expected, actual) in expected_attributes.iter().zip(tag.attributes) {
                    assert_eq!(expected, &actual);
                }
            } else {
                panic!("Missing ElementStart event");
            }
            assert!(p.next().is_none());
        }
    }

    #[test]
    fn test_unescape_in_place_matches_public_unescape() {
        let cases = [
            "", "plain", "a&b", "&amp;", "&&", "&amp;&nbsp;", "&&amp;", "abc&", "&;",
            "&#x201c;", "&#65;", "&#0;", "&#x110000;", "&quot;&apos;&gt;&lt;&amp;",
            "&#x1F600;x", "&foo_bar;", "&######;", "x&amp;y&amp;z", "&&amp;&lt;",
            "&#x1F600;&#x1F600;&#x1F600;", "&#10;&#13;&#9;", "&#x10FFFF;",
            "&#xFFFFFFFF;", "&#-1;", "&#x;", "&#;", "&", "&a;b&c;", "&#x0041;",
            "&#000065;", "日本語&amp;😀&#x1F600;",
        ];
        for &c in &cases {
            let expected = crate::unescape(c);
            let actual = super::unescape_owned(c.to_owned());
            assert_eq!(actual, expected, "unescape mismatch for {:?}", c);
        }
    }

    // Feeds `input` in pieces of `chunks` bytes (the last piece may be shorter)
    // and returns all events.
    fn feed_in_chunks(input: &[u8], chunk: usize) -> Vec<Result<Event, ParserError>> {
        let mut p = Parser::new();
        let mut pos = 0;
        while pos < input.len() {
            let end = (pos + chunk).min(input.len());
            p.feed_bytes(&input[pos..end]);
            pos = end;
        }
        p.collect()
    }

    fn check_split_invariance(input: &[u8]) {
        let whole = feed_in_chunks(input, input.len().max(1));
        for &chunk in &[1usize, 2, 3, 5, 7, 13, 64, 4096] {
            assert_eq!(
                feed_in_chunks(input, chunk),
                whole,
                "splitting at {} bytes changed the events for {:?}",
                chunk,
                String::from_utf8_lossy(input),
            );
        }
        // A byte-wise split must be the same as feeding it as a string, too.
        if let Ok(s) = str::from_utf8(input) {
            let mut p = Parser::new();
            p.feed_str(s);
            assert_eq!(p.collect::<Vec<_>>(), whole);
        }
    }

    #[test]
    fn test_split_invariance_utf8_and_entities() {
        check_split_invariance(
            "<a xmlns='urn:x' x:a='日本語 😀 &amp; &#x1F600;'>\
             naïve 𐍈 𝄞 <b>会话 &#10;</b><![CDATA[🐉]]></a>"
                .as_bytes(),
        );
    }

    #[test]
    fn test_split_invariance_invalid_utf8() {
        // Truncated and outright invalid sequences must produce the same
        // replacement characters regardless of where the bytes are split.
        check_split_invariance(b"<a>ok \xff\xff</a>");
        check_split_invariance(b"<a>\xe0\x80\x80 tail</a>");
        check_split_invariance(b"<a>tail \xf0\x9f</a>");
        check_split_invariance(b"<a>\xc3</a>");
    }

    #[test]
    fn test_split_invariance_errors() {
        // The error kind and position must be identical for every split, and
        // nothing is emitted after the error.
        check_split_invariance(b"<a>\n<b>\n<c:d/>\n</a>");
        check_split_invariance(b"<a>ok</a><b:c/>");
        check_split_invariance(b"<a x='1' x='2'/>");
        check_split_invariance(b"<a>&nbsp;</a>");
        check_split_invariance("<a>日本語😀</a>\n<c:d/>".as_bytes());
    }

    #[test]
    fn test_no_events_after_error() {
        let mut p = Parser::new();
        p.feed_str("<a><b:c/><d/>");
        let events: Vec<_> = p.by_ref().collect();
        assert_eq!(events.len(), 2);
        assert_eq!(events[0], Ok(Event::ElementStart(StartTag {
            name: "a".to_owned(),
            ns: None,
            prefix: None,
            attributes: AttrMap::new(),
        })));
        assert!(events[1].is_err());
        assert!(p.next().is_none());
    }

    #[test]
    fn test_feed_str_and_bytes_interleaved() {
        let mut p = Parser::new();
        p.feed_str("<a x='語");
        p.feed_bytes(b"\xe6\x9c");
        p.feed_bytes(b"\xac' y='&#x1F600;'>");
        p.feed_str("text</a>");
        let events: Vec<_> = p.collect();
        assert_eq!(events.len(), 3);
        match &events[0] {
            Ok(Event::ElementStart(tag)) => {
                assert_eq!(tag.name, "a");
                assert_eq!(
                    tag.attributes.get(&("x".to_owned(), None)).map(|s| &s[..]),
                    Some("語本")
                );
                assert_eq!(
                    tag.attributes.get(&("y".to_owned(), None)).map(|s| &s[..]),
                    Some("😀")
                );
            }
            other => panic!("unexpected event: {:?}", other),
        }
    }
}

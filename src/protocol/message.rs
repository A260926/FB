use super::frame::{CloseFrame, Frame};
use crate::{
    error::{CapacityError, Error, Result},
    protocol::frame::Utf8Bytes,
};
use std::{fmt, result::Result as StdResult, str};

/// Incremental UTF-8 validator for fragmented text messages.
///
/// Every fragment is checked as soon as it arrives, so invalid text is rejected
/// on the frame that contains the bad bytes instead of waiting for the final
/// frame. A UTF-8 code point may be cut at a fragment boundary; the at most
/// three bytes of an incomplete trailing sequence are carried into the next
/// `feed` call and prepended to the next fragment before validation.
#[derive(Debug, Default)]
struct TextValidator {
    /// Incomplete suffix carried over from the previous fragment (at most
    /// three bytes, since a full UTF-8 sequence is at most four bytes).
    pending: Vec<u8>,
}

impl TextValidator {
    /// Validate the bytes of one fragment.
    ///
    /// Returns [`Error::Utf8`] as soon as an invalid byte sequence is found in
    /// this fragment (including a sequence that only becomes invalid once the
    /// carried suffix is combined with the new bytes).
    fn feed(&mut self, chunk: &[u8]) -> Result<()> {
        if self.pending.is_empty() {
            return Self::validate(chunk, &mut self.pending);
        }

        // Resolve the carried partial sequence together with the new fragment.
        // The carried part is at most three bytes, so this copy stays tiny even
        // for large fragments; the previously validated prefix is not re-read.
        let mut combined = Vec::with_capacity(self.pending.len() + chunk.len());
        combined.extend_from_slice(&self.pending);
        combined.extend_from_slice(chunk);
        self.pending.clear();
        Self::validate(&combined, &mut self.pending)
    }

    /// Validate `data`, keeping an incomplete trailing sequence in `pending`.
    fn validate(data: &[u8], pending: &mut Vec<u8>) -> Result<()> {
        match str::from_utf8(data) {
            Ok(_) => {
                pending.clear();
                Ok(())
            }
            Err(error) => {
                let valid_up_to = error.valid_up_to();
                match error.error_len() {
                    Some(invalid_len) => {
                        let invalid = &data[valid_up_to..valid_up_to + invalid_len];
                        Err(Error::Utf8(format!(
                            "invalid UTF-8 sequence {invalid:02x?} after {valid_up_to} valid bytes"
                        )))
                    }
                    None => {
                        // The input ends in the middle of a multi-byte sequence;
                        // carry those bytes to the next fragment.
                        pending.clear();
                        pending.extend_from_slice(&data[valid_up_to..]);
                        Ok(())
                    }
                }
            }
        }
    }

    /// Check that no code point is left unfinished at the end of the message.
    fn finish(&self) -> Result<()> {
        if !self.pending.is_empty() {
            let tail = &self.pending;
            return Err(Error::Utf8(format!(
                "incomplete UTF-8 sequence {tail:02x?} at end of message"
            )));
        }
        Ok(())
    }
}

use bytes::{Bytes, BytesMut};

/// A struct representing the incomplete message.
///
/// All fragment payloads are appended to one contiguous buffer. Keeping a
/// single allocation (rather than one `Bytes` per fragment plus a final join
/// copy) keeps the peak heap usage close to the message size.
#[derive(Debug)]
pub struct IncompleteMessage {
    buffer: BytesMut,
    len: usize,
    /// `Some` for text messages.
    utf8: Option<TextValidator>,
}

impl IncompleteMessage {
    /// Create new.
    pub fn new(message_type: MessageType) -> Self {
        IncompleteMessage {
            buffer: BytesMut::new(),
            len: 0,
            utf8: match message_type {
                MessageType::Binary => None,
                MessageType::Text => Some(TextValidator::default()),
            },
        }
    }

    /// Get the current filled size of the buffer.
    pub fn len(&self) -> usize {
        self.len
    }

    /// Add a received fragment payload to an existing message.
    pub fn extend(&mut self, tail: Bytes, size_limit: Option<usize>) -> Result<()> {
        // Always have a max size. This ensures an error in case of concatenating two buffers
        // of more than `usize::max_value()` bytes in total.
        let max_size = size_limit.unwrap_or(usize::MAX);
        let my_size = self.len();
        let portion_size = tail.len();
        // Be careful about integer overflows here.
        if my_size > max_size || portion_size > max_size - my_size {
            return Err(Error::Capacity(CapacityError::MessageTooLong {
                size: my_size + portion_size,
                max_size,
            }));
        }

        // Validate before touching the accumulation buffer so a bad fragment
        // is reported immediately and the message state stays consistent.
        if let Some(utf8) = self.utf8.as_mut() {
            utf8.feed(&tail)?;
        }
        self.buffer.extend_from_slice(&tail);
        self.len += portion_size;
        Ok(())
    }

    /// Convert an incomplete message into a complete one.
    pub fn complete(self) -> Result<Message> {
        if let Some(utf8) = &self.utf8 {
            utf8.finish()?;
        }
        let joined = self.buffer.freeze();
        match self.utf8 {
            None => Ok(Message::Binary(joined)),
            // SAFETY: every fragment went through the incremental validator and
            // `finish` rejected any unfinished trailing sequence.
            Some(_) => Ok(Message::Text(unsafe { Utf8Bytes::from_bytes_unchecked(joined) })),
        }
    }
}

/// The type of incomplete message.
pub enum MessageType {
    Text,
    Binary,
}

/// An enum representing the various forms of a WebSocket message.
#[derive(Debug, Eq, PartialEq, Clone)]
pub enum Message {
    /// A text WebSocket message
    Text(Utf8Bytes),
    /// A binary WebSocket message
    Binary(Bytes),
    /// A ping message with the specified payload
    ///
    /// The payload here must have a length less than 125 bytes
    Ping(Bytes),
    /// A pong message with the specified payload
    ///
    /// The payload here must have a length less than 125 bytes
    Pong(Bytes),
    /// A close message with the optional close frame.
    Close(Option<CloseFrame>),
    /// Raw frame. Note, that you're not going to get this value while reading the message.
    Frame(Frame),
}

impl Message {
    /// Create a new text WebSocket message from a stringable.
    pub fn text<S>(string: S) -> Message
    where
        S: Into<Utf8Bytes>,
    {
        Message::Text(string.into())
    }

    /// Create a new binary WebSocket message by converting to `Bytes`.
    pub fn binary<B>(bin: B) -> Message
    where
        B: Into<Bytes>,
    {
        Message::Binary(bin.into())
    }

    /// Indicates whether a message is a text message.
    pub fn is_text(&self) -> bool {
        matches!(*self, Message::Text(_))
    }

    /// Indicates whether a message is a binary message.
    pub fn is_binary(&self) -> bool {
        matches!(*self, Message::Binary(_))
    }

    /// Indicates whether a message is a ping message.
    pub fn is_ping(&self) -> bool {
        matches!(*self, Message::Ping(_))
    }

    /// Indicates whether a message is a pong message.
    pub fn is_pong(&self) -> bool {
        matches!(*self, Message::Pong(_))
    }

    /// Indicates whether a message is a close message.
    pub fn is_close(&self) -> bool {
        matches!(*self, Message::Close(_))
    }

    /// Get the length of the WebSocket message.
    pub fn len(&self) -> usize {
        match *self {
            Message::Text(ref string) => string.len(),
            Message::Binary(ref data) | Message::Ping(ref data) | Message::Pong(ref data) => {
                data.len()
            }
            Message::Close(ref data) => data.as_ref().map(|d| d.reason.len()).unwrap_or(0),
            Message::Frame(ref frame) => frame.len(),
        }
    }

    /// Returns true if the WebSocket message has no content.
    /// For example, if the other side of the connection sent an empty string.
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// Consume the WebSocket message and return it as binary data.
    pub fn into_data(self) -> Bytes {
        match self {
            Message::Text(utf8) => utf8.into(),
            Message::Binary(data) | Message::Ping(data) | Message::Pong(data) => data,
            Message::Close(None) => <_>::default(),
            Message::Close(Some(frame)) => frame.reason.into(),
            Message::Frame(frame) => frame.into_payload(),
        }
    }

    /// Attempt to consume the WebSocket message and convert it to a String.
    pub fn into_text(self) -> Result<Utf8Bytes> {
        match self {
            Message::Text(txt) => Ok(txt),
            Message::Binary(data) | Message::Ping(data) | Message::Pong(data) => {
                Ok(data.try_into()?)
            }
            Message::Close(None) => Ok(<_>::default()),
            Message::Close(Some(frame)) => Ok(frame.reason),
            Message::Frame(frame) => Ok(frame.into_text()?),
        }
    }

    /// Attempt to get a &str from the WebSocket message,
    /// this will try to convert binary data to utf8.
    pub fn to_text(&self) -> Result<&str> {
        match *self {
            Message::Text(ref string) => Ok(string.as_str()),
            Message::Binary(ref data) | Message::Ping(ref data) | Message::Pong(ref data) => {
                Ok(str::from_utf8(data)?)
            }
            Message::Close(None) => Ok(""),
            Message::Close(Some(ref frame)) => Ok(&frame.reason),
            Message::Frame(ref frame) => Ok(frame.to_text()?),
        }
    }
}

impl From<String> for Message {
    #[inline]
    fn from(string: String) -> Self {
        Message::text(string)
    }
}

impl<'s> From<&'s str> for Message {
    #[inline]
    fn from(string: &'s str) -> Self {
        Message::text(string)
    }
}

impl<'b> From<&'b [u8]> for Message {
    #[inline]
    fn from(data: &'b [u8]) -> Self {
        Message::binary(Bytes::copy_from_slice(data))
    }
}

impl From<Bytes> for Message {
    fn from(data: Bytes) -> Self {
        Message::binary(data)
    }
}

impl From<Vec<u8>> for Message {
    #[inline]
    fn from(data: Vec<u8>) -> Self {
        Message::binary(data)
    }
}

impl From<Message> for Bytes {
    #[inline]
    fn from(message: Message) -> Self {
        message.into_data()
    }
}

impl fmt::Display for Message {
    fn fmt(&self, f: &mut fmt::Formatter) -> StdResult<(), fmt::Error> {
        if let Ok(string) = self.to_text() {
            write!(f, "{string}")
        } else {
            write!(f, "Binary Data<length={}>", self.len())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn display() {
        let t = Message::text("test".to_owned());
        assert_eq!(t.to_string(), "test".to_owned());

        let bin = Message::binary(vec![0, 1, 3, 4, 241]);
        assert_eq!(bin.to_string(), "Binary Data<length=5>".to_owned());
    }

    #[test]
    fn binary_convert() {
        let bin = [6u8, 7, 8, 9, 10, 241];
        let msg = Message::from(&bin[..]);
        assert!(msg.is_binary());
        assert!(msg.into_text().is_err());
    }

    #[test]
    fn binary_convert_bytes() {
        let bin = Bytes::from_iter([6u8, 7, 8, 9, 10, 241]);
        let msg = Message::from(bin);
        assert!(msg.is_binary());
        assert!(msg.into_text().is_err());
    }

    #[test]
    fn binary_convert_vec() {
        let bin = vec![6u8, 7, 8, 9, 10, 241];
        let msg = Message::from(bin);
        assert!(msg.is_binary());
        assert!(msg.into_text().is_err());
    }

    #[test]
    fn binary_convert_into_bytes() {
        let bin = vec![6u8, 7, 8, 9, 10, 241];
        let bin_copy = bin.clone();
        let msg = Message::from(bin);
        let serialized: Bytes = msg.into();
        assert_eq!(bin_copy, serialized);
    }

    #[test]
    fn text_convert() {
        let s = "kiwotsukete";
        let msg = Message::from(s);
        assert!(msg.is_text());
    }

    #[test]
    fn fragmented_text_split_at_every_byte() {
        let text = "上海，温度 23℃ 🌤️😀🚀 𝔘𝔫𝔦𝔠𝔬𝔡𝔢 日本語";
        let mut msg = IncompleteMessage::new(MessageType::Text);
        for b in text.as_bytes() {
            msg.extend(Bytes::copy_from_slice(&[*b]), None).unwrap();
        }
        match msg.complete().unwrap() {
            Message::Text(t) => assert_eq!(t.as_str(), text),
            other => panic!("expected text message, got {other:?}"),
        }
    }

    #[test]
    fn fragmented_text_with_arbitrary_byte_cuts() {
        let text = "the model returns \"上海\"，温度是 23℃ 🌤️ 明天有雨 ☔ 😀🚀 naïve café 日本語のテキスト 한국어";
        let bytes = text.as_bytes();
        let mut msg = IncompleteMessage::new(MessageType::Text);
        let mut pos = 0;
        let mut state = 0x1234_5678_9abc_def0u64;
        while pos < bytes.len() {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            let n = 1 + (state as usize % 7);
            let end = (pos + n).min(bytes.len());
            msg.extend(Bytes::copy_from_slice(&bytes[pos..end]), None).unwrap();
            pos = end;
        }
        assert_eq!(msg.complete().unwrap().to_text().unwrap(), text);
    }

    #[test]
    fn invalid_utf8_in_fragment_is_reported_immediately() {
        let mut msg = IncompleteMessage::new(MessageType::Text);
        msg.extend(Bytes::copy_from_slice(b"hello "), None).unwrap();
        let err = msg.extend(Bytes::copy_from_slice(b"\xff\xfe"), None).unwrap_err();
        assert!(matches!(err, Error::Utf8(_)), "expected Error::Utf8, got {err:?}");
    }

    #[test]
    fn invalid_utf8_spanning_fragment_boundary_is_reported_on_later_fragment() {
        let mut msg = IncompleteMessage::new(MessageType::Text);
        // Lead byte of "上" (E4 B8 8A) cut after the first byte.
        msg.extend(Bytes::copy_from_slice(b"\xe4"), None).unwrap();
        // A bad continuation arrives with the next fragment.
        let err = msg.extend(Bytes::copy_from_slice(b"\xff"), None).unwrap_err();
        assert!(matches!(err, Error::Utf8(_)), "expected Error::Utf8, got {err:?}");
    }

    #[test]
    fn trailing_incomplete_sequence_is_rejected_at_completion() {
        let mut msg = IncompleteMessage::new(MessageType::Text);
        msg.extend(Bytes::copy_from_slice(b"abc"), None).unwrap();
        // "上" truncated after its lead and one continuation byte.
        msg.extend(Bytes::copy_from_slice(b"\xe4\xb8"), None).unwrap();
        assert!(matches!(msg.complete().unwrap_err(), Error::Utf8(_)));

        let mut msg = IncompleteMessage::new(MessageType::Text);
        // "😀" (F0 9F 98 80) truncated after three bytes.
        msg.extend(Bytes::copy_from_slice(b"\xf0\x9f\x98"), None).unwrap();
        assert!(matches!(msg.complete().unwrap_err(), Error::Utf8(_)));
    }

    #[test]
    fn fragmented_binary_is_assembled_without_utf8_checks() {
        let mut msg = IncompleteMessage::new(MessageType::Binary);
        msg.extend(Bytes::copy_from_slice(&[0xff, 0xfe]), None).unwrap();
        msg.extend(Bytes::copy_from_slice(&[0x00, 0x01]), None).unwrap();
        let out = msg.complete().unwrap();
        assert_eq!(out.into_data(), Bytes::from(vec![0xff, 0xfe, 0x00, 0x01]));
    }

    #[test]
    fn message_size_limit_still_enforced_across_fragments() {
        let mut msg = IncompleteMessage::new(MessageType::Text);
        msg.extend(Bytes::copy_from_slice(b"Hello, "), Some(10)).unwrap();
        let err = msg.extend(Bytes::copy_from_slice(b"World!"), Some(10)).unwrap_err();
        assert!(matches!(
            err,
            Error::Capacity(CapacityError::MessageTooLong { size: 13, max_size: 10 })
        ));
    }
}

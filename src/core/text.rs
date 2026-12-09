use std::ops::Deref;

/// An owned, lowercased copy of a text.
///
/// The lowercasing is the plain Unicode `str::to_lowercase` mapping, so the
/// result is independent of pointer addresses, allocator reuse and threads.
#[derive(Debug)]
pub struct LowercaseText {
    inner: String,
}

impl LowercaseText {
    pub fn new(original_text: &str) -> Self {
        Self {
            inner: original_text.to_lowercase(),
        }
    }

    /// Explicit accessor for the lowercased string (also available via `Deref`).
    #[allow(dead_code)]
    pub fn as_str(&self) -> &str {
        &self.inner
    }
}

impl Deref for LowercaseText {
    type Target = str;

    fn deref(&self) -> &Self::Target {
        &self.inner
    }
}

/// A borrowed input text for one detection query.
///
/// Detection never mutates shared state: the lowercase character sequence is
/// produced on the fly while scanning, so the same `Text` can be used from
/// multiple threads and over buffers whose memory is reused between messages.
#[derive(Debug)]
pub struct Text<'a> {
    original: &'a str,
}

impl<'a> Text<'a> {
    pub fn new(original_text: &'a str) -> Self {
        Self {
            original: original_text,
        }
    }

    pub fn as_str(&self) -> &'a str {
        self.original
    }

    /// Build an owned lowercased copy.
    ///
    /// The hot detection path streams lowercased characters instead; this
    /// helper is kept for the alphabet/trigram raw APIs and the `dev`
    /// benchmarks that take a `&LowercaseText`.
    #[allow(dead_code)]
    pub fn lowercase(&self) -> LowercaseText {
        LowercaseText::new(self.original)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_text() {
        let text = Text::new("Hello THERE");
        assert_eq!(text.lowercase().as_str(), "hello there");
        assert_eq!(text.as_str(), "Hello THERE");
    }

    #[test]
    fn test_lowercase_is_not_keyed_by_address() {
        // Two different strings that may land at the same (reused) address
        // must always produce their own correct lowercase form.
        let a = LowercaseText::new("ÉPOQUE");
        let b = LowercaseText::new("époque");
        assert_eq!(a.as_str(), "époque");
        assert_eq!(b.as_str(), "époque");

        let mut buf = String::from("HELLO");
        let first = LowercaseText::new(&buf);
        buf.clear();
        buf.push_str("WORLD");
        let second = LowercaseText::new(&buf);
        assert_eq!(first.as_str(), "hello");
        assert_eq!(second.as_str(), "world");
    }
}

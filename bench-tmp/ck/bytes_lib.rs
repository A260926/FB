//! Minimal stub of the `bytes` crate pieces this crate uses, for offline type checking only.
use std::ops::RangeTo;

#[derive(Default, Clone)]
pub struct BytesMut {
    buf: Vec<u8>,
    start: usize,
}

impl BytesMut {
    pub fn new() -> BytesMut {
        BytesMut::default()
    }
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
    pub fn len(&self) -> usize {
        self.buf.len() - self.start
    }
    pub fn iter(&self) -> std::slice::Iter<'_, u8> {
        self.buf[self.start..].iter()
    }
    pub fn extend_from_slice(&mut self, s: &[u8]) {
        self.compact();
        self.buf.extend_from_slice(s);
    }
    fn compact(&mut self) {
        if self.start > 0 {
            self.buf.drain(..self.start);
            self.start = 0;
        }
    }
    pub fn advance(&mut self, cnt: usize) {
        self.start += cnt;
        if self.start == self.buf.len() {
            self.buf.clear();
            self.start = 0;
        }
    }
    pub fn split_to(&mut self, at: usize) -> BytesMut {
        let mut out = BytesMut::default();
        out.buf = self.buf[self.start..self.start + at].to_vec();
        self.advance(at);
        out
    }
    pub fn extend(&mut self, iter: impl IntoIterator<Item = u8>) {
        self.compact();
        self.buf.extend(iter);
    }
}

impl std::ops::Deref for BytesMut {
    type Target = [u8];
    fn deref(&self) -> &[u8] {
        &self.buf[self.start..]
    }
}

impl std::ops::Index<std::ops::RangeFrom<usize>> for BytesMut {
    type Output = [u8];
    fn index(&self, r: std::ops::RangeFrom<usize>) -> &[u8] {
        &self.buf[self.start + r.start..]
    }
}

impl std::ops::Index<usize> for BytesMut {
    type Output = u8;
    fn index(&self, i: usize) -> &u8 {
        &self.buf[self.start + i]
    }
}

impl std::ops::Index<RangeTo<usize>> for BytesMut {
    type Output = [u8];
    fn index(&self, r: RangeTo<usize>) -> &[u8] {
        &self.buf[self.start..self.start + r.end]
    }
}

impl std::ops::Index<std::ops::Range<usize>> for BytesMut {
    type Output = [u8];
    fn index(&self, r: std::ops::Range<usize>) -> &[u8] {
        &self.buf[self.start + r.start..self.start + r.end]
    }
}

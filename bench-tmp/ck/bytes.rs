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
        self.advance(self.start);
        self.buf.extend_from_slice(s);
    }
    pub fn advance(&mut self, cnt: usize) {
        self.start += cnt;
        if self.start == self.buf.len() {
            self.buf.clear();
            self.start = 0;
        }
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

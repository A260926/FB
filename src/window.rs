use crate::{Bitstream, DecodeFailed, MAX_CHUNK_SIZE};

/// The longest match an LZX token can encode: a 3-bit length header of 7 is
/// followed by a length-tree symbol in `0..=248`, giving `symbol + 9 <= 257`.
pub(crate) const MAX_MATCH_LENGTH: usize = 257;

/// The window size is not stored in the compressed data stream and must be known before
/// decoding begins.
///
/// The window size should be the smallest power of two between 2^17 and 2^25 that is greater
/// than or equal to the sum of the size of the reference data rounded up to a multiple of
/// 32_768 and the size of the subject data. However, some implementations also seem to support
/// a window size of less than 2^17, and this one is no exception.
#[repr(u32)]
#[derive(Debug, Clone, Copy, Hash, PartialEq, Eq)]
pub enum WindowSize {
    /// Window size of 32 KB (2^15 bytes).
    KB32 = 0x0000_8000,
    /// Window size of 64 KB (2^16 bytes).
    KB64 = 0x0001_0000,
    /// Window size of 128 KB (2^17 bytes).
    KB128 = 0x0002_0000,
    /// Window size of 256 KB (2^18 bytes).
    KB256 = 0x0004_0000,
    /// Window size of 512 KB (2^19 bytes).
    KB512 = 0x0008_0000,
    /// Window size of 1 MB (2^20 bytes).
    MB1 = 0x0010_0000,
    /// Window size of 2 MB (2^21 bytes).
    MB2 = 0x0020_0000,
    /// Window size of 4 MB (2^22 bytes).
    MB4 = 0x0040_0000,
    /// Window size of 8 MB (2^23 bytes).
    MB8 = 0x0080_0000,
    /// Window size of 16 MB (2^24 bytes).
    MB16 = 0x0100_0000,
    /// Window size of 32 MB (2^25 bytes).
    MB32 = 0x0200_0000,
}

/// A sliding window of a certain size.
///
/// The buffer is a power-of-two circular buffer; `pos` is the index at which the
/// next output byte is written. Match copies are expanded through [`Window::tmp`]
/// so that overlapping copies (length greater than offset, i.e. periodic repeats)
/// get the exact sequential LZ feedback semantics without a checked per-byte loop
/// over the circular buffer.
pub struct Window {
    pos: usize,
    buffer: Box<[u8]>,
    /// `buffer.len() - 1`, valid because the size is a power of two.
    mask: usize,
    /// Scratch space for expanding one match (at most [`MAX_MATCH_LENGTH`]).
    tmp: [u8; MAX_MATCH_LENGTH],
}

impl WindowSize {
    /// The window size determines the number of window subdivisions, or position slots.
    pub(crate) fn position_slots(&self) -> usize {
        use WindowSize::*;

        match self {
            KB32 => 30,
            KB64 => 32,
            KB128 => 34,
            KB256 => 36,
            KB512 => 38,
            MB1 => 42,
            MB2 => 50,
            MB4 => 66,
            MB8 => 98,
            MB16 => 162,
            MB32 => 290,
        }
    }

    fn value(&self) -> usize {
        *self as usize
    }

    pub(crate) fn create_buffer(&self) -> Window {
        // The window must be at least as big as the smallest chunk, or else we can't possibly
        // contain an entire chunk inside of the sliding window.
        assert!(self.value() >= MAX_CHUNK_SIZE);

        // We can use bit operations if we rely on this assumption so make sure it holds.
        assert!(self.value().is_power_of_two());

        Window {
            pos: 0,
            buffer: vec![0; self.value()].into_boxed_slice(),
            mask: self.value() - 1,
            tmp: [0; MAX_MATCH_LENGTH],
        }
    }
}

impl Window {
    pub fn push(&mut self, value: u8) {
        self.buffer[self.pos] = value;
        self.pos = (self.pos + 1) & self.mask;
    }

    /// Copy an LZ match from the window onto itself.
    ///
    /// `offset` is the 1-based distance back from the current output position and
    /// `length` is the number of bytes to produce. The copy uses the same
    /// byte-by-byte forward semantics as the reference decoders: when
    /// `length > offset`, bytes produced earlier in this match are fed back as
    /// the source (this is what expands short periodic patterns).
    ///
    /// `history` is the total number of output bytes already produced by the
    /// decoder before this match. It is used to reject references to data that
    /// does not exist yet (the initial window is zeroed, but an untrusted stream
    /// must not be allowed to read those unused slots and succeed with zeros).
    #[inline(always)]
    pub fn copy_match(
        &mut self,
        offset: usize,
        length: usize,
        history: usize,
    ) -> Result<(), DecodeFailed> {
        if length == 0 {
            return Err(DecodeFailed::OverreadBlock);
        }
        if length > MAX_MATCH_LENGTH
            || offset == 0
            || offset > self.buffer.len()
            || offset > history
        {
            return Err(DecodeFailed::InvalidMatchOffset {
                offset,
                window: self.buffer.len(),
                produced: history,
            });
        }

        let w = self.buffer.len();
        let mask = self.mask;
        let pos = self.pos;

        // Fast path: both the source history and the destination are contiguous
        // ranges inside the linear buffer (no circular wrap). This covers the
        // overwhelming majority of real tokens, including the short matches and
        // the small-offset periodic repeats.
        if offset <= pos && pos + length <= w {
            if length <= offset {
                // Source and destination do not overlap.
                let start = pos - offset;
                self.buffer.copy_within(start..start + length, pos);
            } else {
                // Overlapping copy (length > offset): the first `offset` bytes
                // are the repeating pattern taken from history; replicate it by
                // doubling the already-produced destination prefix. This is
                // equivalent to the byte-by-byte LZ feedback but runs as
                // optimized memmoves.
                self.buffer.copy_within(pos - offset..pos, pos);
                let mut done = offset;
                while done < length {
                    let chunk = done.min(length - done);
                    self.buffer.copy_within(pos..pos + chunk, pos + done);
                    done += chunk;
                }
            }
            self.pos = (pos + length) & mask;
            return Ok(());
        }

        // General path: a source or destination range wraps around the circular
        // buffer. Expand into the scratch buffer with circular source reads and
        // write the result back in at most two contiguous segments.
        //
        // Gather the bytes sourced from pre-match history into the scratch
        // buffer. When `length > offset` these are exactly the repeating
        // pattern; otherwise the whole match is historical.
        let head = offset.min(length);
        for i in 0..head {
            let src = (pos + i + w - offset) & mask;
            self.tmp[i] = self.buffer[src];
        }

        if length > offset {
            // Expand the pattern to the full match length by doubling copies
            // inside the scratch buffer.
            let mut done = offset;
            while done < length {
                let chunk = done.min(length - done);
                self.tmp.copy_within(0..chunk, done);
                done += chunk;
            }
        }

        // Bulk-write the expanded match to the circular destination, splitting
        // at the wrap point so each half is a contiguous slice copy.
        let first = length.min(w - pos);
        self.buffer[pos..pos + first].copy_from_slice(&self.tmp[..first]);
        if length > first {
            self.buffer[..length - first].copy_from_slice(&self.tmp[first..length]);
        }

        self.pos = (pos + length) & mask;
        Ok(())
    }

    pub fn copy_from_bitstream(
        &mut self,
        bitstream: &mut Bitstream,
        len: usize,
    ) -> Result<(), DecodeFailed> {
        if len > self.buffer.len() {
            return Err(DecodeFailed::WindowTooSmall);
        }

        if self.pos + len > self.buffer.len() {
            let shift = self.pos + len - self.buffer.len();
            self.pos -= shift;

            // No need to actually save the part we're about to overwrite because when reading
            // with the bitstream we would also overwrite it anyway.
            self.buffer.copy_within(shift.., 0);
        }

        bitstream.read_raw(&mut self.buffer[self.pos..self.pos + len])?;
        self.pos = (self.pos + len) & self.mask;
        Ok(())
    }

    /// Return the last `len` bytes as a contiguous slice of the circular buffer
    /// when they do not wrap around its end. Returns `None` when the tail is
    /// split (the caller must linearize it via [`Window::copy_tail`]).
    #[inline]
    pub fn tail_view(&self, len: usize) -> Option<&[u8]> {
        if self.pos >= len {
            Some(&self.buffer[self.pos - len..self.pos])
        } else {
            None
        }
    }

    /// Copy the last `len` bytes written into the circular window into the
    /// contiguous `out` buffer (which must have length at least `len`).
    ///
    /// This linearizes exactly the bytes produced by the current chunk without
    /// rotating the whole window.
    #[inline]
    pub fn copy_tail(&self, len: usize, out: &mut [u8]) {
        debug_assert!(len <= MAX_CHUNK_SIZE);
        debug_assert!(len <= self.buffer.len());
        let out = &mut out[..len];

        let w = self.buffer.len();
        let start = (self.pos + w - len) & self.mask;
        let first = len.min(w - start);
        out[..first].copy_from_slice(&self.buffer[start..start + first]);
        if len > first {
            out[first..].copy_from_slice(&self.buffer[..len - first]);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn window32k() -> Window {
        WindowSize::KB32.create_buffer()
    }

    #[test]
    fn check_push() {
        let mut window = window32k();
        window.push(1);
        window.push(2);
        window.push(3);
        assert_eq!(window.pos, 3);
        assert_eq!(&window.buffer[..3], &[1, 2, 3]);
        assert!(window.buffer[3..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_push_before_boundary() {
        let mut window = window32k();
        window.pos = window.buffer.len() - 1;
        window.push(1);
        assert_eq!(window.pos, 0);
    }

    #[test]
    fn check_push_at_boundary() {
        let mut window = window32k();
        for _ in 0..((1 << 15) - 2) {
            window.push(0);
        }
        window.push(1);
        window.push(2);
        window.push(3);
        window.push(4);
        assert_eq!(window.pos, 2);
        assert_eq!(&window.buffer[window.buffer.len() - 2..], &[1, 2]);
        assert_eq!(&window.buffer[..2], &[3, 4]);
        assert!(window.buffer[2..window.buffer.len() - 2]
            .iter()
            .all(|&x| x == 0));
    }

    #[test]
    fn check_copy_from_self() {
        let mut window = window32k();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        window.copy_match(3, 2, 3).unwrap();
        assert_eq!(window.pos, 5);
        assert_eq!(&window.buffer[..5], &[1, 2, 3, 1, 2]);
        assert!(window.buffer[5..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_copy_from_self_overlap() {
        let mut window = window32k();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        window.copy_match(2, 3, 3).unwrap();
        assert_eq!(window.pos, 6);
        assert_eq!(&window.buffer[..6], &[1, 2, 3, 2, 3, 2]);
        assert!(window.buffer[6..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_copy_periodic_repeat() {
        // offset 12, length 257 expands a 12-byte pattern exactly like the
        // repeat-heavy symbol dumps.
        let mut window = window32k();
        let pat = b"abcdefghijkl";
        window.buffer[0..12].copy_from_slice(pat);
        window.pos = 12;
        window.copy_match(12, 257, 12).unwrap();
        assert_eq!(window.pos, 269);
        let mut out = vec![0u8; 269];
        window.copy_tail(269, &mut out);
        let expected: Vec<u8> = pat.iter().cloned().cycle().take(269).collect();
        assert_eq!(out, expected);
    }

    #[test]
    fn check_copy_at_boundary_from_self() {
        let mut window = window32k();
        window.buffer[window.buffer.len() - 3] = 1;
        window.buffer[window.buffer.len() - 2] = 2;
        window.pos = window.buffer.len() - 1;
        window.copy_match(2, 2, window.pos).unwrap();
        assert_eq!(window.pos, 1);
        assert_eq!(window.buffer[0], 2);
        assert_eq!(&window.buffer[window.buffer.len() - 3..], &[1, 2, 1]);
    }

    #[test]
    fn check_copy_from_self_before_boundary() {
        let mut window = window32k();
        window.buffer[window.buffer.len() - 4] = 1;
        window.buffer[window.buffer.len() - 3] = 2;
        window.pos = window.buffer.len() - 2;
        window.copy_match(2, 2, window.pos).unwrap();
        assert_eq!(window.pos, 0);
    }

    #[test]
    fn check_copy_from_self_at_boundary() {
        let mut window = window32k();
        window.buffer[window.buffer.len() - 2] = 1;
        window.buffer[window.buffer.len() - 1] = 2;
        window.buffer[0] = 3;
        window.buffer[1] = 4;
        window.pos = 2;
        window.copy_match(4, 3, 4).unwrap();
        assert_eq!(window.pos, 5);
        assert_eq!(&window.buffer[..5], &[3, 4, 1, 2, 3]);
        assert_eq!(&window.buffer[window.buffer.len() - 2..], &[1, 2]);
    }

    #[test]
    fn check_rejects_pre_start_reference() {
        let mut window = window32k();
        window.buffer[0] = 0xAA;
        window.pos = 0;
        // No output produced yet but a match wants offset 1.
        let err = window.copy_match(1, 8, 0);
        assert!(matches!(err, Err(DecodeFailed::InvalidMatchOffset { .. })));
        // Offset beyond the window is rejected even with plenty of history.
        let err = window.copy_match(1 << 20, 4, 1 << 20);
        assert!(matches!(err, Err(DecodeFailed::InvalidMatchOffset { .. })));
        // Offset zero is invalid.
        let err = window.copy_match(0, 4, 10);
        assert!(matches!(err, Err(DecodeFailed::InvalidMatchOffset { .. })));
    }

    #[test]
    fn check_bitstream() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = window32k();
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 4);
        assert_eq!(&window.buffer[..4], &[1, 2, 3, 4]);
        assert!(window.buffer[4..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_bitstream_before_boundary() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = window32k();
        window.pos = window.buffer.len() - 4;
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 0);
    }

    #[test]
    fn check_bitstream_at_boundary() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = window32k();
        window.pos = window.buffer.len() - 2;
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 0);
        assert_eq!(&window.buffer[window.buffer.len() - 4..], &[1, 2, 3, 4]);
        assert!(window.buffer[..window.buffer.len() - 4]
            .iter()
            .all(|&x| x == 0));
    }

    #[test]
    fn check_copy_tail() {
        let mut window = window32k();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        let mut out = [0u8; 3];
        window.copy_tail(2, &mut out);
        assert_eq!(&out[..2], &[2, 3]);
        window.copy_tail(3, &mut out);
        assert_eq!(&out, &[1, 2, 3]);
    }

    #[test]
    fn check_copy_tail_at_boundary() {
        let mut window = window32k();
        window.buffer[window.buffer.len() - 2] = 1;
        window.buffer[window.buffer.len() - 1] = 2;
        window.buffer[0] = 3;
        window.buffer[1] = 4;
        window.pos = 2;
        let mut out = [0u8; 4];
        window.copy_tail(4, &mut out);
        assert_eq!(&out, &[1, 2, 3, 4]);
    }

    #[test]
    fn check_copy_tail_shifted_max_size() {
        let mut window = window32k();
        window.pos = 123;
        let mut out = vec![0u8; MAX_CHUNK_SIZE];
        // Should not panic and produce exactly MAX_CHUNK_SIZE bytes.
        window.copy_tail(MAX_CHUNK_SIZE, &mut out);
        assert_eq!(out.len(), MAX_CHUNK_SIZE);
    }
}

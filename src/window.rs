use crate::{Bitstream, DecodeFailed, MAX_CHUNK_SIZE};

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
/// The buffer is kept contiguous: newly produced bytes are always appended at `pos`, and once
/// the buffer fills up the live portion (the last `window_size` bytes) is moved back to the
/// front. This makes match copies plain `memmove`s instead of byte-at-a-time ring arithmetic,
/// which is what heavily repetitive data (zero runs, fixed-size records) spends its time on.
/// How much room beyond the window proper is kept for appending output before the window
/// has to be compacted. Bigger values amortise the move over more output; it must be at
/// least [`MAX_CHUNK_SIZE`] so a chunk can always be appended after a single compaction.
const SLACK: usize = 16 * MAX_CHUNK_SIZE;

pub struct Window {
    /// Size of the window proper, i.e. the maximum distance a match may reach back.
    window_size: usize,
    /// Write cursor into `buffer`.
    pos: usize,
    /// Backing storage. It is `window_size + SLACK` long so that many chunks' worth of
    /// output can be appended contiguously before the live window has to be moved back to
    /// the front. A larger slack directly amortises the cost of that move.
    buffer: Box<[u8]>,
    /// Total number of bytes ever appended to this window. Used to tell how much of the
    /// window actually holds data from this stream (as opposed to the initial zeroes), so
    /// that matches referring to data before the stream started can be rejected.
    total: u64,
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
            window_size: self.value(),
            pos: 0,
            buffer: vec![0; self.value() + SLACK].into_boxed_slice(),
            total: 0,
        }
    }
}

impl Window {
    /// The number of bytes currently available to be referenced by a match.
    #[inline]
    fn history(&self) -> u64 {
        self.total.min(self.window_size as u64)
    }

    /// Make sure at least `len` bytes can be appended at `pos` without overflowing `buffer`,
    /// moving the live portion of the window back to the front when necessary.
    #[inline]
    fn reserve(&mut self, len: usize) {
        if self.pos + len <= self.buffer.len() {
            return;
        }
        self.compact_and_reserve();
    }

    #[cold]
    #[inline(never)]
    fn compact_and_reserve(&mut self) {
        // Keep at most `window_size` bytes of history, but never more than we produced.
        let keep = (self.pos as u64).min(self.window_size as u64) as usize;
        let drop = self.pos - keep;
        self.buffer.copy_within(drop..self.pos, 0);
        self.pos = keep;
    }

    /// Append `delta` bytes that have just been written at the cursor.
    #[inline]
    fn advance(&mut self, delta: usize) {
        self.pos += delta;
        self.total += delta as u64;
    }

    #[inline]
    pub fn push(&mut self, value: u8) {
        // Literals are the most frequent element by far; keep this branch-only fast path
        // inline and let the rare compaction live out of line.
        if self.pos == self.buffer.len() {
            self.compact_and_reserve();
        }
        self.buffer[self.pos] = value;
        self.advance(1);
    }

    /// Copy `length` bytes starting `offset` bytes back in the window. Returns
    /// `Err(DecodeFailed::InvalidMatchOffset)` when the match would refer to data that is
    /// either before the start of the stream or further back than the window can hold.
    #[inline]
    pub fn copy_from_self(&mut self, offset: usize, length: usize) -> Result<(), DecodeFailed> {
        // A match may not reach back before the start of the stream, nor further than the
        // window can hold…
        if offset == 0 || offset as u64 > self.history() {
            return Err(DecodeFailed::InvalidMatchOffset);
        }

        self.reserve(length);

        // Source and destination are always both in bounds now: the source lies in
        // `pos - offset .. pos`, and `offset <= window_size` plus the compact-on-reserve
        // above guarantees `pos - offset >= 0`.
        //
        // Matches must be copied the way LZ77 decoders do it: byte by byte, so that when
        // `length > offset` the bytes written earlier in the same match feed the later ones
        // (this is how zero runs and short-period repeats expand). A plain `memmove` would
        // read stale source bytes instead, so emulate it by first copying one period and
        // then doubling the just-written region, which is O(log length) `memmove`s.
        let start = self.pos - offset;
        if length <= offset {
            self.buffer.copy_within(start..start + length, self.pos);
        } else if offset == 1 {
            // Run-length style match: every output byte equals the previous one. This is the
            // all-zeroes case and is much faster as a single `memset`-like fill than as the
            // sequence of tiny doubling copies below.
            let value = self.buffer[start];
            self.buffer[self.pos..self.pos + length].fill(value);
        } else {
            let mut done = offset;
            self.buffer.copy_within(start..start + offset, self.pos);
            while done < length {
                let chunk = (length - done).min(done);
                self.buffer
                    .copy_within(self.pos..self.pos + chunk, self.pos + done);
                done += chunk;
            }
        }

        self.advance(length);
        Ok(())
    }

    pub fn copy_from_bitstream(
        &mut self,
        bitstream: &mut Bitstream,
        len: usize,
    ) -> Result<(), DecodeFailed> {
        if len > self.window_size {
            return Err(DecodeFailed::WindowTooSmall);
        }

        self.reserve(len);
        bitstream.read_raw(&mut self.buffer[self.pos..self.pos + len])?;
        self.advance(len);
        Ok(())
    }

    pub fn past_view(&mut self, len: usize) -> Result<&mut [u8], DecodeFailed> {
        if len > MAX_CHUNK_SIZE {
            return Err(DecodeFailed::ChunkTooLong);
        }
        // `decoded_len` never exceeds what has been appended this chunk, but guard anyway so
        // a logic slip cannot underflow into a huge slice index.
        if len > self.pos {
            return Err(DecodeFailed::InvalidChunkLength);
        }

        Ok(&mut self.buffer[self.pos - len..self.pos])
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn check_push() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        window.push(2);
        window.push(3);
        assert_eq!(window.pos, 3);
        assert_eq!(&window.buffer[..3], &[1, 2, 3]);
        assert!(window.buffer[3..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_push_past_capacity_compacts() {
        let mut window = WindowSize::KB32.create_buffer();
        let cap = window.buffer.len();
        for i in 0..cap {
            window.push((i % 251) as u8);
        }
        // One more push must compact rather than overwrite history wrongly.
        window.push(0xAB);
        assert_eq!(window.pos, window.window_size + 1);
        assert_eq!(window.buffer[window.pos - 1], 0xAB);
        // The last `window_size` bytes before the new one are still intact with the same
        // pattern, i.e. the byte produced just before is at pos - 2.
        assert_eq!(window.buffer[window.pos - 2], ((cap - 1) % 251) as u8);
    }

    #[test]
    fn check_copy_from_self() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        window.push(2);
        window.push(3);
        window.copy_from_self(3, 2).unwrap();
        assert_eq!(window.pos, 5);
        assert_eq!(&window.buffer[..5], &[1, 2, 3, 1, 2]);
    }

    #[test]
    fn check_copy_from_self_overlap() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        window.push(2);
        window.push(3);
        window.copy_from_self(2, 3).unwrap();
        assert_eq!(window.pos, 6);
        assert_eq!(&window.buffer[..6], &[1, 2, 3, 2, 3, 2]);
    }

    #[test]
    fn check_copy_from_self_long_repeat() {
        // The zero-run shape: offset 1 repeated over a long distance.
        let mut window = WindowSize::KB32.create_buffer();
        window.push(7);
        window.copy_from_self(1, 1000).unwrap();
        assert!(window.buffer[..1001].iter().all(|&x| x == 7));
    }

    #[test]
    fn check_copy_from_self_rejects_before_start() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        assert_eq!(
            window.copy_from_self(2, 1),
            Err(DecodeFailed::InvalidMatchOffset)
        );
        assert_eq!(
            window.copy_from_self(0, 1),
            Err(DecodeFailed::InvalidMatchOffset)
        );
    }

    #[test]
    fn check_copy_from_self_rejects_beyond_window() {
        let mut window = WindowSize::KB32.create_buffer();
        for _ in 0..(1 << 15) {
            window.push(0);
        }
        // History is capped at the window size, so reaching one byte further is rejected.
        assert_eq!(
            window.copy_from_self((1 << 15) + 1, 1),
            Err(DecodeFailed::InvalidMatchOffset)
        );
        assert!(window.copy_from_self(1 << 15, 1).is_ok());
    }

    #[test]
    fn check_max_distance_match_after_compaction() {
        // Produce well over a full buffer of distinct bytes, forcing at least one
        // compaction, then copy from exactly `window_size` bytes back and confirm it reads
        // the byte produced that long ago (not a stale or zero byte).
        let mut window = WindowSize::KB32.create_buffer();
        let n = window.buffer.len() + 12345;
        for i in 0..n {
            window.push((i % 251) as u8);
        }
        let expected = ((n - window.window_size) % 251) as u8;
        window.copy_from_self(window.window_size, 1).unwrap();
        assert_eq!(window.buffer[window.pos - 1], expected);
    }

    #[test]
    fn check_copy_across_compaction() {
        let mut window = WindowSize::KB32.create_buffer();
        // Fill so the next writes force a compaction.
        for i in 0..window.buffer.len() {
            window.push((i % 253) as u8);
        }
        let before = window.buffer[window.pos - 1];
        window.copy_from_self(1, 100).unwrap();
        assert!(window.buffer[window.pos - 100..window.pos]
            .iter()
            .all(|&x| x == before));
    }

    #[test]
    fn check_bitstream() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = WindowSize::KB32.create_buffer();
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 4);
        assert_eq!(&window.buffer[..4], &[1, 2, 3, 4]);
        assert!(window.buffer[4..].iter().all(|&x| x == 0));
    }

    #[test]
    fn check_past_view() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        window.push(2);
        window.push(3);
        assert_eq!(window.past_view(2).unwrap(), &[2, 3]);
        assert_eq!(window.past_view(3).unwrap(), &[1, 2, 3]);
    }

    #[test]
    fn check_past_view_too_long() {
        let mut window = WindowSize::KB32.create_buffer();
        assert_eq!(
            window.past_view((1 << 15) + 1),
            Err(DecodeFailed::ChunkTooLong)
        );
    }

    #[test]
    fn check_past_view_max_size() {
        let mut window = WindowSize::KB32.create_buffer();
        for _ in 0..MAX_CHUNK_SIZE {
            window.push(0);
        }
        assert!(window.past_view(MAX_CHUNK_SIZE).is_ok());
    }
}

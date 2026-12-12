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
/// This is a ring buffer. Decoding a chunk walks `pos` forward, wrapping around the end; matches
/// read from before `pos`. A separate `history` counter remembers how many bytes have actually
/// been decoded, so a match may never reference the (zero-initialised) unwritten part of the
/// ring. That distinction matters for corrupted input: the previous implementation silently
/// produced zeros for such matches, which downstream code would cache as real data.
pub struct Window {
    pos: usize,
    buffer: Box<[u8]>,
    /// Bytes decoded so far, capped at the buffer length.
    history: usize,
    /// Used to hand out a contiguous view when the requested bytes wrap around the ring.
    scratch: Box<[u8]>,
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
            history: 0,
            scratch: vec![0; MAX_CHUNK_SIZE].into_boxed_slice(),
        }
    }
}

impl Window {
    #[inline]
    fn mask(&self) -> usize {
        self.buffer.len() - 1
    }

    /// Copy `len` bytes that are contiguous in the logical stream from ring position `src` to
    /// ring position `dst`, splitting at the ring's end. The two regions must not overlap.
    #[inline]
    fn copy_run(&mut self, mut src: usize, mut dst: usize, mut len: usize) {
        let mask = self.mask();
        while len > 0 {
            let run = len
                .min(self.buffer.len() - src)
                .min(self.buffer.len() - dst);
            self.buffer.copy_within(src..src + run, dst);
            src = (src + run) & mask;
            dst = (dst + run) & mask;
            len -= run;
        }
    }

    /// Write a repeated byte `len` times starting at ring position `dst`.
    #[inline]
    fn fill_run(&mut self, mut dst: usize, mut len: usize, value: u8) {
        let mask = self.mask();
        while len > 0 {
            let run = len.min(self.buffer.len() - dst);
            self.buffer[dst..dst + run].fill(value);
            dst = (dst + run) & mask;
            len -= run;
        }
    }

    #[inline(always)]
    pub fn push(&mut self, value: u8) {
        self.buffer[self.pos] = value;
        self.pos = (self.pos + 1) & self.mask();
        if self.history < self.buffer.len() {
            self.history += 1;
        }
    }

    /// Copy `length` bytes from `offset` bytes back in the window to the current position.
    ///
    /// Returns false (without touching the window) when the match refers to data that was never
    /// decoded (before the start of the stream) or lies further back than the window. A valid
    /// LZXD stream can never do either, so the caller must treat it as corruption.
    #[inline(always)]
    pub fn copy_from_self(&mut self, offset: usize, length: usize) -> bool {
        if offset == 0 || offset > self.history {
            return false;
        }

        let mask = self.mask();
        let len = self.buffer.len();
        let dst = self.pos;

        // Fast paths for the copies that dominate real streams.
        if offset == 1 {
            let value = self.buffer[(dst + len - 1) & mask];
            self.fill_run(dst, length, value);
        } else if offset >= length {
            // No overlap: a plain forward copy is enough.
            let src = (dst + len - offset) & mask;
            self.copy_run(src, dst, length);
        } else if dst >= offset && dst + length <= len {
            // Overlap entirely inside the ring. A plain forward `copy_within` would copy the
            // *original* source bytes (memmove semantics), but LZXD requires the periodic
            // repetition, so copy one period and then double the region (see below).
            let src = dst - offset;
            self.buffer.copy_within(src..src + offset, dst);

            let mut copied = offset;
            while copied < length {
                let n = copied.min(length - copied);
                self.buffer.copy_within(dst..dst + n, dst + copied);
                copied += n;
            }
        } else {
            // Overlapping match: the output repeats the `offset`-byte period. Copy one period
            // (which cannot overlap), then keep doubling the copied region. Every prefix length
            // used for doubling is a multiple of `offset`, so the repetition stays exact.
            let src = (dst + len - offset) & mask;
            self.copy_run(src, dst, offset);

            let mut copied = offset;
            while copied < length {
                let n = copied.min(length - copied);
                self.copy_run(dst, (dst + copied) & mask, n);
                copied += n;
            }
        }

        self.pos = (dst + length) & mask;
        self.history = (self.history + length).min(len);
        true
    }

    pub fn copy_from_bitstream(
        &mut self,
        bitstream: &mut Bitstream,
        len: usize,
    ) -> Result<(), DecodeFailed> {
        // A run cannot be larger than the window, or it would wrap onto itself.
        if len > self.buffer.len() {
            return Err(DecodeFailed::WindowTooSmall);
        }
        // Reading beyond what the chunk still holds is a truncated stream, not a reason to
        // panic or to leave uninitialised data behind.
        if len > bitstream.remaining_bytes() {
            return Err(DecodeFailed::UnexpectedEof);
        }

        let mask = self.mask();
        let first = len.min(self.buffer.len() - self.pos);
        bitstream.read_raw(&mut self.buffer[self.pos..self.pos + first])?;
        if first < len {
            bitstream.read_raw(&mut self.buffer[..len - first])?;
        }

        self.pos = (self.pos + len) & mask;
        self.history = (self.history + len).min(self.buffer.len());
        Ok(())
    }

    pub fn past_view(&mut self, len: usize) -> Result<&mut [u8], DecodeFailed> {
        if len > MAX_CHUNK_SIZE {
            return Err(DecodeFailed::ChunkTooLong);
        }
        if len > self.history {
            return Err(DecodeFailed::UnexpectedEof);
        }

        let span = self.buffer.len();
        let start = (self.pos + span - len) & self.mask();
        if start + len <= span {
            Ok(&mut self.buffer[start..start + len])
        } else {
            // The view wraps around the ring; hand out a contiguous copy instead.
            let first = span - start;
            self.scratch[..first].copy_from_slice(&self.buffer[start..]);
            self.scratch[first..len].copy_from_slice(&self.buffer[..len - first]);
            Ok(&mut self.scratch[..len])
        }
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
        assert_eq!(window.history, 3);
        assert_eq!(&window.buffer[..3], &[1, 2, 3]);
    }

    #[test]
    fn check_push_before_boundary() {
        let mut window = WindowSize::KB32.create_buffer();
        window.pos = window.buffer.len() - 1;
        window.push(1);
        assert_eq!(window.pos, 0);
    }

    #[test]
    fn check_copy_from_self() {
        let mut window = WindowSize::KB32.create_buffer();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        window.history = 3;
        assert!(window.copy_from_self(3, 2));
        assert_eq!(window.pos, 5);
        assert_eq!(&window.buffer[..5], &[1, 2, 3, 1, 2]);
    }

    #[test]
    fn check_copy_from_self_overlap() {
        let mut window = WindowSize::KB32.create_buffer();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        window.history = 3;
        assert!(window.copy_from_self(2, 3));
        assert_eq!(window.pos, 6);
        assert_eq!(&window.buffer[..6], &[1, 2, 3, 2, 3, 2]);
    }

    #[test]
    fn check_copy_from_self_long_zero_run() {
        // A long, periodic copy is what real-world symbol dumps mostly contain.
        let mut window = WindowSize::KB32.create_buffer();
        for i in 0..4u8 {
            window.push(i);
        }
        assert!(window.copy_from_self(4, 10_000));
        assert_eq!(window.pos, 10_004);
        for i in 0..10_000 {
            assert_eq!(window.buffer[4 + i], (i % 4) as u8);
        }
    }

    #[test]
    fn check_copy_from_self_offset_one() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(0xAB);
        assert!(window.copy_from_self(1, 257));
        assert!(window.buffer[..258].iter().all(|&x| x == 0xAB));
    }

    #[test]
    fn check_copy_from_self_rejects_unknown_history() {
        let mut window = WindowSize::KB32.create_buffer();
        window.push(1);
        window.push(2);
        assert!(!window.copy_from_self(3, 1)); // only 2 bytes of history exist
        assert!(!window.copy_from_self(0, 1)); // zero offsets are not valid matches
        assert_eq!(window.pos, 2);
        assert!(window.copy_from_self(2, 1));
    }

    #[test]
    fn check_copy_at_ring_boundary() {
        let mut window = WindowSize::KB32.create_buffer();
        let len = window.buffer.len();
        for i in 0..len {
            window.buffer[i] = (i % 251) as u8;
        }
        window.pos = len - 2;
        window.history = len;
        // Source and destination both wrap; the 4-byte period repeats across the boundary.
        assert!(window.copy_from_self(4, 8));
        for i in 0..8 {
            let expected = ((len - 6 + (i % 4)) % 251) as u8;
            assert_eq!(window.buffer[(len - 2 + i) % len], expected);
        }
        assert_eq!(window.pos, 6);
    }

    #[test]
    fn check_copy_periodic_across_ring_boundary() {
        let mut window = WindowSize::KB32.create_buffer();
        let len = window.buffer.len();
        // Fill everything with a 7-byte period, then start right at the ring boundary.
        for i in 0..len {
            window.buffer[i] = (i % 7) as u8;
        }
        window.pos = len - 1;
        window.history = len;
        assert!(window.copy_from_self(7, 257));
        for i in 0..257 {
            assert_eq!(
                window.buffer[(len - 1 + i) % len],
                ((len - 1 + i - 7) % 7) as u8
            );
        }
    }

    #[test]
    fn check_bitstream() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = WindowSize::KB32.create_buffer();
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 4);
        assert_eq!(&window.buffer[..4], &[1, 2, 3, 4]);
    }

    #[test]
    fn check_bitstream_across_boundary() {
        let buffer = [1, 2, 3, 4];
        let mut bitstream = Bitstream::new(&buffer);
        let mut window = WindowSize::KB32.create_buffer();
        window.pos = window.buffer.len() - 2;
        window.copy_from_bitstream(&mut bitstream, 4).unwrap();
        assert_eq!(window.pos, 2);
        assert_eq!(&window.buffer[window.buffer.len() - 2..], &[1, 2]);
        assert_eq!(&window.buffer[..2], &[3, 4]);
    }

    #[test]
    fn check_past_view() {
        let mut window = WindowSize::KB32.create_buffer();
        window.buffer[0] = 1;
        window.buffer[1] = 2;
        window.buffer[2] = 3;
        window.pos = 3;
        window.history = 3;
        assert_eq!(window.past_view(2).unwrap(), &[2, 3]);
        assert_eq!(window.past_view(3).unwrap(), &[1, 2, 3]);
    }

    #[test]
    fn check_past_view_at_boundary() {
        let mut window = WindowSize::KB32.create_buffer();
        let len = window.buffer.len();
        window.buffer[len - 2] = 1;
        window.buffer[len - 1] = 2;
        window.buffer[0] = 3;
        window.buffer[1] = 4;
        window.pos = 2;
        window.history = 4;
        assert_eq!(window.past_view(4).unwrap(), &[1, 2, 3, 4]);
    }

    #[test]
    fn check_past_view_too_long() {
        let mut window = WindowSize::KB32.create_buffer();
        assert_eq!(
            window.past_view(1 << 15 + 1),
            Err(DecodeFailed::ChunkTooLong)
        );
    }

    #[test]
    fn check_past_view_more_than_decoded() {
        let mut window = WindowSize::KB32.create_buffer();
        assert_eq!(window.past_view(1), Err(DecodeFailed::UnexpectedEof));
    }

    #[test]
    fn check_past_view_new_max_size() {
        let mut window = WindowSize::KB32.create_buffer();
        window.pos = 1234;
        window.history = MAX_CHUNK_SIZE;
        assert!(window.past_view(1 << 15).is_ok());
    }
}

#[cfg(test)]
mod model_tests {
    //! Randomized comparison of the window against a naive reference model, to make sure the
    //! ring buffer behaves exactly like a straightforward append-only history.
    use super::*;

    struct Model {
        history: Vec<u8>,
        window: usize,
    }

    impl Model {
        fn push(&mut self, value: u8) {
            self.history.push(value);
        }

        fn copy_from_self(&mut self, offset: usize, length: usize) -> bool {
            if offset == 0 || offset > self.history.len() || offset > self.window {
                return false;
            }
            let start = self.history.len();
            for i in 0..length {
                let value = self.history[start + i - offset];
                self.history.push(value);
            }
            true
        }

        fn view(&self, len: usize) -> &[u8] {
            &self.history[self.history.len() - len..]
        }
    }

    #[test]
    fn window_matches_naive_model() {
        let mut seed: u64 = 0xDEADBEEFCAFEBABE;
        let mut rnd = || {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            seed
        };

        let mut window = WindowSize::KB32.create_buffer();
        let mut model = Model {
            history: Vec::new(),
            window: window.buffer.len(),
        };

        for _chunk in 0..300 {
            let target = 1 + (rnd() as usize % 200);
            let mut produced = 0;
            while produced < target {
                match rnd() % 7 {
                    0..=2 => {
                        let value = rnd() as u8;
                        window.push(value);
                        model.push(value);
                        produced += 1;
                    }
                    3..=5 => {
                        let max_off = model.history.len().min(model.window);
                        let offset = if max_off == 0 {
                            1
                        } else {
                            1 + (rnd() as usize % max_off)
                        };
                        // Occasionally ask for something invalid.
                        let offset = if rnd() % 16 == 0 {
                            offset + model.window
                        } else {
                            offset
                        };
                        let length = 1 + (rnd() as usize % 300);
                        let a = window.copy_from_self(offset, length);
                        let b = model.copy_from_self(offset, length);
                        assert_eq!(a, b, "offset={offset} length={length}");
                        if b {
                            produced += length;
                        }
                    }
                    _ => {
                        let len = 1 + (rnd() as usize % 40);
                        if len > target - produced {
                            continue;
                        }
                        let bytes: Vec<u8> = (0..len).map(|_| rnd() as u8).collect();
                        let mut bitstream = Bitstream::new(&bytes);
                        window.copy_from_bitstream(&mut bitstream, len).unwrap();
                        model.history.extend_from_slice(&bytes);
                        produced += len;
                    }
                }
            }

            let view = window.past_view(produced).unwrap();
            assert_eq!(view, model.view(produced));
        }
    }
}

/// > An LZXD bitstream is encoded as a sequence of aligned 16-bit integers stored in the
/// > least-significant- byte to most-significant-byte order, also known as byte-swapped,
/// > or little-endian, words. Given an input stream of bits named a, b, c,..., x, y, z,
/// > A, B, C, D, E, F, the output byte stream MUST be as [ 0| 1| 2| 3|...|30|31].
///
/// It is worth mentioning that older revisions of the document explain this better:
///
/// > Given an input stream of bits named a, b, c, ..., x, y, z, A, B, C, D, E, F, the output
/// > byte stream (with byte boundaries highlighted) would be as follows:
/// > [i|j|k|l|m|n|o#p|a|b|c|d|e|f|g|h#y|z|A|B|C|D|E|F#q|r|s|t|u|v|w|x]
use crate::DecodeFailed;

/// The number of bits buffered after a refill. Keeping two words around makes the common
/// `peek_bits` + `read_bits` pair a couple of shifts instead of a byte-by-byte assembly.
const REFILL_TARGET: u32 = 32;

pub struct Bitstream<'a> {
    /// The whole chunk.
    data: &'a [u8],
    /// Index into `data` of the next byte to load. Bytes before it are either consumed or
    /// held in `bits`.
    pos: usize,
    /// Unconsumed bits, MSB-first in the top `nbits` bits of the word.
    bits: u64,
    /// Number of valid bits in `bits`. Always below `REFILL_TARGET + 16`.
    nbits: u32,
}

impl<'a> Bitstream<'a> {
    pub fn new(data: &'a [u8]) -> Self {
        Self {
            data,
            pos: 0,
            bits: 0,
            nbits: 0,
        }
    }

    /// Load whole little-endian 16-bit words until at least `want` bits are buffered.
    ///
    /// `want` is at most [`REFILL_TARGET`] (32), so at most 47 bits are ever buffered and the
    /// shift below stays in range. The debug assertion documents that invariant.
    #[inline]
    fn refill(&mut self, want: u32) -> bool {
        debug_assert!(want <= REFILL_TARGET);
        while self.nbits < want {
            // A word is made up of two bytes; a stray trailing byte is not enough.
            if self.pos + 2 > self.data.len() {
                return false;
            }
            debug_assert!(self.nbits <= 48);
            let word = u16::from_le_bytes([self.data[self.pos], self.data[self.pos + 1]]) as u64;
            self.pos += 2;
            self.bits |= word << (64 - self.nbits - 16);
            self.nbits += 16;
        }
        true
    }

    #[inline]
    fn mask(bits: u32) -> u64 {
        // `bits` is at most 32 here; `1 << 64` is never formed.
        if bits == 0 {
            0
        } else {
            (1u64 << bits) - 1
        }
    }

    #[inline]
    fn take_bits(&mut self, bits: u32) -> u64 {
        debug_assert!(bits <= 32);
        debug_assert!(self.nbits >= bits);
        if bits == 0 {
            return 0;
        }
        let value = (self.bits >> (64 - bits)) & Self::mask(bits);
        self.bits <<= bits;
        self.nbits -= bits;
        value
    }

    pub fn read_bit(&mut self) -> Result<u16, DecodeFailed> {
        self.read_bits(1).map(|b| b as u16)
    }

    pub fn read_byte(&mut self) -> Option<u8> {
        // Called between blocks, when the bit cursor is word-aligned and no partial word can
        // be outstanding.
        debug_assert_eq!(self.nbits % 16, 0);
        let start = self.pos - (self.nbits / 8) as usize;
        if start >= self.data.len() {
            return None;
        }
        let byte = self.data[start];
        self.bits = 0;
        self.nbits = 0;
        self.pos = start + 1;
        Some(byte)
    }

    pub fn read_bits(&mut self, bits: u8) -> Result<u32, DecodeFailed> {
        assert!(bits <= 32);
        let want = bits as u32;
        // Reading zero bits is valid (several coded fields are zero-width) and must succeed
        // even at the very end of the chunk.
        if want == 0 {
            return Ok(0);
        }

        // Refill eagerly up to a full word and a half so subsequent peeks are cheap, but
        // fall back to satisfying just this read when near the end of the chunk.
        if !self.refill(want.max(REFILL_TARGET)) && !self.refill(want) {
            return Err(DecodeFailed::UnexpectedEof);
        }

        Ok(self.take_bits(want) as u32)
    }

    /// Consume `bits` already covered by a preceding [`Self::peek_bits`] of at least that
    /// many bits. This is the hot path for Huffman decoding: the code width is known only
    /// after the peek, so the caller cannot use [`Self::read_bits`] without a second refill
    /// attempt.
    #[inline]
    pub fn skip_bits(&mut self, bits: u8) -> Result<(), DecodeFailed> {
        assert!(bits <= 32);
        let want = bits as u32;
        if want == 0 {
            return Ok(());
        }
        if self.nbits < want {
            // The peek ran past the end of the chunk and invented zeroes; consuming real
            // bits for it is still required to make progress, but there are none.
            if !self.refill(want) {
                return Err(DecodeFailed::UnexpectedEof);
            }
        }
        self.take_bits(want);
        // Keep at least a word buffered so the next peek (the usual next operation) hits the
        // fast path without re-entering the refill loop.
        let _ = self.refill(16);
        Ok(())
    }

    /// Peek at the next `bits` bits without consuming them.
    ///
    /// Unlike [`Self::read_bits`], peeking is allowed to run past the end of the chunk, in
    /// which case the missing bits are treated as zeroes. The decoder peeks a whole tree
    /// width even when the final symbol is shorter.
    #[inline]
    pub fn peek_bits(&self, bits: u8) -> u32 {
        assert!(bits <= 32);
        let want = bits as u32;
        if want == 0 {
            return 0;
        }

        if self.nbits >= want {
            return ((self.bits >> (64 - want)) & Self::mask(want)) as u32;
        }

        // Assemble the buffered bits followed by look-ahead words, without mutating the
        // stream. Missing bytes read as zero.
        let mut value = if self.nbits > 0 {
            (self.bits >> (64 - self.nbits)) & Self::mask(self.nbits)
        } else {
            0
        };
        let mut have = self.nbits;
        let mut pos = self.pos;
        while have < want {
            let word = if pos + 2 <= self.data.len() {
                u16::from_le_bytes([self.data[pos], self.data[pos + 1]]) as u64
            } else {
                0
            };
            pos += 2;

            let take = (want - have).min(16);
            value = (value << take) | ((word >> (16 - take)) & Self::mask(take));
            have += take;
        }
        value as u32
    }

    pub fn read_u32_le(&mut self) -> Result<u32, DecodeFailed> {
        let lo = self.read_bits(16)?.to_le_bytes();
        let hi = self.read_bits(16)?.to_le_bytes();
        Ok(u32::from_le_bytes([lo[0], lo[1], hi[0], hi[1]]))
    }

    pub fn read_u24_be(&mut self) -> Result<u32, DecodeFailed> {
        let hi = self.read_bits(16)?;
        let lo = self.read_bits(8)?;
        Ok(hi << 8 | lo)
    }

    pub fn align(&mut self) -> Result<(), DecodeFailed> {
        // Skip to the next input word boundary. Being exactly on a boundary skips a whole
        // word, matching the historical word-at-a-time behaviour.
        let remainder = self.nbits % 16;
        let discard = if remainder == 0 { 16 } else { remainder };
        if !self.refill(discard) {
            return Err(DecodeFailed::UnexpectedEof);
        }
        self.take_bits(discard);
        Ok(())
    }

    /// Copies from the current (word-aligned) raw position to the destination output,
    /// ignoring the bit representation.
    pub fn read_raw(&mut self, output: &mut [u8]) -> Result<(), DecodeFailed> {
        debug_assert_eq!(self.nbits % 8, 0);
        let start = self.pos - (self.nbits / 8) as usize;
        if self.data.len() - start < output.len() {
            return Err(DecodeFailed::UnexpectedEof);
        }
        output.copy_from_slice(&self.data[start..start + output.len()]);

        // Drop whatever was buffered; the raw read supersedes it.
        self.bits = 0;
        self.nbits = 0;
        self.pos = start + output.len();
        Ok(())
    }

    pub fn remaining_bytes(&self) -> usize {
        debug_assert_eq!(self.nbits % 8, 0);
        self.data.len() - (self.pos - (self.nbits / 8) as usize)
    }
}

#[cfg(test)]
#[allow(clippy::unusual_byte_groupings)] // bit patterns are grouped to mirror the spec
mod tests {
    use super::*;

    #[test]
    fn read_sequential() {
        // 0..=10 and padding using the least amount of bits possible, read LTR
        let ns = [0b0_1_10_11_100_101_110_1u16, 0b11_1000_1001_1010_00u16];
        let bit_lengths = [1u8, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4];

        // Convert input sequence of 16-bit integers to byte-stream
        let mut bytes = Vec::with_capacity(ns.len() * 2);
        ns.iter().for_each(|n| bytes.extend(&n.to_le_bytes()));

        let mut bitstream = Bitstream::new(&bytes);
        bit_lengths
            .iter()
            .copied()
            .enumerate()
            .for_each(|(value, bit_length)| {
                assert_eq!(bitstream.read_bits(bit_length), Ok(value as u32));
            });
    }

    #[test]
    fn read_32le() {
        let bytes = [0x56, 0x78, 0x12, 0x34];
        let mut bitstream = Bitstream::new(&bytes);

        assert_eq!(bitstream.read_u32_le(), Ok(873625686));
    }

    #[test]
    fn read_24be() {
        let ns = [0b0000_1100_0001_1000_u16, 0b0001_1000_0011_0000_u16];
        let mut bytes = Vec::with_capacity(ns.len() * 2);
        ns.iter().for_each(|n| bytes.extend(&n.to_le_bytes()));

        let mut bitstream = Bitstream::new(&bytes);

        assert_eq!(bitstream.read_bits(4), Ok(0));
        assert_eq!(bitstream.read_u24_be(), Ok(0b1100_0001_1000_0001_1000_0011));
        assert_eq!(bitstream.read_bits(4), Ok(0));
    }

    #[test]
    fn align() {
        let bytes = [0b0100_0000, 0b0010_0000, 0b1000_0000, 0b0110_0000];
        let mut bitstream = Bitstream::new(&bytes);

        assert_eq!(bitstream.read_bits(3), Ok(1));
        bitstream.align().unwrap();
        assert_eq!(bitstream.read_bits(3), Ok(3));
    }

    #[test]
    fn no_remain_after_aligned() {
        let bytes = [0b0100_0000, 0b0010_0000, 0b1000_0000, 0b0110_0000];
        let mut bitstream = Bitstream::new(&bytes);

        bitstream.read_bits(3).unwrap();
        assert_ne!(bitstream.nbits % 16, 0);

        bitstream.align().unwrap();
        assert_eq!(bitstream.nbits % 16, 0);

        bitstream.read_bits(16).unwrap();
        assert_eq!(bitstream.nbits % 16, 0);
    }

    #[test]
    fn check_read_bit() {
        let bytes = [0b0110_1001, 0b1001_0110];
        let mut bitstream_1 = Bitstream::new(&bytes);
        let mut bitstream_n = Bitstream::new(&bytes);

        (0..16).for_each(|_| {
            assert_eq!(
                bitstream_1.read_bit().map(|b| b as u32),
                bitstream_n.read_bits(1)
            )
        });
    }

    #[test]
    fn read_bit_positions_match_description() {
        // bits _abcdefgh_ijklmnop_qrstuvwx_yzABCDEF become:
        let bit_indices: [u32; 32] = [
            8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 24, 25, 26, 27, 28, 29, 30, 31,
            16, 17, 18, 19, 20, 21, 22, 23,
        ];
        for (index, bit_index) in bit_indices.iter().copied().enumerate() {
            let n = 1u32.rotate_right(1).rotate_right(bit_index);
            let bytes = n.to_be_bytes();

            let mut bitstream = Bitstream::new(&bytes);

            if index != 0 {
                assert_eq!(bitstream.read_bits(index as u8), Ok(0));
            }

            assert_eq!(bitstream.read_bit(), Ok(1));

            if let Some(remaining) = 31usize.checked_sub(index) {
                assert_eq!(bitstream.read_bits(remaining as u8), Ok(0));
            }
        }
    }

    #[test]
    fn read_equals_peek() {
        for index in 0..20 {
            let n =
                (0b11_0_111_0_11111_0_1111111_0_11111111111_0_1111111111111u64).rotate_left(index);

            let bytes = n.to_be_bytes();
            for offset in 0..20 {
                for size in 0..20 {
                    let mut bitstream = Bitstream::new(&bytes);
                    bitstream.read_bits(offset).unwrap();

                    let peeked = bitstream.peek_bits(size);
                    assert_eq!(
                        bitstream.read_bits(size),
                        Ok(peeked),
                        "offset={offset}, size={size}, bytes={n:032b}",
                    );
                }
            }
        }
    }

    #[test]
    fn peek_past_end_is_zero() {
        let bytes = [0xFF, 0xFF];
        let mut bitstream = Bitstream::new(&bytes);
        bitstream.read_bits(16).unwrap();
        assert_eq!(bitstream.peek_bits(16), 0);
        assert_eq!(bitstream.peek_bits(32), 0);
    }

    #[test]
    fn read_past_end_errors() {
        let bytes = [0xFF, 0xFF];
        let mut bitstream = Bitstream::new(&bytes);
        bitstream.read_bits(16).unwrap();
        assert_eq!(bitstream.read_bits(1), Err(DecodeFailed::UnexpectedEof));
    }

    #[test]
    fn odd_trailing_byte_is_eof() {
        let bytes = [0x12];
        let mut bitstream = Bitstream::new(&bytes);
        assert_eq!(bitstream.read_bits(8), Err(DecodeFailed::UnexpectedEof));
    }
}

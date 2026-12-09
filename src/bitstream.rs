/// An LZXD bitstream is encoded as a sequence of aligned 16-bit integers stored in the
/// least-significant- byte to most-significant-byte order, also known as byte-swapped,
/// or little-endian, words. Given an input stream of bits named a, b, c,..., x, y, z,
/// A, B, C, D, E, F, the output byte stream MUST be as [ 0| 1| 2| 3|...|30|31].
///
/// It is worth mentioning that older revisions of the document explain this better:
///
/// > Given an input stream of bits named a, b, c, ..., x, y, z, A, B, C, D, E, F, the
/// > output byte stream (with byte boundaries highlighted) would be as follows:
/// > [i|j|k|l|m|n|o#p|a|b|c|d|e|f|g|h#y|z|A|B|C|D|E|F#q|r|s|t|u|v|w|x]
use crate::DecodeFailed;

/// Reader for the LZXD bitstream.
///
/// The wire format groups bits into little-endian 16-bit words whose bits are
/// consumed from the most significant bit towards the least significant one.
/// The reader keeps the not-yet-consumed bits in `acc`, right-aligned with the
/// first upcoming bit at position `cnt - 1`; `cnt` is the number of valid bits.
/// Refilling appends the next wire word (16 bits) to the reservoir.
pub struct Bitstream<'a> {
    buffer: &'a [u8],
    acc: u32,
    cnt: u8,
}

impl<'a> Bitstream<'a> {
    pub fn new(buffer: &'a [u8]) -> Self {
        Self {
            buffer,
            acc: 0,
            cnt: 0,
        }
    }

    /// Number of bytes of the input slice that have not yet been pulled into a
    /// word reader or consumed as raw bytes.
    pub fn remaining_bytes(&self) -> usize {
        self.buffer.len()
    }

    /// Load the next little-endian 16-bit word from the byte buffer and append
    /// its 16 wire bits to the reservoir.
    fn refill_word(&mut self) -> Result<(), DecodeFailed> {
        let word = self
            .buffer
            .split_first_chunk::<2>()
            .ok_or(DecodeFailed::UnexpectedEof)?
            .0;
        let w = u16::from_le_bytes(*word) as u32;
        self.buffer = &self.buffer[2..];

        // Append after the `cnt` pending bits. `cnt` is at most 15 here because
        // a refill is only needed when a read needs more bits than available.
        self.acc = (self.acc << 16) | w;
        self.cnt += 16;
        Ok(())
    }

    #[inline]
    pub fn read_bit(&mut self) -> Result<u16, DecodeFailed> {
        self.read_bits_oneword(1)
    }

    /// Read from the bitstream, no more than 16 bits (one word).
    #[inline]
    fn read_bits_oneword(&mut self, bits: u8) -> Result<u16, DecodeFailed> {
        debug_assert!(bits <= 16);

        if self.cnt < bits {
            self.refill_word()?;
            // A refill appends 16 bits; since `bits <= 16` and `cnt < bits`,
            // the reservoir now holds at least 16 bits and suffices.
        }

        let shift = self.cnt - bits;
        let value = ((self.acc >> shift) & low_mask(bits)) as u16;
        self.cnt = shift;
        Ok(value)
    }

    #[inline(always)]
    pub fn read_bits(&mut self, bits: u8) -> Result<u32, DecodeFailed> {
        debug_assert!(bits <= 32);
        if bits <= 16 {
            self.read_bits_oneword(bits).map(u32::from)
        } else {
            // Read the two words that make up the value.
            let w0 = self.read_bits_oneword(16)? as u32;
            let w1 = self.read_bits_oneword(bits - 16)? as u32;
            Ok((w0 << (bits - 16)) | w1)
        }
    }

    /// Peek at the next `bits` stream bits (at most 16) without advancing.
    #[inline]
    fn peek_bits_oneword(&self, bits: u8) -> u16 {
        debug_assert!(bits <= 16);

        if self.cnt >= bits {
            let shift = self.cnt - bits;
            return ((self.acc >> shift) & low_mask(bits)) as u16;
        }

        // The lookahead crosses into the next wire word. Assemble the pending
        // reservoir bits with the leading bits of the following word. Missing
        // trailing bytes are treated as zeros (end-of-chunk lookahead).
        let hi = self.acc & low_mask(self.cnt);
        let need = bits - self.cnt;

        let next_word = if self.buffer.len() >= 2 {
            u16::from_le_bytes([self.buffer[0], self.buffer[1]]) as u32
        } else if self.buffer.len() == 1 {
            self.buffer[0] as u32
        } else {
            0
        };
        let lo = (next_word >> (16 - need as u32)) & low_mask(need);

        ((hi << need) | lo) as u16
    }

    #[inline(always)]
    pub fn peek_bits(&self, bits: u8) -> u32 {
        debug_assert!(bits <= 32);
        if bits <= 16 {
            u32::from(self.peek_bits_oneword(bits))
        } else {
            // The only >16 peek is not used by tree decoding; keep a correct
            // fallback by reading through a temporary copy.
            let mut advanced_stream = Self {
                buffer: self.buffer,
                acc: self.acc,
                cnt: self.cnt,
            };
            let w0 = advanced_stream.read_bits_oneword(16).unwrap_or(0) as u32;
            let w1 = advanced_stream.peek_bits_oneword(bits - 16) as u32;
            (w0 << (bits - 16)) | w1
        }
    }

    pub fn read_u32_le(&mut self) -> Result<u32, DecodeFailed> {
        let lo = self.read_bits_oneword(16)?.to_le_bytes();
        let hi = self.read_bits_oneword(16)?.to_le_bytes();
        Ok(u32::from_le_bytes([lo[0], lo[1], hi[0], hi[1]]))
    }

    pub fn read_u24_be(&mut self) -> Result<u32, DecodeFailed> {
        let hi = self.read_bits(16)?;
        let lo = self.read_bits(8)?;
        Ok(hi << 8 | lo)
    }

    /// Align the bitstream to the next 16-bit word boundary.
    pub fn align(&mut self) -> Result<(), DecodeFailed> {
        if self.cnt == 0 {
            self.read_bits(16)?;
        } else {
            // Discard the unconsumed tail of the current word; the next read
            // refills from the following pair of bytes.
            self.cnt = 0;
            self.acc = 0;
        }
        Ok(())
    }

    /// Read a single raw byte from the unconsumed byte buffer, if any.
    pub fn read_byte(&mut self) -> Option<u8> {
        let byte = *self.buffer.first()?;
        self.buffer = &self.buffer[1..];
        Some(byte)
    }

    /// Copies from the current buffer to the destination output ignoring the
    /// bit representation.
    pub fn read_raw(&mut self, output: &mut [u8]) -> Result<(), DecodeFailed> {
        if self.buffer.len() < output.len() {
            return Err(DecodeFailed::UnexpectedEof);
        }
        output.copy_from_slice(&self.buffer[..output.len()]);
        self.buffer = &self.buffer[output.len()..];
        Ok(())
    }
}

/// Low `bits` bits mask, with `bits == 16` producing all ones without shifting
/// a 16-bit value by 16 (which would overflow in debug builds).
#[inline]
fn low_mask(bits: u8) -> u32 {
    if bits == 16 {
        u32::MAX
    } else {
        (1u32 << bits) - 1
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn read_sequential() {
        // 0..=10 and padding using the least amount of bits possible, read LTR.
        // The two words pack the bit sequences
        // `0 1 10 11 100 101 110 1` and `11 1000 1001 1010 00`.
        let ns = [0x6E5D_u16, 0xE268_u16];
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
        assert_ne!(bitstream.cnt, 0);

        bitstream.align().unwrap();
        assert_eq!(bitstream.cnt, 0);

        bitstream.read_bits(16).unwrap();
        assert_eq!(bitstream.cnt, 0);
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
            );
        });
    }

    #[test]
    fn read_bit_positions_match_description() {
        // bits _abcdefgh_ijklmnop_qrstuvwx_yzABCDEF become:
        let bit_indices: [u32; 32] = [
            8,  // i
            9,  // j
            10, // k
            11, // l
            12, // m
            13, // n
            14, // o
            15, // p
            0,  // a
            1,  // b
            2,  // c
            3,  // d
            4,  // e
            5,  // f
            6,  // g
            7,  // h
            24, // y
            25, // z
            26, // A
            27, // B
            28, // C
            29, // D
            30, // E
            31, // F
            16, // q
            17, // r
            18, // s
            19, // t
            20, // u
            21, // v
            22, // w
            23, // x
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
            let n = (0x377D_FDFF_DFFF_u64).rotate_left(index);

            let bytes = n.to_be_bytes();
            for offset in 0..20 {
                for size in 0..20 {
                    let mut bitstream = Bitstream::new(&bytes);
                    bitstream.read_bits(offset).unwrap();

                    let peeked = bitstream.peek_bits(size as u8);
                    assert_eq!(
                        bitstream.read_bits(size as u8),
                        Ok(peeked),
                        "offset={offset}, size={size}, bytes={n:032b}",
                    );
                }
            }
        }
    }

    #[test]
    fn truncated_word_is_error_not_panic() {
        // A single trailing byte cannot supply a full 16-bit word for a real read.
        let mut bs = Bitstream::new(&[0x00]);
        assert_eq!(bs.read_bits(16), Err(DecodeFailed::UnexpectedEof));
        let mut bs = Bitstream::new(&[]);
        assert_eq!(bs.read_bits(1), Err(DecodeFailed::UnexpectedEof));
        // Peeking at a truncated tail zero-fills instead of indexing out of bounds.
        let bs = Bitstream::new(&[0x00]);
        let _ = bs.peek_bits(16);
    }
}

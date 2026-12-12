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

#[inline]
fn mask(bits: u8) -> u16 {
    ((1u32 << bits) as u16).wrapping_sub(1)
}

/// Reads an LZXD bitstream.
///
/// This is a faithful port of the classic reader: one little-endian 16-bit word is held in the
/// accumulator and bits are taken from its most-significant end. Every operation that used to
/// panic on truncated or corrupted input (an outdated `assert!`, indexing a lone trailing byte,
/// shifting by 32, or unwrapping an EOF result) now returns `DecodeFailed::UnexpectedEof`
/// instead. For any input the old reader accepted, the results are identical.
pub struct Bitstream<'a> {
    buffer: &'a [u8],
    /// The word currently being consumed; its first unconsumed bit is the most-significant one.
    n: u16,
    /// How many bits of `n` have not been consumed yet.
    remaining: u8,
}

impl<'a> Bitstream<'a> {
    pub fn new(buffer: &'a [u8]) -> Self {
        Self {
            buffer,
            n: 0,
            remaining: 0,
        }
    }

    /// Advance the buffer to the next 16-bit integer.
    #[inline]
    fn next_word(&self) -> Option<u16> {
        if self.buffer.len() < 2 {
            None
        } else {
            Some(u16::from_le_bytes([self.buffer[0], self.buffer[1]]))
        }
    }

    #[inline(always)]
    fn advance_buffer(&mut self) -> Result<(), DecodeFailed> {
        if self.buffer.len() < 2 {
            return Err(DecodeFailed::UnexpectedEof);
        }

        self.remaining = 16;
        self.n = u16::from_le_bytes([self.buffer[0], self.buffer[1]]);
        self.buffer = &self.buffer[2..];
        Ok(())
    }

    /// Make sure there is a word to read from.
    #[inline]
    fn ensure_word(&mut self) -> Result<(), DecodeFailed> {
        if self.remaining == 0 {
            self.advance_buffer()?;
        }
        Ok(())
    }

    pub fn read_bit(&mut self) -> Result<u16, DecodeFailed> {
        self.ensure_word()?;

        self.remaining -= 1;
        self.n = self.n.rotate_left(1);
        Ok(self.n & 1)
    }

    /// Read a single byte from the raw (byte aligned) stream.
    ///
    /// Like the classic reader this looks at the next untouched byte in the input, ignoring any
    /// partially-consumed word. It is only used after alignment, where the two coincide.
    pub fn read_byte(&mut self) -> Option<u8> {
        if self.buffer.is_empty() {
            return None;
        }
        let byte = self.buffer[0];
        self.buffer = &self.buffer[1..];
        Some(byte)
    }

    /// Read from the bitstream, no more than 16 bits (one word).
    #[inline(always)]
    fn read_bits_oneword(&mut self, bits: u8) -> Result<u16, DecodeFailed> {
        debug_assert!(bits <= 16);

        Ok(if bits <= self.remaining {
            self.remaining -= bits;
            self.n = self.n.rotate_left(bits as u32);
            self.n & ((1u32 << bits) as u16).wrapping_sub(1)
        } else {
            // No need to store the `rotate_left` result in `n`, it is about to be overwritten.
            let hi = self.n.rotate_left(self.remaining as u32)
                & ((1u32 << self.remaining) as u16).wrapping_sub(1);
            let bits = bits - self.remaining;
            self.advance_buffer()?;

            self.remaining -= bits;
            self.n = self.n.rotate_left(bits as u32);
            // `bits` may be 16, which would overflow a 16-bit left shift; operate on `u32`.
            let lo = self.n & ((1u32 << bits) as u16).wrapping_sub(1);

            ((hi as u32) << bits) as u16 | lo
        })
    }

    pub fn read_bits(&mut self, bits: u8) -> Result<u32, DecodeFailed> {
        debug_assert!(bits <= 32);
        if bits <= 16 {
            self.read_bits_oneword(bits).map(|w| w as u32)
        } else {
            // Read the two words.
            let w0 = self.read_bits_oneword(16)? as u32;
            let w1 = self.read_bits_oneword(bits - 16)? as u32;

            Ok((w0 << (bits - 16)) | w1)
        }
    }

    /// Peek at the next `bits` bits without consuming them, no more than 16 bits (one word).
    #[inline(always)]
    fn peek_bits_oneword(&self, bits: u8) -> u16 {
        debug_assert!(bits <= 16);

        if bits <= self.remaining {
            self.n.rotate_left(bits as u32) & ((1u32 << bits) as u16).wrapping_sub(1)
        } else {
            let hi = self.n.rotate_left(self.remaining as u32)
                & ((1u32 << self.remaining) as u16).wrapping_sub(1);
            let bits = bits - self.remaining;

            // A peek may reach past the end of the chunk, due to the way the decoder is
            // implemented. Missing bits are treated as zero.
            let n = if self.buffer.len() < 2 {
                0
            } else {
                u16::from_le_bytes([self.buffer[0], self.buffer[1]])
            };
            let lo = n.rotate_left(bits as u32) & ((1u32 << bits) as u16).wrapping_sub(1);

            ((hi as u32) << bits) as u16 | lo
        }
    }

    /// Peek the next `bits` bits (at most 16), then advance past `consume` of them.
    ///
    /// Equivalent to `peek_bits(bits)` followed by `skip_bits(consume)`, but performs the
    /// straddling-word combine only once. Used by `Tree::decode_element`.
    #[inline(always)]
    pub(crate) fn peek_and_skip(&mut self, bits: u8, skip: u8) -> Result<u16, DecodeFailed> {
        debug_assert!(bits <= 16 && skip <= bits);

        if bits <= self.remaining {
            let value = self.n.rotate_left(bits as u32) & mask(bits);
            self.remaining -= skip;
            self.n = self.n.rotate_left(skip as u32);
            return Ok(value);
        }

        // Value: assemble from current word + next word (peek semantics, zero past the end).
        let value = self.peek_bits_oneword(bits);

        if skip <= self.remaining {
            // `skip` fits in the current word even though `bits` did not. (Possible when a
            // short code straddles: skip is the code length in practice, but keep it general.)
            self.remaining -= skip;
            self.n = self.n.rotate_left(skip as u32);
        } else if let Some(next) = self.next_word() {
            let in_next = skip - self.remaining;
            self.n = next;
            self.remaining = 16 - in_next;
            self.n = self.n.rotate_left(in_next as u32);
            self.buffer = &self.buffer[2..];
        } else {
            let skip = skip - self.remaining;
            self.advance_buffer()?;
            self.remaining -= skip;
            self.n = self.n.rotate_left(skip as u32);
        }

        Ok(value)
    }

    /// Peek at the next `bits` bits without consuming them.
    ///
    /// Reads may extend beyond the end of the chunk; the bits the implementation cannot see are
    /// treated as zero, which matches the "pretend there are just zeros after" rule the decoder
    /// relies on at a chunk's tail.
    pub fn peek_bits(&self, bits: u8) -> u32 {
        debug_assert!(bits <= 32);
        if bits <= 16 {
            self.peek_bits_oneword(bits) as u32
        } else {
            // Read the first word through a throwaway copy, then peek the rest.
            let mut advanced_stream = Self {
                buffer: self.buffer,
                n: self.n,
                remaining: self.remaining,
            };
            let w0 = match advanced_stream.read_bits_oneword(16) {
                Ok(w) => w as u32,
                Err(_) => return 0,
            };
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

    pub fn align(&mut self) -> Result<(), DecodeFailed> {
        if self.remaining == 0 {
            self.read_bits(16)?;
        } else {
            self.remaining = 0;
        }
        Ok(())
    }

    /// Copies from the current buffer to the destination output ignoring the representation.
    pub fn read_raw(&mut self, output: &mut [u8]) -> Result<(), DecodeFailed> {
        if self.buffer.len() < output.len() {
            return Err(DecodeFailed::UnexpectedEof);
        }
        output.copy_from_slice(&self.buffer[..output.len()]);
        self.buffer = &self.buffer[output.len()..];
        Ok(())
    }

    /// Number of whole bytes left in the stream. Only meaningful when the reader is byte
    /// aligned, which is the only way this is used.
    pub fn remaining_bytes(&self) -> usize {
        self.buffer.len()
    }
}

#[cfg(test)]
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
        assert_ne!(bitstream.remaining, 0);

        bitstream.align().unwrap();
        assert_eq!(bitstream.remaining, 0);

        bitstream.read_bits(16).unwrap();
        assert_eq!(bitstream.remaining, 0);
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
            eprintln!("index={index}, bit_index={bit_index}, bytes={n:032b}");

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
    fn short_stream_reads_are_errors() {
        let mut bitstream = Bitstream::new(&[]);
        assert_eq!(bitstream.read_bits(1), Err(DecodeFailed::UnexpectedEof));
        assert_eq!(bitstream.read_bit(), Err(DecodeFailed::UnexpectedEof));

        // An odd trailing byte is not a whole word and must not panic.
        let mut bitstream = Bitstream::new(&[0xFF]);
        assert_eq!(bitstream.read_bits(17), Err(DecodeFailed::UnexpectedEof));
    }

    #[test]
    fn short_stream_peek_is_zero_filled() {
        let bitstream = Bitstream::new(&[]);
        assert_eq!(bitstream.peek_bits(1), 0);
        assert_eq!(bitstream.peek_bits(16), 0);
        assert_eq!(bitstream.peek_bits(32), 0);

        // A lone trailing byte cannot form a 16-bit word, so nothing is readable from it.
        let bitstream = Bitstream::new(&[0xAA]);
        assert_eq!(bitstream.peek_bits(16), 0);
    }

    #[test]
    fn read_raw_after_align() {
        let bytes = [0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC];
        let mut bitstream = Bitstream::new(&bytes);
        assert_eq!(bitstream.read_bits(1), Ok(0));
        bitstream.align().unwrap();

        let mut output = [0u8; 4];
        bitstream.read_raw(&mut output).unwrap();
        assert_eq!(output, [0x56, 0x78, 0x9A, 0xBC]);
    }
}

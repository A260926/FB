use alloc::borrow::Cow;
use alloc::vec::Vec;
use core::iter;
use core::mem;

use super::decoder::{DecodingError, OutputBuffer, PLTE_CHANNELS};
use crate::MemoryLimit;
use crate::common::Frame;

pub(crate) const N_CHANNELS: usize = 4;

/// Maximum number of bytes by which an output buffer may grow in one step while
/// decoding. Growth aims at roughly sixteen steps per frame; bounding the step
/// keeps the transient allocation overshoot (capacity beyond length) small even
/// for multi-megabyte frames, while a frame whose declared size is huge but whose
/// actual pixel data is tiny never allocates anywhere near its declared size.
const MAX_STEP: usize = 256 * 1024;

/// Maximum size of the indexed scratch buffer used when expanding to RGBA.
const RGBA_CHUNK: usize = 4 * 1024;

/// Number of bytes to add to the output buffer in one decoding step.
///
/// The step always covers whole pixels, and is aligned to the output's pixel
/// size so that the decoder is never handed a partial pixel.
#[inline]
fn growth_step(target: usize, color_output: ColorOutput) -> usize {
    let unit = match color_output {
        ColorOutput::Indexed => 1,
        ColorOutput::RGBA => N_CHANNELS,
    };
    // `div_ceil` keeps the step >= 1 even for tiny frames.
    let step = target.div_ceil(16).clamp(1, MAX_STEP);
    step.div_ceil(unit) * unit
}

/// Ensures `vec` has at least `len` bytes, zero-filling the added range.
///
/// The `Vec` is grown with exact reservations so that its capacity tracks the
/// amount of pixel data actually decoded as closely as possible.
#[inline]
fn grow_to(vec: &mut Vec<u8>, len: usize) -> Result<(), DecodingError> {
    if len > vec.len() {
        vec.try_reserve_exact(len - vec.len())
            .map_err(|_| DecodingError::OutOfMemory)?;
        vec.resize(len, 0);
    }
    Ok(())
}

/// Output mode for the image data
#[derive(Clone, Copy, Debug, PartialEq)]
#[repr(u8)]
pub enum ColorOutput {
    /// The decoder expands the image data to 32bit RGBA.
    /// This affects:
    ///
    ///  - The buffer buffer of the `Frame` returned by [`Decoder::read_next_frame`].
    ///  - `Decoder::fill_buffer`, `Decoder::buffer_size` and `Decoder::line_length`.
    RGBA = 0,
    /// The decoder returns the raw indexed data.
    Indexed = 1,
}

pub(crate) type FillBufferCallback<'a> =
    &'a mut dyn FnMut(&mut OutputBuffer<'_>) -> Result<usize, DecodingError>;

/// Deinterlaces and expands to RGBA if needed
pub(crate) struct PixelConverter {
    color_output: ColorOutput,
    buffer: Vec<u8>,
    global_palette: Option<Vec<u8>>,
}

impl PixelConverter {
    pub(crate) const fn new(color_output: ColorOutput) -> Self {
        Self {
            color_output,
            buffer: Vec::new(),
            global_palette: None,
        }
    }

    /// Enforces the configured memory limit for a frame.
    ///
    /// Returns the number of bytes an output buffer for the frame has.
    pub(crate) fn check_buffer_size(
        &self,
        frame: &Frame<'_>,
        memory_limit: &MemoryLimit,
    ) -> Result<usize, DecodingError> {
        let pixel_bytes = memory_limit
            .buffer_size(self.color_output, frame.width, frame.height)
            .ok_or_else(|| DecodingError::OutOfMemory)?;

        debug_assert_eq!(
            pixel_bytes,
            self.buffer_size(frame).unwrap(),
            "Checked computation diverges from required buffer size"
        );
        Ok(pixel_bytes)
    }

    #[inline]
    pub(crate) fn read_frame(
        &mut self,
        frame: &mut Frame<'_>,
        data_callback: FillBufferCallback<'_>,
        memory_limit: &MemoryLimit,
    ) -> Result<(), DecodingError> {
        // This both enforces the declared-size memory limit (and thus the
        // `OutOfMemory` behaviour for oversized frames) and gives us the target
        // size of the buffer.
        let pixel_bytes = self.check_buffer_size(frame, memory_limit)?;
        // A buffer left over from a previous frame can be reused as is; the
        // decoding loop below starts empty and grows lazily.
        let mut vec = match mem::replace(&mut frame.buffer, Cow::Borrowed(&[])) {
            Cow::Owned(vec) if vec.capacity() >= pixel_bytes => vec,
            _ => Vec::new(),
        };
        let result = self.decode_frame_into_vec(frame, &mut vec, pixel_bytes, data_callback);
        frame.buffer = Cow::Owned(vec);
        frame.interlaced = false;
        result
    }

    /// Decodes the current frame into `out`, growing it only as pixel data is
    /// actually produced.
    ///
    /// `target` is the number of bytes a fully decoded frame occupies. The
    /// buffer is never grown beyond what has been decoded so far (plus one small
    /// step), which keeps peak memory proportional to the real content of a
    /// (possibly malformed or truncated) frame rather than to its declared
    /// dimensions.
    pub(crate) fn decode_frame_into_vec(
        &mut self,
        frame: &Frame<'_>,
        out: &mut Vec<u8>,
        target: usize,
        data_callback: FillBufferCallback<'_>,
    ) -> Result<(), DecodingError> {
        out.clear();
        if target == 0 {
            // Frames with a zero width or height carry no pixels; hand them out
            // as empty frames in every output mode.
            return Ok(());
        }
        if frame.interlaced {
            self.decode_interlaced(frame, out, target, data_callback)
        } else {
            self.decode_contiguous(frame, out, target, data_callback)
        }
    }

    fn decode_contiguous(
        &mut self,
        frame: &Frame<'_>,
        out: &mut Vec<u8>,
        target: usize,
        data_callback: FillBufferCallback<'_>,
    ) -> Result<(), DecodingError> {
        let mut written = 0usize;
        while written < target {
            let end = (written + growth_step(target, self.color_output)).min(target);
            grow_to(out, end)?;
            match self.fill_buffer(frame, &mut out[written..end], data_callback) {
                Ok(filled) if filled == end - written => {}
                // The frame's pixel data ended before the declared size was
                // reached, or the stream ended prematurely (also reported as
                // `UnexpectedEof` by the callback).
                Ok(_) | Err(DecodingError::UnexpectedEof) => {
                    return Err(DecodingError::Truncated);
                }
                Err(e) => return Err(e),
            }
            written = end;
        }
        debug_assert_eq!(out.len(), target);
        Ok(())
    }

    fn decode_interlaced(
        &mut self,
        frame: &Frame<'_>,
        out: &mut Vec<u8>,
        target: usize,
        data_callback: FillBufferCallback<'_>,
    ) -> Result<(), DecodingError> {
        let width = self.line_length(frame);
        let mut row_iter = InterlaceIterator {
            len: frame.height,
            next: 0,
            pass: Pass(0),
        };
        for (row, pass) in &mut row_iter {
            // this can't overflow 32-bit, because row never equals (maximum) height
            let start = row * width;
            let end = start + width;
            grow_to(out, end)?;
            let filled = match self.fill_buffer(frame, &mut out[start..end], data_callback) {
                Ok(filled) => filled,
                Err(DecodingError::UnexpectedEof) => 0,
                Err(e) => return Err(e),
            };
            if filled < width {
                match pass.0 {
                    0 => out[start + filled..end].fill(0),
                    1 => out.copy_within((row - 4) * width..(row - 4) * width + width, start),
                    2 => out.copy_within((row - 2) * width..(row - 2) * width + width, start),
                    3 => out.copy_within((row - 1) * width..(row - 1) * width + width, start),
                    _ => unreachable!(),
                };
                // The pixel data ended here; nothing that follows can contain
                // more pixels. Stop decoding and leave the buffer at the size
                // of the rows decoded so far, instead of allocating the rest of
                // the declared frame.
                return Err(DecodingError::Truncated);
            }
        }
        debug_assert_eq!(out.len(), target);
        Ok(())
    }

    #[inline]
    pub(crate) const fn buffer_size(&self, frame: &Frame<'_>) -> Option<usize> {
        self.line_length(frame).checked_mul(frame.height as usize)
    }

    #[inline]
    pub(crate) const fn line_length(&self, frame: &Frame<'_>) -> usize {
        use self::ColorOutput::{Indexed, RGBA};
        match self.color_output {
            RGBA => frame.width as usize * N_CHANNELS,
            Indexed => frame.width as usize,
        }
    }

    /// Use `read_into_buffer` to deinterlace
    #[inline(never)]
    pub(crate) fn fill_buffer(
        &mut self,
        current_frame: &Frame<'_>,
        mut buf: &mut [u8],
        data_callback: FillBufferCallback<'_>,
    ) -> Result<usize, DecodingError> {
        let original_len = buf.len();
        if original_len == 0 || self.line_length(current_frame) == 0 {
            // Frames with a zero width or height carry no pixel data, and an
            // empty buffer has nothing to fill. Both are valid "empty frame"
            // inputs rather than malformed ones.
            return Ok(0);
        }
        loop {
            let decode_into = match self.color_output {
                // When decoding indexed data, LZW can write the pixels directly
                ColorOutput::Indexed => &mut buf[..],
                // When decoding RGBA, the pixel data will be expanded by a factor of 4,
                // and it's simpler to decode indexed pixels to another buffer first
                ColorOutput::RGBA => {
                    let needed = buf.len() / N_CHANNELS;
                    if needed == 0 {
                        return Err(DecodingError::format("odd-sized buffer"));
                    }
                    // Keep the scratch buffer small: a malformed frame must not
                    // make us allocate an indexed buffer of its declared size.
                    if self.buffer.len() < RGBA_CHUNK {
                        self.buffer
                            .try_reserve(RGBA_CHUNK - self.buffer.len())
                            .map_err(|_| DecodingError::OutOfMemory)?;
                        self.buffer.resize(RGBA_CHUNK, 0);
                    }
                    let buffer_size = needed.min(RGBA_CHUNK);
                    &mut self.buffer[..buffer_size]
                }
            };
            let decode_into_len = decode_into.len();
            match data_callback(&mut OutputBuffer::Slice(decode_into)) {
                Ok(0) => return Ok(original_len - buf.len()),
                Ok(bytes_decoded) => {
                    if bytes_decoded > decode_into_len {
                        return Err(DecodingError::format("decoder produced too much data"));
                    }
                    match self.color_output {
                        ColorOutput::RGBA => {
                            let transparent = current_frame.transparent;
                            let palette: &[u8] = current_frame
                                .palette
                                .as_deref()
                                .or(self.global_palette.as_deref())
                                .unwrap_or_default(); // next_frame_info already checked it won't happen

                            let (pixels, rest) = buf.split_at_mut(bytes_decoded * N_CHANNELS);
                            buf = rest;

                            for (rgba, idx) in pixels
                                .chunks_exact_mut(N_CHANNELS)
                                .zip(self.buffer[..bytes_decoded].iter().copied())
                            {
                                let plte_offset = PLTE_CHANNELS * idx as usize;
                                if let Some(colors) =
                                    palette.get(plte_offset..plte_offset + PLTE_CHANNELS)
                                {
                                    rgba[0] = colors[0];
                                    rgba[1] = colors[1];
                                    rgba[2] = colors[2];
                                    rgba[3] = if let Some(t) = transparent {
                                        if t == idx { 0x00 } else { 0xFF }
                                    } else {
                                        0xFF
                                    };
                                }
                            }
                        }
                        ColorOutput::Indexed => {
                            buf = &mut buf[bytes_decoded..];
                        }
                    }
                    if buf.is_empty() {
                        return Ok(original_len);
                    }
                }
                Err(DecodingError::UnexpectedEof) => {
                    return Ok(original_len - buf.len());
                }
                Err(e) => return Err(e),
            }
        }
    }

    pub(crate) fn global_palette(&self) -> Option<&[u8]> {
        self.global_palette.as_deref()
    }

    pub(crate) fn set_global_palette(&mut self, palette: Vec<u8>) {
        self.global_palette = if !palette.is_empty() {
            Some(palette)
        } else {
            None
        };
    }

    /// Applies deinterlacing
    ///
    /// Set `frame.interlaced = false` afterwards if you're putting the buffer back into the `Frame`
    pub(crate) fn read_into_buffer(
        &mut self,
        frame: &Frame<'_>,
        buf: &mut [u8],
        data_callback: FillBufferCallback<'_>,
    ) -> Result<(), DecodingError> {
        if frame.interlaced {
            let width = self.line_length(frame);
            let mut row_iter = InterlaceIterator {
                len: frame.height,
                next: 0,
                pass: Pass(0),
            };
            let mut truncated = false;
            for (row, pass) in &mut row_iter {
                // this can't overflow 32-bit, because row never equals (maximum) height
                let start = row * width;
                // Handle a too-small buffer and 32-bit usize overflow without panicking
                let line = buf
                    .get_mut(start..)
                    .and_then(|b| b.get_mut(..width))
                    .ok_or_else(|| DecodingError::format("buffer too small"))?;
                let filled = self.fill_buffer(frame, line, data_callback)?;
                if filled < line.len() {
                    truncated = true;
                    match pass.0 {
                        0 => line[filled..].fill(0),
                        1 => buf.copy_within((row - 4) * width..(row - 4) * width + width, start),
                        2 => buf.copy_within((row - 2) * width..(row - 2) * width + width, start),
                        3 => buf.copy_within((row - 1) * width..(row - 1) * width + width, start),
                        _ => unreachable!(),
                    };
                }
            }
            if truncated {
                return Err(DecodingError::Truncated);
            }
        } else {
            let buf = self
                .buffer_size(frame)
                .and_then(|buffer_size| buf.get_mut(..buffer_size))
                .ok_or_else(|| DecodingError::format("buffer too small"))?;
            let filled = self.fill_buffer(frame, buf, data_callback)?;
            if filled < buf.len() {
                // Once MSRV is >= 1.95:
                // core::hint::cold_path();
                buf[filled..].fill(0);
                return Err(DecodingError::Truncated);
            }
        };
        Ok(())
    }
}

/// Represents one of the four GIF interlace passes.
///
/// GIF interlacing works in four passes:
/// - Pass 0: every 8th row, starting from row 0
/// - Pass 1: every 8th row, starting from row 4
/// - Pass 2: every 4th row, starting from row 2
/// - Pass 3: every 2nd row, starting from row 1
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Pass(pub usize);

struct InterlaceIterator {
    len: u16,
    next: usize,
    pass: Pass,
}

impl iter::Iterator for InterlaceIterator {
    type Item = (usize, Pass);

    #[inline]
    fn next(&mut self) -> Option<Self::Item> {
        if self.len == 0 {
            return None;
        }
        let current_pass = self.pass;
        // although the pass never goes out of bounds thanks to len==0,
        // the optimizer doesn't see it. get()? avoids costlier panicking code.
        let mut next = self.next + *[8, 8, 4, 2].get(self.pass.0)?;
        while next >= self.len as usize {
            debug_assert!(self.pass.0 < 4);
            next = *[4, 2, 1, 0].get(self.pass.0)?;
            self.pass.0 += 1;
        }
        mem::swap(&mut next, &mut self.next);
        Some((next, current_pass))
    }
}

#[cfg(test)]
mod test {
    use alloc::vec::Vec;

    use super::{InterlaceIterator, Pass};

    #[rustfmt::skip]
    #[test]
    fn test_interlace_iterator_row() {
        for &(len, expect) in &[
            (0, &[][..]),
            (1, &[0][..]),
            (2, &[0, 1][..]),
            (3, &[0, 2, 1][..]),
            (4, &[0, 2, 1, 3][..]),
            (5, &[0, 4, 2, 1, 3][..]),
            (6, &[0, 4, 2, 1, 3, 5][..]),
            (7, &[0, 4, 2, 6, 1, 3, 5][..]),
            (8, &[0, 4, 2, 6, 1, 3, 5, 7][..]),
            (9, &[0, 8, 4, 2, 6, 1, 3, 5, 7][..]),
            (10, &[0, 8, 4, 2, 6, 1, 3, 5, 7, 9][..]),
            (11, &[0, 8, 4, 2, 6, 10, 1, 3, 5, 7, 9][..]),
            (12, &[0, 8, 4, 2, 6, 10, 1, 3, 5, 7, 9, 11][..]),
            (13, &[0, 8, 4, 12, 2, 6, 10, 1, 3, 5, 7, 9, 11][..]),
            (14, &[0, 8, 4, 12, 2, 6, 10, 1, 3, 5, 7, 9, 11, 13][..]),
            (15, &[0, 8, 4, 12, 2, 6, 10, 14, 1, 3, 5, 7, 9, 11, 13][..]),
            (16, &[0, 8, 4, 12, 2, 6, 10, 14, 1, 3, 5, 7, 9, 11, 13, 15][..]),
            (17, &[0, 8, 16, 4, 12, 2, 6, 10, 14, 1, 3, 5, 7, 9, 11, 13, 15][..]),
        ] {
            let iter = InterlaceIterator { len, next: 0, pass: Pass(0) };
            let lines = iter.map(|(r, _)| r).collect::<Vec<_>>();
            assert_eq!(lines, expect);
        }
    }

    #[rustfmt::skip]
    #[test]
    fn test_interlace_iterator_pass() {
        for &(len, expect) in &[
            (0, &[][..]),
            (1, &[0][..]),
            (2, &[0, 3][..]),
            (3, &[0, 2, 3][..]),
            (4, &[0, 2, 3, 3][..]),
            (5, &[0, 1, 2, 3, 3][..]),
            (6, &[0, 1, 2, 3, 3, 3][..]),
            (7, &[0, 1, 2, 2, 3, 3, 3][..]),
            (8, &[0, 1, 2, 2, 3, 3, 3, 3][..]),
            (9, &[0, 0, 1, 2, 2, 3, 3, 3, 3][..]),
            (10, &[0, 0, 1, 2, 2, 3, 3, 3, 3, 3][..]),
            (11, &[0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3][..]),
            (12, &[0, 0, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3][..]),
            (13, &[0, 0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3][..]),
            (14, &[0, 0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3][..]),
            (15, &[0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3][..]),
            (16, &[0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3][..]),
            (17, &[0, 0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3][..]),
        ] {
            let iter = InterlaceIterator { len, next: 0, pass: Pass(0) };
            let passes = iter.map(|(_, p)| p.0).collect::<Vec<_>>();
            assert_eq!(passes, expect);
        }
    }

    #[test]
    fn interlace_max() {
        let iter = InterlaceIterator {
            len: 0xFFFF,
            next: 0,
            pass: Pass(0),
        };
        assert_eq!((65533, Pass(3)), iter.last().unwrap());
    }
}

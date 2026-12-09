//! Memory-safe decoding and validation of `iCCP` chunk payloads.
//!
//! An `iCCP` chunk contains a keyword, a compression method (always `0`), and
//! a zlib-compressed ICC profile.  The ICC profile header starts with a big
//! endian `u32` that declares the total size of the profile.  Malformed or
//! hostile files may lie about that size, ship a corrupt deflate stream, or
//! decompress into tens of MiB of (for example) zero bytes.
//!
//! This module never decompresses more than the size claimed by the ICC header
//! (when that claim is plausible and within the configured limit) and otherwise
//! caps decompression at a small safety budget.  The decompressed length is
//! then compared against the declared size.  Any inconsistency or decompression
//! failure causes the profile to be discarded; the surrounding PNG is still
//! decoded normally by the caller.

use fdeflate::Decompressor;

/// Size of the fixed ICC profile header (ICC.1 specification), in bytes.
///
/// Payloads shorter than this cannot be ICC profiles.  The decoder has always
/// treated `iCCP` payloads as opaque bytes (and the encoder round-trips
/// arbitrary bytes), so such short payloads are preserved unchanged for
/// backwards compatibility instead of being subjected to ICC size validation.
const ICC_HEADER_SIZE: usize = 128;

/// Number of leading decompressed bytes inspected to read the ICC size field.
const PROBE_BYTES: usize = 16;

/// Safety cap for decompression when the declared size cannot be used as an
/// exact bound: a declared size below the ICC header size, above the configured
/// memory limit, or unreadable.  This keeps peak heap usage of a single bad
/// `iCCP` chunk well below the decoder's resource budget.
const UNTRUSTED_OUTPUT_CAP: usize = 1 << 20; // 1 MiB

/// Result of decoding an `iCCP` payload.
#[derive(Debug)]
pub(crate) enum IccOutcome {
    /// The profile is consistent and should be retained byte-for-byte.
    Keep(Vec<u8>),
    /// The profile is corrupt or its declared length does not match the actual
    /// content; it must be dropped without failing the image decode.
    Discard,
}

#[derive(Debug)]
enum IccDecompressError {
    /// The deflate/zlib stream reported an error.
    Decompress(fdeflate::DecompressionError),
    /// More output was produced than the allocated bound.
    TooLarge,
    /// The stream ended before producing a complete, valid zlib stream.
    Truncated,
}

/// Decode and validate a complete `iCCP` compressed payload (the bytes after
/// the keyword and compression-method octet).
///
/// `memory_limit` is the configured [`crate::Limits::bytes`] ceiling.
pub(crate) fn decode_iccp(compressed: &[u8], memory_limit: usize) -> IccOutcome {
    // A probe failure simply means the stream is corrupt; the full bounded
    // decompression below reports the same condition and leads to discard.
    let declared = probe_declared_length(compressed).unwrap_or(None);

    let cap = decompression_cap(declared, memory_limit);

    let profile = match decompress_bounded_exact(compressed, cap) {
        Ok(profile) => profile,
        // Corrupt compressed data or an output that exceeded the bound means
        // the profile cannot be trusted.
        Err(_) => return IccOutcome::Discard,
    };

    if profile.len() >= ICC_HEADER_SIZE && !length_matches(profile.len(), declared) {
        return IccOutcome::Discard;
    }

    // The bounded buffer may have been allocated with a cap larger than the
    // final payload (notably for short opaque payloads); hand back a
    // exactly-sized allocation so the retained profile is the only large
    // heap block associated with it.  On the trusted exact-size path
    // capacity already equals length and this is a no-op.
    let mut profile = profile;
    profile.shrink_to_fit();
    IccOutcome::Keep(profile)
}

/// The output bound used for a full decompression attempt.
///
/// When the ICC size field carries a plausible exact size (a real ICC header is
/// at least [`ICC_HEADER_SIZE`] bytes and the claim is within the configured
/// limit) we decompress exactly that many bytes into a tightly sized buffer.
/// Everything else is decompressed only up to [`UNTRUSTED_OUTPUT_CAP`].
fn decompression_cap(declared: Option<u32>, memory_limit: usize) -> usize {
    match declared {
        Some(size) if size as usize >= ICC_HEADER_SIZE && (size as usize) <= memory_limit => {
            size as usize
        }
        _ => UNTRUSTED_OUTPUT_CAP,
    }
}

/// Checks that the actual decompressed length agrees with the ICC header's
/// self-declared profile size.
fn length_matches(actual_len: usize, declared: Option<u32>) -> bool {
    declared.is_some_and(|size| actual_len == size as usize)
}

/// Reads the big-endian profile size from the first four decompressed bytes
/// using only a small stack buffer, so that a huge expansion cannot allocate
/// before the header is inspected.
///
/// Returns `None` if fewer than four bytes could be produced.  A decompression
/// error is reported as `Err(())` and is handled by the caller as a corrupt
/// profile.
fn probe_declared_length(compressed: &[u8]) -> Result<Option<u32>, ()> {
    let mut decompressor = Decompressor::new();
    let mut head = [0u8; PROBE_BYTES];
    let mut filled = 0usize;
    let mut input = compressed;

    loop {
        if filled >= 4 {
            let size = u32::from_be_bytes([head[0], head[1], head[2], head[3]]);
            return Ok(Some(size));
        }

        let (input_consumed, output_produced) = decompressor
            .read(input, &mut head[..PROBE_BYTES], filled, false)
            .map_err(|_| ())?;
        filled += output_produced;
        input = &input[input_consumed..];

        if decompressor.is_done() {
            return Ok(if filled >= 4 {
                Some(u32::from_be_bytes([head[0], head[1], head[2], head[3]]))
            } else {
                None
            });
        }

        if input_consumed == 0 && output_produced == 0 {
            if input.is_empty() {
                // Signal end of input so truncation/checksum failures surface.
                let (_, output_produced) = decompressor
                    .read(&[], &mut head[..PROBE_BYTES], filled, true)
                    .map_err(|_| ())?;
                filled += output_produced;
                return Ok(if filled >= 4 {
                    Some(u32::from_be_bytes([head[0], head[1], head[2], head[3]]))
                } else {
                    None
                });
            }
            return Err(());
        }
    }
}

/// Decompresses `compressed` into a freshly allocated `Vec` whose capacity is
/// exactly `cap`.  The buffer is never grown, so an output larger than `cap`
/// is rejected as [`IccDecompressError::TooLarge`] instead of triggering
/// runaway allocation.
///
/// The `output_start` argument of [`Decompressor::read`] is used exactly as in
/// [`crate::decoder::zlib`]: the already produced prefix of the output buffer is
/// preserved as the deflate look-back history and new bytes are written after
/// it.
fn decompress_bounded_exact(compressed: &[u8], cap: usize) -> Result<Vec<u8>, IccDecompressError> {
    let mut decompressor = Decompressor::new();
    let mut output = vec![0u8; cap];
    let mut filled = 0usize;
    let mut input = compressed;

    loop {
        if filled >= cap {
            return Err(IccDecompressError::TooLarge);
        }

        let (input_consumed, output_produced) = decompressor
            .read(input, &mut output[..cap], filled, false)
            .map_err(IccDecompressError::Decompress)?;
        filled += output_produced;
        input = &input[input_consumed..];

        if decompressor.is_done() {
            output.truncate(filled);
            return Ok(output);
        }

        if input_consumed == 0 && output_produced == 0 {
            if input.is_empty() {
                let (_, output_produced) = decompressor
                    .read(&[], &mut output[..cap], filled, true)
                    .map_err(IccDecompressError::Decompress)?;
                filled += output_produced;
                if decompressor.is_done() {
                    output.truncate(filled);
                    return Ok(output);
                }
                return Err(IccDecompressError::Truncated);
            }
            // No progress is possible with remaining input; treat as corrupt.
            return Err(IccDecompressError::Truncated);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cap_uses_declared_size_in_plausible_range() {
        assert_eq!(decompression_cap(Some(3144), 64 << 20), 3144);
        assert_eq!(decompression_cap(Some(5 << 20), 64 << 20), 5 << 20);
        // Declared below an ICC header is not trusted as an exact bound.
        assert_eq!(decompression_cap(Some(0), 64 << 20), UNTRUSTED_OUTPUT_CAP);
        assert_eq!(decompression_cap(Some(127), 64 << 20), UNTRUSTED_OUTPUT_CAP);
        // Declared above the configured limit is not allocated.
        assert_eq!(
            decompression_cap(Some(0xffff_ffff), 64 << 20),
            UNTRUSTED_OUTPUT_CAP
        );
        assert_eq!(decompression_cap(None, 64 << 20), UNTRUSTED_OUTPUT_CAP);
        // A custom small limit makes even a medium claim untrusted.
        assert_eq!(decompression_cap(Some(3144), 1024), UNTRUSTED_OUTPUT_CAP);
    }

    #[test]
    fn length_validation() {
        assert!(length_matches(3144, Some(3144)));
        assert!(!length_matches(30_000_000, Some(0)));
        assert!(!length_matches(5000, Some(1000)));
        assert!(!length_matches(200, None));
        // Short opaque payloads bypass ICC size validation at the caller.
        assert!(b"I'm a profile".len() < ICC_HEADER_SIZE);
    }
}

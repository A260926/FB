// Symphonia
// Copyright (c) 2019-2026 The Project Symphonia Developers.
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

/// `PacketInfo` helps to simulate packetization over a number of blocks of data.
/// In case the codec is blockless the block size equals one full audio frame in bytes.
use std::marker::PhantomData;
use std::num::NonZero;

use symphonia_core::audio::Channels;
use symphonia_core::codecs::audio::well_known::{
    CODEC_ID_ADPCM_IMA_WAV, CODEC_ID_ADPCM_MS, CODEC_ID_PCM_F32BE, CODEC_ID_PCM_F32LE,
    CODEC_ID_PCM_F64BE, CODEC_ID_PCM_F64LE,
};
use symphonia_core::codecs::audio::{AudioCodecId, AudioCodecParameters};
use symphonia_core::errors::{Error, Result, decode_error};
use symphonia_core::formats::prelude::*;
use symphonia_core::io::{MediaSourceStream, ReadBytes, ScopedStream};

use log::info;

pub enum ByteOrder {
    LittleEndian,
    BigEndian,
}

/// The maximum number of frames that will be in a packet.
/// Since there are no real packets in AIFF, this is arbitrary, used same value as MP3.
const MAX_FRAMES_PER_PACKET: NonZero<u64> = NonZero::new(1152).unwrap();

/// `ParseChunkTag` implements `parse_tag` to map between the 4-byte chunk identifier and the
/// enumeration
pub trait ParseChunkTag: Sized {
    fn parse_tag(tag: [u8; 4], len: u32) -> Option<Self>;
}

pub enum NullChunks {}

impl ParseChunkTag for NullChunks {
    fn parse_tag(_tag: [u8; 4], _len: u32) -> Option<Self> {
        None
    }
}

/// `ChunksReader` reads chunks from a `ByteStream`. It is generic across a type, usually an enum,
/// implementing the `ParseChunkTag` trait. When a new chunk is encountered in the stream,
/// `parse_tag` on T is called to return an object capable of parsing/reading that chunk or `None`.
/// This makes reading the actual chunk data lazy in that the  chunk is not read until the object is
/// consumed.
///
/// # Recovery from malformed containers
///
/// Both the length declared in a chunk header and the length of the parent chunk are untrusted
/// inputs. A child chunk may claim more bytes than actually remain in its parent, or than remain
/// in the underlying source (e.g. an upload truncated mid-transfer). Rather than rejecting the whole
/// file in either case, every chunk's effective length is clamped down to the number of bytes that
/// can really be read, and parsing continues. A chunk whose 8-byte header is itself truncated ends
/// the scan cleanly instead of surfacing an I/O error.
pub struct ChunksReader<T: ParseChunkTag> {
    /// The declared length of the parent chunk, if known.
    len: Option<u64>,
    /// The physical length of the underlying source, if known. Used to clamp child chunks to the
    /// bytes that can actually be read.
    source_len: Option<u64>,
    byte_order: ByteOrder,
    consumed: u64,
    phantom: PhantomData<T>,
}

impl<T: ParseChunkTag> ChunksReader<T> {
    pub fn new(len: Option<u32>, byte_order: ByteOrder) -> Self {
        ChunksReader {
            len: len.map(u64::from),
            source_len: None,
            byte_order,
            consumed: 0,
            phantom: PhantomData,
        }
    }

    /// Provide the physical length of the underlying source so child chunk lengths can be clamped
    /// to the bytes actually available. A length of `None` means the source length is unknown (for
    /// example, an unseekable stream), in which case only the parent-declared length is used.
    pub fn with_source_len(mut self, source_len: Option<u64>) -> Self {
        self.source_len = source_len;
        self
    }

    /// The physical length of the underlying source provided via
    /// [`ChunksReader::with_source_len`], if any.
    pub fn source_len(&self) -> Option<u64> {
        self.source_len
    }

    /// Read the 8-byte chunk header (tag and length). A truncated header at the end of the
    /// available data is reported as `Ok(None)` so that a partially-uploaded file still scans the
    /// chunks that fully arrived.
    fn read_header<B: ReadBytes>(&self, reader: &mut B) -> Result<Option<([u8; 4], u32)>> {
        let tag = match reader.read_quad_bytes() {
            Ok(tag) => tag,
            Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => return Ok(None),
            Err(e) => return Err(Error::IoError(e)),
        };

        let chunk_len = match self.byte_order {
            ByteOrder::LittleEndian => reader.read_u32(),
            ByteOrder::BigEndian => reader.read_be_u32(),
        };

        match chunk_len {
            Ok(chunk_len) => Ok(Some((tag, chunk_len))),
            Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => Ok(None),
            Err(e) => Err(Error::IoError(e)),
        }
    }

    /// Clamp a chunk's declared body length to the number of bytes that can really be read given
    /// the parent boundary and the physical end of the source.
    fn effective_len<B: ReadBytes>(&self, reader: &B, declared: u64) -> u64 {
        let mut effective = declared;

        if let Some(parent_len) = self.len {
            // The parent boundary. `consumed` already accounts for the header just read.
            let parent_remaining = parent_len.saturating_sub(self.consumed);
            effective = effective.min(parent_remaining);
        }

        if let Some(source_len) = self.source_len {
            // The physical source boundary. Never underflow if the reader is somehow past the end.
            let source_remaining = source_len.saturating_sub(reader.pos());
            effective = effective.min(source_remaining);
        }

        effective
    }

    pub fn next<B: ReadBytes>(&mut self, reader: &mut B) -> Result<Option<T>> {
        // Loop until a chunk is recognized and returned, or the end of stream is reached.
        loop {
            // Check if at the end of the parent chunk.
            if let Some(len) = self.len {
                if self.consumed >= len {
                    return Ok(None);
                }
            }

            // Align to the next 2-byte boundary if not currently aligned. A missing pad byte at the
            // end of the available data ends the scan cleanly.
            if self.consumed & 0x1 == 1 {
                match reader.read_u8() {
                    Ok(_) => self.consumed += 1,
                    Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => return Ok(None),
                    Err(e) => return Err(Error::IoError(e)),
                }
            }

            // Check if there are enough bytes (8) to read a chunk header. If not, there are no more
            // chunks to be read.
            if let Some(len) = self.len {
                if self.consumed + 8 > len {
                    return Ok(None);
                }
            }

            // Read chunk tag and length (the chunk header). A truncated header ends the scan.
            let Some((tag, chunk_len)) = self.read_header(reader)? else {
                return Ok(None);
            };

            self.consumed += 8;

            // Clamp the declared body length to what can actually be read. This is the central
            // recovery mechanism: a child can no longer claim bytes beyond its parent or beyond the
            // physical end of the source.
            let effective_len = self.effective_len(reader, u64::from(chunk_len));

            if effective_len < u64::from(chunk_len) {
                info!(
                    "chunk {} declares {} body bytes but only {} are available; truncating",
                    String::from_utf8_lossy(&tag),
                    chunk_len,
                    effective_len
                );
            }

            // Account for the bytes that will actually be consumed from the parent chunk.
            self.consumed = self.consumed.saturating_add(effective_len);

            // The length handed to the parser is the effective one, so it can never observe a body
            // larger than the readable region.
            let parser_len = u32::try_from(effective_len).unwrap_or(u32::MAX);

            match T::parse_tag(tag, parser_len) {
                Some(chunk) => return Ok(Some(chunk)),
                None => {
                    // As per the RIFF spec, unknown chunks are to be ignored. Only the available
                    // bytes are skipped so a truncated source does not error here.
                    info!(
                        "ignoring unknown chunk: tag={}, len={}.",
                        String::from_utf8_lossy(&tag),
                        chunk_len
                    );

                    ignore_available(reader, effective_len)?;
                }
            }
        }
    }

    pub fn finish<B: ReadBytes>(&mut self, reader: &mut B) -> Result<()> {
        // If data is remaining in the parent chunk, skip it. Tolerate a source that ends before the
        // declared parent length.
        if let Some(parent_len) = self.len {
            if self.consumed < parent_len {
                let remaining = parent_len - self.consumed;
                ignore_available(reader, remaining)?;
                self.consumed = self.consumed.saturating_add(remaining);
            }

            // Pad the chunk to the next 2-byte boundary.
            if parent_len & 0x1 == 1 {
                match reader.read_u8() {
                    Ok(_) => {}
                    Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => {}
                    Err(e) => return Err(Error::IoError(e)),
                }
            }
        }

        Ok(())
    }
}

/// Ignore up to `count` bytes, stopping cleanly at the physical end of the source. This mirrors
/// [`ReadBytes::ignore_bytes`] but treats an unexpected EOF as the end of the skippable region
/// rather than an error, which is required to recover from truncated uploads.
pub(crate) fn ignore_available<B: ReadBytes>(reader: &mut B, count: u64) -> Result<()> {
    match reader.ignore_bytes(count) {
        Ok(()) => Ok(()),
        Err(e) if e.kind() == std::io::ErrorKind::UnexpectedEof => Ok(()),
        Err(e) => Err(Error::IoError(e)),
    }
}

/// Common trait implemented for all chunks that are parsed by a `ChunkParser`.
pub trait ParseChunk: Sized {
    /// Parse the chunk.
    fn parse<B: ReadBytes>(reader: &mut B, tag: [u8; 4], len: u32) -> Result<Self>;

    /// Parse the chunk and discard any unread data in the chunk.
    ///
    /// The parse is bounded to the chunk's effective length through a [`ScopedStream`], so a parser
    /// can never read beyond its own body. Any bytes left unread (including when the parser stopped
    /// early because the body was truncated) are drained to keep the underlying reader positioned
    /// at the next chunk.
    fn parse_and_skip_unread<B: ReadBytes>(reader: &mut B, tag: [u8; 4], len: u32) -> Result<Self> {
        let mut scope = ScopedStream::new(reader, u64::from(len));
        let result = Self::parse(&mut scope, tag, len);

        // Drain whatever remains of the bounded body. The scope cannot run past the source because
        // the effective length is already clamped to the physical boundary.
        let _ = scope.ignore();

        result
    }
}

/// `ChunkParser` is a utility struct for unifying the parsing of chunks.
pub struct ChunkParser<P: ParseChunk> {
    tag: [u8; 4],
    pub len: u32,
    phantom: PhantomData<P>,
}

impl<P: ParseChunk> ChunkParser<P> {
    pub fn new(tag: [u8; 4], len: u32) -> Self {
        ChunkParser { tag, len, phantom: PhantomData }
    }

    pub fn parse<B: ReadBytes>(&self, reader: &mut B) -> Result<P> {
        P::parse(reader, self.tag, self.len)
    }

    pub fn parse_and_skip_unread<B: ReadBytes>(&self, reader: &mut B) -> Result<P> {
        P::parse_and_skip_unread(reader, self.tag, self.len)
    }
}

pub enum FormatData {
    Pcm(FormatPcm),
    Adpcm(FormatAdpcm),
    IeeeFloat(FormatIeeeFloat),
    Extensible(FormatExtensible),
    ALaw(FormatALaw),
    MuLaw(FormatMuLaw),
}

pub struct FormatPcm {
    /// The number of bits per sample as written.
    pub bits_per_sample: u16,
    /// The number of bits per sample that are valid. Must be <= `bits_per_sample`.
    pub valid_bits_per_sample: u16,
    /// Channel bitmask.
    pub channels: Channels,
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatPcm {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        let num_channels = self.channels.count() as u16;
        let frame_len = (self.bits_per_sample / 8) * num_channels;
        PacketInfo::without_blocks(u32::from(frame_len))
    }
}

pub struct FormatAdpcm {
    pub block_align: u16,
    /// The number of bits per sample. At the moment only 4bit is supported.
    pub bits_per_sample: u16,
    /// Channel bitmask.
    pub channels: Channels,
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatAdpcm {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        let num_channels = self.channels.count() as u16;
        let bits_per_frame = (self.bits_per_sample * num_channels) as u64;

        match self.codec {
            CODEC_ID_ADPCM_MS => {
                // Don't allow underflow to occur.
                if 7 * num_channels > self.block_align {
                    return decode_error("riff (adpcm_ms): block align too small");
                }
                let frames_per_block =
                    (8 * u64::from(self.block_align - 7 * num_channels)) / bits_per_frame + 2;
                PacketInfo::with_blocks(self.block_align, frames_per_block)
            }
            CODEC_ID_ADPCM_IMA_WAV => {
                // Don't allow underflow to occur.
                if 4 * num_channels > self.block_align {
                    return decode_error("riff (adpcm_ima_wav): block align too small");
                }
                let frames_per_block =
                    (8 * u64::from(self.block_align - 4 * num_channels)) / bits_per_frame + 1;
                PacketInfo::with_blocks(self.block_align, frames_per_block)
            }
            _ => unimplemented!("incomplete new adpcm codec"),
        }
    }
}

pub struct FormatIeeeFloat {
    /// Channel bitmask.
    pub channels: Channels,
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatIeeeFloat {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        let num_channels = self.channels.count() as u32;
        let bytes_per_sample = match self.codec {
            CODEC_ID_PCM_F32LE | CODEC_ID_PCM_F32BE => 4,
            CODEC_ID_PCM_F64LE | CODEC_ID_PCM_F64BE => 8,
            _ => unreachable!(),
        };
        let frame_len = num_channels * bytes_per_sample;
        PacketInfo::without_blocks(frame_len)
    }
}

pub struct FormatExtensible {
    /// The number of bits per sample as written. This value is always a multiple of 8-bits.
    pub bits_per_sample: u16,
    /// The number of bits per sample that are valid. This number is always less than the number
    /// of bits per sample.
    pub valid_bits_per_sample: u16,
    /// Channel bitmask.
    pub channels: Channels,
    /// Globally unique identifier of the format.
    pub sub_format_guid: [u8; 16],
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatExtensible {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        // NOTE: This is only valid for compressed sub-types.
        let num_channels = self.channels.count() as u16;
        let frame_len = (self.bits_per_sample / 8) * num_channels;
        PacketInfo::without_blocks(u32::from(frame_len))
    }
}

pub struct FormatALaw {
    /// Channel bitmask.
    pub channels: Channels,
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatALaw {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        let num_channels = self.channels.count() as u32;
        PacketInfo::without_blocks(num_channels)
    }
}

pub struct FormatMuLaw {
    /// Channel bitmask.
    pub channels: Channels,
    /// Codec ID.
    pub codec: AudioCodecId,
}

impl FormatMuLaw {
    pub fn make_packet_info(&self) -> Result<PacketInfo> {
        let num_channels = self.channels.count() as u32;
        PacketInfo::without_blocks(num_channels)
    }
}

pub struct PacketInfo {
    pub block_size: NonZero<u64>,
    pub frames_per_block: NonZero<u64>,
    pub max_blocks_per_packet: NonZero<u64>,
    pub max_frames_per_packet: NonZero<u64>,
}

impl PacketInfo {
    pub fn with_blocks(block_size: u16, frames_per_block: u64) -> Result<Self> {
        // Frames/block must be non-zero.
        let frames_per_block = match NonZero::new(frames_per_block) {
            Some(value) => value,
            _ => return decode_error("riff: frames per block is 0"),
        };

        // Block size must be non-zero.
        let block_size = match NonZero::new(u64::from(block_size)) {
            Some(value) => value,
            None => return decode_error("riff: block size is 0"),
        };

        // Atleast one block must be present per packet.
        let max_blocks_per_packet = match NonZero::new(
            frames_per_block.max(MAX_FRAMES_PER_PACKET).get() / frames_per_block,
        ) {
            Some(value) => value,
            _ => return decode_error("riff: max blocks per packet is 0"),
        };

        // Pre-compute maximum frames per packet.
        let max_frames_per_packet = match max_blocks_per_packet.checked_mul(frames_per_block) {
            Some(value) => value,
            _ => return decode_error("riff: max frames per packet overflow"),
        };

        Ok(Self { block_size, frames_per_block, max_blocks_per_packet, max_frames_per_packet })
    }

    pub fn without_blocks(frame_len: u32) -> Result<Self> {
        // Block size must be non-zero.
        let block_size = match NonZero::new(u64::from(frame_len)) {
            Some(value) => value,
            None => return decode_error("riff: block size is 0"),
        };

        Ok(Self {
            block_size,
            frames_per_block: NonZero::new(1).expect("1 is non-zero"),
            max_blocks_per_packet: MAX_FRAMES_PER_PACKET,
            max_frames_per_packet: MAX_FRAMES_PER_PACKET,
        })
    }

    pub fn get_num_frames_at(&self, data_pos: u64) -> u64 {
        (data_pos / self.block_size) * self.frames_per_block.get()
    }

    pub fn get_actual_ts(&self, ts: Timestamp) -> Timestamp {
        let max_frames_per_packet = self.max_frames_per_packet.get();
        ts.align_towards_zero(Duration::from(max_frames_per_packet))
            .expect("max_frames_per_packet is non-zero")
    }
}

pub fn next_packet(
    reader: &mut MediaSourceStream<'_>,
    packet_info: &PacketInfo,
    tracks: &[Track],
    data_start_pos: u64,
    data_end_pos: u64,
) -> Result<Option<Packet>> {
    let pos = reader.pos();
    if tracks.is_empty() {
        return decode_error("riff: no tracks");
    }

    // Determine the number of complete blocks remaining in the data chunk.
    let num_blocks_left =
        if pos < data_end_pos { (data_end_pos - pos) / packet_info.block_size } else { 0 };

    if num_blocks_left == 0 {
        return Ok(None);
    }

    let blocks_per_packet = num_blocks_left.min(packet_info.max_blocks_per_packet.get());

    // The packet timestamp is the position of the first byte of the first frame in the
    // packet relative to the start of the data chunk divided by the length per frame.
    let pts = match packet_info.get_num_frames_at(pos - data_start_pos).try_into() {
        Ok(pts) => pts,
        Err(_) => return Ok(None),
    };

    let dur = Duration::from(blocks_per_packet * packet_info.frames_per_block.get());
    let pkt_len = blocks_per_packet * packet_info.block_size.get();

    // Copy the frames.
    let packet_buf = reader.read_boxed_slice(pkt_len as usize)?;

    Ok(Some(Packet::new(0, pts, dur, packet_buf)))
}

/// TODO: format here refers to format chunk in Wave terminology, but the data being handled here is
/// generic - find a better name, or combine with append_data_params
pub fn append_format_params(
    codec_params: &mut AudioCodecParameters,
    format_data: FormatData,
    sample_rate: u32,
) {
    codec_params.with_sample_rate(sample_rate);

    match format_data {
        FormatData::Pcm(pcm) => {
            codec_params
                .for_codec(pcm.codec)
                .with_bits_per_coded_sample(u32::from(pcm.valid_bits_per_sample))
                .with_bits_per_sample(u32::from(pcm.valid_bits_per_sample))
                .with_channels(pcm.channels);
        }
        FormatData::Adpcm(adpcm) => {
            codec_params.for_codec(adpcm.codec).with_channels(adpcm.channels);
        }
        FormatData::IeeeFloat(ieee) => {
            codec_params.for_codec(ieee.codec).with_channels(ieee.channels);
        }
        FormatData::Extensible(ext) => {
            codec_params
                .for_codec(ext.codec)
                .with_bits_per_coded_sample(u32::from(ext.valid_bits_per_sample))
                .with_bits_per_sample(u32::from(ext.valid_bits_per_sample))
                .with_channels(ext.channels);
        }
        FormatData::ALaw(alaw) => {
            codec_params.for_codec(alaw.codec).with_channels(alaw.channels);
        }
        FormatData::MuLaw(mulaw) => {
            codec_params.for_codec(mulaw.codec).with_channels(mulaw.channels);
        }
    }
}

/// TODO: format here refers to format chunk in Wave terminology, but the data being handled here is
/// generic - find a better name, or combine with append_data_params append_format_params
pub fn append_data_params(track: &mut Track, data_len: u64, packet_info: &PacketInfo) {
    // Prefer the duration in the FACT chunk.
    let num_frames = packet_info.get_num_frames_at(data_len);
    track.with_num_frames(num_frames);
    // Duration equals the number of frames because the timebase is always 1 / sample rate.
    track.with_duration(Duration::from(num_frames));
}

#[cfg(test)]
mod tests {
    use std::io::Cursor;

    use symphonia_core::io::MediaSourceStream;

    use super::{ByteOrder, ChunksReader, ParseChunkTag};

    /// Captures the tag and the (possibly clamped) effective length the reader hands to a chunk.
    #[derive(Debug, PartialEq, Eq)]
    struct TestChunk {
        tag: [u8; 4],
        len: u32,
    }

    enum TestChunks {
        Chunk(TestChunk),
    }

    impl ParseChunkTag for TestChunks {
        fn parse_tag(tag: [u8; 4], len: u32) -> Option<Self> {
            Some(TestChunks::Chunk(TestChunk { tag, len }))
        }
    }

    fn mss(data: Vec<u8>) -> MediaSourceStream<'static> {
        MediaSourceStream::new(Box::new(Cursor::new(data)), Default::default())
    }

    fn collect(
        reader: &mut ChunksReader<TestChunks>,
        mss: &mut MediaSourceStream<'_>,
    ) -> Vec<TestChunk> {
        use symphonia_core::io::ReadBytes;

        let mut chunks = Vec::new();
        while let Some(TestChunks::Chunk(chunk)) = reader.next(mss).unwrap() {
            // `next` is lazy: the caller must consume the body before the following header can be
            // read, mirroring how the demuxer parses or skips every returned chunk.
            mss.ignore_bytes(u64::from(chunk.len)).unwrap();
            chunks.push(chunk);
        }
        chunks
    }

    fn be_chunk(tag: &[u8; 4], body: &[u8]) -> Vec<u8> {
        let mut out = tag.to_vec();
        out.extend_from_slice(&(body.len() as u32).to_be_bytes());
        out.extend_from_slice(body);
        if body.len() & 1 == 1 {
            out.push(0);
        }
        out
    }

    #[test]
    fn well_formed_chunks_pass_through_unchanged() {
        let mut data = Vec::new();
        data.extend_from_slice(&be_chunk(b"AAAA", &[1, 2, 3, 4]));
        data.extend_from_slice(&be_chunk(b"BBBB", &[5, 6]));

        let parent_len = data.len() as u32;
        let mut reader = ChunksReader::<TestChunks>::new(Some(parent_len), ByteOrder::BigEndian)
            .with_source_len(Some(u64::from(parent_len)));
        let mut mss = mss(data);

        assert_eq!(
            collect(&mut reader, &mut mss),
            vec![TestChunk { tag: *b"AAAA", len: 4 }, TestChunk { tag: *b"BBBB", len: 2 },]
        );
    }

    #[test]
    fn child_longer_than_physical_source_is_clamped_not_fatal() {
        // One chunk header that claims a 1 MiB body but only 4 bytes follow.
        let mut data = b"AAAA".to_vec();
        data.extend_from_slice(&1_048_576u32.to_be_bytes());
        data.extend_from_slice(&[9, 9, 9, 9]);
        let physical = data.len() as u64;

        // The parent also lies about its length.
        let mut reader = ChunksReader::<TestChunks>::new(Some(4_000_000), ByteOrder::BigEndian)
            .with_source_len(Some(physical));
        let mut mss = mss(data);

        let chunks = collect(&mut reader, &mut mss);
        // The single chunk survives with its body clamped to the four physical bytes.
        assert_eq!(chunks, vec![TestChunk { tag: *b"AAAA", len: 4 }]);
    }

    #[test]
    fn child_longer_than_parent_is_clamped_to_parent() {
        let mut data = be_chunk(b"AAAA", &[1, 2]);
        // A second header that over-declares relative to a short parent region.
        data.extend_from_slice(b"BBBB");
        data.extend_from_slice(&1_000u32.to_be_bytes());
        data.extend_from_slice(&[7, 8, 9]);

        // Parent claims only the first (well-formed) chunk plus this 3-byte tail.
        let parent_len = (8 + 2 + 8 + 3) as u32;
        let mut reader = ChunksReader::<TestChunks>::new(Some(parent_len), ByteOrder::BigEndian)
            .with_source_len(Some(data.len() as u64));
        let mut mss = mss(data);

        let chunks = collect(&mut reader, &mut mss);
        assert_eq!(chunks[0], TestChunk { tag: *b"AAAA", len: 2 });
        assert_eq!(chunks[1].tag, *b"BBBB");
        // Clamped to the three bytes left inside the parent.
        assert_eq!(chunks[1].len, 3);
    }

    #[test]
    fn truncated_header_ends_scan_cleanly() {
        // A complete chunk followed by only 3 stray bytes (no full 8-byte header).
        let mut data = be_chunk(b"AAAA", &[1, 2]);
        data.extend_from_slice(&[0xff, 0xee, 0xdd]);

        let mut reader =
            ChunksReader::<TestChunks>::new(Some(data.len() as u32), ByteOrder::BigEndian)
                .with_source_len(Some(data.len() as u64));
        let mut mss = mss(data);

        let chunks = collect(&mut reader, &mut mss);
        // The good chunk is returned; the truncated tail is ignored rather than erroring.
        assert_eq!(chunks, vec![TestChunk { tag: *b"AAAA", len: 2 }]);
    }
}

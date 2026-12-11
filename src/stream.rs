//! Incremental decoding of Fetch responses read from a connection.
//!
//! A [`FetchResponseStream`] accepts bytes exactly as they come off the socket, in pieces of any
//! size, and turns them into a sequence of [`FetchEvent`]s. Records are handed out as they are
//! decoded, so a consumer can start processing a large fetch before the whole response has
//! arrived.
//!
//! The input side is a coalescing block queue: every `push` copies its bytes
//! into bounded 16 KiB blocks (amortizing allocations regardless of how small
//! individual socket reads are), and reads that cross block boundaries are
//! handled explicitly. Record batches are framed record-by-record straight
//! out of the queue: each record's size-delimited span is waited for, then
//! decoded with the shared [`Record`] parser and handed out as one event, so a
//! multi-megabyte batch is never assembled or decoded as a whole.
//!
//! Only the flexible Fetch versions (12 and later) are supported.
//!
//! ```
//! use kafka_protocol::stream::{FetchEvent, FetchResponseStream};
//!
//! let mut stream = FetchResponseStream::new(13).unwrap();
//! # let socket_reads: Vec<Vec<u8>> = Vec::new();
//! for chunk in socket_reads {
//!     stream.push(&chunk);
//!     while let Some(event) = stream.next_event().unwrap() {
//!         if let FetchEvent::Record(record) = event {
//!             println!("{} {:?}", record.offset, record.value);
//!         }
//!     }
//! }
//! ```
use std::collections::{BTreeMap, VecDeque};

use anyhow::{ensure, Result};
use bytes::{Bytes, BytesMut};
use uuid::Uuid;

use crate::messages::fetch_response::{
    AbortedTransaction, EpochEndOffset, LeaderIdAndEpoch, NodeEndpoint, SnapshotId,
};
use crate::messages::{BrokerId, ProducerId, TopicName};
use crate::protocol::{types, Decodable, Decoder, StrBytes};
use crate::records::{BatchDecodeInfo, Compression, Record, RecordBatchDecoder};

/// Largest response frame accepted unless configured otherwise.
pub const DEFAULT_MAX_FRAME_SIZE: usize = 100 * 1024 * 1024;

const BATCH_LENGTH_OFFSET: usize = 8;
const BATCH_PREFIX_LEN: usize = 12;
/// Full fixed batch header: 12-byte prefix (base offset + length) plus the 49
/// batch header fields that precede the encoded records.
const BATCH_HEADER_LEN: usize = 61;
/// Offset within a batch where the CRC-covered content starts (the attributes
/// field, right after the CRC).
const CRC_CONTENT_START: usize = 21;

/// Target size of the coalescing input blocks. A block is allocated once per
/// this many input bytes regardless of how small individual `push` slices are.
const INPUT_BLOCK_CAP: usize = 16 * 1024;

/// Fields of a Fetch response partition that precede its records.
#[derive(Debug, Clone, PartialEq)]
pub struct PartitionHeader {
    /// The partition index.
    pub partition_index: i32,
    /// The error code, or 0 if there was no fetch error.
    pub error_code: i16,
    /// The current high water mark.
    pub high_watermark: i64,
    /// The last stable offset of the partition.
    pub last_stable_offset: i64,
    /// The current log start offset.
    pub log_start_offset: i64,
    /// The aborted transactions.
    pub aborted_transactions: Option<Vec<AbortedTransaction>>,
    /// The preferred read replica for the consumer to use on its next fetch request.
    pub preferred_read_replica: BrokerId,
    /// Size in bytes of the record data that follows, `None` when the broker sent null records.
    pub records_size: Option<usize>,
}

/// Tagged fields that follow the records of a partition.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct PartitionTrailer {
    /// In case divergence is detected based on the `LastFetchedEpoch` and `FetchOffset` in the
    /// request, this field indicates the largest epoch and its end offset.
    pub diverging_epoch: EpochEndOffset,
    /// The current leader of the partition.
    pub current_leader: LeaderIdAndEpoch,
    /// In the case of fetching an offset less than the LogStartOffset, this is the end offset
    /// and epoch that should be used in the FetchSnapshot request.
    pub snapshot_id: SnapshotId,
    /// Other tagged fields
    pub unknown_tagged_fields: BTreeMap<i32, Bytes>,
}

/// One step of a decoded Fetch response.
#[derive(Debug, Clone, PartialEq)]
pub enum FetchEvent {
    /// Start of a response frame.
    Begin {
        /// Correlation id from the response header.
        correlation_id: i32,
        /// Duration in milliseconds for which the request was throttled.
        throttle_time_ms: i32,
        /// The top level response error code.
        error_code: i16,
        /// The fetch session ID.
        session_id: i32,
    },
    /// Start of a topic.
    Topic {
        /// The topic name (versions up to 12).
        topic: TopicName,
        /// The unique topic ID (versions 13 and later).
        topic_id: Uuid,
    },
    /// Start of a partition.
    Partition(PartitionHeader),
    /// A record of the current partition.
    Record(Record),
    /// End of a partition.
    PartitionEnd(PartitionTrailer),
    /// End of a topic.
    TopicEnd {
        /// Other tagged fields
        unknown_tagged_fields: BTreeMap<i32, Bytes>,
    },
    /// End of a response frame.
    End {
        /// Endpoints for all current leaders enumerated in PartitionData (versions 16 and later).
        node_endpoints: Vec<NodeEndpoint>,
        /// Other tagged fields
        unknown_tagged_fields: BTreeMap<i32, Bytes>,
    },
}

/// One sealed, refcounted block of received bytes with a read cursor.
#[derive(Debug)]
struct Block {
    data: Bytes,
    pos: usize,
}

/// Bytes received from the connection that have not been decoded yet.
///
/// Incoming slices are accumulated into an open [`BytesMut`] tail and sealed
/// into bounded [`Block`]s once they reach [`INPUT_BLOCK_CAP`] bytes, so a
/// stream of one-byte reads only allocates a new backing buffer once per
/// 16 KiB of input. Reads that span block boundaries are handled explicitly
/// by the peek/consume helpers. Record frames that lie inside one block are
/// handed out as zero-copy [`Bytes::slice`] handles, so decoding a record does
/// not copy its bytes or allocate per record.
#[derive(Debug)]
struct ByteQueue {
    /// Sealed blocks in wire order (front = oldest).
    blocks: VecDeque<Block>,
    /// Open accumulation buffer for newly pushed bytes; logically after `blocks`.
    tail: BytesMut,
    /// Consumed prefix of `tail` (only nonzero once every sealed block is gone).
    tail_pos: usize,
    len: usize,
}

impl ByteQueue {
    fn new() -> Self {
        Self {
            blocks: VecDeque::new(),
            tail: BytesMut::new(),
            tail_pos: 0,
            len: 0,
        }
    }

    fn push(&mut self, data: &[u8]) {
        if data.is_empty() {
            return;
        }
        self.len += data.len();
        self.tail.extend_from_slice(data);
        while self.tail.len() - self.tail_pos >= INPUT_BLOCK_CAP {
            // Seal the unread suffix of the tail as a refcounted block and
            // reuse the tail's allocation for the next accumulation.
            let unread = self.tail.split_off(self.tail_pos);
            self.tail.clear();
            self.tail_pos = 0;
            self.blocks.push_back(Block {
                data: unread.freeze(),
                pos: 0,
            });
        }
    }

    fn remaining(&self) -> usize {
        self.len
    }

    fn have(&self, n: usize) -> bool {
        self.len >= n
    }

    /// The unread contiguous segments in wire order (sealed blocks, then tail).
    fn segments(&self) -> impl Iterator<Item = &[u8]> {
        self.blocks
            .iter()
            .map(|block| &block.data[block.pos..])
            .chain(std::iter::once(&self.tail[self.tail_pos..]))
    }

    /// Copies the first `out.len()` bytes without consuming them. Returns
    /// `false` if fewer than `out.len()` bytes are queued.
    fn peek_into(&self, out: &mut [u8]) -> bool {
        if self.len < out.len() {
            return false;
        }
        let mut filled = 0;
        for src in self.segments() {
            let n = src.len().min(out.len() - filled);
            out[filled..filled + n].copy_from_slice(&src[..n]);
            filled += n;
            if filled == out.len() {
                break;
            }
        }
        true
    }

    /// Returns the first `N` queued bytes as a fixed array, or `None` if
    /// fewer than `N` bytes are available.
    fn peek_array<const N: usize>(&self) -> Option<[u8; N]> {
        let mut out = [0u8; N];
        self.peek_into(&mut out).then_some(out)
    }

    /// Looks at the unsigned LEB128 varint (Kafka `UnsignedVarInt`) at the
    /// front of the queue, spanning arbitrary block boundaries.
    ///
    /// Returns the value and its encoded length, or `None` if a complete
    /// varint is not available yet.
    fn peek_uvarint32(&self) -> Result<Option<(u32, usize)>> {
        let mut scratch = [0u8; 5];
        let mut available = 0;
        for src in self.segments() {
            let n = src.len().min(scratch.len() - available);
            scratch[available..available + n].copy_from_slice(&src[..n]);
            available += n;
            if available == scratch.len() {
                break;
            }
        }
        let mut value = 0u32;
        for (i, &byte) in scratch.iter().enumerate().take(available) {
            value |= ((byte & 0x7f) as u32) << (i * 7);
            if byte & 0x80 == 0 {
                return Ok(Some((value, i + 1)));
            }
        }
        ensure!(available < 5, "unsigned varint is longer than 5 bytes");
        Ok(None)
    }

    /// Discards the first `n` bytes.
    fn consume(&mut self, mut n: usize) {
        assert!(n <= self.len, "consume past end of input");
        self.len -= n;
        while n > 0 {
            if let Some(block) = self.blocks.front_mut() {
                let available = block.data.len() - block.pos;
                if n < available {
                    block.pos += n;
                    return;
                }
                n -= available;
                self.blocks.pop_front();
            } else {
                let available = self.tail.len() - self.tail_pos;
                if n < available {
                    self.tail_pos += n;
                    self.compact_tail_if_needed();
                    return;
                }
                n -= available;
                self.tail_pos = self.tail.len();
                self.tail.clear();
                self.tail_pos = 0;
            }
        }
    }

    /// Drops a long consumed prefix of the open tail by moving the unread
    /// suffix into a fresh bounded buffer, releasing the old (possibly grown)
    /// allocation. Runs at most once per [`INPUT_BLOCK_CAP`] consumed bytes.
    fn compact_tail_if_needed(&mut self) {
        if self.tail_pos < INPUT_BLOCK_CAP {
            return;
        }
        let unread = self.tail[self.tail_pos..].to_vec();
        let mut fresh = BytesMut::with_capacity(unread.len().max(INPUT_BLOCK_CAP));
        fresh.extend_from_slice(&unread);
        self.tail = fresh;
        self.tail_pos = 0;
    }

    /// Removes the first `n` bytes and returns them as one contiguous owned
    /// [`Bytes`] (a copy when the span crosses segments). Used for short
    /// length-delimited fields such as topic names and tagged values.
    fn take_bytes(&mut self, n: usize) -> Bytes {
        assert!(n <= self.len, "take_bytes past end of input");
        let mut out = BytesMut::with_capacity(n);
        let mut remaining = n;
        for src in self.segments() {
            let k = src.len().min(remaining);
            out.extend_from_slice(&src[..k]);
            remaining -= k;
            if remaining == 0 {
                break;
            }
        }
        self.consume(n);
        out.freeze()
    }

    /// Removes the first `n` bytes and returns them as a [`Bytes`] handle.
    ///
    /// When the span lies inside the front sealed block this is a zero-copy
    /// slice sharing the block's allocation; otherwise it falls back to
    /// [`ByteQueue::take_bytes`].
    fn take_span(&mut self, n: usize) -> Bytes {
        assert!(n <= self.len, "take_span past end of input");
        if let Some(block) = self.blocks.front_mut() {
            let available = block.data.len() - block.pos;
            if n <= available {
                let out = block.data.slice(block.pos..block.pos + n);
                block.pos += n;
                self.len -= n;
                if block.pos == block.data.len() {
                    self.blocks.pop_front();
                }
                return out;
            }
        }
        self.take_bytes(n)
    }
}

/// Incremental CRC32C (Castagnoli), matching `crc_fast::crc32_iscsi` used by
/// the whole-batch record decoder.
#[derive(Clone, Copy, Debug)]
struct Crc32c {
    state: u32,
}

impl Crc32c {
    fn new() -> Self {
        Self { state: 0xffff_ffff }
    }

    fn update(&mut self, data: &[u8]) {
        for &byte in data {
            let index = ((self.state ^ byte as u32) & 0xff) as usize;
            self.state = CRC32C_TABLE[index] ^ (self.state >> 8);
        }
    }

    fn finalize(&self) -> u32 {
        self.state ^ 0xffff_ffff
    }
}

fn build_crc32c_table() -> [u32; 256] {
    const POLY: u32 = 0x82f6_3b78; // reflected CRC32C polynomial
    let mut table = [0u32; 256];
    let mut i = 0;
    while i < 256 {
        let mut c = i as u32;
        let mut j = 0;
        while j < 8 {
            c = if c & 1 != 0 { (c >> 1) ^ POLY } else { c >> 1 };
            j += 1;
        }
        table[i] = c;
        i += 1;
    }
    table
}

static CRC32C_TABLE: std::sync::LazyLock<[u32; 256]> = std::sync::LazyLock::new(build_crc32c_table);

/// Where a tagged field section belongs.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum TagOwner {
    ResponseHeader,
    AbortedTransaction,
    Partition,
    Topic,
    Response,
}

#[derive(Debug)]
enum State {
    FrameSize,
    CorrelationId,
    Body,
    TopicCount,
    TopicName,
    TopicNameBytes { len: usize },
    TopicId,
    PartitionCount,
    PartitionFixed,
    AbortedCount,
    AbortedEntry,
    PreferredReplica,
    RecordsSize,
    Records,
    TagCount(TagOwner),
    TagId(TagOwner),
    TagSize(TagOwner, u32),
    TagValue(TagOwner, u32, usize),
}

#[derive(Debug, Default)]
struct PartitionBuilder {
    partition_index: i32,
    error_code: i16,
    high_watermark: i64,
    last_stable_offset: i64,
    log_start_offset: i64,
    aborted: Option<Vec<AbortedTransaction>>,
    aborted_left: usize,
    preferred_read_replica: i32,
}

/// What one drive of a [`BatchStream`] produced.
enum BatchStep {
    /// Not all bytes for the next record/batch stage have arrived.
    NeedInput,
    /// One fully decoded record.
    Record(Record),
    /// The whole batch was consumed and its CRC verified.
    Complete,
}

/// Incremental decoder for a single record batch inside a partition's records.
///
/// Uncompressed batches are framed record-by-record: the zigzag size varint at
/// the front of the queue gives the exact span of the next record, and only
/// that span is assembled before invoking the shared
/// [`Record::decode_new`] parser. Compressed batches (and any batch the
/// incremental path does not handle directly) fall back to the proven
/// [`RecordBatchDecoder`] on the complete batch bytes, still yielding records
/// one at a time.
#[derive(Debug)]
struct BatchStream {
    /// Total wire length of the batch (12-byte prefix + batch_length).
    total: usize,
    phase: BatchPhase,
    info: Option<BatchDecodeInfo>,
    crc: Crc32c,
    crc_expected: u32,
}

#[derive(Debug)]
enum BatchPhase {
    /// Parsing the fixed 61-byte batch header.
    Header,
    /// Streaming records straight from the queue.
    Raw {
        records_remaining: i32,
        payload_left: usize,
    },
    /// Whole-batch fallback; decoded records are handed out from this queue.
    Whole {
        records: VecDeque<Record>,
        decoded: bool,
    },
}

impl BatchStream {
    fn new(total: usize) -> Self {
        Self {
            total,
            phase: BatchPhase::Header,
            info: None,
            crc: Crc32c::new(),
            crc_expected: 0,
        }
    }

    fn drive(&mut self, queue: &mut ByteQueue) -> Result<BatchStep> {
        match self.phase {
            BatchPhase::Header => self.drive_header(queue),
            BatchPhase::Raw { .. } => self.drive_raw(queue),
            BatchPhase::Whole { .. } => self.drive_whole(queue),
        }
    }

    fn drive_header(&mut self, queue: &mut ByteQueue) -> Result<BatchStep> {
        if !queue.have(BATCH_HEADER_LEN) {
            return Ok(BatchStep::NeedInput);
        }
        let mut header = [0u8; BATCH_HEADER_LEN];
        let filled = queue.peek_into(&mut header);
        debug_assert!(filled, "BATCH_HEADER_LEN bytes were reported available");
        let (info, crc_expected) = parse_batch_header(&header)?;
        let streaming_raw = info.compression == Compression::None;

        if streaming_raw {
            self.crc
                .update(&header[CRC_CONTENT_START..BATCH_HEADER_LEN]);
            self.crc_expected = crc_expected;
            queue.consume(BATCH_HEADER_LEN);
            let payload_left = self.total - BATCH_HEADER_LEN;
            let records_remaining = info.record_count;
            self.info = Some(info);
            self.phase = BatchPhase::Raw {
                records_remaining,
                payload_left,
            };
            self.drive_raw(queue)
        } else {
            self.info = Some(info);
            self.phase = BatchPhase::Whole {
                records: VecDeque::new(),
                decoded: false,
            };
            self.drive_whole(queue)
        }
    }

    fn drive_raw(&mut self, queue: &mut ByteQueue) -> Result<BatchStep> {
        let (records_remaining, payload_left) = match &mut self.phase {
            BatchPhase::Raw {
                records_remaining,
                payload_left,
            } => (*records_remaining, *payload_left),
            _ => unreachable!("drive_raw called outside raw phase"),
        };

        if records_remaining == 0 {
            // Consume any trailing payload bytes so the queue is aligned with
            // the next batch, and finish the batch-wide CRC check.
            if payload_left > 0 {
                if !queue.have(payload_left) {
                    return Ok(BatchStep::NeedInput);
                }
                let tail = queue.take_bytes(payload_left);
                self.crc.update(&tail);
                if let BatchPhase::Raw {
                    payload_left: p, ..
                } = &mut self.phase
                {
                    *p = 0;
                }
            }
            let actual = self.crc.finalize();
            ensure!(
                actual == self.crc_expected,
                "Cyclic redundancy check failed ({} != {})",
                self.crc_expected,
                actual
            );
            return Ok(BatchStep::Complete);
        }

        // Peek the zigzag-encoded record size without consuming anything until
        // the whole record span is known to be present.
        let (raw_size, size_len) = match queue.peek_uvarint32()? {
            Some(value) => value,
            None => return Ok(BatchStep::NeedInput),
        };
        let size = zigzag_decode_i32(raw_size);
        ensure!(size >= 0, "Unexpected negative record size: {size}");
        let span = size_len + size as usize;
        ensure!(
            span <= payload_left,
            "Record of {span} bytes runs past the end of the batch payload ({payload_left})"
        );
        if !queue.have(span) {
            return Ok(BatchStep::NeedInput);
        }

        let mut span_bytes = queue.take_span(span);
        self.crc.update(&span_bytes);
        if let BatchPhase::Raw { payload_left, .. } = &mut self.phase {
            *payload_left -= span;
        }

        let info = self
            .info
            .as_ref()
            .expect("batch info is set before raw record decoding");
        let record = Record::decode_new(&mut span_bytes, info, 2)?;
        if let BatchPhase::Raw {
            records_remaining, ..
        } = &mut self.phase
        {
            *records_remaining -= 1;
        }
        Ok(BatchStep::Record(record))
    }

    fn drive_whole(&mut self, queue: &mut ByteQueue) -> Result<BatchStep> {
        let (records, decoded) = match &mut self.phase {
            BatchPhase::Whole { records, decoded } => (records, decoded),
            _ => unreachable!("drive_whole called outside whole phase"),
        };

        if let Some(record) = records.pop_front() {
            return Ok(BatchStep::Record(record));
        }
        if *decoded {
            return Ok(BatchStep::Complete);
        }
        if !queue.have(self.total) {
            return Ok(BatchStep::NeedInput);
        }

        let mut batch = queue.take_bytes(self.total);
        let set = RecordBatchDecoder::decode(&mut batch)?;
        let BatchPhase::Whole { records, decoded } = &mut self.phase else {
            unreachable!("phase changed during whole-batch decode")
        };
        records.extend(set.records);
        *decoded = true;

        Ok(records
            .pop_front()
            .map_or(BatchStep::Complete, BatchStep::Record))
    }
}

/// Parses the fixed 49-byte batch header following the 12-byte prefix.
///
/// `header` is the full 61-byte batch prefix (base offset through record
/// count), exactly as laid out on the wire.
fn parse_batch_header(header: &[u8; BATCH_HEADER_LEN]) -> Result<(BatchDecodeInfo, u32)> {
    let partition_leader_epoch = i32::from_be_bytes(header[12..16].try_into().unwrap());
    let magic = header[16] as i8;
    ensure!(magic == 2, "Unknown record batch version ({magic})");
    let supplied_crc = u32::from_be_bytes(header[17..21].try_into().unwrap());
    let attributes = i16::from_be_bytes(header[21..23].try_into().unwrap());

    let compression = match attributes & 0x7 {
        0 => Compression::None,
        1 => Compression::Gzip,
        2 => Compression::Snappy,
        3 => Compression::Lz4,
        4 => Compression::Zstd,
        other => anyhow::bail!("Unknown compression algorithm used: {other}"),
    };
    let transactional = (attributes & (1 << 4)) != 0;
    let control = (attributes & (1 << 5)) != 0;
    let delete_horizon = (attributes & (1 << 6)) != 0;
    let timestamp_type = if (attributes & (1 << 3)) != 0 {
        crate::records::TimestampType::LogAppend
    } else {
        crate::records::TimestampType::Creation
    };

    let _last_offset_delta = i32::from_be_bytes(header[23..27].try_into().unwrap());
    let min_timestamp = i64::from_be_bytes(header[27..35].try_into().unwrap());
    let _max_timestamp = i64::from_be_bytes(header[35..43].try_into().unwrap());
    let producer_id = i64::from_be_bytes(header[43..51].try_into().unwrap());
    let producer_epoch = i16::from_be_bytes(header[51..53].try_into().unwrap());
    let base_sequence = i32::from_be_bytes(header[53..57].try_into().unwrap());
    let record_count = i32::from_be_bytes(header[57..61].try_into().unwrap());
    ensure!(
        record_count >= 0,
        "Unexpected negative record count ({record_count})"
    );

    let info = BatchDecodeInfo {
        record_count,
        timestamp_type,
        min_offset: i64::from_be_bytes(header[0..8].try_into().unwrap()),
        min_timestamp,
        base_sequence,
        transactional,
        control,
        delete_horizon,
        partition_leader_epoch,
        producer_id,
        producer_epoch,
        compression,
        version: 2,
    };
    Ok((info, supplied_crc))
}

fn zigzag_decode_i32(value: u32) -> i32 {
    ((value >> 1) as i32) ^ -((value & 1) as i32)
}

/// Incremental decoder for a sequence of Fetch response frames on one connection.
#[derive(Debug)]
pub struct FetchResponseStream {
    version: i16,
    max_frame_size: usize,
    input: ByteQueue,
    state: State,
    events: VecDeque<FetchEvent>,
    frame_left: usize,
    in_frame: bool,
    correlation_id: i32,
    topics_left: usize,
    partitions_left: usize,
    tags_left: u32,
    records_left: usize,
    partition: PartitionBuilder,
    trailer: PartitionTrailer,
    tagged: BTreeMap<i32, Bytes>,
    node_endpoints: Vec<NodeEndpoint>,
    pending_aborted: Option<AbortedTransaction>,
    batch: Option<BatchStream>,
}

impl FetchResponseStream {
    /// Creates a decoder for Fetch responses of the given (flexible) API version.
    pub fn new(version: i16) -> Result<Self> {
        Self::with_max_frame_size(version, DEFAULT_MAX_FRAME_SIZE)
    }

    /// Creates a decoder that rejects frames larger than `max_frame_size` bytes.
    pub fn with_max_frame_size(version: i16, max_frame_size: usize) -> Result<Self> {
        ensure!(
            (12..=18).contains(&version),
            "Fetch v{version} is not supported by the streaming decoder"
        );
        Ok(Self {
            version,
            max_frame_size,
            input: ByteQueue::new(),
            state: State::FrameSize,
            events: VecDeque::new(),
            frame_left: 0,
            in_frame: false,
            correlation_id: 0,
            topics_left: 0,
            partitions_left: 0,
            tags_left: 0,
            records_left: 0,
            partition: PartitionBuilder::default(),
            trailer: PartitionTrailer::default(),
            tagged: BTreeMap::new(),
            node_endpoints: Vec::new(),
            pending_aborted: None,
            batch: None,
        })
    }

    /// Appends bytes received from the connection.
    pub fn push(&mut self, data: &[u8]) {
        self.input.push(data);
    }

    /// Number of received bytes that have not been decoded yet.
    pub fn buffered(&self) -> usize {
        self.input.remaining()
    }

    /// Returns `true` when no partially received frame is pending.
    pub fn is_idle(&self) -> bool {
        !self.in_frame && self.input.remaining() == 0 && self.events.is_empty()
    }

    /// Returns the next decoded event, or `None` if more input is needed.
    pub fn next_event(&mut self) -> Result<Option<FetchEvent>> {
        loop {
            if let Some(event) = self.events.pop_front() {
                return Ok(Some(event));
            }
            if !self.step()? {
                return Ok(None);
            }
        }
    }

    fn take(&mut self, n: usize) -> Result<()> {
        ensure!(
            n <= self.frame_left,
            "Fetch response field runs past the end of the frame"
        );
        self.frame_left -= n;
        Ok(())
    }

    fn read_uvarint(&mut self) -> Result<Option<u32>> {
        match self.input.peek_uvarint32()? {
            Some((value, len)) => {
                self.take(len)?;
                self.input.consume(len);
                Ok(Some(value))
            }
            None => Ok(None),
        }
    }

    fn have(&self, n: usize) -> bool {
        self.input.have(n)
    }

    /// Advances the state machine by one field/record stage. Returns `false`
    /// if more input is needed.
    fn step(&mut self) -> Result<bool> {
        match self.state {
            State::FrameSize => {
                if !self.have(4) {
                    return Ok(false);
                }
                let bytes = self.input.peek_array::<4>().expect("4 bytes available");
                let size = i32::from_be_bytes(bytes);
                ensure!(size >= 0, "Negative response frame size {size}");
                let size = size as usize;
                ensure!(
                    size <= self.max_frame_size,
                    "Response frame of {size} bytes exceeds the limit of {} bytes",
                    self.max_frame_size
                );
                self.frame_left = size;
                self.in_frame = true;
                self.input.consume(4);
                self.state = State::CorrelationId;
            }
            State::CorrelationId => {
                if !self.have(4) {
                    return Ok(false);
                }
                self.take(4)?;
                let bytes = self.input.peek_array::<4>().expect("4 bytes available");
                self.correlation_id = i32::from_be_bytes(bytes);
                self.input.consume(4);
                self.state = State::TagCount(TagOwner::ResponseHeader);
            }
            State::Body => {
                if !self.have(10) {
                    return Ok(false);
                }
                self.take(10)?;
                let bytes = self.input.peek_array::<10>().expect("10 bytes available");
                self.input.consume(10);
                self.events.push_back(FetchEvent::Begin {
                    correlation_id: self.correlation_id,
                    throttle_time_ms: i32::from_be_bytes(bytes[0..4].try_into().unwrap()),
                    error_code: i16::from_be_bytes(bytes[4..6].try_into().unwrap()),
                    session_id: i32::from_be_bytes(bytes[6..10].try_into().unwrap()),
                });
                self.state = State::TopicCount;
            }
            State::TopicCount => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                ensure!(n > 0, "Fetch response topics array is null");
                self.topics_left = n as usize - 1;
                self.state = self.next_topic_state();
            }
            State::TopicName => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                ensure!(n > 0, "Fetch response topic name is null");
                self.state = State::TopicNameBytes {
                    len: n as usize - 1,
                };
            }
            State::TopicNameBytes { len } => {
                if !self.have(len) {
                    return Ok(false);
                }
                self.take(len)?;
                let name = StrBytes::try_from(self.input.take_bytes(len))?;
                self.events.push_back(FetchEvent::Topic {
                    topic: TopicName(name),
                    topic_id: Uuid::nil(),
                });
                self.state = State::PartitionCount;
            }
            State::TopicId => {
                if !self.have(16) {
                    return Ok(false);
                }
                self.take(16)?;
                let bytes = self.input.peek_array::<16>().expect("16 bytes available");
                self.input.consume(16);
                let topic_id = Uuid::from_u128(u128::from_be_bytes(bytes));
                self.events.push_back(FetchEvent::Topic {
                    topic: TopicName::default(),
                    topic_id,
                });
                self.state = State::PartitionCount;
            }
            State::PartitionCount => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                ensure!(n > 0, "Fetch response partitions array is null");
                self.partitions_left = n as usize - 1;
                self.state = self.next_partition_state();
            }
            State::PartitionFixed => {
                if !self.have(30) {
                    return Ok(false);
                }
                self.take(30)?;
                let bytes = self.input.peek_array::<30>().expect("30 bytes available");
                self.input.consume(30);
                self.partition = PartitionBuilder {
                    partition_index: i32::from_be_bytes(bytes[0..4].try_into().unwrap()),
                    error_code: i16::from_be_bytes(bytes[4..6].try_into().unwrap()),
                    high_watermark: i64::from_be_bytes(bytes[6..14].try_into().unwrap()),
                    last_stable_offset: i64::from_be_bytes(bytes[14..22].try_into().unwrap()),
                    log_start_offset: i64::from_be_bytes(bytes[22..30].try_into().unwrap()),
                    ..Default::default()
                };
                self.state = State::AbortedCount;
            }
            State::AbortedCount => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                if n == 0 {
                    self.partition.aborted = None;
                    self.state = State::PreferredReplica;
                } else {
                    let len = n as usize - 1;
                    ensure!(
                        len.saturating_mul(17) <= self.frame_left,
                        "Aborted transaction count {len} exceeds the frame"
                    );
                    self.partition.aborted = Some(Vec::with_capacity(len));
                    self.partition.aborted_left = len;
                    self.state = self.next_aborted_state();
                }
            }
            State::AbortedEntry => {
                if !self.have(16) {
                    return Ok(false);
                }
                self.take(16)?;
                let bytes = self.input.peek_array::<16>().expect("16 bytes available");
                self.input.consume(16);
                self.pending_aborted = Some(AbortedTransaction {
                    producer_id: ProducerId(i64::from_be_bytes(bytes[0..8].try_into().unwrap())),
                    first_offset: i64::from_be_bytes(bytes[8..16].try_into().unwrap()),
                    unknown_tagged_fields: BTreeMap::new(),
                });
                self.state = State::TagCount(TagOwner::AbortedTransaction);
            }
            State::PreferredReplica => {
                if !self.have(4) {
                    return Ok(false);
                }
                self.take(4)?;
                let bytes = self.input.peek_array::<4>().expect("4 bytes available");
                self.partition.preferred_read_replica = i32::from_be_bytes(bytes);
                self.input.consume(4);
                self.state = State::RecordsSize;
            }
            State::RecordsSize => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                let records_size = if n == 0 { None } else { Some(n as usize - 1) };
                let p = std::mem::take(&mut self.partition);
                self.events
                    .push_back(FetchEvent::Partition(PartitionHeader {
                        partition_index: p.partition_index,
                        error_code: p.error_code,
                        high_watermark: p.high_watermark,
                        last_stable_offset: p.last_stable_offset,
                        log_start_offset: p.log_start_offset,
                        aborted_transactions: p.aborted,
                        preferred_read_replica: BrokerId(p.preferred_read_replica),
                        records_size,
                    }));
                self.records_left = records_size.unwrap_or(0);
                ensure!(
                    self.records_left <= self.frame_left,
                    "Partition records run past the end of the frame"
                );
                self.batch = None;
                self.state = State::Records;
            }
            State::Records => {
                // An in-flight batch (including the last one, whose start has
                // already decremented `records_left` to zero) must be driven to
                // completion before the partition trailer section is reached.
                if self.batch.is_some() {
                    match self
                        .batch
                        .as_mut()
                        .expect("batch stream present")
                        .drive(&mut self.input)?
                    {
                        BatchStep::NeedInput => return Ok(false),
                        BatchStep::Record(record) => {
                            self.events.push_back(FetchEvent::Record(record));
                            return Ok(true);
                        }
                        BatchStep::Complete => {
                            self.batch = None;
                        }
                    }
                }

                if self.records_left == 0 {
                    self.trailer = PartitionTrailer::default();
                    self.state = State::TagCount(TagOwner::Partition);
                    return Ok(true);
                }

                // Start the next batch: read just the 12-byte prefix to learn
                // its length; the full batch is deliberately not required.
                let mut prefix = [0u8; BATCH_PREFIX_LEN];
                if !self.input.peek_into(&mut prefix) {
                    return Ok(false);
                }
                let batch_length = i32::from_be_bytes(
                    prefix[BATCH_LENGTH_OFFSET..BATCH_PREFIX_LEN]
                        .try_into()
                        .unwrap(),
                );
                ensure!(
                    batch_length >= 0,
                    "Negative record batch length {batch_length}"
                );
                let total = BATCH_PREFIX_LEN + batch_length as usize;
                ensure!(
                    total <= self.records_left,
                    "Record batch runs past the end of the partition records"
                );
                self.take(total)?;
                self.records_left -= total;
                self.batch = Some(BatchStream::new(total));
                match self
                    .batch
                    .as_mut()
                    .expect("batch stream present")
                    .drive(&mut self.input)?
                {
                    BatchStep::NeedInput => return Ok(false),
                    BatchStep::Record(record) => {
                        self.events.push_back(FetchEvent::Record(record));
                    }
                    BatchStep::Complete => {
                        self.batch = None;
                    }
                }
            }
            State::TagCount(owner) => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                self.tags_left = n;
                self.tagged = BTreeMap::new();
                if n == 0 {
                    self.finish_tags(owner)?;
                } else {
                    self.state = State::TagId(owner);
                }
            }
            State::TagId(owner) => {
                let Some(tag) = self.read_uvarint()? else {
                    return Ok(false);
                };
                self.state = State::TagSize(owner, tag);
            }
            State::TagSize(owner, tag) => {
                let Some(size) = self.read_uvarint()? else {
                    return Ok(false);
                };
                self.state = State::TagValue(owner, tag, size as usize);
            }
            State::TagValue(owner, tag, size) => {
                if !self.have(size) {
                    return Ok(false);
                }
                self.take(size)?;
                let value = self.input.take_bytes(size);
                self.tagged_field(owner, tag, value)?;
                self.tags_left -= 1;
                if self.tags_left == 0 {
                    self.finish_tags(owner)?;
                } else {
                    self.state = State::TagId(owner);
                }
            }
        }
        Ok(true)
    }

    fn tagged_field(&mut self, owner: TagOwner, tag: u32, mut value: Bytes) -> Result<()> {
        let version = self.version;
        match (owner, tag) {
            (TagOwner::Partition, 0) => {
                self.trailer.diverging_epoch = EpochEndOffset::decode(&mut value, version)?;
            }
            (TagOwner::Partition, 1) => {
                self.trailer.current_leader = LeaderIdAndEpoch::decode(&mut value, version)?;
            }
            (TagOwner::Partition, 2) => {
                self.trailer.snapshot_id = SnapshotId::decode(&mut value, version)?;
            }
            (TagOwner::Response, 0) => {
                ensure!(version >= 16, "Tag 0 is not valid for version {version}");
                self.node_endpoints =
                    types::CompactArray(types::Struct { version }).decode(&mut value)?;
            }
            _ => {
                self.tagged.insert(tag as i32, value);
            }
        }
        Ok(())
    }

    fn finish_tags(&mut self, owner: TagOwner) -> Result<()> {
        let tagged = std::mem::take(&mut self.tagged);
        match owner {
            TagOwner::ResponseHeader => {
                self.state = State::Body;
            }
            TagOwner::AbortedTransaction => {
                let mut entry = self.pending_aborted.take().unwrap();
                entry.unknown_tagged_fields = tagged;
                let aborted = self.partition.aborted.as_mut().unwrap();
                aborted.push(entry);
                self.partition.aborted_left -= 1;
                self.state = self.next_aborted_state();
            }
            TagOwner::Partition => {
                let mut trailer = std::mem::take(&mut self.trailer);
                trailer.unknown_tagged_fields = tagged;
                self.events.push_back(FetchEvent::PartitionEnd(trailer));
                self.state = self.next_partition_state();
            }
            TagOwner::Topic => {
                self.events.push_back(FetchEvent::TopicEnd {
                    unknown_tagged_fields: tagged,
                });
                self.state = self.next_topic_state();
            }
            TagOwner::Response => {
                ensure!(
                    self.frame_left == 0,
                    "{} trailing bytes after Fetch response",
                    self.frame_left
                );
                self.events.push_back(FetchEvent::End {
                    node_endpoints: std::mem::take(&mut self.node_endpoints),
                    unknown_tagged_fields: tagged,
                });
                self.in_frame = false;
                self.batch = None;
                self.state = State::FrameSize;
            }
        }
        Ok(())
    }

    fn next_topic_state(&mut self) -> State {
        if self.topics_left == 0 {
            return State::TagCount(TagOwner::Response);
        }
        self.topics_left -= 1;
        if self.version >= 13 {
            State::TopicId
        } else {
            State::TopicName
        }
    }

    fn next_partition_state(&mut self) -> State {
        if self.partitions_left == 0 {
            return State::TagCount(TagOwner::Topic);
        }
        self.partitions_left -= 1;
        State::PartitionFixed
    }

    fn next_aborted_state(&mut self) -> State {
        if self.partition.aborted_left == 0 {
            State::PreferredReplica
        } else {
            State::AbortedEntry
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc32c_matches_known_check_vector() {
        let mut crc = Crc32c::new();
        crc.update(b"123456789");
        assert_eq!(crc.finalize(), 0xe306_9283);
    }

    #[test]
    fn queue_uvarint_spans_arbitrary_blocks() {
        let mut q = ByteQueue::new();
        // 4-byte LEB128 value whose first two bytes both have continuation bits.
        q.push(&[0xc1]);
        q.push(&[0x8d]);
        assert_eq!(q.peek_uvarint32().unwrap(), None);
        q.push(&[0xb7]);
        assert_eq!(q.peek_uvarint32().unwrap(), None);
        q.push(&[0x01]);
        assert_eq!(q.peek_uvarint32().unwrap(), Some((3_000_001, 4)));
    }

    #[test]
    fn queue_coalesces_many_tiny_pushes() {
        let mut q = ByteQueue::new();
        for _ in 0..4096 {
            q.push(&[0x7f]);
        }
        assert_eq!(q.remaining(), 4096);
        let mut out = [0u8; 4096];
        assert!(q.peek_into(&mut out));
        assert!(out.iter().all(|&b| b == 0x7f));
        let taken = q.take_bytes(4096);
        assert_eq!(taken.len(), 4096);
        assert_eq!(q.remaining(), 0);
    }
}

//! Incremental decoding of Fetch responses read from a connection.
//!
//! A [`FetchResponseStream`] accepts bytes exactly as they come off the socket, in pieces of any
//! size, and turns them into a sequence of [`FetchEvent`]s. Records are handed out as they are
//! decoded, so a consumer can start processing a large fetch before the whole response has
//! arrived.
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
use bytes::{Buf, Bytes, BytesMut};
use uuid::Uuid;

use crate::messages::fetch_response::{
    AbortedTransaction, EpochEndOffset, LeaderIdAndEpoch, NodeEndpoint, SnapshotId,
};
use crate::messages::{BrokerId, ProducerId, TopicName};
use crate::protocol::{types, Decodable, Decoder, StrBytes};
use crate::records::{Record, RecordBatchDecoder};

/// Largest response frame accepted unless configured otherwise.
pub const DEFAULT_MAX_FRAME_SIZE: usize = 100 * 1024 * 1024;

const BATCH_LENGTH_OFFSET: usize = 8;
const BATCH_PREFIX_LEN: usize = 12;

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

/// Bytes received from the connection that have not been decoded yet.
#[derive(Debug, Default)]
struct InputQueue {
    chunks: VecDeque<Bytes>,
    len: usize,
}

impl InputQueue {
    fn push(&mut self, data: &[u8]) {
        if data.is_empty() {
            return;
        }
        self.chunks.push_back(Bytes::copy_from_slice(data));
        self.len += data.len();
    }

    /// Copies the first `out.len()` bytes without consuming them.
    fn peek_into(&self, out: &mut [u8]) -> bool {
        if self.len < out.len() {
            return false;
        }
        let mut filled = 0;
        for chunk in &self.chunks {
            let n = chunk.len().min(out.len() - filled);
            out[filled..filled + n].copy_from_slice(&chunk[..n]);
            filled += n;
            if filled == out.len() {
                break;
            }
        }
        true
    }

    /// Looks at the unsigned varint at the front of the queue.
    ///
    /// Returns the value and its encoded length, or `None` if more input is needed.
    fn peek_uvarint(&self) -> Result<Option<(u32, usize)>> {
        let front = self.chunk();
        let mut scratch = [0u8; 5];
        let window = if front.len() >= scratch.len() {
            &front[..scratch.len()]
        } else {
            let n = front.len();
            scratch[..n].copy_from_slice(front);
            let next = self.chunks.get(1).map(|c| &c[..]).unwrap_or(&[]);
            let m = (scratch.len() - n).min(next.len());
            scratch[n..n + m].copy_from_slice(&next[..m]);
            &scratch[..n + m]
        };
        let mut value = 0u32;
        for (i, b) in window.iter().enumerate() {
            value |= ((b & 0x7f) as u32) << (i * 7);
            if b & 0x80 == 0 {
                return Ok(Some((value, i + 1)));
            }
        }
        ensure!(window.len() < 5, "unsigned varint is longer than 5 bytes");
        Ok(None)
    }
}

impl Buf for InputQueue {
    fn remaining(&self) -> usize {
        self.len
    }

    fn chunk(&self) -> &[u8] {
        self.chunks.front().map(|c| &c[..]).unwrap_or(&[])
    }

    fn advance(&mut self, mut cnt: usize) {
        assert!(cnt <= self.len, "advance past end of input");
        self.len -= cnt;
        while cnt > 0 {
            let front = self.chunks.front_mut().unwrap();
            if cnt < front.len() {
                front.advance(cnt);
                break;
            }
            cnt -= front.len();
            self.chunks.pop_front();
        }
    }

    fn copy_to_bytes(&mut self, len: usize) -> Bytes {
        assert!(len <= self.len, "copy_to_bytes past end of input");
        if let Some(front) = self.chunks.front_mut() {
            if front.len() >= len {
                let out = front.split_to(len);
                if front.is_empty() {
                    self.chunks.pop_front();
                }
                self.len -= len;
                return out;
            }
        }
        let mut out = BytesMut::with_capacity(len);
        let mut left = len;
        while left > 0 {
            let front = self.chunks.front_mut().unwrap();
            let n = left.min(front.len());
            out.extend_from_slice(&front[..n]);
            front.advance(n);
            if front.is_empty() {
                self.chunks.pop_front();
            }
            left -= n;
        }
        self.len -= len;
        out.freeze()
    }
}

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

/// Incremental decoder for a sequence of Fetch response frames on one connection.
#[derive(Debug)]
pub struct FetchResponseStream {
    version: i16,
    max_frame_size: usize,
    input: InputQueue,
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
            input: InputQueue::default(),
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
        match self.input.peek_uvarint()? {
            Some((value, len)) => {
                self.take(len)?;
                self.input.advance(len);
                Ok(Some(value))
            }
            None => Ok(None),
        }
    }

    fn have(&self, n: usize) -> bool {
        self.input.remaining() >= n
    }

    /// Advances the state machine by one field. Returns `false` if more input is needed.
    fn step(&mut self) -> Result<bool> {
        match self.state {
            State::FrameSize => {
                if !self.have(4) {
                    return Ok(false);
                }
                let size = self.input.get_i32();
                ensure!(size >= 0, "Negative response frame size {size}");
                let size = size as usize;
                ensure!(
                    size <= self.max_frame_size,
                    "Response frame of {size} bytes exceeds the limit of {} bytes",
                    self.max_frame_size
                );
                self.frame_left = size;
                self.in_frame = true;
                self.state = State::CorrelationId;
            }
            State::CorrelationId => {
                if !self.have(4) {
                    return Ok(false);
                }
                self.take(4)?;
                self.correlation_id = self.input.get_i32();
                self.state = State::TagCount(TagOwner::ResponseHeader);
            }
            State::Body => {
                if !self.have(10) {
                    return Ok(false);
                }
                self.take(10)?;
                self.events.push_back(FetchEvent::Begin {
                    correlation_id: self.correlation_id,
                    throttle_time_ms: self.input.get_i32(),
                    error_code: self.input.get_i16(),
                    session_id: self.input.get_i32(),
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
                self.state = State::TopicNameBytes { len: n as usize - 1 };
            }
            State::TopicNameBytes { len } => {
                if !self.have(len) {
                    return Ok(false);
                }
                self.take(len)?;
                let name = StrBytes::try_from(self.input.copy_to_bytes(len))?;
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
                let topic_id = Uuid::from_u128(self.input.get_u128());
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
                self.partition = PartitionBuilder {
                    partition_index: self.input.get_i32(),
                    error_code: self.input.get_i16(),
                    high_watermark: self.input.get_i64(),
                    last_stable_offset: self.input.get_i64(),
                    log_start_offset: self.input.get_i64(),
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
                self.pending_aborted = Some(AbortedTransaction {
                    producer_id: ProducerId(self.input.get_i64()),
                    first_offset: self.input.get_i64(),
                    unknown_tagged_fields: BTreeMap::new(),
                });
                self.state = State::TagCount(TagOwner::AbortedTransaction);
            }
            State::PreferredReplica => {
                if !self.have(4) {
                    return Ok(false);
                }
                self.take(4)?;
                self.partition.preferred_read_replica = self.input.get_i32();
                self.state = State::RecordsSize;
            }
            State::RecordsSize => {
                let Some(n) = self.read_uvarint()? else {
                    return Ok(false);
                };
                let records_size = if n == 0 { None } else { Some(n as usize - 1) };
                let p = std::mem::take(&mut self.partition);
                self.events.push_back(FetchEvent::Partition(PartitionHeader {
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
                self.state = State::Records;
            }
            State::Records => {
                if self.records_left == 0 {
                    self.trailer = PartitionTrailer::default();
                    self.state = State::TagCount(TagOwner::Partition);
                    return Ok(true);
                }
                let mut prefix = [0u8; BATCH_PREFIX_LEN];
                if !self.input.peek_into(&mut prefix) {
                    return Ok(false);
                }
                let batch_length = i32::from_be_bytes(
                    prefix[BATCH_LENGTH_OFFSET..BATCH_PREFIX_LEN]
                        .try_into()
                        .unwrap(),
                );
                ensure!(batch_length >= 0, "Negative record batch length {batch_length}");
                let total = BATCH_PREFIX_LEN + batch_length as usize;
                ensure!(
                    total <= self.records_left,
                    "Record batch runs past the end of the partition records"
                );
                if !self.have(total) {
                    return Ok(false);
                }
                self.take(total)?;
                self.records_left -= total;
                let mut batch = self.input.copy_to_bytes(total);
                let set = RecordBatchDecoder::decode(&mut batch)?;
                self.events
                    .extend(set.records.into_iter().map(FetchEvent::Record));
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
                let value = self.input.copy_to_bytes(size);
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

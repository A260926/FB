use crate::directory::OwnedBytes;
use crate::postings::compression::{compressed_block_size, COMPRESSION_BLOCK_SIZE};
use crate::query::Bm25Weight;
use crate::schema::IndexRecordOption;
use crate::{DocId, Score, TERMINATED};

// doc num bits uses the following encoding:
// given 0b a b cdefgh
//         |1|2|3|  4  |
// - 1: unused
// - 2: is delta-1 encoded. 0 if not, 1, if yes
// - 3: unused
// - 4: a 5 bit number in 0..32, the actual bitwidth. Bitpacking could in theory say this is 32
//   (requiring a 6th bit), but the biggest doc_id we can want to encode is TERMINATED-1, which can
//   be represented on 31b without delta encoding.
fn encode_bitwidth(bitwidth: u8, delta_1: bool) -> u8 {
    assert!(
        bitwidth < 32,
        "bitwidth needs to be less than 32, but got {}",
        bitwidth
    );
    bitwidth | ((delta_1 as u8) << 6)
}

fn decode_bitwidth(raw_bitwidth: u8) -> (u8, bool) {
    let delta_1 = ((raw_bitwidth >> 6) & 1) != 0;
    let bitwidth = raw_bitwidth & 0x1f;
    (bitwidth, delta_1)
}

#[inline]
fn encode_block_wand_max_tf(max_tf: u32) -> u8 {
    max_tf.min(u8::MAX as u32) as u8
}

#[inline]
fn decode_block_wand_max_tf(max_tf_code: u8) -> u32 {
    if max_tf_code == u8::MAX {
        u32::MAX
    } else {
        max_tf_code as u32
    }
}

#[inline]
fn read_u32(data: &[u8]) -> u32 {
    u32::from_le_bytes(data[..4].try_into().unwrap())
}

#[inline]
fn write_u32(val: u32, buf: &mut Vec<u8>) {
    buf.extend_from_slice(&val.to_le_bytes());
}

#[inline]
fn write_u64(val: u64, buf: &mut Vec<u8>) {
    buf.extend_from_slice(&val.to_le_bytes());
}

/// Number of fine skip blocks covered by one directory group.
///
/// The directory stores an absolute postings/positions offset for the first
/// fine block of every group. A seek binary-searches the fine `last_doc`
/// bounds, jumps to the nearest group start and then walks at most
/// `SKIP_DIR_STRIDE` fine entries with the ordinary forward cursor. The
/// directory adds a 16-byte offset pair per 64 blocks, which is well under 1%
/// of the inverted-index file even for dense posting lists.
const SKIP_DIR_STRIDE: u32 = 64;

/// Maximum number of forward fine-block steps handled by the plain linear
/// cursor before using the directory jump. This keeps the per-hit intersection
/// iteration (monotonic, tiny gaps) on the cheapest path.
const SKIP_LINEAR_LIMIT: u32 = 16;

/// Magic trailing the skip directory. Version 1 of the compact skip directory.
const SKIP_DIR_MAGIC: &[u8; 4] = b"SKD1";

/// Size of one serialized directory group: `byte_offset: u64` +
/// `position_offset: u64`.
const SKIP_DIR_GROUP_LEN: usize = 16;

/// Size of the directory footer: `dir_len: u32` + magic.
const SKIP_DIR_FOOTER_LEN: usize = 8;

/// One directory group: absolute offsets of the first fine block of the group
/// in the term's postings stream and in the positions stream.
#[derive(Clone, Copy, Debug)]
struct SkipDirGroup {
    byte_offset: u64,
    position_offset: u64,
}

impl SkipDirGroup {
    fn serialize(&self, buf: &mut Vec<u8>) {
        write_u64(self.byte_offset, buf);
        write_u64(self.position_offset, buf);
    }

    fn parse(bytes: &[u8]) -> Option<Self> {
        Some(SkipDirGroup {
            byte_offset: u64::from_le_bytes(bytes[..8].try_into().ok()?),
            position_offset: u64::from_le_bytes(bytes[8..16].try_into().ok()?),
        })
    }
}

/// Parses the optional skip directory trailer appended after the fixed-width
/// fine entries. Returns an empty vector for directory-less buffers (for
/// example hand-built buffers used in unit tests or older indexes).
fn parse_skip_directory(bytes: &[u8]) -> Vec<SkipDirGroup> {
    if bytes.len() < SKIP_DIR_FOOTER_LEN {
        return Vec::new();
    }
    let footer_start = bytes.len() - SKIP_DIR_FOOTER_LEN;
    if &bytes[footer_start + 4..] != SKIP_DIR_MAGIC {
        return Vec::new();
    }
    let dir_len = read_u32(&bytes[footer_start..footer_start + 4]) as usize;
    if dir_len == 0
        || dir_len % SKIP_DIR_GROUP_LEN != 0
        || dir_len > footer_start
    {
        return Vec::new();
    }
    let dir_start = footer_start - dir_len;
    let mut groups = Vec::with_capacity(dir_len / SKIP_DIR_GROUP_LEN);
    let mut p = dir_start;
    while p < footer_start {
        match SkipDirGroup::parse(&bytes[p..p + SKIP_DIR_GROUP_LEN]) {
            Some(group) => groups.push(group),
            None => return Vec::new(),
        }
        p += SKIP_DIR_GROUP_LEN;
    }
    groups
}

/// Length of the fine-entry region of a skip blob, excluding the optional
/// directory trailer. Used by the per-term record-option heuristic.
pub(crate) fn skip_fine_region_len(bytes: &[u8]) -> usize {
    if bytes.len() < SKIP_DIR_FOOTER_LEN {
        return bytes.len();
    }
    let footer_start = bytes.len() - SKIP_DIR_FOOTER_LEN;
    if &bytes[footer_start + 4..] != SKIP_DIR_MAGIC {
        return bytes.len();
    }
    let dir_len = read_u32(&bytes[footer_start..footer_start + 4]) as usize;
    if dir_len > footer_start {
        return bytes.len();
    }
    footer_start - dir_len
}

/// Parses one fixed-width fine skip entry from `bytes` (at least `width`
/// bytes). Returns the block's last doc, its `BlockInfo` and the entry width.
fn parse_fine_entry(
    bytes: &[u8],
    skip_info: IndexRecordOption,
) -> (DocId, BlockInfo, usize) {
    let last_doc_in_block = read_u32(bytes);
    let (doc_num_bits, strict_delta_encoded) = decode_bitwidth(bytes[4]);
    match skip_info {
        IndexRecordOption::Basic => (
            last_doc_in_block,
            BlockInfo::BitPacked {
                doc_num_bits,
                strict_delta_encoded,
                tf_num_bits: 0,
                tf_sum: 0,
                block_wand_fieldnorm_id: 0,
                block_wand_term_freq: 0,
            },
            5,
        ),
        IndexRecordOption::WithFreqs => {
            let tf_num_bits = bytes[5];
            let block_wand_fieldnorm_id = bytes[6];
            let block_wand_term_freq = decode_block_wand_max_tf(bytes[7]);
            (
                last_doc_in_block,
                BlockInfo::BitPacked {
                    doc_num_bits,
                    strict_delta_encoded,
                    tf_num_bits,
                    tf_sum: 0,
                    block_wand_fieldnorm_id,
                    block_wand_term_freq,
                },
                8,
            )
        }
        IndexRecordOption::WithFreqsAndPositions => {
            let tf_num_bits = bytes[5];
            let tf_sum = read_u32(&bytes[6..10]);
            let block_wand_fieldnorm_id = bytes[10];
            let block_wand_term_freq = decode_block_wand_max_tf(bytes[11]);
            (
                last_doc_in_block,
                BlockInfo::BitPacked {
                    doc_num_bits,
                    strict_delta_encoded,
                    tf_num_bits,
                    tf_sum,
                    block_wand_fieldnorm_id,
                    block_wand_term_freq,
                },
                12,
            )
        }
    }
}

pub struct SkipSerializer {
    buffer: Vec<u8>,
    /// Number of fine block entries written so far.
    num_blocks: u32,
    /// Cumulative term-frequency sum of all fine blocks written so far; this
    /// is the positions-stream offset before the next block.
    position_offset: u64,
    /// Directory groups, one per `SKIP_DIR_STRIDE` fine blocks.
    directory: Vec<SkipDirGroup>,
}

impl SkipSerializer {
    pub fn new() -> SkipSerializer {
        SkipSerializer {
            buffer: Vec::new(),
            num_blocks: 0,
            position_offset: 0,
            directory: Vec::new(),
        }
    }

    pub fn write_doc(&mut self, last_doc: DocId, doc_num_bits: u8) {
        write_u32(last_doc, &mut self.buffer);
        self.buffer.push(encode_bitwidth(doc_num_bits, true));
        self.num_blocks += 1;
    }

    pub fn write_term_freq(&mut self, tf_num_bits: u8) {
        self.buffer.push(tf_num_bits);
    }

    pub fn write_total_term_freq(&mut self, tf_sum: u32) {
        write_u32(tf_sum, &mut self.buffer);
        self.position_offset += tf_sum as u64;
    }

    pub fn write_blockwand_max(&mut self, fieldnorm_id: u8, term_freq: u32) {
        let block_wand_tf = encode_block_wand_max_tf(term_freq);
        self.buffer
            .extend_from_slice(&[fieldnorm_id, block_wand_tf]);
    }

    /// Records a directory group for the current fine block when it starts a
    /// group. Must be called immediately after [`SkipSerializer::write_doc`],
    /// with the byte offset of the current block's encoded data in the term's
    /// postings stream (i.e. the length of the postings buffer before the
    /// block's doc/freq bytes are appended).
    pub fn record_directory_group(&mut self, byte_offset: u64) {
        let block_index = self.num_blocks - 1;
        if block_index % SKIP_DIR_STRIDE == 0 {
            self.directory.push(SkipDirGroup {
                byte_offset,
                position_offset: self.position_offset,
            });
        }
    }

    /// Appends the compact directory trailer and returns the complete skip
    /// blob (fine entries + directory + footer).
    pub fn finish(&mut self) -> &[u8] {
        if !self.directory.is_empty() {
            let dir_start = self.buffer.len();
            for group in &self.directory {
                group.serialize(&mut self.buffer);
            }
            let dir_len = (self.buffer.len() - dir_start) as u32;
            write_u32(dir_len, &mut self.buffer);
            self.buffer.extend_from_slice(SKIP_DIR_MAGIC);
        }
        &self.buffer[..]
    }

    pub fn data(&self) -> &[u8] {
        &self.buffer[..]
    }

    pub fn clear(&mut self) {
        self.buffer.clear();
        self.num_blocks = 0;
        self.position_offset = 0;
        self.directory.clear();
    }
}

#[derive(Clone)]
pub(crate) struct SkipReader {
    last_doc_in_block: DocId,
    pub(crate) last_doc_in_previous_block: DocId,
    owned_read: OwnedBytes,
    /// Full skip blob (fine entries + optional directory trailer), retained so
    /// that seeks can binary-search fine bounds and reposition arbitrarily.
    skip_bytes: OwnedBytes,
    doc_freq: u32,
    /// Compact offset directory parsed from the trailer; empty for legacy or
    /// hand-built directory-less skip buffers.
    directory: Box<[SkipDirGroup]>,
    skip_info: IndexRecordOption,
    byte_offset: usize,
    remaining_docs: u32, // number of docs remaining, including the
    // documents in the current block.
    block_info: BlockInfo,
    /// Index of the fine block currently positioned on.
    current_block: u32,

    position_offset: u64,
}

#[derive(Clone, Eq, PartialEq, Copy, Debug)]
pub(crate) enum BlockInfo {
    BitPacked {
        doc_num_bits: u8,
        strict_delta_encoded: bool,
        tf_num_bits: u8,
        tf_sum: u32,
        block_wand_fieldnorm_id: u8,
        block_wand_term_freq: u32,
    },
    VInt {
        num_docs: u32,
    },
}

impl Default for BlockInfo {
    fn default() -> Self {
        BlockInfo::VInt { num_docs: 0u32 }
    }
}

impl SkipReader {
    pub fn new(data: OwnedBytes, doc_freq: u32, skip_info: IndexRecordOption) -> SkipReader {
        let directory = parse_skip_directory(data.as_slice()).into_boxed_slice();
        let skip_bytes = data.clone();
        let mut skip_reader = SkipReader {
            last_doc_in_block: if doc_freq >= COMPRESSION_BLOCK_SIZE as u32 {
                0
            } else {
                TERMINATED
            },
            last_doc_in_previous_block: 0u32,
            owned_read: data,
            skip_bytes,
            doc_freq,
            directory,
            skip_info,
            block_info: BlockInfo::VInt { num_docs: doc_freq },
            byte_offset: 0,
            remaining_docs: doc_freq,
            current_block: 0,
            position_offset: 0u64,
        };
        if doc_freq >= COMPRESSION_BLOCK_SIZE as u32 {
            skip_reader.read_block_info();
        }
        skip_reader
    }

    #[inline(always)]
    pub fn has_remaining_docs(&self) -> bool {
        self.remaining_docs != 0
    }

    pub fn reset(&mut self, data: OwnedBytes, doc_freq: u32) {
        self.directory = parse_skip_directory(data.as_slice()).into_boxed_slice();
        self.skip_bytes = data.clone();
        self.last_doc_in_block = if doc_freq >= COMPRESSION_BLOCK_SIZE as u32 {
            0
        } else {
            TERMINATED
        };
        self.last_doc_in_previous_block = 0u32;
        self.owned_read = data;
        self.doc_freq = doc_freq;
        self.block_info = BlockInfo::VInt { num_docs: doc_freq };
        self.byte_offset = 0;
        self.remaining_docs = doc_freq;
        self.current_block = 0;
        self.position_offset = 0u64;
        if doc_freq >= COMPRESSION_BLOCK_SIZE as u32 {
            self.read_block_info();
        }
    }

    // Returns the block max score for this block if available.
    //
    // The block max score is available for all full bitpacked block,
    // but no available for the last VInt encoded incomplete block.
    pub fn block_max_score(&self, bm25_weight: &Bm25Weight) -> Option<Score> {
        match self.block_info {
            BlockInfo::BitPacked {
                block_wand_fieldnorm_id,
                block_wand_term_freq,
                ..
            } => Some(bm25_weight.score(block_wand_fieldnorm_id, block_wand_term_freq)),
            BlockInfo::VInt { .. } => None,
        }
    }

    pub(crate) fn last_doc_in_block(&self) -> DocId {
        self.last_doc_in_block
    }

    /// Number of docs from the start of the current block to the end of the postings
    /// (i.e. the current block plus every block after it).
    pub(crate) fn remaining_docs(&self) -> u32 {
        self.remaining_docs
    }

    pub fn position_offset(&self) -> u64 {
        self.position_offset
    }

    #[inline]
    pub fn byte_offset(&self) -> usize {
        self.byte_offset
    }

    fn read_block_info(&mut self) {
        let bytes = self.owned_read.as_slice();
        let (last_doc_in_block, block_info, advance_len) =
            parse_fine_entry(bytes, self.skip_info);
        self.last_doc_in_block = last_doc_in_block;
        self.block_info = block_info;
        self.owned_read.advance(advance_len);
    }

    pub fn block_info(&self) -> BlockInfo {
        self.block_info
    }

    /// Width in bytes of one fine skip entry for the record option in use.
    #[inline]
    fn entry_width(&self) -> usize {
        match self.skip_info {
            IndexRecordOption::Basic => 5,
            IndexRecordOption::WithFreqs => 8,
            IndexRecordOption::WithFreqsAndPositions => 12,
        }
    }

    /// Number of full 128-doc blocks in the posting list (each has one fine
    /// skip entry; the incomplete tail block has none).
    #[inline]
    fn num_fine_blocks(&self) -> usize {
        self.doc_freq as usize / COMPRESSION_BLOCK_SIZE
    }

    /// Binary-searches the fixed-width fine entries for the first block whose
    /// `last_doc_in_block` is `>= target`. Returns `None` when every full
    /// block ends before `target` (the destination is then the VInt tail).
    fn lower_bound_fine_block(&self, target: DocId) -> Option<usize> {
        let ewidth = self.entry_width();
        let n = self.num_fine_blocks();
        let fine = self.skip_bytes.as_slice();
        let mut lo = 0usize;
        let mut hi = n;
        while lo < hi {
            let mid = (lo + hi) / 2;
            let last_doc = read_u32(&fine[mid * ewidth..mid * ewidth + 4]);
            if last_doc < target {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        if lo == n {
            None
        } else {
            Some(lo)
        }
    }

    /// Repositions the cursor on fine block `g`, using the directory group
    /// offsets for absolute stream positions. Afterwards the streaming reader
    /// is positioned right after entry `g`, so the ordinary [`SkipReader::advance`]
    /// transitions parse entries `g + 1`, `g + 2`, ...
    fn reposition_to_group(&mut self, g: usize, group: SkipDirGroup) {
        let ewidth = self.entry_width();
        let fine_len = self.num_fine_blocks() * ewidth;
        let entry_off = g * ewidth;
        let entry_bytes = &self.skip_bytes.as_slice()[entry_off..entry_off + ewidth];
        let (last_doc_in_block, block_info, _advance_len) =
            parse_fine_entry(entry_bytes, self.skip_info);
        self.last_doc_in_block = last_doc_in_block;
        self.block_info = block_info;
        self.last_doc_in_previous_block = if g == 0 {
            0u32
        } else {
            read_u32(
                &self.skip_bytes.as_slice()[(g - 1) * ewidth..(g - 1) * ewidth + 4],
            )
        };
        self.byte_offset = group.byte_offset as usize;
        self.position_offset = group.position_offset;
        self.remaining_docs =
            self.doc_freq - g as u32 * COMPRESSION_BLOCK_SIZE as u32;
        self.current_block = g as u32;
        self.owned_read = self.skip_bytes.slice(entry_off + ewidth..fine_len);
    }

    /// Classic forward-only walk over consecutive fine entries.
    fn seek_linear(&mut self, target: DocId) -> bool {
        loop {
            self.advance();
            if self.last_doc_in_block() >= target {
                return true;
            }
        }
    }

    /// Advance the skip reader to the block that may contain the target.
    ///
    /// If the target is larger than all documents, the skip_reader
    /// then advance to the last Variable In block.
    ///
    /// Seek cost is `O(log number_of_blocks + SKIP_DIR_STRIDE)` when a skip
    /// directory is present, and `O(number_of_blocks)` for directory-less
    /// buffers. Consecutive targets are expected to be non-decreasing; the
    /// directory path also supports arbitrary jumps.
    pub fn seek(&mut self, target: DocId) -> bool {
        if self.last_doc_in_block() >= target {
            return false;
        }
        if self.directory.is_empty() {
            return self.seek_linear(target);
        }

        let n_full = self.num_fine_blocks();
        let landing = self
            .lower_bound_fine_block(target)
            .unwrap_or(n_full);

        // For a small forward gap (typical of the per-hit intersection loop),
        // walking the already-loaded cursor is cheaper than a directory jump.
        if landing.saturating_sub(self.current_block as usize) <= SKIP_LINEAR_LIMIT as usize {
            return self.seek_linear(target);
        }

        // Large jump: land on the directory group containing `landing`, then
        // finish with at most SKIP_DIR_STRIDE ordinary advances.
        let group_landing = landing.min(n_full.saturating_sub(1));
        let group_j = group_landing / SKIP_DIR_STRIDE as usize;
        let group_start = group_j * SKIP_DIR_STRIDE as usize;
        let group_idx = group_j.min(self.directory.len() - 1);
        let group = self.directory[group_idx];
        self.reposition_to_group(group_start, group);
        while self.last_doc_in_block() < target {
            self.advance();
        }
        true
    }

    pub fn advance(&mut self) {
        match self.block_info {
            BlockInfo::BitPacked {
                doc_num_bits,
                tf_num_bits,
                tf_sum,
                ..
            } => {
                self.remaining_docs -= COMPRESSION_BLOCK_SIZE as u32;
                self.byte_offset += compressed_block_size(doc_num_bits + tf_num_bits);
                self.position_offset += tf_sum as u64;
            }
            BlockInfo::VInt { num_docs } => {
                debug_assert_eq!(num_docs, self.remaining_docs);
                self.remaining_docs = 0;
                self.byte_offset = usize::MAX;
            }
        }
        self.last_doc_in_previous_block = self.last_doc_in_block;
        if self.remaining_docs >= COMPRESSION_BLOCK_SIZE as u32 {
            self.read_block_info();
            self.current_block += 1;
        } else {
            self.last_doc_in_block = TERMINATED;
            self.block_info = BlockInfo::VInt {
                num_docs: self.remaining_docs,
            };
            self.current_block = self.doc_freq / COMPRESSION_BLOCK_SIZE as u32;
        }
    }
}

#[cfg(test)]
mod tests {

    use super::{
        decode_bitwidth, encode_bitwidth, BlockInfo, IndexRecordOption, SkipReader,
        SkipSerializer, SKIP_DIR_STRIDE, TERMINATED,
    };
    use crate::directory::OwnedBytes;
    use crate::postings::compression::COMPRESSION_BLOCK_SIZE;

    #[test]
    fn test_encode_block_wand_max_tf() {
        for tf in 0..255 {
            assert_eq!(super::encode_block_wand_max_tf(tf), tf as u8);
        }
        for &tf in &[255, 256, 1_000_000, u32::MAX] {
            assert_eq!(super::encode_block_wand_max_tf(tf), 255);
        }
    }

    #[test]
    fn test_decode_block_wand_max_tf() {
        for tf in 0..255 {
            assert_eq!(super::decode_block_wand_max_tf(tf), tf as u32);
        }
        assert_eq!(super::decode_block_wand_max_tf(255), u32::MAX);
    }

    #[test]
    fn test_skip_with_freq() {
        let buf = {
            let mut skip_serializer = SkipSerializer::new();
            skip_serializer.write_doc(1u32, 2u8);
            skip_serializer.write_term_freq(3u8);
            skip_serializer.write_blockwand_max(13u8, 3u32);
            skip_serializer.write_doc(5u32, 5u8);
            skip_serializer.write_term_freq(2u8);
            skip_serializer.write_blockwand_max(8u8, 2u32);
            skip_serializer.data().to_owned()
        };
        let doc_freq = 3u32 + (COMPRESSION_BLOCK_SIZE * 2) as u32;
        let mut skip_reader =
            SkipReader::new(OwnedBytes::new(buf), doc_freq, IndexRecordOption::WithFreqs);
        assert_eq!(skip_reader.last_doc_in_block(), 1u32);
        assert_eq!(
            skip_reader.block_info,
            BlockInfo::BitPacked {
                doc_num_bits: 2u8,
                strict_delta_encoded: true,
                tf_num_bits: 3u8,
                tf_sum: 0,
                block_wand_fieldnorm_id: 13,
                block_wand_term_freq: 3
            }
        );
        skip_reader.advance();
        assert_eq!(skip_reader.last_doc_in_block(), 5u32);
        assert_eq!(
            skip_reader.block_info(),
            BlockInfo::BitPacked {
                doc_num_bits: 5u8,
                strict_delta_encoded: true,
                tf_num_bits: 2u8,
                tf_sum: 0,
                block_wand_fieldnorm_id: 8,
                block_wand_term_freq: 2
            }
        );
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 3u32 });
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 0u32 });
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 0u32 });
    }

    #[test]
    fn test_skip_no_freq() {
        let buf = {
            let mut skip_serializer = SkipSerializer::new();
            skip_serializer.write_doc(1u32, 2u8);
            skip_serializer.write_doc(5u32, 5u8);
            skip_serializer.data().to_owned()
        };
        let doc_freq = 3u32 + (COMPRESSION_BLOCK_SIZE * 2) as u32;
        let mut skip_reader =
            SkipReader::new(OwnedBytes::new(buf), doc_freq, IndexRecordOption::Basic);
        assert_eq!(skip_reader.last_doc_in_block(), 1u32);
        assert_eq!(
            skip_reader.block_info(),
            BlockInfo::BitPacked {
                doc_num_bits: 2u8,
                strict_delta_encoded: true,
                tf_num_bits: 0,
                tf_sum: 0u32,
                block_wand_fieldnorm_id: 0,
                block_wand_term_freq: 0
            }
        );
        skip_reader.advance();
        assert_eq!(skip_reader.last_doc_in_block(), 5u32);
        assert_eq!(
            skip_reader.block_info(),
            BlockInfo::BitPacked {
                doc_num_bits: 5u8,
                strict_delta_encoded: true,
                tf_num_bits: 0,
                tf_sum: 0u32,
                block_wand_fieldnorm_id: 0,
                block_wand_term_freq: 0
            }
        );
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 3u32 });
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 0u32 });
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 0u32 });
    }

    #[test]
    fn test_skip_multiple_of_block_size() {
        let buf = {
            let mut skip_serializer = SkipSerializer::new();
            skip_serializer.write_doc(1u32, 2u8);
            skip_serializer.data().to_owned()
        };
        let doc_freq = COMPRESSION_BLOCK_SIZE as u32;
        let mut skip_reader =
            SkipReader::new(OwnedBytes::new(buf), doc_freq, IndexRecordOption::Basic);
        assert_eq!(skip_reader.last_doc_in_block(), 1u32);
        assert_eq!(
            skip_reader.block_info(),
            BlockInfo::BitPacked {
                doc_num_bits: 2u8,
                strict_delta_encoded: true,
                tf_num_bits: 0,
                tf_sum: 0u32,
                block_wand_fieldnorm_id: 0,
                block_wand_term_freq: 0
            }
        );
        skip_reader.advance();
        assert_eq!(skip_reader.block_info(), BlockInfo::VInt { num_docs: 0u32 });
    }

    #[test]
    fn test_encode_decode_bitwidth() {
        for bitwidth in 0..32 {
            for delta_1 in [false, true] {
                assert_eq!(
                    (bitwidth, delta_1),
                    decode_bitwidth(encode_bitwidth(bitwidth, delta_1))
                );
            }
        }
        assert_eq!(0b01000010, encode_bitwidth(0b10, true));
        assert_eq!(0b00000010, encode_bitwidth(0b10, false));
    }

    /// Builds a many-block skip stream with the v2 directory trailer and
    /// checks that directory-driven seeks land on the same block and leave the
    /// same byte/position offsets as the classic linear cursor.
    #[test]
    fn test_skip_directory_seek_matches_linear() {
        const NUM_BLOCKS: u32 = 200;
        const DOC_FREQ: u32 = NUM_BLOCKS * COMPRESSION_BLOCK_SIZE as u32;
        // doc_num_bits=1 and tf_num_bits=1 => 16 + 16 = 32 bytes per block.
        const BLOCK_BYTES: usize = 32;
        const TF_SUM: u32 = COMPRESSION_BLOCK_SIZE as u32;

        let (fine_buf, directory_buf) = {
            let mut ser = SkipSerializer::new();
            for block in 0..NUM_BLOCKS {
                let last_doc = (block + 1) * COMPRESSION_BLOCK_SIZE as u32;
                ser.write_doc(last_doc, 1);
                // Mirrors PostingsSerializer::write_block: the offset of this
                // block in the per-term postings stream.
                ser.record_directory_group(block as u64 * BLOCK_BYTES as u64);
                ser.write_term_freq(1);
                ser.write_total_term_freq(TF_SUM);
                ser.write_blockwand_max(10, 1);
            }
            let fine = ser.data().to_owned();
            let with_directory = ser.finish().to_owned();
            (fine, with_directory)
        };

        let dir_reader = SkipReader::new(
            OwnedBytes::new(directory_buf.clone()),
            DOC_FREQ,
            IndexRecordOption::WithFreqsAndPositions,
        );
        let expected_groups =
            ((NUM_BLOCKS as usize) + SKIP_DIR_STRIDE as usize - 1) / SKIP_DIR_STRIDE as usize;
        assert_eq!(dir_reader.directory.len(), expected_groups);

        let mut targets = Vec::new();
        for block in 0..NUM_BLOCKS {
            // First doc of `block` (block 0 starts at doc 1) and its last doc.
            targets.push(block * COMPRESSION_BLOCK_SIZE as u32 + 1);
            targets.push((block + 1) * COMPRESSION_BLOCK_SIZE as u32);
        }
        targets.push(TERMINATED);

        for &target in &targets {
            let mut linear = SkipReader::new(
                OwnedBytes::new(fine_buf.clone()),
                DOC_FREQ,
                IndexRecordOption::WithFreqsAndPositions,
            );
            let mut dir = SkipReader::new(
                OwnedBytes::new(directory_buf.clone()),
                DOC_FREQ,
                IndexRecordOption::WithFreqsAndPositions,
            );
            let moved_linear = linear.seek(target);
            let moved_dir = dir.seek(target);
            assert_eq!(moved_linear, moved_dir, "moved mismatch for target {target}");
            assert_eq!(
                linear.last_doc_in_block(),
                dir.last_doc_in_block(),
                "last_doc mismatch for target {target}"
            );
            assert_eq!(
                linear.byte_offset(),
                dir.byte_offset(),
                "byte_offset mismatch for target {target}"
            );
            assert_eq!(
                linear.position_offset(),
                dir.position_offset(),
                "position_offset mismatch for target {target}"
            );
            assert_eq!(
                linear.remaining_docs(),
                dir.remaining_docs(),
                "remaining mismatch for target {target}"
            );
        }

        // A monotonic forward sequence on a single directory reader must take
        // the small-gap linear path and stay consistent block by block.
        let mut dir = SkipReader::new(
            OwnedBytes::new(directory_buf),
            DOC_FREQ,
            IndexRecordOption::WithFreqsAndPositions,
        );
        let mut linear = SkipReader::new(
            OwnedBytes::new(fine_buf),
            DOC_FREQ,
            IndexRecordOption::WithFreqsAndPositions,
        );
        for block in 0..NUM_BLOCKS {
            let target = block * COMPRESSION_BLOCK_SIZE as u32 + 1;
            assert_eq!(dir.seek(target), linear.seek(target));
            assert_eq!(dir.last_doc_in_block(), linear.last_doc_in_block());
            assert_eq!(dir.byte_offset(), linear.byte_offset());
            assert_eq!(dir.position_offset(), linear.position_offset());
            // On landing on full block `block`, the stream offsets point at it.
            assert_eq!(dir.byte_offset(), block as usize * BLOCK_BYTES);
            assert_eq!(dir.position_offset(), block as u64 * TF_SUM as u64);
        }
    }
}

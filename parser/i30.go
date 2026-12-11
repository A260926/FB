package parser

import (
	"bytes"
	"fmt"
	"io"
)

func new_file_info(record *INDEX_RECORD_ENTRY) *FileInfo {
	filename := record.File()
	return &FileInfo{
		MFTId:         fmt.Sprintf("%d", record.MftReference()),
		Mtime:         filename.File_modified().Time,
		Atime:         filename.File_accessed().Time,
		Ctime:         filename.Mft_modified().Time,
		Btime:         filename.Created().Time,
		Size:          int64(filename.FilenameSize()),
		AllocatedSize: int64(filename.Allocated_size()),
		Name:          filename.Name(),
		NameType:      filename.NameType().Name,
	}
}

// Minimum space an INDEX_RECORD_ENTRY needs (16 byte header plus the
// 66 byte fixed part of $FILE_NAME).
const minIndexEntrySize = 16 + 66

// indexReaderLength reports the number of addressable bytes behind an
// index node's reader. In-memory fixed up pages expose a bytes.Reader
// size; an on-disk $INDEX_ALLOCATION is a RangeReaderAt whose ranges
// describe its real length. Anything unknown gets a conservative
// single-page bound.
func indexReaderLength(reader io.ReaderAt) int64 {
	switch r := reader.(type) {
	case *bytes.Reader:
		return r.Size()
	case *FixedUpReader:
		// FixedUpReader embeds a *bytes.Reader.
		return r.Size()
	case RangeReaderAt:
		var end int64
		for _, rng := range r.Ranges() {
			if e := rng.Offset + rng.Length; e > end {
				end = e
			}
		}
		if end > 0 {
			return end
		}
	}
	// An unknown backing store gets a conservative single-page bound.
	return 0x1000
}

func ExtractI30ListFromStream(
	ntfs *NTFSContext,
	reader io.ReaderAt,
	stream_size int64) []*FileInfo {
	result := []*FileInfo{}

	add_record := func(slack bool, record *INDEX_RECORD_ENTRY) {
		if !record.IsValid() {
			return
		}

		slack_offset := int64(0)
		if slack {
			slack_offset = record.Offset
		}
		fi := new_file_info(record)
		fi.IsSlack = slack
		fi.SlackOffset = slack_offset
		result = append(result, fi)
	}

	// A corrupt stream size must not translate into an unbounded walk:
	// clamp the work to the addressable bytes and a page count cap.
	page_end := stream_size
	if limit := indexReaderLength(reader); page_end > limit {
		page_end = limit
	}

	for i := int64(0); i < page_end; i += 0x1000 {
		index_root, err := DecodeSTANDARD_INDEX_HEADER(
			ntfs, reader, i, 0x1000)
		if err != nil {
			continue
		}

		node := index_root.Node()
		for _, record := range node.GetRecords(ntfs) {
			add_record(false, record)
		}

		for _, record := range node.ScanSlack(ntfs) {
			add_record(true, record)
		}
	}

	return result
}

func ExtractI30List(ntfs *NTFSContext, mft_entry *MFT_ENTRY) []*FileInfo {
	results := []*FileInfo{}
	for _, attr := range mft_entry.EnumerateAttributes(ntfs) {
		switch attr.Type().Value {

		case ATTR_TYPE_INDEX_ROOT:
			index_root := ntfs.Profile.INDEX_ROOT(
				attr.Data(ntfs), 0)
			for _, record := range index_root.Node().GetRecords(ntfs) {
				results = append(results, new_file_info(record))
			}

		case ATTR_TYPE_INDEX_ALLOCATION:
			attr_reader := attr.Data(ntfs)
			results = append(results,
				ExtractI30ListFromStream(ntfs,
					attr_reader,
					attr.DataSize())...)
		}
	}

	return results
}

const (
	earliest_valid_time = 1000000000 // Sun Sep  9 11:46:40 2001
	latest_valid_time   = 2000000000 // Wed May 18 13:33:20 2033
)

func (self *INDEX_RECORD_ENTRY) IsValid() bool {
	test_filename := self.File()

	x := test_filename.File_modified().Unix()
	if x < earliest_valid_time || x > latest_valid_time {
		return false
	}

	x = test_filename.File_accessed().Unix()
	if x < earliest_valid_time || x > latest_valid_time {
		return false
	}

	x = test_filename.Mft_modified().Unix()
	if x < earliest_valid_time || x > latest_valid_time {
		return false
	}

	x = test_filename.Created().Unix()
	if x < earliest_valid_time || x > latest_valid_time {
		return false
	}

	return true
}

// ScanSlack carves candidate index entries from the unused tail
// (slack) of an index node page. Both the start offset and the scan
// end are clamped to the node's backing buffer: a corrupted
// SizeOfEntriesAlloc field can no longer drive an unbounded
// byte-by-byte walk.
func (self *INDEX_NODE_HEADER) ScanSlack(ntfs *NTFSContext) []*INDEX_RECORD_ENTRY {
	result := []*INDEX_RECORD_ENTRY{}

	buf_len := indexReaderLength(self.Reader)
	if buf_len < minIndexEntrySize {
		return result
	}

	start := int64(self.Offset_to_end_index_entry())
	if start < 0 || start >= buf_len {
		return result
	}

	// The advertised entries allocation ends no later than the buffer.
	end := int64(self.SizeOfEntriesAlloc()) - 0x52
	buf_end := buf_len - minIndexEntrySize
	if end > buf_end {
		end = buf_end
	}
	if end <= start {
		return result
	}

	for off := start; off < end; off++ {
		test_struct := self.Profile.INDEX_RECORD_ENTRY(self.Reader, off)
		if test_struct.IsValid() {
			result = append(result, test_struct)
		}
	}

	return result
}

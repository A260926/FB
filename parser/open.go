package parser

import (
	"context"
	"errors"
	"io"
	"sync"
	"time"

	"github.com/Velocidex/ordereddict"
	"github.com/klauspost/compress/zstd"
)

const (
	objectTypeData  = 1
	objectTypeEntry = 3

	// objectHeaderSize is the size of the common ObjectHeader struct.
	objectHeaderSize = 16
	// entryFieldsSize is the size of seqnum, realtime and monotonic.
	entryFieldsSize = 48

	// maxHeaderSize and maxArenaSize bound the header fields accepted by
	// OpenFile. A real journal header is a few hundred bytes and its arena
	// is bounded by the file itself; these caps turn an absurd value from
	// a torn file into an error instead of a huge address range.
	maxHeaderSize = 1 << 20
	maxArenaSize  = 1 << 40
)

type JournalFile struct {
	Reader  io.ReaderAt
	Profile *JournalProfile
	Header  *FileHeader

	IsCompact  bool
	NumEntries uint64
	NumObjects uint64
	ArenaSize  int64

	// The minimum sequence number to process
	MinSeq  uint64
	MaxSeq  uint64
	MinTime time.Time
	MaxTime time.Time

	RawLogs bool

	// Cached copies of the header fields used on every object lookup. The
	// generated accessors allocate a buffer per call, which is far too
	// expensive in the per-item path.
	headerSize int64
	arenaSize  int64
	arenaEnd_  int64

	mu           sync.Mutex
	zstd_decoder *zstd.Decoder
}

// payloadResult is one entry of the direct mapped payload cache.
type payloadResult struct {
	offset int64
	value  string
	ok     bool
}

// journalReader holds the mutable state of a single GetLogs call. Keeping it
// out of JournalFile means concurrent reads of the same file do not share
// caches or scratch buffers.
type journalReader struct {
	file   *JournalFile
	header [objectHeaderSize]byte

	// payloadCache holds decoded values of expensive DATA objects. It is a
	// small direct mapped cache: a handful of fields shared by many entries
	// is the common case.
	payloadCache      [payloadCacheSlots]payloadResult
	payloadCacheBytes int64

	// payloadScratch is reused to read LZ4 payloads before they are
	// decoded. Decoding is sequential, so a single buffer is enough.
	payloadScratch []byte

	// zstdScratch is the destination buffer handed to the zstd decoder.
	// The decoder associates its Huffman/FSE scratch with that buffer, so
	// reusing it avoids rebuilding those tables for every field.
	zstdScratch []byte
}

func (self *JournalFile) Close() {
	self.mu.Lock()
	defer self.mu.Unlock()

	if self.zstd_decoder != nil {
		self.zstd_decoder.Close()
	}
	self.zstd_decoder = nil
}

func (self *JournalFile) DebugString() string {
	return self.Header.DebugString()
}

func (self *JournalFile) GetLastSequence() uint64 {
	return self.Header.tail_entry_seqnum()
}

// arenaEnd is the end of the journal arena. Objects and their payloads must
// fit before it.
func (self *JournalFile) arenaEnd() int64 {
	return self.arenaEnd_
}

func (self *JournalFile) GetLogs(ctx context.Context) chan *ordereddict.Dict {
	output_chan := make(chan *ordereddict.Dict)

	var time_start, time_end int64

	if !self.MinTime.IsZero() {
		time_start = self.MinTime.UnixNano() / 1000
	}

	if !self.MaxTime.IsZero() {
		time_end = self.MaxTime.UnixNano() / 1000
	} else {
		time_end = int64(^uint64(0) >> 1)
	}

	reader := &journalReader{file: self}

	go func() {
		defer close(output_chan)
		defer func() {
			// A malformed file must never take the process down.
			// An unexpected panic ends the stream.
			recover()
		}()

		i := self.headerSize
		end := self.arenaEnd_

		// The object walk reads the 16 byte object header once per
		// object into a reused buffer. Parse* allocates a buffer per
		// call.
		header := &reader.header
		var entry_fields [16]byte

		for i >= 0 && i <= self.arenaSize {
			n, _ := self.Reader.ReadAt(header[:], i)
			if n < objectHeaderSize {
				return
			}
			obj_type := header[0]
			obj_size := readInt64(header[8:])

			if obj_size <= 0 || obj_size > end-i {
				// A torn or corrupt size ends the walk: the
				// next object cannot be located.
				return
			}

			if obj_type == objectTypeEntry && obj_size >= objectHeaderSize+entryFieldsSize {
				// Entries are in sequence order: none of the
				// rest is wanted.
				seqnum, realtime := readEntryHeader(
					self.Reader, i+objectHeaderSize, &entry_fields)

				if self.MaxSeq > 0 && seqnum > self.MaxSeq {
					return
				}

				// obj_size includes the object header, the
				// entry does not.
				entry_size := obj_size - objectHeaderSize

				// Check the entry time is within range and that
				// the sequence number is high enough.
				if realtime >= time_start && realtime <= time_end &&
					seqnum > self.MinSeq {

					row, ok := reader.readEntry(i+objectHeaderSize, entry_size)
					if ok {
						select {
						case <-ctx.Done():
							return
						case output_chan <- row:
							// Sent log to channel
						}
					}
				}
			}

			// Size is rounded up to be 64 bit aligned.
			if obj_size%8 > 0 {
				obj_size += 8 - obj_size%8
			}
			i += obj_size
		}
	}()

	return output_chan
}

// readEntryHeader reads seqnum and realtime from the start of an entry body.
func readEntryHeader(reader io.ReaderAt, offset int64, scratch *[16]byte) (seqnum uint64, realtime int64) {
	n, _ := reader.ReadAt(scratch[:], offset)
	if n < 16 {
		return 0, 0
	}
	seqnum = uint64(readInt64(scratch[0:]))
	realtime = readInt64(scratch[8:])
	return seqnum, realtime
}

// readEntry builds one output row. A panic caused by a damaged entry is
// contained so the following entries are still produced.
func (self *journalReader) readEntry(offset, entrySize int64) (result *ordereddict.Dict, ok bool) {
	defer func() {
		if recover() != nil {
			result = nil
			ok = false
		}
	}()

	file := self.file
	entry := file.Profile.EntryObject(file.Reader, offset)
	if file.RawLogs {
		return entry.getRaw(self, entrySize), true
	}
	return entry.getParsed(self, entrySize), true
}

func readInt64(data []byte) int64 {
	return int64(uint64(data[0]) | uint64(data[1])<<8 |
		uint64(data[2])<<16 | uint64(data[3])<<24 |
		uint64(data[4])<<32 | uint64(data[5])<<40 |
		uint64(data[6])<<48 | uint64(data[7])<<56)
}

func OpenFile(reader io.ReaderAt) (*JournalFile, error) {
	self := &JournalFile{
		Reader:  reader,
		Profile: NewJournalProfile(),
	}

	self.Header = self.Profile.FileHeader(reader, 0)
	if self.Header.Signature() != "LPKSHHRH" {
		return nil, errors.New("Unknown signature!")
	}

	// A malformed header must not produce a nonsensical arena. A journal
	// header is a few hundred bytes, so an implausible header or arena
	// size is corruption, not a real file.
	headerSize := self.Header.header_size()
	arenaSize := self.Header.arena_size()
	if headerSize < 0 || arenaSize < 0 ||
		headerSize > maxHeaderSize || arenaSize > maxArenaSize {
		return nil, errors.New("Invalid journal header")
	}

	self.headerSize = headerSize
	self.arenaSize = arenaSize
	self.arenaEnd_ = headerSize + arenaSize

	self.IsCompact = self.Header.incompatible_flags().IsSet("COMPACT")
	self.NumEntries = self.Header.n_entries()
	self.NumObjects = self.Header.n_objects()
	self.ArenaSize = self.Header.arena_size()

	return self, nil
}

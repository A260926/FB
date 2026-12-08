package wal

import (
	"encoding/binary"
	"errors"
	"fmt"
	"hash/crc32"
	"io"
	"os"
	"sync"

	"github.com/valyala/bytebufferpool"
)

type ChunkType = byte
type SegmentID = uint32

const (
	ChunkTypeFull ChunkType = iota
	ChunkTypeFirst
	ChunkTypeMiddle
	ChunkTypeLast
)

var (
	ErrClosed     = errors.New("the segment file is closed")
	ErrInvalidCRC = errors.New("invalid crc, the data may be corrupted")
)

const (
	// 7 Bytes
	// Checksum Length Type
	//    4      2     1
	chunkHeaderSize = 7

	// 32 KB
	blockSize = 32 * KB

	fileModePerm = 0644

	// uin32 + uint32 + int64 + uin32
	// segmentId + BlockNumber + ChunkOffset + ChunkSize
	maxLen = binary.MaxVarintLen32*3 + binary.MaxVarintLen64
)

// Segment represents a single segment file in WAL.
// The segment file is append-only, and the data is written in blocks.
// Each block is 32KB, and the data is written in chunks.
type segment struct {
	id                 SegmentID
	fd                 *os.File
	currentBlockNumber uint32
	currentBlockSize   uint32
	closed             bool
	header             []byte
	startupBlock       *startupBlock
	isStartupTraversal bool
}

// segmentReader is used to iterate all the data from the segment file.
// You can call Next to get the next chunk data,
// and io.EOF will be returned when there is no data.
type segmentReader struct {
	segment     *segment
	blockNumber uint32
	chunkOffset int64
}

// There is only one reader(single goroutine) for startup traversal,
// so we can use one block to finish the whole traversal
// to avoid memory allocation.
type startupBlock struct {
	block       []byte
	blockNumber int64
}

// ChunkPosition represents the position of a chunk in a segment file.
// Used to read the data from the segment file.
type ChunkPosition struct {
	SegmentId SegmentID
	// BlockNumber The block number of the chunk in the segment file.
	BlockNumber uint32
	// ChunkOffset The start offset of the chunk in the segment file.
	ChunkOffset int64
	// ChunkSize How many bytes the chunk data takes up in the segment file.
	ChunkSize uint32
}

var blockPool = sync.Pool{
	New: func() interface{} {
		return make([]byte, blockSize)
	},
}

func getBuffer() []byte {
	return blockPool.Get().([]byte)
}

func putBuffer(buf []byte) {
	blockPool.Put(buf)
}

// openSegmentFile a new segment file.
func openSegmentFile(dirPath, extName string, id uint32) (*segment, error) {
	fd, err := os.OpenFile(
		SegmentFileName(dirPath, extName, id),
		os.O_CREATE|os.O_RDWR|os.O_APPEND,
		fileModePerm,
	)

	if err != nil {
		return nil, err
	}

	// set the current block number and block size.
	offset, err := fd.Seek(0, io.SeekEnd)
	if err != nil {
		return nil, fmt.Errorf("seek to the end of segment file %d%s failed: %v", id, extName, err)
	}

	return &segment{
		id:                 id,
		fd:                 fd,
		header:             make([]byte, chunkHeaderSize),
		currentBlockNumber: uint32(offset / blockSize),
		currentBlockSize:   uint32(offset % blockSize),
		startupBlock: &startupBlock{
			block:       make([]byte, blockSize),
			blockNumber: -1,
		},
		isStartupTraversal: false,
	}, nil
}

// NewReader creates a new segment reader.
// You can call Next to get the next chunk data,
// and io.EOF will be returned when there is no data.
func (seg *segment) NewReader() *segmentReader {
	return &segmentReader{
		segment:     seg,
		blockNumber: 0,
		chunkOffset: 0,
	}
}

// Sync flushes the segment file to disk.
func (seg *segment) Sync() error {
	if seg.closed {
		return nil
	}
	return seg.fd.Sync()
}

// Remove removes the segment file.
func (seg *segment) Remove() error {
	if !seg.closed {
		seg.closed = true
		if err := seg.fd.Close(); err != nil {
			return err
		}
	}

	return os.Remove(seg.fd.Name())
}

// tailScan walks a segment file block by block, keeping only the position of
// the last complete, checksum-valid record. It is used at open time to find
// how much of a possibly torn tail has to be dropped.
type tailScan struct {
	assembling  bool
	recordStart int64
	validSize   int64
}

// block inspects every chunk inside one block (blockBase is the block's
// absolute offset in the file). It returns true as soon as an incomplete or
// corrupted chunk is reached; false means the block ended cleanly on padding
// and the scan should continue with the next block.
func (s *tailScan) block(block []byte, blockBase int64) bool {
	var off int64
	for {
		// The remaining bytes of a full block can only hold padding.
		if off+chunkHeaderSize >= blockSize {
			return false
		}

		_, chunkType, end, err := parseChunkInBlock(block, off)
		if err != nil {
			// Torn or checksum-invalid chunk. If a split record was being
			// assembled, the whole record is incomplete and is dropped.
			if s.assembling {
				s.validSize = s.recordStart
				s.assembling = false
			}
			return true
		}

		switch chunkType {
		case ChunkTypeFull:
			if s.assembling {
				return true
			}
			s.validSize = blockBase + end
		case ChunkTypeFirst:
			if s.assembling {
				return true
			}
			s.assembling = true
			s.recordStart = blockBase + off
		case ChunkTypeMiddle:
			if !s.assembling {
				return true
			}
		case ChunkTypeLast:
			if !s.assembling {
				return true
			}
			s.assembling = false
			s.validSize = blockBase + end
		}
		off = end
	}
}

// validSize scans the segment sequentially with large buffered reads and
// returns the offset immediately after the last complete, valid record. All
// bytes from that offset on belong to an incomplete or corrupted tail.
func (seg *segment) validSize() (int64, error) {
	file, err := os.Open(seg.fd.Name())
	if err != nil {
		return 0, err
	}
	defer file.Close()

	st, err := file.Stat()
	if err != nil {
		return 0, err
	}
	return scanValidData(file, st.Size())
}

// scanValidData consumes exactly fileSize bytes from r and returns the offset
// immediately after the last complete, checksum-valid record. It is purely
// sequential and keeps no per-record state beyond the current chunk position,
// which makes reopening large logs cheap.
func scanValidData(r io.Reader, fileSize int64) (int64, error) {
	if fileSize == 0 {
		return 0, nil
	}

	// Read many blocks per syscall; a chunk never spans more than one block
	// boundary in a way that requires keeping the previous buffer, so blocks
	// can be processed independently.
	const blocksPerRead = 64
	readBuf := make([]byte, blocksPerRead*blockSize)
	state := &tailScan{}
	var readOffset int64

	for readOffset < fileSize {
		n, readErr := io.ReadFull(r, readBuf)
		data := readBuf[:n]

		processed := 0
		for processed < n {
			blockLen := blockSize
			if n-processed < blockSize {
				blockLen = n - processed
			}
			if state.block(data[processed:processed+blockLen], readOffset+int64(processed)) {
				return state.validSize, nil
			}
			processed += blockLen
		}

		readOffset += int64(n)
		if readErr == io.EOF || readErr == io.ErrUnexpectedEOF {
			break
		}
		if readErr != nil {
			return 0, readErr
		}
	}

	// The file ended while a split record (FIRST/MIDDLE without LAST) was open:
	// the whole record is incomplete and must be dropped.
	if state.assembling {
		return state.recordStart, nil
	}
	return state.validSize, nil
}

// truncate cuts the segment file to the given size and syncs it.
func (seg *segment) truncate(size int64) error {
	if err := seg.fd.Truncate(size); err != nil {
		return err
	}
	if err := seg.fd.Sync(); err != nil {
		return err
	}
	seg.currentBlockNumber = uint32(size / blockSize)
	seg.currentBlockSize = uint32(size % blockSize)
	seg.startupBlock.blockNumber = -1
	return nil
}

// Close closes the segment file.
func (seg *segment) Close() error {
	if seg.closed {
		return nil
	}

	seg.closed = true
	return seg.fd.Close()
}

// Size returns the size of the segment file.
func (seg *segment) Size() int64 {
	size := int64(seg.currentBlockNumber) * int64(blockSize)
	return size + int64(seg.currentBlockSize)
}

// writeToBuffer calculate chunkPosition for data, write data to bytebufferpool, update segment status
// The data will be written in chunks, and the chunk has four types:
// ChunkTypeFull, ChunkTypeFirst, ChunkTypeMiddle, ChunkTypeLast.
//
// Each chunk has a header, and the header contains the length, type and checksum.
// And the payload of the chunk is the real data you want to Write.
func (seg *segment) writeToBuffer(data []byte, chunkBuffer *bytebufferpool.ByteBuffer) (*ChunkPosition, error) {
	startBufferLen := chunkBuffer.Len()
	padding := uint32(0)

	if seg.closed {
		return nil, ErrClosed
	}

	// if the left block size can not hold the chunk header, padding the block
	if seg.currentBlockSize+chunkHeaderSize >= blockSize {
		// padding if necessary
		if seg.currentBlockSize < blockSize {
			p := make([]byte, blockSize-seg.currentBlockSize)
			chunkBuffer.B = append(chunkBuffer.B, p...)
			padding += blockSize - seg.currentBlockSize

			// a new block
			seg.currentBlockNumber += 1
			seg.currentBlockSize = 0
		}
	}

	// return the start position of the chunk, then the user can use it to read the data.
	position := &ChunkPosition{
		SegmentId:   seg.id,
		BlockNumber: seg.currentBlockNumber,
		ChunkOffset: int64(seg.currentBlockSize),
	}

	dataSize := uint32(len(data))
	// The entire chunk can fit into the block.
	if seg.currentBlockSize+dataSize+chunkHeaderSize <= blockSize {
		seg.appendChunkBuffer(chunkBuffer, data, ChunkTypeFull)
		position.ChunkSize = dataSize + chunkHeaderSize
	} else {
		// If the size of the data exceeds the size of the block,
		// the data should be written to the block in batches.
		var (
			leftSize             = dataSize
			blockCount    uint32 = 0
			currBlockSize        = seg.currentBlockSize
		)

		for leftSize > 0 {
			chunkSize := blockSize - currBlockSize - chunkHeaderSize
			if chunkSize > leftSize {
				chunkSize = leftSize
			}

			var end = dataSize - leftSize + chunkSize
			if end > dataSize {
				end = dataSize
			}

			// append the chunks to the buffer
			var chunkType ChunkType
			switch leftSize {
			case dataSize: // First chunk
				chunkType = ChunkTypeFirst
			case chunkSize: // Last chunk
				chunkType = ChunkTypeLast
			default: // Middle chunk
				chunkType = ChunkTypeMiddle
			}
			seg.appendChunkBuffer(chunkBuffer, data[dataSize-leftSize:end], chunkType)

			leftSize -= chunkSize
			blockCount += 1
			currBlockSize = (currBlockSize + chunkSize + chunkHeaderSize) % blockSize
		}
		position.ChunkSize = blockCount*chunkHeaderSize + dataSize
	}

	// the buffer length must be equal to chunkSize+padding length
	endBufferLen := chunkBuffer.Len()
	if position.ChunkSize+padding != uint32(endBufferLen-startBufferLen) {
		return nil, fmt.Errorf("wrong!!! the chunk size %d is not equal to the buffer len %d",
			position.ChunkSize+padding, endBufferLen-startBufferLen)
	}

	// update segment status
	seg.currentBlockSize += position.ChunkSize
	if seg.currentBlockSize >= blockSize {
		seg.currentBlockNumber += seg.currentBlockSize / blockSize
		seg.currentBlockSize = seg.currentBlockSize % blockSize
	}

	return position, nil
}

// writeAll write batch data to the segment file.
func (seg *segment) writeAll(data [][]byte) (positions []*ChunkPosition, err error) {
	if seg.closed {
		return nil, ErrClosed
	}

	// if any error occurs, restore the segment status
	originBlockNumber := seg.currentBlockNumber
	originBlockSize := seg.currentBlockSize

	// init chunk buffer
	chunkBuffer := bytebufferpool.Get()
	chunkBuffer.Reset()
	defer func() {
		if err != nil {
			seg.currentBlockNumber = originBlockNumber
			seg.currentBlockSize = originBlockSize
		}
		bytebufferpool.Put(chunkBuffer)
	}()

	// write all data to the chunk buffer
	var pos *ChunkPosition
	positions = make([]*ChunkPosition, len(data))
	for i := 0; i < len(positions); i++ {
		pos, err = seg.writeToBuffer(data[i], chunkBuffer)
		if err != nil {
			return
		}
		positions[i] = pos
	}
	// write the chunk buffer to the segment file
	if err = seg.writeChunkBuffer(chunkBuffer); err != nil {
		return
	}
	return
}

// Write writes the data to the segment file.
func (seg *segment) Write(data []byte) (pos *ChunkPosition, err error) {
	if seg.closed {
		return nil, ErrClosed
	}

	originBlockNumber := seg.currentBlockNumber
	originBlockSize := seg.currentBlockSize

	// init chunk buffer
	chunkBuffer := bytebufferpool.Get()
	chunkBuffer.Reset()
	defer func() {
		if err != nil {
			seg.currentBlockNumber = originBlockNumber
			seg.currentBlockSize = originBlockSize
		}
		bytebufferpool.Put(chunkBuffer)
	}()

	// write all data to the chunk buffer
	pos, err = seg.writeToBuffer(data, chunkBuffer)
	if err != nil {
		return
	}
	// write the chunk buffer to the segment file
	if err = seg.writeChunkBuffer(chunkBuffer); err != nil {
		return
	}

	return
}

func (seg *segment) appendChunkBuffer(buf *bytebufferpool.ByteBuffer, data []byte, chunkType ChunkType) {
	// Length	2 Bytes	index:4-5
	binary.LittleEndian.PutUint16(seg.header[4:6], uint16(len(data)))
	// Type	1 Byte	index:6
	seg.header[6] = chunkType
	// Checksum	4 Bytes index:0-3
	sum := crc32.ChecksumIEEE(seg.header[4:])
	sum = crc32.Update(sum, crc32.IEEETable, data)
	binary.LittleEndian.PutUint32(seg.header[:4], sum)

	// append the header and data to segment chunk buffer
	buf.B = append(buf.B, seg.header...)
	buf.B = append(buf.B, data...)
}

// write the pending chunk buffer to the segment file
func (seg *segment) writeChunkBuffer(buf *bytebufferpool.ByteBuffer) error {
	if seg.currentBlockSize > blockSize {
		return errors.New("the current block size exceeds the maximum block size")
	}

	// write the data into underlying file
	if _, err := seg.fd.Write(buf.Bytes()); err != nil {
		return err
	}

	// the cached block can not be reused again after writes.
	seg.startupBlock.blockNumber = -1
	return nil
}

// parseChunkInBlock validates a single chunk that starts at chunkOffset inside
// the given block buffer. block must hold the bytes that are actually present
// for that block on disk, so its length may be smaller than blockSize for the
// final, partially written block.
//
// It never indexes past the buffer: an incomplete header or payload (the
// signature of a torn append) yields io.EOF, while a checksum mismatch or an
// unknown chunk type yields ErrInvalidCRC. On success it returns the payload
// as a sub-slice of block, the chunk type and the offset just past the chunk
// within the block.
func parseChunkInBlock(block []byte, chunkOffset int64) (payload []byte, chunkType ChunkType, end int64, err error) {
	if chunkOffset < 0 || chunkOffset+chunkHeaderSize > int64(len(block)) {
		// The whole header did not make it to disk.
		return nil, 0, 0, io.EOF
	}

	header := block[chunkOffset : chunkOffset+chunkHeaderSize]
	length := int64(binary.LittleEndian.Uint16(header[4:6]))
	chunkType = header[6]
	end = chunkOffset + chunkHeaderSize + length

	if end > int64(len(block)) {
		// The declared payload runs past the bytes that exist on disk:
		// a torn write or a corrupted length field. Never slice beyond block.
		return nil, 0, 0, io.EOF
	}

	if chunkType > ChunkTypeLast {
		return nil, 0, 0, ErrInvalidCRC
	}

	savedSum := binary.LittleEndian.Uint32(header[:4])
	checksum := crc32.ChecksumIEEE(block[chunkOffset+4 : end])
	if savedSum != checksum {
		return nil, 0, 0, ErrInvalidCRC
	}

	return block[chunkOffset+chunkHeaderSize : end], chunkType, end, nil
}

// Read reads the data from the segment file by the block number and chunk offset.
func (seg *segment) Read(blockNumber uint32, chunkOffset int64) ([]byte, error) {
	value, _, err := seg.readInternal(blockNumber, chunkOffset)
	return value, err
}

func (seg *segment) readInternal(blockNumber uint32, chunkOffset int64) ([]byte, *ChunkPosition, error) {
	if seg.closed {
		return nil, nil, ErrClosed
	}

	var (
		result    []byte
		block     []byte
		segSize   = seg.Size()
		nextChunk = &ChunkPosition{SegmentId: seg.id}
	)

	if seg.isStartupTraversal {
		block = seg.startupBlock.block
	} else {
		block = getBuffer()
		if len(block) != blockSize {
			block = make([]byte, blockSize)
		}
		defer putBuffer(block)
	}

	// assembling is true while the chunks of a record split across blocks
	// (FIRST -> MIDDLE* -> LAST) are being collected.
	assembling := false
	for {
		offset := int64(blockNumber) * blockSize
		if offset >= segSize {
			// No more bytes on disk. A record that was never closed by a
			// LAST/FULL chunk is incomplete and must not be returned.
			return nil, nil, io.EOF
		}

		size := int64(blockSize)
		if size+offset > segSize {
			size = segSize - offset
		}

		if chunkOffset >= size {
			// Clean end of the data inside this block.
			return nil, nil, io.EOF
		}

		if seg.isStartupTraversal {
			// There are two cases that we should read block from file:
			// 1. the acquired block is not the cached one
			// 2. new writes appended to the block, and the block
			// is still smaller than 32KB, we must read it again because of the new writes.
			if seg.startupBlock.blockNumber != int64(blockNumber) || size != blockSize {
				// read block from segment file at the specified offset.
				_, err := seg.fd.ReadAt(block[0:size], offset)
				if err != nil {
					return nil, nil, err
				}
				// remember the block
				seg.startupBlock.blockNumber = int64(blockNumber)
			}
		} else {
			if _, err := seg.fd.ReadAt(block[0:size], offset); err != nil {
				return nil, nil, err
			}
		}

		payload, chunkType, end, err := parseChunkInBlock(block[:size], chunkOffset)
		if err != nil {
			if assembling {
				// A torn tail in the middle of a split record: the whole
				// record is incomplete, report a clean end-of-data so the
				// caller truncates back to where the record started.
				return nil, nil, io.EOF
			}
			return nil, nil, err
		}

		switch chunkType {
		case ChunkTypeFull:
			if assembling {
				return nil, nil, ErrInvalidCRC
			}
			result = append(result, payload...)
			nextChunk.BlockNumber = blockNumber
			nextChunk.ChunkOffset = end
			// If this is the last chunk in the block, and the left block
			// space are paddings, the next chunk should be in the next block.
			if end+chunkHeaderSize >= blockSize {
				nextChunk.BlockNumber += 1
				nextChunk.ChunkOffset = 0
			}
			return result, nextChunk, nil
		case ChunkTypeLast:
			if !assembling {
				// Dangling LAST without a FIRST: corrupted tail.
				return nil, nil, ErrInvalidCRC
			}
			result = append(result, payload...)
			nextChunk.BlockNumber = blockNumber
			nextChunk.ChunkOffset = end
			if end+chunkHeaderSize >= blockSize {
				nextChunk.BlockNumber += 1
				nextChunk.ChunkOffset = 0
			}
			return result, nextChunk, nil
		case ChunkTypeFirst:
			if assembling {
				return nil, nil, ErrInvalidCRC
			}
			assembling = true
			result = append(result, payload...)
		case ChunkTypeMiddle:
			if !assembling {
				// Dangling MIDDLE without a FIRST: corrupted tail.
				return nil, nil, ErrInvalidCRC
			}
			result = append(result, payload...)
		}

		// FIRST and MIDDLE chunks always run to the end of their block; the
		// rest of the record lives in the next block.
		blockNumber += 1
		chunkOffset = 0
	}
}

// Next returns the Next chunk data.
// You can call it repeatedly until io.EOF is returned.
func (segReader *segmentReader) Next() ([]byte, *ChunkPosition, error) {
	// The segment file is closed
	if segReader.segment.closed {
		return nil, nil, ErrClosed
	}

	// this position describes the current chunk info
	chunkPosition := &ChunkPosition{
		SegmentId:   segReader.segment.id,
		BlockNumber: segReader.blockNumber,
		ChunkOffset: segReader.chunkOffset,
	}

	value, nextChunk, err := segReader.segment.readInternal(
		segReader.blockNumber,
		segReader.chunkOffset,
	)
	if err != nil {
		return nil, nil, err
	}

	// Calculate the chunk size.
	// Remember that the chunk size is just an estimated value,
	// not accurate, so don't use it for any important logic.
	chunkPosition.ChunkSize =
		nextChunk.BlockNumber*blockSize + uint32(nextChunk.ChunkOffset) -
			(segReader.blockNumber*blockSize + uint32(segReader.chunkOffset))

	// update the position
	segReader.blockNumber = nextChunk.BlockNumber
	segReader.chunkOffset = nextChunk.ChunkOffset

	return value, chunkPosition, nil
}

// Encode encodes the chunk position to a byte slice.
// Return the slice with the actual occupied elements.
// You can decode it by calling wal.DecodeChunkPosition().
func (cp *ChunkPosition) Encode() []byte {
	return cp.encode(true)
}

// EncodeFixedSize encodes the chunk position to a byte slice.
// Return a slice of size "maxLen".
// You can decode it by calling wal.DecodeChunkPosition().
func (cp *ChunkPosition) EncodeFixedSize() []byte {
	return cp.encode(false)
}

// encode the chunk position to a byte slice.
func (cp *ChunkPosition) encode(shrink bool) []byte {
	buf := make([]byte, maxLen)

	var index = 0
	// SegmentId
	index += binary.PutUvarint(buf[index:], uint64(cp.SegmentId))
	// BlockNumber
	index += binary.PutUvarint(buf[index:], uint64(cp.BlockNumber))
	// ChunkOffset
	index += binary.PutUvarint(buf[index:], uint64(cp.ChunkOffset))
	// ChunkSize
	index += binary.PutUvarint(buf[index:], uint64(cp.ChunkSize))

	if shrink {
		return buf[:index]
	}
	return buf
}

// DecodeChunkPosition decodes the chunk position from a byte slice.
// You can encode it by calling wal.ChunkPosition.Encode().
func DecodeChunkPosition(buf []byte) *ChunkPosition {
	if len(buf) == 0 {
		return nil
	}

	var index = 0
	// SegmentId
	segmentId, n := binary.Uvarint(buf[index:])
	index += n
	// BlockNumber
	blockNumber, n := binary.Uvarint(buf[index:])
	index += n
	// ChunkOffset
	chunkOffset, n := binary.Uvarint(buf[index:])
	index += n
	// ChunkSize
	chunkSize, n := binary.Uvarint(buf[index:])
	index += n

	return &ChunkPosition{
		SegmentId:   uint32(segmentId),
		BlockNumber: uint32(blockNumber),
		ChunkOffset: int64(chunkOffset),
		ChunkSize:   uint32(chunkSize),
	}
}

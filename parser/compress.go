package parser

import (
	"bufio"
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"errors"
	"fmt"
	"hash/crc32"
	"hash/crc64"
	"io"

	"github.com/klauspost/compress/zstd"
	"github.com/pierrec/lz4/v4"
	"github.com/ulikunitz/xz"
	"github.com/ulikunitz/xz/lzma"
)

// Compression flag bits in ObjectHeader.flags(); see OBJECT_COMPRESSED_* in
// https://github.com/systemd/systemd/blob/main/src/libsystemd/sd-journal/journal-def.h
const (
	objectCompressedXZ   = 0x01
	objectCompressedLZ4  = 0x02
	objectCompressedZSTD = 0x04
)

// maxDataSize is the largest DATA object payload we are willing to read or
// decompress. systemd caps a single journal field at 64 MiB; anything larger
// in the file is the result of corruption and must not be allocated.
const maxDataSize = 64 << 20

// payloadCacheThreshold is the payload size above which a DATA object is
// worth keeping in the small direct mapped payload cache. Journald shares
// even tiny fields between entries, so caching from the first byte pays off.
const payloadCacheThreshold = 0

// maxPayloadCacheBytes bounds the total size of decoded values retained in the
// payload cache.
const maxPayloadCacheBytes = 32 << 20

// payloadCacheSlots is the number of entries in the direct mapped payload
// cache. A fixed array costs no allocation and makes the common case (a
// handful of fields referenced by many entries) cheap without a per-object
// map.
const payloadCacheSlots = 64

// xz encodes the dictionary capacity with a single byte. 0x28 (40) means the
// maximum, which we treat as invalid for a journal field.
const maxXZDictCode = 40

func (self *JournalFile) getZSTDDecoder() (res *zstd.Decoder, err error) {
	self.mu.Lock()
	defer self.mu.Unlock()

	if self.zstd_decoder != nil {
		return self.zstd_decoder, nil
	}

	// Decoding is used for one payload at a time. A single low memory
	// decoder keeps its scratch buffers between payloads instead of
	// allocating one decoder (and its buffers) per field.
	self.zstd_decoder, err = zstd.NewReader(nil,
		zstd.WithDecoderConcurrency(1),
		zstd.WithDecoderLowmem(true),
		// Reject frames that claim to expand beyond a single journal
		// field. DecodeAll checks the size declared in the frame
		// header before allocating output, and the decoded size after
		// every frame.
		zstd.WithDecoderMaxMemory(maxDataSize),
	)
	return self.zstd_decoder, err
}

// zstdFrameSize returns the decompressed size declared in the frame header,
// or -1 when the frame does not declare one. The value is not validated.
func zstdFrameSize(compressed []byte) int64 {
	if len(compressed) < 5 || compressed[0] != 0x28 || compressed[1] != 0xb5 ||
		compressed[2] != 0x2f || compressed[3] != 0xfd {
		return -1
	}
	descriptor := compressed[4]
	fcs_flag := (descriptor >> 6) & 3
	single_segment := (descriptor >> 5) & 1
	pos := 5
	if single_segment == 0 {
		if pos >= len(compressed) {
			return -1
		}
		pos++
	}
	switch descriptor & 3 {
	case 0:
	case 1:
		pos++
	case 2:
		pos += 2
	case 3:
		pos += 4
	}
	var field_size int
	switch fcs_flag {
	case 0:
		if single_segment != 0 {
			field_size = 1
		} else {
			return -1
		}
	case 1:
		field_size = 2
	case 2:
		field_size = 4
	case 3:
		field_size = 8
	}
	if pos+field_size > len(compressed) {
		return -1
	}
	var value uint64
	for i := field_size - 1; i >= 0; i-- {
		value = value<<8 | uint64(compressed[pos+i])
	}
	// The two byte form is stored as size-256.
	if field_size == 2 {
		value += 256
	}
	if value >= 1<<63 {
		return -1
	}
	return int64(value)
}

// ZSTD: payload is a raw ZSTD frame (starts with magic 0xFD2FB528)
func decompressZSTD(reader *journalReader, compressed []byte) ([]byte, error) {
	if len(compressed) < 4 {
		return nil, fmt.Errorf("zstd: payload too short (%d bytes)", len(compressed))
	}
	declared := zstdFrameSize(compressed)
	if declared > maxDataSize {
		return nil, fmt.Errorf("zstd: decompressed size %d is too large", declared)
	}
	dec, err := reader.file.getZSTDDecoder()
	if err != nil {
		return nil, fmt.Errorf("zstd: failed to init decoder: %w", err)
	}

	// DecodeAll keeps its (surprisingly large) Huffman and FSE scratch
	// state associated with the destination buffer it is given. Reusing
	// one buffer across fields makes those buffers be reused too; the
	// result is copied into an exactly sized buffer below.
	if int64(cap(reader.zstdScratch)) < declared {
		reader.zstdScratch = make([]byte, 0, declared)
	}
	out, err := dec.DecodeAll(compressed, reader.zstdScratch[:0])
	if err != nil {
		return nil, fmt.Errorf("zstd: failed to decompress: %w", err)
	}
	if len(out) > maxDataSize {
		return nil, fmt.Errorf("zstd: decompressed size %d is too large", len(out))
	}
	reader.zstdScratch = out[:0]
	if int64(cap(out)) > maxDataSize {
		// Do not keep an oversized buffer alive for later fields.
		reader.zstdScratch = nil
	}

	result := make([]byte, len(out))
	copy(result, out)
	return result, nil
}

// LZ4 (older journals): payload is a raw LZ4 block prefixed by a
// little-endian uint64 giving the original (decompressed) size.
func decompressLZ4(compressed []byte) ([]byte, error) {
	if len(compressed) < 8 {
		return nil, fmt.Errorf("lz4: payload too short (%d bytes)", len(compressed))
	}
	orig_size := binary.LittleEndian.Uint64(compressed[:8])

	// The size is corruption controlled: an unset or negative value used
	// to overflow int and panic in make().
	if orig_size > maxDataSize {
		return nil, fmt.Errorf("lz4: invalid decompressed size %d", orig_size)
	}

	dst := make([]byte, int(orig_size))
	n, err := lz4.UncompressBlock(compressed[8:], dst)
	if err != nil {
		return nil, fmt.Errorf("lz4: failed to decompress: %w", err)
	}
	return dst[:n], nil
}

var errXZ = errors.New("xz: invalid stream")

// errXZUnsupported reports a well formed stream that this fast decoder does
// not handle (for example a non-LZMA2 filter). Such streams are handed to the
// generic xz reader.
var errXZUnsupported = errors.New("xz: unsupported stream")

var xzMagic = []byte{0xfd, '7', 'z', 'X', 'Z', 0x00}

func xzUvarint(data []byte, pos int) (uint64, int, error) {
	var value uint64
	for shift := uint(0); shift < 64; shift += 7 {
		if pos >= len(data) {
			return 0, pos, errXZ
		}
		b := data[pos]
		pos++
		value |= uint64(b&0x7f) << shift
		if b&0x80 == 0 {
			return value, pos, nil
		}
	}
	return 0, pos, errXZ
}

// xzCheckSize returns the size of the integrity check for the stream flags
// stored in the XZ stream header.
func xzCheckSize(flags byte) (int64, error) {
	switch flags {
	case 0x00:
		return 0, nil
	case 0x01:
		return 4, nil
	case 0x04:
		return 8, nil
	case 0x0a:
		return 32, nil
	default:
		return 0, errXZ
	}
}

func readAtFull(reader io.ReaderAt, buf []byte, offset int64) error {
	n, err := reader.ReadAt(buf, offset)
	if n == len(buf) {
		return nil
	}
	if err == nil || err == io.EOF {
		return io.ErrUnexpectedEOF
	}
	return err
}

type xzBlock struct {
	compressedSize   int64 // -1 when not stored in the block header
	uncompressedSize int64 // -1 when not stored in the block header
	dictCap          int64 // dictionary size declared by the LZMA2 filter
}

// parseXZBlockHeader parses a complete block header (including its length
// byte) and returns the block description.
func parseXZBlockHeader(header []byte) (*xzBlock, error) {
	if len(header) < 8 || header[0] == 0 {
		return nil, errXZ
	}
	headerLen := (int(header[0]) + 1) * 4
	if len(header) != headerLen {
		return nil, errXZ
	}
	// CRC32 of the header without its trailing checksum.
	if binary.LittleEndian.Uint32(header[headerLen-4:]) != crc32.ChecksumIEEE(header[:headerLen-4]) {
		return nil, errXZ
	}

	const (
		reservedFlags           = 0x3c
		compressedSizePresent   = 0x40
		uncompressedSizePresent = 0x80
	)
	flags := header[1]
	if flags&reservedFlags != 0 {
		return nil, errXZ
	}
	if flags&0x03 != 0 {
		// More than one filter: hand this to the generic reader.
		return nil, errXZUnsupported
	}

	result := &xzBlock{compressedSize: -1, uncompressedSize: -1}
	idx := 2
	readSize := func() (int64, error) {
		value, next, err := xzUvarint(header, idx)
		if err != nil || value >= 1<<63 {
			return 0, errXZ
		}
		idx = next
		return int64(value), nil
	}
	var err error
	if flags&compressedSizePresent != 0 {
		if result.compressedSize, err = readSize(); err != nil {
			return nil, err
		}
	}
	if flags&uncompressedSizePresent != 0 {
		if result.uncompressedSize, err = readSize(); err != nil {
			return nil, err
		}
	}

	filterID, next, err := xzUvarint(header, idx)
	if err != nil {
		return nil, err
	}
	idx = next
	propsSize, next, err := xzUvarint(header, idx)
	if err != nil {
		return nil, err
	}
	idx = next
	if filterID != 0x21 {
		return nil, errXZUnsupported
	}
	if propsSize != 1 || idx+1 > headerLen-4 {
		return nil, errXZ
	}
	dictCap, err := lzma.DecodeDictCap(header[idx])
	if err != nil || dictCap <= 0 || dictCap > maxDataSize || header[idx] >= maxXZDictCode {
		return nil, errXZ
	}
	result.dictCap = dictCap
	return result, nil
}

type xzRecord struct{ unpadded, uncompressed int64 }

// parseXZIndex parses the index stored at the end of a single stream.
func parseXZIndex(index []byte) ([]xzRecord, error) {
	if len(index) < 4 || index[0] != 0 {
		return nil, errXZ
	}
	if binary.LittleEndian.Uint32(index[len(index)-4:]) != crc32.ChecksumIEEE(index[:len(index)-4]) {
		return nil, errXZ
	}
	recordCount, pos, err := xzUvarint(index, 1)
	if err != nil || recordCount == 0 || recordCount > 1<<20 {
		return nil, errXZ
	}
	records := make([]xzRecord, 0, recordCount)
	for i := uint64(0); i < recordCount; i++ {
		unpadded, next, err := xzUvarint(index, pos)
		if err != nil {
			return nil, err
		}
		pos = next
		uncompressed, next, err := xzUvarint(index, pos)
		if err != nil {
			return nil, err
		}
		pos = next
		if unpadded < 1 || unpadded >= 1<<63 || uncompressed > maxDataSize {
			return nil, errXZ
		}
		records = append(records, xzRecord{int64(unpadded), int64(uncompressed)})
	}
	return records, nil
}

// decompressXZ decodes an XZ stream held in memory.
func decompressXZ(compressed []byte) ([]byte, error) {
	return decompressXZSection(bytes.NewReader(compressed), 0, int64(len(compressed)))
}

// decompressXZSection decodes the XZ stream stored in [offset, offset+length)
// of reader.
//
// The xz package allocates the full LZMA2 dictionary announced in the block
// header (8 MiB for the streams systemd used to write) for every payload, even
// when the field only decodes to a few dozen bytes. Decoding the stream here
// sizes the dictionary to the block's uncompressed size and streams the block
// data from the reader instead of copying it, while producing exactly the same
// bytes as xz.NewReader for the streams systemd writes.
func decompressXZSection(reader io.ReaderAt, offset, length int64) ([]byte, error) {
	const streamFooterLen = 12
	const maxBlockHeaderLen = 1024

	if length < 24 {
		return nil, errXZ
	}

	var header [12]byte
	if err := readAtFull(reader, header[:], offset); err != nil {
		return nil, errXZ
	}
	if !bytes.Equal(header[:6], xzMagic) || header[6] != 0 {
		return nil, errXZ
	}
	checkSize, err := xzCheckSize(header[7])
	if err != nil {
		return nil, errXZ
	}
	if binary.LittleEndian.Uint32(header[8:]) != crc32.ChecksumIEEE(header[6:8]) {
		return nil, errXZ
	}

	var footer [12]byte
	if err := readAtFull(reader, footer[:], offset+length-streamFooterLen); err != nil {
		return nil, errXZ
	}
	if footer[10] != 'Y' || footer[11] != 'Z' ||
		footer[8] != header[6] || footer[9] != header[7] {
		return nil, errXZ
	}
	backwardSize := int64(binary.LittleEndian.Uint32(footer[4:8]))
	indexSize := (backwardSize + 1) * 4
	bodyLen := length - streamFooterLen
	indexStart := bodyLen - indexSize
	if indexSize < 4 || indexStart < 12 {
		return nil, errXZ
	}
	// The index cannot be larger than the payload; also bound it so a
	// corrupt footer cannot make us allocate without limit.
	if indexSize > maxDataSize || indexSize > bodyLen {
		return nil, errXZ
	}
	index := make([]byte, indexSize)
	if err := readAtFull(reader, index, offset+indexStart); err != nil {
		return nil, errXZ
	}
	records, err := parseXZIndex(index)
	if err != nil {
		return nil, err
	}

	var total int64
	for _, rec := range records {
		total += rec.uncompressed
		if total > maxDataSize {
			return nil, fmt.Errorf("xz: decompressed size is too large")
		}
	}
	output := make([]byte, 0, total)

	var blockHeader [maxBlockHeaderLen]byte
	blockPos := int64(12)
	for _, rec := range records {
		if err := readAtFull(reader, blockHeader[:1], offset+blockPos); err != nil {
			return nil, errXZ
		}
		headerLen := (int(blockHeader[0]) + 1) * 4
		if headerLen < 8 || headerLen > maxBlockHeaderLen {
			return nil, errXZ
		}
		if err := readAtFull(reader, blockHeader[:headerLen], offset+blockPos); err != nil {
			return nil, errXZ
		}
		block, err := parseXZBlockHeader(blockHeader[:headerLen])
		if err != nil {
			return nil, err
		}

		dataPos := blockPos + int64(headerLen)
		dataLen := block.compressedSize
		if dataLen < 0 {
			dataLen = rec.unpadded - int64(headerLen) - checkSize
		}
		if dataLen < 0 || dataPos+dataLen > indexStart {
			return nil, errXZ
		}

		expected := block.uncompressedSize
		if expected < 0 {
			expected = rec.uncompressed
		}
		if expected < 0 || expected > maxDataSize {
			return nil, errXZ
		}

		// The dictionary only has to hold the bytes the block can refer
		// back to. Matches can never reach further back than the bytes
		// decoded so far, so a capacity of the block's uncompressed
		// size is enough and never changes the output.
		dictCap := block.dictCap
		if expected < dictCap {
			dictCap = expected
		}
		if dictCap < lzma.MinDictCap {
			dictCap = lzma.MinDictCap
		}

		if len(output)+int(rec.uncompressed) > cap(output) {
			return nil, errXZ
		}
		start := len(output)
		output = output[:start+int(rec.uncompressed)]

		section := io.NewSectionReader(reader, offset+dataPos, dataLen)
		// The LZMA2 reader pulls bytes one at a time, so it needs a
		// buffered reader. Size the buffer to the block: systemd wrote
		// many tiny fields, and a fixed 64 KiB buffer would dwarf them.
		bufSize := int(dataLen) + 16
		if bufSize < 64 {
			bufSize = 64
		}
		if bufSize > 4096 {
			bufSize = 4096
		}
		blockReader, err := (lzma.Reader2Config{DictCap: int(dictCap)}).
			NewReader2(bufio.NewReaderSize(section, bufSize))
		if err != nil {
			return nil, fmt.Errorf("xz: failed to init reader: %w", err)
		}
		n, err := io.ReadFull(blockReader, output[start:])
		if err != nil && err != io.ErrUnexpectedEOF {
			return nil, fmt.Errorf("xz: failed to decompress: %w", err)
		}
		// The index stores the exact uncompressed size; a mismatch means
		// the block or the index was damaged.
		if int64(n) != rec.uncompressed {
			return nil, errXZ
		}

		// Verify the block's integrity check over the compressed data,
		// as the generic xz reader does. The compressed data is padded
		// to a four byte boundary before the check.
		blockPos = dataPos + dataLen
		if pad := blockPos % 4; pad != 0 {
			blockPos += 4 - pad
		}
		if checkSize > 0 {
			if err := verifyXZCheck(reader, offset, dataPos, dataLen,
				blockPos, checkSize, header[7], output[start:]); err != nil {
				return nil, err
			}
		}
		blockPos += checkSize
		if blockPos > indexStart {
			return nil, errXZ
		}
	}

	return output, nil
}

// verifyXZCheck checks the integrity check stored after the padded block
// data. streamOffset is where the stream starts in the file, dataPos and
// dataLen locate the compressed data within it, and checkPos is the position
// of the check relative to the stream.
func verifyXZCheck(reader io.ReaderAt, streamOffset, dataPos, dataLen, checkPos,
	checkSize int64, checkType byte, blockOutput []byte) error {
	var checksum [32]byte
	if err := readAtFull(reader, checksum[:checkSize], streamOffset+checkPos); err != nil {
		return errXZ
	}
	var computed []byte
	switch checkType {
	case 0x01:
		var sum [4]byte
		value := crc32.ChecksumIEEE(blockOutput)
		binary.LittleEndian.PutUint32(sum[:], value)
		computed = sum[:]
	case 0x04:
		var sum [8]byte
		value := crc64.Checksum(blockOutput, crc64.MakeTable(crc64.ECMA))
		binary.LittleEndian.PutUint64(sum[:], value)
		computed = sum[:]
	case 0x0a:
		value := sha256.Sum256(blockOutput)
		computed = value[:]
	case 0x00:
		return nil
	default:
		return errXZ
	}
	if !bytes.Equal(computed, checksum[:checkSize]) {
		return errXZ
	}
	return nil
}

// decompressXZFallback decodes a stream that the fast path does not support
// using the generic xz reader.
func decompressXZFallback(reader io.ReaderAt, offset, length int64) ([]byte, error) {
	section := io.NewSectionReader(reader, offset, length)
	bufSize := int(length) + 16
	if bufSize < 64 {
		bufSize = 64
	}
	if bufSize > 4096 {
		bufSize = 4096
	}
	r, err := xz.NewReader(bufio.NewReaderSize(section, bufSize))
	if err != nil {
		return nil, fmt.Errorf("xz: failed to init reader: %w", err)
	}
	out, err := io.ReadAll(io.LimitReader(r, maxDataSize+1))
	if err != nil {
		return nil, fmt.Errorf("xz: failed to decompress: %w", err)
	}
	if len(out) > maxDataSize {
		return nil, fmt.Errorf("xz: decompressed size is too large")
	}
	return out, nil
}

// decompressXZPayload decodes an XZ DATA object read directly from the file.
func decompressXZPayload(ctx *JournalFile, data dataObject) ([]byte, error) {
	out, err := decompressXZSection(ctx.Reader, data.payloadOffset, data.payloadLen)
	if err == errXZUnsupported {
		return decompressXZFallback(ctx.Reader, data.payloadOffset, data.payloadLen)
	}
	return out, err
}

// decompressPayload decompresses a DATA object payload if the object flags
// indicate compression, then returns the raw bytes.
func decompressPayload(
	ctx *journalReader, flags byte, compressed []byte) ([]byte, error) {
	switch {
	case flags&objectCompressedXZ != 0:
		return decompressXZ(compressed)
	case flags&objectCompressedZSTD != 0:
		return decompressZSTD(ctx, compressed)
	case flags&objectCompressedLZ4 != 0:
		return decompressLZ4(compressed)
	default:
		return nil, fmt.Errorf("unknown compression flags: 0x%02x", flags)
	}
}

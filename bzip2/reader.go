// Copyright 2015, Joe Tsai. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE.md file.

package bzip2

import (
	"io"

	"github.com/dsnet/compress/internal"
	"github.com/dsnet/compress/internal/errors"
	"github.com/dsnet/compress/internal/prefix"
)

type Reader struct {
	InputOffset  int64 // Total number of bytes read from underlying io.Reader
	OutputOffset int64 // Total number of bytes emitted from Read

	rd        prefixReader
	err       error
	level     int    // The current compression level
	rdHdrFtr  int    // Number of times we read the stream header and footer
	haveBlock bool   // Whether blkCRC/crc refer to a block awaiting checksum verification
	blkCRC    uint32 // CRC-32 IEEE of each block (as stored)
	endCRC    uint32 // Checksum of all blocks using bzip2's custom method

	crc   crc
	mtf   moveToFront
	bwt   burrowsWheelerTransform
	rle   runLengthEncoding // Streaming state of the RLE1 stage for the current block
	rleOn bool              // Whether the current block still has RLE1 data to emit

	// These fields are allocated with Reader and re-used later.
	treeSels [maxNumSelectors]uint8
	codes2D  [maxNumTrees][maxNumSyms]prefix.PrefixCode
	codes1D  [maxNumTrees]prefix.PrefixCodes
	trees1D  [maxNumTrees]prefix.Decoder
	syms     []uint16

	fuzzReader // Exported functionality when fuzz testing
}

type ReaderConfig struct {
	_ struct{} // Blank field to prevent unkeyed struct literals
}

func NewReader(r io.Reader, conf *ReaderConfig) (*Reader, error) {
	zr := new(Reader)
	zr.Reset(r)
	return zr, nil
}

func (zr *Reader) Reset(r io.Reader) error {
	*zr = Reader{
		rd: zr.rd,

		mtf: zr.mtf,
		bwt: zr.bwt,

		trees1D: zr.trees1D,
		syms:    zr.syms,
	}
	zr.rd.Init(r)
	return nil
}

func (zr *Reader) Read(buf []byte) (int, error) {
	if zr.err != nil {
		return 0, zr.err
	}
	var n int
	for len(buf) > 0 {
		// Drain the RLE1 stage of the current block before decoding the
		// next one, so blocks are expanded incrementally instead of being
		// fully materialized up front.
		if zr.rleOn {
			cnt, err := zr.rle.Read(buf)
			n += cnt
			zr.crc.update(buf[:cnt])
			zr.OutputOffset += int64(cnt)
			buf = buf[cnt:]
			switch err {
			case nil:
				return n, nil
			case rleDone:
				zr.rleOn = false
				continue
			default:
				zr.fail(err)
				return n, zr.err
			}
		}

		// Read the next chunk.
		zr.rd.Offset = zr.InputOffset
		var blk []byte
		func() {
			defer errors.Recover(&zr.err)
			if zr.rdHdrFtr%2 == 0 {
				// Check if we are already at EOF.
				if err := zr.rd.PullBits(1); err != nil {
					if err == io.ErrUnexpectedEOF && zr.rdHdrFtr > 0 {
						err = io.EOF // EOF is okay if we read at least one stream
					}
					errors.Panic(err)
				}
				zr.readStreamHeader(zr.rdHdrFtr >= 2)
			} else if internal.GoFuzz {
				zr.updateChecksum(-1, zr.crc.val) // Update with value
				zr.blkCRC = zr.crc.val            // Suppress CRC failures
			}
			blk = zr.decodeBlock()
		}()
		var err error
		if zr.InputOffset, err = zr.rd.Flush(); zr.err == nil {
			zr.err = err
		}
		if zr.err != nil {
			zr.err = errWrap(zr.err, errors.Corrupted)
			return n, zr.err
		}
		if blk == nil {
			// Reached a stream footer; another stream may follow.
			continue
		}
		zr.rle.Init(blk)
		zr.rleOn = true
	}
	return n, nil
}

// fail records a persistent, wrapped error so that all subsequent reads fail.
func (zr *Reader) fail(err error) {
	if zr.err == nil {
		zr.err = errWrap(err, errors.Corrupted)
	}
	zr.rleOn = false
}

// readStreamHeader consumes the 4-byte "BZh<level>" header. The bit reader is
// byte aligned at a stream boundary. afterStream reports that a complete stream
// already precedes these bytes, in which case bytes that cannot be the start of
// another valid stream are treated as trailing garbage (clean EOF), exactly as
// the reference decoder does. A byte that is present but invalid means garbage;
// a byte that is missing means a truncated stream and always errors.
func (zr *Reader) readStreamHeader(afterStream bool) {
	// readByte gates each header byte on availability so that a short trailer
	// is distinguishable from a present-but-invalid field.
	readByte := func() uint64 {
		if err := zr.rd.PullBits(8); err != nil {
			errors.Panic(err)
		}
		return zr.rd.ReadBitsBE64(8)
	}

	// Magic "BZ".
	if b0 := readByte(); b0 != 'B' {
		if afterStream {
			errors.Panic(io.EOF)
		}
		panicf(errors.Corrupted, "invalid bzip2 stream magic")
	}
	if b1 := readByte(); b1 != 'Z' {
		if afterStream {
			errors.Panic(io.EOF)
		}
		panicf(errors.Corrupted, "invalid bzip2 stream magic")
	}
	// Version. A present but unsupported version after a stream is garbage.
	switch ver := readByte(); ver {
	case 'h':
	case '0':
		if afterStream {
			errors.Panic(io.EOF)
		}
		panicf(errors.Deprecated, "bzip1 format is not supported")
	default:
		if afterStream {
			errors.Panic(io.EOF)
		}
		panicf(errors.Corrupted, "invalid bzip2 stream version: %q", ver)
	}
	// Level. If this byte is missing the "BZh" stream is truncated; if it is
	// present but out of range it is garbage after a completed stream.
	lvl := int(readByte()) - '0'
	if lvl < BestSpeed || lvl > BestCompression {
		if afterStream {
			errors.Panic(io.EOF)
		}
		panicf(errors.Corrupted, "invalid bzip2 block size: %d", lvl*blockSize)
	}
	zr.level = lvl
	zr.rdHdrFtr++
}

func (zr *Reader) Close() error {
	if zr.err == io.EOF || zr.err == errClosed {
		zr.rleOn = false // Make sure future reads fail
		zr.err = errClosed
		return nil
	}
	return zr.err // Return the persistent error
}

func (zr *Reader) decodeBlock() []byte {
	if magic := zr.rd.ReadBitsBE64(48); magic != blkMagic {
		if magic == endMagic {
			endCRC := uint32(zr.rd.ReadBitsBE64(32))
			if internal.GoFuzz {
				zr.updateChecksum(zr.rd.BitsRead()-32, zr.endCRC)
				endCRC = zr.endCRC // Suppress CRC failures
			}
			// The check at the top of a block only covers the *previous*
			// block, so the last block of a stream must be checked here.
			// The combined endCRC is derived from the stored per-block CRCs
			// and thus cannot catch a tampered payload on its own.
			if zr.haveBlock && zr.blkCRC != zr.crc.val {
				panicf(errors.Corrupted, "mismatching block checksum")
			}
			if zr.endCRC != endCRC {
				panicf(errors.Corrupted, "mismatching stream checksum")
			}
			zr.endCRC = 0
			zr.haveBlock = false
			zr.rd.ReadPads()
			zr.rdHdrFtr++
			return nil
		}
		panicf(errors.Corrupted, "invalid block or footer magic")
	}

	// Check the previous block before starting a new one.
	if zr.blkCRC != zr.crc.val {
		panicf(errors.Corrupted, "mismatching block checksum")
	}
	zr.crc.val = 0
	zr.blkCRC = uint32(zr.rd.ReadBitsBE64(32))
	zr.haveBlock = true
	zr.endCRC = (zr.endCRC<<1 | zr.endCRC>>31) ^ zr.blkCRC
	if internal.GoFuzz {
		zr.updateChecksum(zr.rd.BitsRead()-32, 0) // Record offset only
	}
	if zr.rd.ReadBitsBE64(1) != 0 {
		panicf(errors.Deprecated, "block randomization is not supported")
	}

	// Read BWT related fields.
	ptr := int(zr.rd.ReadBitsBE64(24)) // BWT origin pointer

	// Read MTF related fields.
	var dictArr [256]uint8
	dict := dictArr[:0]
	bmapHi := uint16(zr.rd.ReadBits(16))
	for i := 0; i < 256; i, bmapHi = i+16, bmapHi>>1 {
		if bmapHi&1 > 0 {
			bmapLo := uint16(zr.rd.ReadBits(16))
			for j := 0; j < 16; j, bmapLo = j+1, bmapLo>>1 {
				if bmapLo&1 > 0 {
					dict = append(dict, uint8(i+j))
				}
			}
		}
	}

	// Reuse the per-Reader scratch buffers across blocks; each stage reslices
	// to length zero before appending, so stale contents never escape. Size
	// the symbol buffer for the largest possible block once, avoiding
	// repeated geometric growth on the first block of every new Reader.
	if cap(zr.syms) < zr.level*blockSize {
		zr.syms = make([]uint16, 0, zr.level*blockSize)
	}
	syms := zr.syms[:0]

	// Step 1: Prefix encoding.
	syms = zr.decodePrefix(dict, syms)

	// Step 2: Move-to-front transform and run-length encoding.
	zr.mtf.Init(dict, zr.level*blockSize)
	buf := zr.mtf.Decode(syms)

	// Step 3: Burrows-Wheeler transformation.
	if ptr >= len(buf) {
		panicf(errors.Corrupted, "origin pointer (0x%06x) exceeds block size: %d", ptr, len(buf))
	}
	buf = zr.bwt.Decode(buf, ptr)

	return buf
}

func (zr *Reader) decodePrefix(dict []uint8, syms []uint16) []uint16 {
	numSyms := len(dict) + 2 // Remove 0 symbol, add RUNA, RUNB, and EOF symbols
	if numSyms < 3 {
		panicf(errors.Corrupted, "not enough prefix symbols: %d", numSyms)
	}

	// Read information about the trees and tree selectors.
	var mtf internal.MoveToFront
	numTrees := int(zr.rd.ReadBitsBE64(3))
	if numTrees < minNumTrees || numTrees > maxNumTrees {
		panicf(errors.Corrupted, "invalid number of prefix trees: %d", numTrees)
	}
	numSels := int(zr.rd.ReadBitsBE64(15))
	if numSels < 1 || numSels > maxNumSelectors {
		panicf(errors.Corrupted, "invalid number of prefix tree selectors: %d", numSels)
	}
	treeSels := zr.treeSels[:numSels]
	for i := range treeSels {
		sym, ok := zr.rd.TryReadSymbol(&decSel)
		if !ok {
			sym = zr.rd.ReadSymbol(&decSel)
		}
		// A selector indexes one of the declared trees, so reject anything
		// out of range before the move-to-front transform, like bzip2 does.
		if int(sym) >= numTrees {
			panicf(errors.Corrupted, "invalid prefix tree selector: %d", sym)
		}
		treeSels[i] = uint8(sym)
	}
	mtf.Decode(treeSels)

	// Initialize prefix codes.
	for i := range zr.codes2D[:numTrees] {
		zr.codes1D[i] = zr.codes2D[i][:numSyms]
	}
	zr.rd.ReadPrefixCodes(zr.codes1D[:numTrees], zr.trees1D[:numTrees])

	// Read prefix encoded symbols of compressed data.
	var tree *prefix.Decoder
	var blkLen, selIdx int
	for {
		if blkLen == 0 {
			blkLen = numBlockSyms
			if selIdx >= len(treeSels) {
				panicf(errors.Corrupted, "not enough prefix tree selectors")
			}
			// The MTF transform preserves the value range, but verify again
			// before indexing the decoder table.
			sel := int(treeSels[selIdx])
			if sel >= numTrees {
				panicf(errors.Corrupted, "invalid prefix tree selector: %d", sel)
			}
			tree = &zr.trees1D[sel]
			selIdx++
		}
		blkLen--
		sym := zr.rd.ReadSymbol(tree)
		if int(sym) == numSyms-1 {
			break // EOF marker
		}
		if int(sym) >= numSyms {
			// A pattern not covered by an incomplete prefix tree decodes to
			// the invalid marker, which is one past the real alphabet.
			panicf(errors.Corrupted, "prefix symbol out of range: %d", sym)
		}
		if len(syms) >= zr.level*blockSize {
			panicf(errors.Corrupted, "number of prefix symbols exceeds block size")
		}
		syms = append(syms, uint16(sym))
	}
	zr.syms = syms
	return syms
}

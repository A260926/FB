// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package segment

import (
	"fmt"
	"hash/crc32"
	"io"
	"sync"

	"github.com/hashicorp/raft-wal/types"
)

// TailSeal describes the durable seal state of a tail segment discovered while
// re-opening it after an unclean shutdown.
type TailSeal struct {
	// Sealed is true when the last committed batch in the file contains an
	// index frame, i.e. the segment was durably sealed even though the metadata
	// might not have recorded the rotation before the crash.
	Sealed bool

	// IndexStart is the file offset of the index array (after its frame header)
	// recorded by the sealed frame. It is only meaningful when Sealed is true.
	IndexStart uint64
}

// tailInfo summarizes the crash-relevant state of a segment file discovered by
// scanning it once from the start. It is the single source of truth used to
// re-open a tail segment for appending after an unclean shutdown.
type tailInfo struct {
	// header is the decoded file header. It is nil when the file has no valid
	// header yet, which is legal for a file that never reached a first commit.
	header *types.SegmentInfo

	// durable points at the last commit frame whose CRC still validates. It is
	// nil if none of the commits in the file survived intact (or there were no
	// commit frames at all).
	durable *frameLocation

	// entryOffsets are the file offsets of every entry frame found before the
	// first unreadable frame or EOF, including entries from uncommitted
	// batches. Callers must only expose the first goodEntries of them.
	entryOffsets []uint32

	// goodEntries is the number of entry frames covered by durable.
	goodEntries int
	// writeOffset is the offset immediately after the durable commit frame,
	// i.e. where the next append must begin. It is zero when no commit survived.
	writeOffset uint32

	seal TailSeal
}

// frameLocation records where a commit frame was found.
type frameLocation struct {
	// offset is the absolute file offset of the frame header.
	offset int64
	// crc is the commit CRC carried by the frame.
	crc uint32
	// entries is the number of entry frames seen in the scan up to this commit.
	entries int
}

// recoverScanSize is the size of the buffer used to scan segment files during
// recovery. Large sequential reads keep the number of read syscalls low even
// for very large tail segments: re-opening an uncleanly closed log must not
// require one syscall per log entry.
const recoverScanSize = 1 << 20 // 1 MiB

// scanTailFile reads through r once from the start and summarizes the frames
// it contains. The scan stops at EOF, a run of zero bytes or a frame that can't
// be decoded: any of those means we've reached the end of durable data (a torn
// write from an incomplete final batch). Only frame headers are decoded here;
// entry payloads are skipped using the length field so a single buffered pass
// covers the whole file regardless of how many entries it holds.
func scanTailFile(r types.ReadableFile) (*tailInfo, error) {
	info := &tailInfo{}

	// Read and decode the file header first. A missing or torn header is fine:
	// it is only required to be valid once some data has been committed, which
	// is verified by the caller once the durable commit is known.
	var hdr [fileHeaderLen]byte
	n, err := io.ReadFull(io.NewSectionReader(r, 0, fileHeaderLen), hdr[:])
	if err == io.ErrUnexpectedEOF || err == io.EOF {
		// Empty or header-less file.
		err = nil
	}
	if err != nil {
		return nil, err
	}
	if n == fileHeaderLen {
		hdrInfo, hdrErr := readFileHeader(hdr[:])
		if hdrErr == nil {
			info.header = hdrInfo
		}
	}

	offsets := make([]uint32, 0, 32*1024)
	var (
		lastCommit *frameLocation
		prevCommit *frameLocation
		indexFrame *int64
	)

	br := newBufferedFrameReader(r, fileHeaderLen, recoverScanSize)
	for {
		fh, off, ok, scanErr := br.nextFrame()
		if scanErr != nil {
			return nil, scanErr
		}
		if !ok {
			break
		}
		switch fh.typ {
		case FrameEntry:
			offsets = append(offsets, uint32(off))
		case FrameIndex:
			// A well-formed segment contains at most one index frame because a
			// sealed writer never accepts more appends. Remember its location so
			// we can tell below whether it is part of the durable prefix.
			indexOff := off + frameHeaderLen
			indexFrame = &indexOff
		case FrameCommit:
			prevCommit = lastCommit
			lastCommit = &frameLocation{offset: off, crc: fh.crc, entries: len(offsets)}
		}
	}

	info.entryOffsets = offsets

	if lastCommit == nil {
		// Nothing was ever committed. The file is effectively empty regardless
		// of partial frames left behind by a crash.
		return info, nil
	}

	// Validate the final committed batch with its CRC. The CRC covers
	// everything written since the previous commit (or the file header for the
	// first commit).
	crcStart := int64(0)
	if prevCommit != nil {
		crcStart = prevCommit.offset + frameHeaderLen
	}
	bufLen := lastCommit.offset - crcStart
	batch := make([]byte, bufLen)
	readN, readErr := r.ReadAt(batch, crcStart)
	if readErr != nil && readErr != io.EOF {
		return nil, fmt.Errorf("failed to read last committed batch for CRC validation: %w", readErr)
	}
	gotCRC := crc32.Checksum(batch[:readN], castagnoliTable)

	if gotCRC == lastCommit.crc && readN == len(batch) {
		// The final batch is intact. A seal only counts if its index frame is
		// part of this same durable batch: it must lie after the previous commit
		// and before this one. An index frame from a torn later batch would have
		// an offset past the durable commit and must not be trusted.
		info.durable = lastCommit
		info.goodEntries = lastCommit.entries
		info.writeOffset = uint32(lastCommit.offset + frameHeaderLen)
		if indexFrame != nil && *indexFrame >= crcStart && *indexFrame <= lastCommit.offset {
			info.seal = TailSeal{Sealed: true, IndexStart: uint64(*indexFrame)}
		}
		return info, nil
	}

	// The final batch was torn. Rewind to the previous commit if there is one,
	// otherwise the whole file counts as uncommitted.
	if prevCommit == nil {
		return info, nil
	}
	info.durable = prevCommit
	info.goodEntries = prevCommit.entries
	info.writeOffset = uint32(prevCommit.offset + frameHeaderLen)
	// Any seal frame was in the torn batch, which starts after prevCommit, so
	// the segment is not durably sealed: leave info.seal as its zero value.
	return info, nil
}

// reopenFile opens an existing segment file and restores a Writer from the
// durable state found on disk. Unlike RecoverTail it never puts the writer into
// the sealed state: a seal found in a committed batch is reported separately so
// the WAL can finish an interrupted rotation, because an open WAL must always
// be able to accept new appends.
func reopenFile(info types.SegmentInfo, wf types.WritableFile, bufPool *sync.Pool) (*Writer, *tailInfo, error) {
	scan, err := scanTailFile(wf)
	if err != nil {
		return nil, nil, err
	}

	r, err := openReader(info, wf, bufPool)
	if err != nil {
		return nil, nil, err
	}
	w := &Writer{
		info: info,
		wf:   wf,
		r:    r,
	}
	r.tail = w

	if scan.durable == nil {
		// No committed data survived. Start from scratch; initEmpty overwrites
		// any partial header so it doesn't matter whether the old one was valid.
		if err := w.initEmpty(); err != nil {
			return nil, nil, err
		}
		return w, scan, nil
	}

	// At least one commit survived so the file header must be valid and match
	// the metadata.
	if scan.header == nil {
		return nil, nil, fmt.Errorf("%w: segment file is missing a valid header despite committed data", types.ErrCorrupt)
	}
	if err := validateFileHeader(*scan.header, info); err != nil {
		return nil, nil, err
	}

	// Only expose entries covered by the last good commit. Entries after it
	// were part of an uncommitted batch and must stay invisible even though
	// their bytes may still be on disk.
	good := append([]uint32(nil), scan.entryOffsets[:scan.goodEntries]...)
	w.offsets.Store(good)
	w.writer.writeOffset = scan.writeOffset
	// Note: a seal recorded in the durable file is intentionally NOT applied to
	// writer.writer.indexStart. The WAL decides whether to complete the rotation
	// based on scan.seal; keeping the writer writable is what allows recovery
	// from a crash mid-rotation without getting stuck with ErrSealed.
	if len(good) > 0 {
		w.commitIdx = info.BaseIndex + uint64(len(good)) - 1
	}
	return w, scan, nil
}

// markRecoveredSealed puts a re-opened writer into the sealed state when its
// file was durably sealed on disk. The WAL recovery path deliberately does not
// call this (it finishes the interrupted rotation instead) but RecoverTail's
// historical contract is that a recovered sealed file stays sealed.
func (w *Writer) markRecoveredSealed(indexStart uint64) {
	w.writer.indexStart = indexStart
}

// bufferedFrameReader walks the frames in a segment file sequentially using
// large buffered reads. All frames are 8-byte aligned and start on a frame
// boundary, so payloads can be skipped without ever being copied into a small
// buffer.
type bufferedFrameReader struct {
	r types.ReadableFile

	// base is the absolute file offset of buf[0], pos the index of the next
	// unread byte and n the number of valid bytes in buf.
	base int64
	buf  []byte
	pos  int
	n    int

	// eof reports that the last read reached the end of the file so any frame
	// that doesn't fully fit in what remains is a torn write.
	eof bool
}

func newBufferedFrameReader(r types.ReadableFile, start int64, bufSize int) *bufferedFrameReader {
	return &bufferedFrameReader{
		r:    r,
		base: start,
		buf:  make([]byte, bufSize),
	}
}

// fill loads the file starting at the next unread offset into buf.
func (b *bufferedFrameReader) fill() error {
	target := b.base + int64(b.pos)
	n, err := b.r.ReadAt(b.buf, target)
	b.base = target
	b.pos = 0
	b.n = n
	b.eof = false
	if err == io.EOF {
		// A short read at EOF is normal; the remaining n bytes are still valid.
		err = nil
		b.eof = true
	}
	return err
}

// nextFrame decodes the next frame header and advances past the whole frame
// (header plus payload). ok is false when durable data ends: EOF, a zero frame
// header or an undecodable header (a torn write at the tail).
func (b *bufferedFrameReader) nextFrame() (fh frameHeader, off int64, ok bool, err error) {
	// Refill until a full frame header is available or the file truly ends.
	for b.n-b.pos < frameHeaderLen {
		if b.eof {
			return frameHeader{}, 0, false, nil
		}
		if err := b.fill(); err != nil {
			return frameHeader{}, 0, false, err
		}
		if b.n == 0 {
			return frameHeader{}, 0, false, nil
		}
	}

	off = b.base + int64(b.pos)
	fh, err = readFrameHeader(b.buf[b.pos : b.pos+frameHeaderLen])
	if err != nil {
		// Torn or unknown header at the tail.
		return frameHeader{}, 0, false, nil
	}
	if fh.typ == FrameInvalid {
		// Zeroes mark the end of the written prefix.
		return frameHeader{}, 0, false, nil
	}

	frameLen := encodedFrameSize(int(fh.len))
	if frameLen > b.n-b.pos {
		// The payload runs past the buffered chunk. If the file already ended
		// this is a torn final write; otherwise skip the whole frame and refill
		// at the next frame boundary without ever touching its payload.
		if b.eof {
			return frameHeader{}, 0, false, nil
		}
		b.pos += frameLen
		if err := b.fill(); err != nil {
			return frameHeader{}, 0, false, err
		}
		return fh, off, true, nil
	}

	b.pos += frameLen
	return fh, off, true, nil
}

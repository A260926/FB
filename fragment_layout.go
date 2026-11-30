package mp4

import (
	"encoding/binary"
	"fmt"
	"io"
)

// This file contains the box-metadata and layout plumbing used by
// RepackFragment.  It never buffers media payloads: source boxes are streamed
// with a bounded work buffer and generated boxes carry only small payloads.

const (
	repackMaxUint32 = uint64(1)<<32 - 1
	repackMaxInt32  = uint64(1)<<31 - 1
	repackMaxInt64  = uint64(1)<<63 - 1
)

func repackAdd(a, b uint64) (uint64, bool) {
	if a > ^uint64(0)-b {
		return 0, false
	}
	return a + b, true
}

// repackAddInt32 adds a signed 32-bit offset to an unsigned base, rejecting
// overflow and negative results.
func repackAddInt32(base uint64, off int32) (uint64, bool) {
	if off >= 0 {
		return repackAdd(base, uint64(off))
	}
	delta := uint64(-(int64(off)))
	if base < delta {
		return 0, false
	}
	return base - delta, true
}

func repackToInt64(v uint64) (int64, bool) {
	if v > repackMaxInt64 {
		return 0, false
	}
	return int64(v), true
}

func repackToInt32(v uint64) (int32, bool) {
	if v > repackMaxInt32 {
		return 0, false
	}
	return int32(v), true
}

type repackSpan struct {
	start uint64
	end   uint64 // exclusive
}

func (s repackSpan) size() uint64 { return s.end - s.start }

func (s repackSpan) empty() bool { return s.end == s.start }

func repackContains(outer, inner repackSpan) bool {
	return outer.start <= inner.start && inner.end <= outer.end
}

func repackOverlap(a, b repackSpan) bool {
	return a.start < b.end && b.start < a.end
}

// repackHeaderSize returns the output header size for a payload of
// payloadSize bytes.  Compact headers are used whenever the size fits in 32
// bits, and 64-bit headers otherwise.
func repackHeaderSize(payloadSize uint64) (uint64, bool) {
	if payloadSize <= repackMaxUint32-SmallHeaderSize {
		return SmallHeaderSize, true
	}
	if payloadSize > ^uint64(0)-LargeHeaderSize {
		return 0, false
	}
	return LargeHeaderSize, true
}

func repackSeek(r io.ReadSeeker, offset uint64) error {
	pos, ok := repackToInt64(offset)
	if !ok {
		return fmt.Errorf("mp4: offset out of range: %d", offset)
	}
	_, err := r.Seek(pos, io.SeekStart)
	return err
}

func repackFileSize(r io.ReadSeeker) (uint64, error) {
	end, err := r.Seek(0, io.SeekEnd)
	if err != nil {
		return 0, err
	}
	if end < 0 {
		return 0, fmt.Errorf("mp4: negative file size")
	}
	return uint64(end), nil
}

// repackScanTopLevel enumerates the top-level boxes of the file.  Every box
// header is validated against the file size before it is returned.
func repackScanTopLevel(r io.ReadSeeker, fileSize uint64) ([]*BoxInfo, error) {
	if err := repackSeek(r, 0); err != nil {
		return nil, err
	}
	boxes := make([]*BoxInfo, 0, 16)
	var pos uint64
	for pos < fileSize {
		if fileSize-pos < SmallHeaderSize {
			return nil, fmt.Errorf("mp4: truncated box header at offset %d", pos)
		}
		bi, err := ReadBoxInfo(r)
		if err != nil {
			return nil, err
		}
		if bi.Offset != pos {
			return nil, fmt.Errorf("mp4: unexpected box offset: got %d want %d", bi.Offset, pos)
		}
		if bi.HeaderSize > bi.Size {
			return nil, fmt.Errorf("mp4: box %s at offset %d has invalid size %d", bi.Type.String(), bi.Offset, bi.Size)
		}
		end, ok := repackAdd(bi.Offset, bi.Size)
		if !ok || end > fileSize {
			return nil, fmt.Errorf("mp4: box %s at offset %d exceeds file size", bi.Type.String(), bi.Offset)
		}
		boxes = append(boxes, bi)
		pos = end
		if err := repackSeek(r, pos); err != nil {
			return nil, err
		}
	}
	return boxes, nil
}

// repackScanChildren enumerates the immediate children of a container box and
// validates that all of them are fully contained by the parent.
func repackScanChildren(r io.ReadSeeker, parent *BoxInfo) ([]*BoxInfo, error) {
	if parent.HeaderSize > parent.Size {
		return nil, fmt.Errorf("mp4: box %s at offset %d has invalid header size", parent.Type.String(), parent.Offset)
	}
	start, ok := repackAdd(parent.Offset, parent.HeaderSize)
	if !ok {
		return nil, fmt.Errorf("mp4: box offset overflow at %d", parent.Offset)
	}
	end, ok := repackAdd(parent.Offset, parent.Size)
	if !ok {
		return nil, fmt.Errorf("mp4: box size overflow at %d", parent.Offset)
	}
	if start > end {
		return nil, fmt.Errorf("mp4: invalid payload range for box %s", parent.Type.String())
	}
	if err := repackSeek(r, start); err != nil {
		return nil, err
	}
	boxes := make([]*BoxInfo, 0, 8)
	pos := start
	for pos < end {
		if end-pos < SmallHeaderSize {
			return nil, fmt.Errorf("mp4: truncated child header in %s at offset %d", parent.Type.String(), pos)
		}
		bi, err := ReadBoxInfo(r)
		if err != nil {
			return nil, err
		}
		if bi.Offset != pos {
			return nil, fmt.Errorf("mp4: unexpected child offset: got %d want %d", bi.Offset, pos)
		}
		if bi.HeaderSize > bi.Size {
			return nil, fmt.Errorf("mp4: child box %s at offset %d has invalid size", bi.Type.String(), bi.Offset)
		}
		childEnd, ok := repackAdd(bi.Offset, bi.Size)
		if !ok || childEnd > end {
			return nil, fmt.Errorf("mp4: child box %s at offset %d exceeds parent %s", bi.Type.String(), bi.Offset, parent.Type.String())
		}
		boxes = append(boxes, bi)
		pos = childEnd
		if err := repackSeek(r, pos); err != nil {
			return nil, err
		}
	}
	return boxes, nil
}

func repackPayloadSize(bi *BoxInfo) (uint64, error) {
	if bi.Size < bi.HeaderSize {
		return 0, fmt.Errorf("mp4: box %s at offset %d has invalid size", bi.Type.String(), bi.Offset)
	}
	return bi.Size - bi.HeaderSize, nil
}

// repackParseBox unmarshals the payload of bi into dst and verifies that the
// whole payload was consumed.  Truncated or padded metadata boxes are rejected.
func repackParseBox(r io.ReadSeeker, bi *BoxInfo, dst IBox) error {
	if _, err := bi.SeekToPayload(r); err != nil {
		return err
	}
	size, err := repackPayloadSize(bi)
	if err != nil {
		return err
	}
	n, err := Unmarshal(r, size, dst, bi.Context)
	if err != nil {
		return err
	}
	if n != size {
		return fmt.Errorf("mp4: box %s at offset %d has %d unexpected trailing bytes", bi.Type.String(), bi.Offset, size-n)
	}
	return nil
}

func repackReadU32At(r io.ReadSeeker, off uint64) (uint32, error) {
	if err := repackSeek(r, off); err != nil {
		return 0, err
	}
	var buf [4]byte
	if _, err := io.ReadFull(r, buf[:]); err != nil {
		return 0, err
	}
	return binary.BigEndian.Uint32(buf[:]), nil
}

func repackWriteAll(w io.Writer, p []byte) error {
	for len(p) > 0 {
		n, err := w.Write(p)
		if n > 0 {
			p = p[n:]
		}
		if err != nil {
			return err
		}
		if n == 0 {
			return io.ErrShortWrite
		}
	}
	return nil
}

// repackCopyN copies exactly n bytes through buf, which bounds each read.
func repackCopyN(dst io.Writer, src io.Reader, n uint64, buf []byte) error {
	for n > 0 {
		chunk := uint64(len(buf))
		if n < chunk {
			chunk = n
		}
		read, err := io.ReadFull(src, buf[:chunk])
		if read > 0 {
			if werr := repackWriteAll(dst, buf[:read]); werr != nil {
				return werr
			}
			n -= uint64(read)
		}
		if err != nil {
			return err
		}
	}
	return nil
}

// Output tree.

type repackKind uint8

const (
	repackKindSource repackKind = iota
	repackKindMemory
	repackKindContainer
)

type repackNode struct {
	typ  BoxType
	kind repackKind

	src     *BoxInfo // repackKindSource: whole box copied from the input
	srcSpan repackSpan

	payload []byte // repackKindMemory

	children []*repackNode

	headerSize  uint64
	payloadSize uint64
	size        uint64
	offset      uint64
}

func repackSourceNode(bi *BoxInfo) (*repackNode, error) {
	payloadSize, err := repackPayloadSize(bi)
	if err != nil {
		return nil, err
	}
	return &repackNode{
		typ:         bi.Type,
		kind:        repackKindSource,
		src:         bi,
		srcSpan:     repackSpan{start: bi.Offset, end: bi.Offset + bi.Size},
		headerSize:  bi.HeaderSize,
		payloadSize: payloadSize,
		size:        bi.Size,
	}, nil
}

func repackMemoryNode(typ BoxType, payload []byte) *repackNode {
	return &repackNode{typ: typ, kind: repackKindMemory, payload: payload, payloadSize: uint64(len(payload))}
}

func repackContainerNode(typ BoxType, children []*repackNode) *repackNode {
	return &repackNode{typ: typ, kind: repackKindContainer, children: children}
}

func (n *repackNode) setPayload(payload []byte) {
	n.kind = repackKindMemory
	n.payload = payload
	n.payloadSize = uint64(len(payload))
}

// finalizeSize computes the size of the node and its descendants bottom-up.
func (n *repackNode) finalizeSize() (uint64, error) {
	if n.kind == repackKindSource {
		return n.size, nil
	}
	if n.kind == repackKindContainer {
		var payload uint64
		for _, child := range n.children {
			size, err := child.finalizeSize()
			if err != nil {
				return 0, err
			}
			var ok bool
			payload, ok = repackAdd(payload, size)
			if !ok {
				return 0, fmt.Errorf("mp4: output box size overflow")
			}
		}
		headerSize, ok := repackHeaderSize(payload)
		if !ok {
			return 0, fmt.Errorf("mp4: output box size overflow")
		}
		n.headerSize = headerSize
		n.payloadSize = payload
		n.size, ok = repackAdd(payload, headerSize)
		if !ok {
			return 0, fmt.Errorf("mp4: output box size overflow")
		}
		return n.size, nil
	}
	headerSize, ok := repackHeaderSize(n.payloadSize)
	if !ok {
		return 0, fmt.Errorf("mp4: output box size overflow")
	}
	n.headerSize = headerSize
	n.size, ok = repackAdd(n.payloadSize, headerSize)
	if !ok {
		return 0, fmt.Errorf("mp4: output box size overflow")
	}
	return n.size, nil
}

// assignOffset assigns output offsets top-down.
func (n *repackNode) assignOffset(offset uint64) error {
	n.offset = offset
	if n.kind != repackKindContainer {
		return nil
	}
	pos, ok := repackAdd(offset, n.headerSize)
	if !ok {
		return fmt.Errorf("mp4: output offset overflow")
	}
	for _, child := range n.children {
		if err := child.assignOffset(pos); err != nil {
			return err
		}
		pos, ok = repackAdd(pos, child.size)
		if !ok {
			return fmt.Errorf("mp4: output offset overflow")
		}
	}
	return nil
}

// repackEncodeHeader encodes a canonical header whose size must have come from
// repackHeaderSize.
func repackEncodeHeader(typ BoxType, size, headerSize uint64) ([]byte, error) {
	switch headerSize {
	case SmallHeaderSize:
		if size > repackMaxUint32 {
			return nil, fmt.Errorf("mp4: box %s does not fit in a 32-bit header", typ.String())
		}
		buf := make([]byte, SmallHeaderSize)
		binary.BigEndian.PutUint32(buf, uint32(size))
		copy(buf[4:], typ[:])
		return buf, nil
	case LargeHeaderSize:
		buf := make([]byte, LargeHeaderSize)
		binary.BigEndian.PutUint32(buf, 1)
		copy(buf[4:], typ[:])
		binary.BigEndian.PutUint64(buf[8:], size)
		return buf, nil
	default:
		return nil, fmt.Errorf("mp4: invalid box header size: %d", headerSize)
	}
}

// repackWriteNode streams node n to w, reading source payloads from r.
func repackWriteNode(w io.Writer, n *repackNode, r io.ReadSeeker, buf []byte) error {
	if n.kind == repackKindSource {
		if err := repackSeek(r, n.srcSpan.start); err != nil {
			return err
		}
		return repackCopyN(w, r, n.srcSpan.size(), buf)
	}
	header, err := repackEncodeHeader(n.typ, n.size, n.headerSize)
	if err != nil {
		return err
	}
	if err := repackWriteAll(w, header); err != nil {
		return err
	}
	if n.kind == repackKindContainer {
		for _, child := range n.children {
			if err := repackWriteNode(w, child, r, buf); err != nil {
				return err
			}
		}
		return nil
	}
	if uint64(len(n.payload)) != n.payloadSize {
		return fmt.Errorf("mp4: internal error: payload size mismatch")
	}
	return repackWriteAll(w, n.payload)
}

package mpeg2

import (
	"errors"
	"io"

	"github.com/yapingcat/gomedia/go-codec"
)

// errTSCorruption is returned when the demuxer had to drop one or more
// elementary stream units because of transport level damage (TEI, continuity
// counter gap or adaptation field discontinuity). It is a package singleton so
// reporting it never allocates.
var errTSCorruption = errors.New("mpeg-ts: transport stream corruption detected, damaged frames dropped")

// sectionAssembler collects PSI sections (PAT/PMT) that span several TS
// packets. A section is at most 1024 bytes. The backing array is reused so a
// long running demuxer allocates for it only once.
type sectionAssembler struct {
	buf    []byte
	len    int
	active bool
}

// damRange marks a damaged byte interval inside an assembled PES. A zero
// length range is a damage point (e.g. the position where packets were lost)
// and is considered to hit any frame that contains that offset.
type damRange struct {
	off int
	len int
}

// tsStreamState holds the per elementary-PID reassembly state. All byte
// storage is reused across PES packets; after the first few frames the hot
// path performs no heap allocation at all.
type tsStreamState struct {
	cid TS_STREAM_TYPE

	// continuity counter tracking
	haveCC bool
	lastCC uint8

	// PES currently being assembled (PES header included)
	inPES  bool
	curBuf []byte
	curLen int

	// damage recorded against curBuf coordinates. Damage only occurs on lossy
	// links, so on a compliant stream this slice stays empty and never grows.
	dam []damRange
}

func (st *tsStreamState) append(b []byte) {
	st.curBuf = append(st.curBuf[:st.curLen], b...)
	st.curLen = len(st.curBuf)
}

// markDamaged records the byte range just appended as bad.
func (st *tsStreamState) markDamaged(n int) {
	st.dam = append(st.dam, damRange{off: st.curLen - n, len: n})
}

// TSDemuxer demultiplexes an MPEG transport stream.
//
// The public construction and input interface as well as the frame and packet
// callback signatures are part of the stable API; everything below is internal
// scratch storage that keeps the per packet hot path free of heap allocations.
type TSDemuxer struct {
	// sectionPID is the set of PIDs carrying PSI tables (PID 0 plus PMT PIDs).
	sectionPID map[uint16]bool
	sections   map[uint16]*sectionAssembler
	streams    map[uint16]*tsStreamState

	OnFrame    func(cid TS_STREAM_TYPE, frame []byte, pts uint64, dts uint64)
	OnTSPacket func(pkg *TSPacket)

	// reusable scratch (no per packet allocation)
	rbuf  [2 * TS_PAKCET_SIZE]byte
	nb    int
	pkt   TSPacket
	field Adaptation_field
	pat   Pat
	pmt   Pmt

	corrupted int
	err       error
}

func NewTSDemuxer() *TSDemuxer {
	d := &TSDemuxer{
		sectionPID: make(map[uint16]bool),
		sections:   make(map[uint16]*sectionAssembler),
		streams:    make(map[uint16]*tsStreamState),
	}
	d.sectionPID[uint16(TS_PID_PAT)] = true
	d.sections[uint16(TS_PID_PAT)] = &sectionAssembler{buf: make([]byte, 0, 1024)}
	return d
}

// Input consumes a whole transport stream from r. Compliant streams never
// return an error. A damaged stream returns errTSCorruption after delivering
// every intact frame, but it never panics and never blocks: any byte sequence is
// consumed bounded by the reader.
func (d *TSDemuxer) Input(r io.Reader) error {
	d.corrupted = 0
	d.err = nil
	buf := d.rbuf[:]
	for {
		ok, err := d.fillPacket(r, buf)
		if err != nil {
			if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
				break
			}
			d.flush()
			return err
		}
		if !ok {
			break
		}
		d.processPacket(buf[:TS_PAKCET_SIZE])
		// retain any bytes read past the packet boundary (only happens on resync)
		extra := d.nb - TS_PAKCET_SIZE
		if extra > 0 {
			copy(buf, buf[TS_PAKCET_SIZE:TS_PAKCET_SIZE+extra])
		}
		d.nb = extra
	}
	d.flush()
	if d.corrupted > 0 && d.err == nil {
		d.err = errTSCorruption
	}
	return d.err
}

// fillPacket guarantees that buf[:188] holds one transport packet beginning
// with the 0x47 sync byte. It returns ok=false at a clean end of stream.
func (d *TSDemuxer) fillPacket(r io.Reader, buf []byte) (bool, error) {
	for d.nb < TS_PAKCET_SIZE {
		m, err := io.ReadFull(r, buf[d.nb:TS_PAKCET_SIZE])
		d.nb += m
		if err != nil {
			return false, err
		}
	}
	for buf[0] != 0x47 {
		// discard one byte and pull one fresh byte until sync is recovered
		copy(buf, buf[1:d.nb])
		d.nb--
		if _, err := io.ReadFull(r, buf[d.nb:d.nb+1]); err != nil {
			return false, err
		}
		d.nb++
		if d.nb >= len(buf) {
			d.nb = TS_PAKCET_SIZE
			if buf[0] == 0x47 {
				return true, nil
			}
		}
	}
	return true, nil
}

func (d *TSDemuxer) processPacket(p []byte) {
	hdr := &d.pkt
	*hdr = TSPacket{}
	hdr.Transport_error_indicator = p[1] >> 7
	hdr.Payload_unit_start_indicator = (p[1] >> 6) & 1
	hdr.Transport_priority = (p[1] >> 5) & 1
	hdr.PID = uint16(p[1]&0x1f)<<8 | uint16(p[2])
	hdr.Transport_scrambling_control = p[3] >> 6
	hdr.Adaptation_field_control = (p[3] >> 4) & 3
	hdr.Continuity_counter = p[3] & 0x0f

	pid := hdr.PID
	if pid == uint16(TS_PID_Nil) {
		d.dispatchPacket()
		return
	}

	afc := hdr.Adaptation_field_control
	off := 4
	discontinuity := false
	if afc == 2 || afc == 3 {
		if off < TS_PAKCET_SIZE {
			afLen := int(p[off])
			off++
			// a malformed length must never reach past the packet boundary
			if remain := TS_PAKCET_SIZE - off; afLen > remain {
				afLen = remain
			}
			if afLen > 0 && off < TS_PAKCET_SIZE {
				discontinuity = p[off]&0x80 != 0
				if d.fillAdaptation(p[off:off+afLen], afLen) {
					hdr.Field = &d.field
				}
			}
			off += afLen
			if off > TS_PAKCET_SIZE {
				off = TS_PAKCET_SIZE
			}
		}
	}

	hasPayload := afc == 1 || afc == 3
	switch {
	case d.sectionPID[pid]:
		if hasPayload {
			d.feedSection(pid, hdr.Payload_unit_start_indicator == 1, p[off:TS_PAKCET_SIZE])
		}
	case hasPayload && hdr.Transport_scrambling_control == 0:
		if st := d.streams[pid]; st != nil {
			d.feedES(st, hdr, p[off:TS_PAKCET_SIZE], discontinuity)
		}
	}
	d.dispatchPacket()
}

func (d *TSDemuxer) fillAdaptation(b []byte, afLen int) bool {
	if len(b) < 1 || afLen < 2 {
		return false
	}
	f := &d.field
	*f = Adaptation_field{}
	f.Adaptation_field_length = uint8(afLen - 1)
	f.Discontinuity_indicator = b[0] >> 7
	f.Random_access_indicator = (b[0] >> 6) & 1
	f.Elementary_stream_priority_indicator = (b[0] >> 5) & 1
	f.PCR_flag = (b[0] >> 4) & 1
	f.OPCR_flag = (b[0] >> 3) & 1
	f.Splicing_point_flag = (b[0] >> 2) & 1
	f.Transport_private_data_flag = (b[0] >> 1) & 1
	f.Adaptation_field_extension_flag = b[0] & 1
	return true
}

func (d *TSDemuxer) dispatchPacket() {
	if d.OnTSPacket != nil {
		d.OnTSPacket(&d.pkt)
	}
}

// feedSection accumulates one PSI section across however many TS packets the
// encoder spread it over and parses it once complete.
func (d *TSDemuxer) feedSection(pid uint16, pusi bool, payload []byte) {
	sa := d.sections[pid]
	if sa == nil {
		sa = &sectionAssembler{buf: make([]byte, 0, 1024)}
		d.sections[pid] = sa
	}
	if pusi {
		if len(payload) < 1 {
			return
		}
		pointer := int(payload[0])
		start := 1 + pointer
		if start >= len(payload) {
			sa.active = false
			sa.len = 0
			return
		}
		sa.buf = append(sa.buf[:0], payload[start:]...)
		sa.len = len(sa.buf)
		sa.active = true
	} else if sa.active {
		sa.buf = append(sa.buf, payload...)
		sa.len = len(sa.buf)
	} else {
		return
	}

	if sa.len < 3 {
		return
	}
	sectionLength := int(uint16(sa.buf[1]&0x0f)<<8 | uint16(sa.buf[2]))
	if sectionLength < 1 || sectionLength > 1021 {
		// impossible length: abandon this section and wait for the next start
		sa.active = false
		sa.len = 0
		sa.buf = sa.buf[:0]
		return
	}
	total := 3 + sectionLength
	if sa.len < total {
		return // wait for the remaining packets
	}
	section := sa.buf[:total]
	sa.active = false
	sa.len = 0
	sa.buf = sa.buf[:0]
	d.parseSection(section)
}

func (d *TSDemuxer) parseSection(section []byte) {
	// Pat.Decode/Pmt.Decode walk the section with a BitStream that panics once
	// it reads past the end. A section's own length fields are not trustworthy
	// on arbitrary input, so turn any such fault into a skipped table instead
	// of crashing the whole demuxer. The recover only fires on malformed data;
	// the compliant hot path pays nothing for it.
	defer func() { _ = recover() }()
	bs := codec.NewBitStream(section)
	switch section[0] {
	case uint8(TS_TID_PAS):
		d.pat = Pat{Pmts: d.pat.Pmts[:0]}
		if err := d.pat.Decode(bs); err != nil {
			return
		}
		d.pkt.Payload = &d.pat
		for _, pmt := range d.pat.Pmts {
			if pmt.Program_number == 0 {
				continue
			}
			if !d.sectionPID[pmt.PID] {
				d.sectionPID[pmt.PID] = true
				d.sections[pmt.PID] = &sectionAssembler{buf: make([]byte, 0, 1024)}
			}
		}
	case uint8(TS_TID_PMS):
		d.pmt = Pmt{Streams: d.pmt.Streams[:0]}
		if err := d.pmt.Decode(bs); err != nil {
			return
		}
		d.pkt.Payload = &d.pmt
		for _, ps := range d.pmt.Streams {
			if _, ok := d.streams[ps.Elementary_PID]; !ok {
				d.streams[ps.Elementary_PID] = &tsStreamState{cid: TS_STREAM_TYPE(ps.StreamType)}
			} else {
				d.streams[ps.Elementary_PID].cid = TS_STREAM_TYPE(ps.StreamType)
			}
		}
	}
}

// feedES applies transport level integrity tracking and appends the payload to
// the PES currently being assembled for the elementary PID.
func (d *TSDemuxer) feedES(st *tsStreamState, hdr *TSPacket, payload []byte, discontinuity bool) {
	afc := hdr.Adaptation_field_control
	cc := hdr.Continuity_counter
	bad := hdr.Transport_error_indicator == 1 || discontinuity

	gap := false
	if afc != 2 {
		if st.haveCC && cc != st.lastCC && cc != (st.lastCC+1)&0x0f {
			// One or more packets were lost and the byte stream has a hole. A
			// repeated counter is a legal retransmission and is not a gap.
			gap = true
			d.corrupted++
		}
		st.lastCC = cc
		st.haveCC = true
	}
	if bad {
		d.corrupted++
	}

	if hdr.Payload_unit_start_indicator == 1 {
		// A hole at a PES boundary touches the tail of the PES that just ended
		// as well as the head of the one starting now.
		if gap {
			st.dam = append(st.dam, damRange{off: st.curLen, len: 0})
		}
		d.finishPES(st)
		st.inPES = true
		st.curLen = 0
		st.dam = st.dam[:0]
		if gap {
			st.dam = append(st.dam, damRange{off: 0, len: 0})
		}
	} else if gap && st.inPES {
		st.dam = append(st.dam, damRange{off: st.curLen, len: 0})
	}
	if !st.inPES {
		// bytes before the first PES start, or after an unreadable header
		return
	}

	st.append(payload)
	if bad {
		st.markDamaged(len(payload))
	}
}

// parsePESHeader parses an ISO/IEC 13818-1 PES header and returns the header
// length (including the start code and fixed fields), PTS and DTS. ok is false
// when the buffer does not contain a full, plausible header.
func parsePESHeader(p []byte) (hdrLen int, pts uint64, dts uint64, ok bool) {
	if len(p) < 9 || p[0] != 0x00 || p[1] != 0x00 || p[2] != 0x01 {
		return 0, 0, 0, false
	}
	ptsDtsFlags := p[7] & 0xc0
	headerDataLen := int(p[8])
	hdrLen = 9 + headerDataLen
	if hdrLen > len(p) {
		return 0, 0, 0, false
	}
	if ptsDtsFlags&0x80 != 0 {
		if headerDataLen < 5 {
			return 0, 0, 0, false
		}
		pts = uint64(p[9]&0x0e)<<29 |
			uint64(p[10])<<22 |
			uint64(p[11]&0xfe)<<14 |
			uint64(p[12])<<7 |
			uint64(p[13]>>1)
	}
	if ptsDtsFlags&0x40 != 0 {
		if headerDataLen < 10 {
			return 0, 0, 0, false
		}
		dts = uint64(p[14]&0x0e)<<29 |
			uint64(p[15])<<22 |
			uint64(p[16]&0xfe)<<14 |
			uint64(p[17])<<7 |
			uint64(p[18]>>1)
	} else {
		dts = pts
	}
	return hdrLen, pts, dts, true
}

// finishPES resolves one fully assembled PES. Damage intervals are mapped into
// payload coordinates and every intact frame inside the PES is delivered;
// frames that touch a damaged or missing interval are dropped. No frame content
// is ever synthesized.
func (d *TSDemuxer) finishPES(st *tsStreamState) {
	if !st.inPES {
		return
	}
	st.inPES = false

	hdrLen, pts, dts, ok := parsePESHeader(st.curBuf[:st.curLen])
	if !ok {
		// header itself unreadable: the whole PES is untrustworthy
		st.curLen = 0
		st.dam = st.dam[:0]
		d.corrupted++
		return
	}
	payload := st.curBuf[hdrLen:st.curLen]
	// shift damage intervals from whole-PES coordinates into payload coordinates
	dam := st.dam[:0]
	for _, r := range st.dam {
		off := r.off - hdrLen
		if off < 0 {
			off = 0
		}
		if r.len > 0 && off >= len(payload) {
			continue
		}
		dam = append(dam, damRange{off: off, len: r.len})
	}
	st.dam = dam

	d.emitFrames(st, payload, pts, dts)
	st.curLen = 0
	st.dam = st.dam[:0]
}

func (d *TSDemuxer) flush() {
	for _, st := range d.streams {
		if st.inPES {
			d.finishPES(st)
		}
	}
}

// rangeDamaged reports whether the half open interval [s,e) intersects any
// recorded damage.
func rangeDamaged(dam []damRange, s, e int) bool {
	for _, r := range dam {
		if r.len == 0 {
			if s <= r.off && r.off < e {
				return true
			}
			continue
		}
		if s < r.off+r.len && r.off < e {
			return true
		}
	}
	return false
}

func (d *TSDemuxer) emitFrames(st *tsStreamState, data []byte, pts, dts uint64) {
	if len(data) == 0 || d.OnFrame == nil {
		return
	}
	switch st.cid {
	case TS_STREAM_H264, TS_STREAM_H265:
		d.emitVideoFrames(st, data, pts, dts)
	case TS_STREAM_AAC:
		d.emitAACFrames(st, data, pts, dts)
	default:
		if !rangeDamaged(st.dam, 0, len(data)) {
			d.OnFrame(st.cid, data, pts/90, dts/90)
		}
	}
}

// findStartCodeAt returns the position and length (3 or 4) of the next Annex B
// start code at or after from, or (-1, 0) when none remains. It scans forward
// only, so repeated calls over a buffer are linear.
func findStartCodeAt(b []byte, from int) (int, int) {
	i := from
	for i+2 < len(b) {
		if b[i] == 0 && b[i+1] == 0 {
			if b[i+2] == 1 {
				return i, 3
			}
			if i+3 < len(b) && b[i+2] == 0 && b[i+3] == 1 {
				return i, 4
			}
		}
		i++
	}
	return -1, 0
}

// emitVideoFrames splits a PES payload into access units following the
// H.264/H.265 boundary rules, strips any leading AUD NAL unit and delivers each
// intact access unit as one frame.
func (d *TSDemuxer) emitVideoFrames(st *tsStreamState, data []byte, pts, dts uint64) {
	isH265 := st.cid == TS_STREAM_H265
	n := len(data)
	auStart := 0
	sawVCL := false
	pos := 0

	for pos < n {
		sc, scLen := findStartCodeAt(data, pos)
		if sc < 0 {
			break
		}
		hdrIdx := sc + scLen
		if hdrIdx >= n {
			break
		}
		next, _ := findStartCodeAt(data, hdrIdx)
		nalEnd := n
		if next >= 0 {
			nalEnd = next
		}
		hdr := data[hdrIdx]

		var ntype int
		if isH265 {
			ntype = int((hdr >> 1) & 0x3f)
		} else {
			ntype = int(hdr & 0x1f)
		}
		isAUD := (!isH265 && ntype == int(codec.H264_NAL_AUD)) ||
			(isH265 && ntype == int(codec.H265_NAL_AUD))
		isVCL := (!isH265 && codec.IsH264VCLNaluType(codec.H264_NAL_TYPE(ntype))) ||
			(isH265 && codec.IsH265VCLNaluType(codec.H265_NAL_TYPE(ntype)))
		isParam := (!isH265 && (ntype == int(codec.H264_NAL_SPS) ||
			ntype == int(codec.H264_NAL_PPS) || ntype == int(codec.H264_NAL_SEI))) ||
			(isH265 && (ntype == int(codec.H265_NAL_VPS) ||
				ntype == int(codec.H265_NAL_SPS) || ntype == int(codec.H265_NAL_PPS) ||
				ntype == int(codec.H265_NAL_SEI)))

		newAU := false
		switch {
		case isAUD:
			newAU = sc > auStart
		case isVCL:
			if sawVCL {
				// first_mb_in_slice == 0 marks the first slice of a new picture.
				// In H.264 that Exp-Golomb field starts in the byte after the one
				// byte NAL header; in H.265 it follows the two byte NAL header.
				mbByteIdx := hdrIdx + 1
				if isH265 {
					mbByteIdx = hdrIdx + 2
				}
				if mbByteIdx < n && data[mbByteIdx]&0x80 != 0 {
					newAU = true
				}
			} else {
				sawVCL = true
			}
		case isParam && sawVCL:
			newAU = true
		}

		if newAU {
			d.emitAccessUnit(st, data, auStart, sc, pts, dts, isH265)
			auStart = sc
			sawVCL = isVCL
		}
		pos = nalEnd
	}
	if auStart < n {
		d.emitAccessUnit(st, data, auStart, n, pts, dts, isH265)
	}
}

// emitAccessUnit delivers one access unit (data[start:end]) after removing a
// leading AUD NAL unit, unless any of its bytes are damaged. All offsets are
// indices into the PES payload, which is the same coordinate system as the
// stream's damage ranges.
func (d *TSDemuxer) emitAccessUnit(st *tsStreamState, data []byte, start, end int, pts, dts uint64, isH265 bool) {
	au := data[start:end]
	off := 0
	sc, scLen := findStartCodeAt(au, 0)
	if sc == 0 {
		hdr := au[scLen]
		ntype := int(hdr & 0x1f)
		if isH265 {
			ntype = int((hdr >> 1) & 0x3f)
		}
		isAUD := (!isH265 && ntype == int(codec.H264_NAL_AUD)) ||
			(isH265 && ntype == int(codec.H265_NAL_AUD))
		if isAUD {
			next, _ := findStartCodeAt(au, scLen)
			if next <= 0 {
				return // access unit contained only an AUD
			}
			off = next
		}
	}
	frameStart := start + off
	if frameStart >= end {
		return
	}
	if rangeDamaged(st.dam, frameStart, end) {
		return
	}
	d.OnFrame(st.cid, data[frameStart:end], pts/90, dts/90)
}

// emitAACFrames walks ADTS frames inside a PES payload, resynchronizing over any
// non ADTS filler bytes. Only frames with a valid header, an in-bounds length
// and no damaged bytes are delivered.
func (d *TSDemuxer) emitAACFrames(st *tsStreamState, data []byte, pts, dts uint64) {
	const maxADTSFrame = 8192
	pos := 0
	n := len(data)
	for pos+7 <= n {
		if data[pos] != 0xFF || data[pos+1]&0xF0 != 0xF0 {
			pos++
			continue
		}
		layer := (data[pos+1] >> 1) & 0x03
		sfi := (data[pos+2] >> 2) & 0x0f
		channel := ((data[pos+2] & 0x01) << 2) | (data[pos+3] >> 6)
		frameLen := int(data[pos+3]&0x03)<<11 | int(data[pos+4])<<3 | int(data[pos+5]>>5)
		if layer != 0 || sfi >= 13 || channel == 0 || frameLen < 7 ||
			frameLen > maxADTSFrame || pos+frameLen > n {
			pos++
			continue
		}
		if !rangeDamaged(st.dam, pos, pos+frameLen) {
			d.OnFrame(st.cid, data[pos:pos+frameLen], pts/90, dts/90)
		}
		pos += frameLen
	}
}

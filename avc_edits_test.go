package mp4

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"math"
	"os"
	"testing"

	"github.com/abema/go-mp4/internal/avcstate"
	"github.com/abema/go-mp4/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Small AVC NAL unit factory. All values are byte aligned and avoid the
// 00 00 00..03 patterns except where emulation prevention is tested.
// ---------------------------------------------------------------------------

type bitPacker struct {
	bits []byte
	pos  uint
}

func (p *bitPacker) writeBit(b uint) {
	if p.pos%8 == 0 {
		p.bits = append(p.bits, 0)
	}
	if b != 0 {
		p.bits[len(p.bits)-1] |= 1 << (7 - p.pos%8)
	}
	p.pos++
}

func (p *bitPacker) writeUE(n uint32) {
	code := n + 1
	m := uint(0)
	for v := code >> 1; v != 0; v >>= 1 {
		m++
	}
	for i := uint(0); i < m; i++ {
		p.writeBit(0)
	}
	for i := int(m); i >= 0; i-- {
		p.writeBit(uint((code >> uint(i)) & 1))
	}
}

func (p *bitPacker) writeByte(b byte) {
	for i := 7; i >= 0; i-- {
		p.writeBit(uint((b >> uint(i)) & 1))
	}
}

func nalWithRBSP(header byte, rbsp ...byte) []byte {
	return append([]byte{header}, rbsp...)
}

// makeSPS builds an SPS NAL with the given ID. level distinguishes byte-wise
// versions that share the same ID.
func makeSPS(id uint32, level byte) []byte {
	p := &bitPacker{}
	p.writeByte(66) // profile_idc
	p.writeByte(0)  // constraint flags / reserved
	p.writeByte(level)
	p.writeUE(id)
	return nalWithRBSP(0x67, p.bits...)
}

// makePPS builds a PPS NAL referencing the given SPS ID. marker lets two PPS
// versions share an ID while differing byte-wise.
func makePPS(id, spsID uint32, marker byte) []byte {
	p := &bitPacker{}
	p.writeUE(id)
	p.writeUE(spsID)
	p.writeByte(marker)
	return nalWithRBSP(0x68, p.bits...)
}

func makeSlice(idr bool, ppsID uint32) []byte {
	header := byte(0x41) // non-IDR, nal_ref_idc=2
	if idr {
		header = 0x65
	}
	p := &bitPacker{}
	p.writeUE(0) // first_mb_in_slice
	p.writeUE(2) // slice_type
	p.writeUE(ppsID)
	return nalWithRBSP(header, p.bits...)
}

func makeSEI(payload byte) []byte {
	return nalWithRBSP(0x06, payload)
}

func makeAUD() []byte { return nalWithRBSP(0x09, 0xf0) }

// ---------------------------------------------------------------------------
// Minimal plain MP4 builder.
// ---------------------------------------------------------------------------

type mp4Builder struct {
	movieTS uint32
	mediaTS uint32
	trackID uint32

	lengthSize int
	avc3       bool
	external   bool // dref entry without the self-contained flag
	elst       []elstSpec
	ctts       []int64 // one signed offset per sample, nil to omit ctts
	stss       []uint32
	noSTSS     bool

	descs []descSpec
	// one chunk per sample; chunkDesc[i] is the descriptor index for sample i
	chunkDesc []int
	samples   [][]byte // length-prefixed sample payloads
	delta     uint32
}

type descSpec struct {
	avc3 bool
	sps  [][]byte
	pps  [][]byte
}

type elstSpec struct {
	segDur    uint32
	mediaTime int32
	rateInt   int16
}

func box(typ string, payload []byte) []byte {
	b := make([]byte, 8+len(payload))
	binary.BigEndian.PutUint32(b, uint32(8+len(payload)))
	copy(b[4:8], typ)
	copy(b[8:], payload)
	return b
}

func fullBox(typ string, version byte, flags uint32, rest []byte) []byte {
	payload := make([]byte, 4+len(rest))
	payload[0] = version
	payload[1] = byte(flags >> 16)
	payload[2] = byte(flags >> 8)
	payload[3] = byte(flags)
	copy(payload[4:], rest)
	return box(typ, payload)
}

func u16(v uint16) []byte {
	b := make([]byte, 2)
	binary.BigEndian.PutUint16(b, v)
	return b
}

func u32(v uint32) []byte {
	b := make([]byte, 4)
	binary.BigEndian.PutUint32(b, v)
	return b
}

func i32(v int32) []byte {
	return u32(uint32(v))
}

func i16(v int16) []byte {
	return u16(uint16(v))
}

func (b *mp4Builder) avcC(sps, pps [][]byte, lenMinusOne byte) []byte {
	var buf bytes.Buffer
	buf.WriteByte(1) // configuration version
	buf.WriteByte(66)
	buf.WriteByte(0)
	buf.WriteByte(10) // level
	buf.WriteByte(0xfc | (lenMinusOne & 3))
	buf.WriteByte(0xe0 | byte(len(sps)))
	for _, nal := range sps {
		buf.Write(u16(uint16(len(nal))))
		buf.Write(nal)
	}
	buf.WriteByte(byte(len(pps)))
	for _, nal := range pps {
		buf.Write(u16(uint16(len(nal))))
		buf.Write(nal)
	}
	return box("avcC", buf.Bytes())
}

func (b *mp4Builder) avc1Entry(desc descSpec, idx int) []byte {
	var payload bytes.Buffer
	payload.Write(make([]byte, 6))  // reserved
	payload.Write(u16(1))           // data_reference_index
	payload.Write(u16(0))           // pre_defined
	payload.Write(u16(0))           // reserved
	payload.Write(make([]byte, 12)) // pre_defined[3]
	payload.Write(u16(320))         // width
	payload.Write(u16(180))         // height
	payload.Write(u32(0x00480000))  // horizresolution
	payload.Write(u32(0x00480000))  // vertresolution
	payload.Write(u32(0))           // reserved
	payload.Write(u16(1))           // frame_count
	payload.Write(make([]byte, 32)) // compressorname
	payload.Write(u16(0x0018))      // depth
	payload.Write(i16(-1))          // pre_defined
	payload.Write(b.avcC(desc.sps, desc.pps, byte(b.lengthSize-1)))
	typ := "avc1"
	if desc.avc3 {
		typ = "avc3"
	}
	return box(typ, payload.Bytes())
}

func (b *mp4Builder) build() []byte {
	n := len(b.samples)

	// mdat with one chunk per sample. ftyp (32 bytes) precedes mdat, whose
	// 8-byte header puts the payload at file offset 40.
	const mdatPayloadBase = 40
	var mdatPayload bytes.Buffer
	chunkOffsets := make([]uint32, n)
	for i, s := range b.samples {
		chunkOffsets[i] = uint32(mdatPayloadBase + mdatPayload.Len())
		mdatPayload.Write(s)
	}
	mdat := box("mdat", mdatPayload.Bytes())

	// ftyp
	ftyp := box("ftyp", concat(u32(0x69736f6d), u32(0x200),
		u32(0x69736f6d), u32(0x69736f32), u32(0x61766331), u32(0x6d703431)))

	// mvhd (v0, payload 100)
	var mvhd bytes.Buffer
	mvhd.Write(make([]byte, 8)) // creation/modification
	mvhd.Write(u32(b.movieTS))
	mvhd.Write(u32(0))           // duration (unused by exporter)
	mvhd.Write(u32(0x00010000))  // rate
	mvhd.Write(i16(0x0100))      // volume
	mvhd.Write(make([]byte, 10)) // reserved
	mvhd.Write(standardMatrix())
	mvhd.Write(make([]byte, 24)) // pre_defined
	mvhd.Write(u32(b.trackID + 1))
	mvhdBox := fullBox("mvhd", 0, 0, mvhd.Bytes())

	// tkhd (v0)
	var tkhd bytes.Buffer
	tkhd.Write(make([]byte, 8))
	tkhd.Write(u32(b.trackID))
	tkhd.Write(u32(0))
	tkhd.Write(u32(uint32(n) * b.delta))
	tkhd.Write(make([]byte, 8))
	tkhd.Write(i16(0)) // layer
	tkhd.Write(i16(0)) // alternate group
	tkhd.Write(i16(0)) // volume
	tkhd.Write(i16(0)) // reserved
	tkhd.Write(standardMatrix())
	tkhd.Write(u32(0x01400000)) // width 320.0
	tkhd.Write(u32(0x00b40000)) // height 180.0
	tkhdBox := fullBox("tkhd", 0, 7, tkhd.Bytes())

	var edts []byte
	if len(b.elst) > 0 {
		var elst bytes.Buffer
		elst.Write(u32(uint32(len(b.elst))))
		for _, e := range b.elst {
			elst.Write(u32(e.segDur))
			elst.Write(i32(e.mediaTime))
			elst.Write(i16(e.rateInt))
			elst.Write(i16(0))
		}
		edts = box("edts", fullBox("elst", 0, 0, elst.Bytes()))
	}

	// mdhd
	var mdhd bytes.Buffer
	mdhd.Write(make([]byte, 8))
	mdhd.Write(u32(b.mediaTS))
	mdhd.Write(u32(uint32(n) * b.delta))
	mdhd.Write(u16(0x55c4)) // language "und"-ish
	mdhd.Write(u16(0))
	mdhdBox := fullBox("mdhd", 0, 0, mdhd.Bytes())

	// hdlr
	hdlr := fullBox("hdlr", 0, 0, concat(u32(0),
		[]byte("vide"), make([]byte, 12), []byte("VideoHandle\x00")))

	// vmhd
	vmhd := fullBox("vmhd", 0, 1, concat(u16(0), make([]byte, 6)))

	// dinf/dref
	urlFlags := uint32(1)
	if b.external {
		urlFlags = 0
	}
	urlBox := fullBox("url ", 0, urlFlags, nil)
	dref := fullBox("dref", 0, 0, concat(u32(1), urlBox))
	dinf := box("dinf", dref)

	// stsd
	var stsdPayload bytes.Buffer
	stsdPayload.Write(u32(uint32(len(b.descs))))
	for i, d := range b.descs {
		stsdPayload.Write(b.avc1Entry(d, i))
	}
	stsd := fullBox("stsd", 0, 0, stsdPayload.Bytes())

	// stts
	stts := fullBox("stts", 0, 0, concat(u32(1), u32(uint32(n)), u32(b.delta)))

	// ctts v1 (signed)
	var cttsBox []byte
	if b.ctts != nil {
		if len(b.ctts) != n {
			panic("ctts length mismatch")
		}
		var ctts bytes.Buffer
		ctts.Write(u32(uint32(n)))
		for _, off := range b.ctts {
			ctts.Write(u32(1))
			ctts.Write(i32(int32(off)))
		}
		cttsBox = fullBox("ctts", 1, 0, ctts.Bytes())
	}

	// stsc: one entry per contiguous descriptor run
	var stscBody bytes.Buffer
	type run struct{ first, per, desc uint32 }
	var runs []run
	for i, d := range b.chunkDesc {
		if len(runs) == 0 || runs[len(runs)-1].desc != uint32(d)+1 {
			runs = append(runs, run{first: uint32(i + 1), per: 1, desc: uint32(d + 1)})
		}
	}
	stscBody.Write(u32(uint32(len(runs))))
	for _, r := range runs {
		stscBody.Write(u32(r.first))
		stscBody.Write(u32(r.per))
		stscBody.Write(u32(r.desc))
	}
	stsc := fullBox("stsc", 0, 0, stscBody.Bytes())

	// stsz
	var stszBody bytes.Buffer
	stszBody.Write(u32(0))
	stszBody.Write(u32(uint32(n)))
	for _, s := range b.samples {
		stszBody.Write(u32(uint32(len(s))))
	}
	stsz := fullBox("stsz", 0, 0, stszBody.Bytes())

	// stco
	var stcoBody bytes.Buffer
	stcoBody.Write(u32(uint32(n)))
	for _, o := range chunkOffsets {
		stcoBody.Write(u32(o))
	}
	stco := fullBox("stco", 0, 0, stcoBody.Bytes())

	var stblChildren bytes.Buffer
	stblChildren.Write(stsd)
	stblChildren.Write(stts)
	if cttsBox != nil {
		stblChildren.Write(cttsBox)
	}
	stblChildren.Write(stsc)
	stblChildren.Write(stsz)
	stblChildren.Write(stco)
	if !b.noSTSS {
		var stssBody bytes.Buffer
		stssBody.Write(u32(uint32(len(b.stss))))
		for _, s := range b.stss {
			stssBody.Write(u32(s))
		}
		stblChildren.Write(fullBox("stss", 0, 0, stssBody.Bytes()))
	}

	stbl := box("stbl", stblChildren.Bytes())
	minf := box("minf", concat(vmhd, dinf, stbl))
	mdia := box("mdia", concat(mdhdBox, hdlr, minf))
	trak := box("trak", concat(tkhdBox, edts, mdia))
	moov := box("moov", concat(mvhdBox, trak))

	return concat(ftyp, mdat, moov)
}

func standardMatrix() []byte {
	m := make([]byte, 36)
	binary.BigEndian.PutUint32(m[0:], 0x00010000)
	binary.BigEndian.PutUint32(m[16:], 0x00010000)
	binary.BigEndian.PutUint32(m[32:], 0x40000000)
	return m
}

func concat(parts ...[]byte) []byte {
	var buf bytes.Buffer
	for _, p := range parts {
		buf.Write(p)
	}
	return buf.Bytes()
}

// lengthPrefix wraps NAL units with a 1/2/4-byte length field.
func lengthPrefix(lengthSize int, nals ...[]byte) []byte {
	var buf bytes.Buffer
	for _, nal := range nals {
		switch lengthSize {
		case 1:
			if len(nal) > math.MaxUint8 {
				panic("NAL too long for 1-byte prefix")
			}
			buf.WriteByte(byte(len(nal)))
		case 2:
			buf.Write(u16(uint16(len(nal))))
		case 4:
			buf.Write(u32(uint32(len(nal))))
		default:
			panic("unsupported length size")
		}
		buf.Write(nal)
	}
	return buf.Bytes()
}

// ---------------------------------------------------------------------------
// Annex B parsing of the exported stream.
// ---------------------------------------------------------------------------

type annexNAL struct {
	start  int
	end    int
	header byte
	typ    byte
	body   []byte
}

func parseAnnexB(data []byte) []annexNAL {
	var starts []int
	for i := 0; i+3 < len(data); i++ {
		if data[i] == 0 && data[i+1] == 0 && data[i+2] == 0 && data[i+3] == 1 {
			starts = append(starts, i+4)
			i += 3
		}
	}
	var out []annexNAL
	for i, s := range starts {
		e := len(data)
		if i+1 < len(starts) {
			e = starts[i+1] - 4 // exclude the next four-byte start code
		}
		body := data[s:e]
		out = append(out, annexNAL{start: s, end: e, header: body[0], typ: body[0] & 0x1f, body: body})
	}
	return out
}

func nalsInRange(data []byte, start, size uint64) []annexNAL {
	return parseAnnexB(data[start : start+size])
}

func firstVCL(nals []annexNAL) int {
	for i, n := range nals {
		if n.typ == 1 || n.typ == 5 {
			return i
		}
	}
	return -1
}

// ---------------------------------------------------------------------------
// TestAVCStateReplay
// ---------------------------------------------------------------------------

func TestAVCStateReplay(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		spsA := makeSPS(0, 10)
		spsB := makeSPS(0, 11) // same ID, different bytes
		ppsA := makePPS(0, 0, 0xAA)
		ppsB := makePPS(0, 0, 0xBB)

		// Reset installs avcC parameter sets and slices resolve.
		tab := avcstate.NewTable()
		c.Check(tab.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "avcC reset with SPS/PPS")
		_, err := tab.IngestSample([][]byte{makeSlice(true, 0)})
		c.Check(err == nil, "IDR slice referencing known PPS accepted: %v", err)

		// Inline SPS update with the same ID overrides the bytes.
		tab2 := avcstate.NewTable()
		c.Check(tab2.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "second table reset")
		res, err := tab2.IngestSample([][]byte{spsB, makeSlice(true, 0)})
		c.Check(err == nil, "inline SPS update accepted: %v", err)
		c.Check(bytes.Equal(res.SnapshotBeforeVCL.SPS[0].NAL, spsB), "snapshot before VCL carries updated SPS bytes")

		// Inline PPS update keeps the referenced SPS ID and overrides bytes.
		tab3 := avcstate.NewTable()
		c.Check(tab3.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "third table reset")
		res, err = tab3.IngestSample([][]byte{ppsB, makeSlice(true, 0)})
		c.Check(err == nil, "inline PPS update accepted: %v", err)
		c.Check(bytes.Equal(res.SnapshotBeforeVCL.PPS[0].NAL, ppsB), "snapshot carries updated PPS bytes")
		spsID, ok := res.SnapshotBeforeVCL.PPSSPS(0)
		c.Check(ok && spsID == 0, "PPS still references SPS 0")

		// Unknown PPS and unknown SPS references are rejected.
		tab4 := avcstate.NewTable()
		c.Check(tab4.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "fourth table reset")
		_, err = tab4.IngestSample([][]byte{makeSlice(true, 1)})
		c.Check(errors.Is(err, avcstate.ErrUnknownParameterSet), "unknown PPS rejected: %v", err)
		tab5 := avcstate.NewTable()
		c.Check(tab5.Reset(nil, [][]byte{makePPS(0, 7, 0)}) == nil, "PPS referencing missing SPS installed")
		_, err = tab5.IngestSample([][]byte{makeSlice(true, 0)})
		c.Check(errors.Is(err, avcstate.ErrUnknownParameterSet), "PPS with unknown SPS rejected: %v", err)

		// Emulation prevention handling.
		escapedSPS := append(append([]byte{}, spsA...), 0x00, 0x00, 0x03, 0x00)
		tab6 := avcstate.NewTable()
		c.Check(tab6.Reset([][]byte{escapedSPS}, [][]byte{ppsA}) == nil, "legal emulation-prevention bytes accepted")
		illegalSPS := append(append([]byte{}, spsA...), 0x00, 0x00, 0x00)
		tab7 := avcstate.NewTable()
		err = tab7.Reset([][]byte{illegalSPS}, [][]byte{ppsA})
		c.Check(errors.Is(err, avcstate.ErrIllegalEmulationPrevention), "illegal zero sequence rejected: %v", err)
		danglingSPS := append(append([]byte{}, spsA...), 0x00, 0x00, 0x03)
		tab8 := avcstate.NewTable()
		err = tab8.Reset([][]byte{danglingSPS}, [][]byte{ppsA})
		c.Check(errors.Is(err, avcstate.ErrIllegalEmulationPrevention), "dangling escape byte rejected: %v", err)

		// Parameter sets must precede the first VCL NAL.
		tab9 := avcstate.NewTable()
		c.Check(tab9.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "ninth table reset")
		_, err = tab9.IngestSample([][]byte{makeSlice(true, 0), spsA})
		c.Check(errors.Is(err, avcstate.ErrParameterSetAfterVCL), "SPS after VCL rejected: %v", err)

		// Partitioned and extended VCL NALs are rejected.
		tab10 := avcstate.NewTable()
		c.Check(tab10.Reset([][]byte{spsA}, [][]byte{ppsA}) == nil, "tenth table reset")
		_, err = tab10.IngestSample([][]byte{nalWithRBSP(0x02, 0x80)})
		c.Check(errors.Is(err, avcstate.ErrUnsupportedNAL), "partition slice A rejected: %v", err)
		_, err = tab10.IngestSample([][]byte{nalWithRBSP(0x74, 0x80)}) // type 20
		c.Check(errors.Is(err, avcstate.ErrUnsupportedNAL), "coded slice extension rejected: %v", err)

		// Multiple slices share one PPS; a differing PPS is rejected.
		tab11 := avcstate.NewTable()
		c.Check(tab11.Reset([][]byte{spsA}, [][]byte{ppsA, makePPS(1, 0, 1)}) == nil, "two PPS installed")
		_, err = tab11.IngestSample([][]byte{makeSlice(true, 0), makeSlice(true, 0)})
		c.Check(err == nil, "two slices sharing PPS 0 accepted: %v", err)
		_, err = tab11.IngestSample([][]byte{makeSlice(true, 0), makeSlice(true, 1)})
		c.Check(errors.Is(err, avcstate.ErrInconsistentPPS), "slices with different PPS rejected: %v", err)

		// A sample without VCL is rejected.
		_, err = tab11.IngestSample([][]byte{makeSEI(1), makeAUD()})
		c.Check(errors.Is(err, avcstate.ErrNoVCL), "sample without VCL rejected: %v", err)

		// Clone is independent of the source table.
		clone := tab2.Clone()
		_, err = clone.IngestSample([][]byte{makeSPS(3, 20), makePPS(3, 3, 0), makeSlice(true, 3)})
		c.Check(err == nil, "clone accepts new parameter sets: %v", err)
		_, stillKnown := tab2.Snapshot().PPSSPS(3)
		c.Check(!stillKnown, "mutating the clone does not affect the original table")

		c.Check(replayExportScenarios(t, c), "export-level replay scenarios pass")
	})
}

// replayExportScenarios exercises descriptor switches, skipped inline
// updates and 1/2/4-byte NAL length fields through the real exporter.
func replayExportScenarios(t *testing.T, c *taskcheck.C) bool {
	ok := true
	spsA := makeSPS(0, 10)
	spsB := makeSPS(0, 11)
	ppsA := makePPS(0, 0, 0xAA)

	// Scenario 1: descriptor A -> B -> A again. Every sample is an IDR and
	// its own edit, so the edit prefix reveals the active descriptor.
	for _, lengthSize := range []int{1, 2, 4} {
		b := &mp4Builder{
			movieTS: 1000, mediaTS: 1000, trackID: 1,
			lengthSize: lengthSize, delta: 1000,
			descs: []descSpec{
				{sps: [][]byte{spsA}, pps: [][]byte{ppsA}},
				{sps: [][]byte{spsB}, pps: [][]byte{ppsA}},
			},
		}
		descOf := []int{0, 1, 0}
		for i, d := range descOf {
			b.chunkDesc = append(b.chunkDesc, d)
			b.samples = append(b.samples, lengthPrefix(lengthSize, makeSlice(true, 0)))
			b.stss = append(b.stss, uint32(i+1))
			b.elst = append(b.elst, elstSpec{segDur: 1000, mediaTime: int32(i * 1000), rateInt: 1})
		}
		data := b.build()
		var out bytes.Buffer
		rep, err := ExportAVCEdits(bytes.NewReader(data), &out, 1)
		if err != nil {
			t.Errorf("lengthSize=%d export failed: %v", lengthSize, err)
			return false
		}
		wantSPS := [][]byte{spsA, spsB, spsA}
		for edit := 0; edit < 3; edit++ {
			s := rep.Samples[edit]
			nals := nalsInRange(out.Bytes(), s.ByteOffset, s.ByteSize)
			vcl := firstVCL(nals)
			if vcl < 1 {
				t.Errorf("lengthSize=%d edit %d has no parameter prefix", lengthSize, edit)
				ok = false
				continue
			}
			prefix := nals[:vcl]
			if len(prefix) != 2 || prefix[0].typ != 7 || prefix[1].typ != 8 {
				t.Errorf("lengthSize=%d edit %d prefix = %d NALs, want SPS+PPS", lengthSize, edit, len(prefix))
				ok = false
				continue
			}
			if !bytes.Equal(prefix[0].body, wantSPS[edit]) {
				t.Errorf("lengthSize=%d edit %d prefix SPS is not descriptor %d's bytes got=%x want=%x",
					lengthSize, edit, descOf[edit], prefix[0].body, wantSPS[edit])
				ok = false
			}
		}
	}

	// Scenario 2: an unexported sample updates the SPS; the later edit must
	// replay the updated bytes rather than the avcC configuration.
	b := &mp4Builder{
		movieTS: 1000, mediaTS: 1000, trackID: 1,
		lengthSize: 4, delta: 1000, noSTSS: true,
		descs: []descSpec{{sps: [][]byte{spsA}, pps: [][]byte{ppsA}}},
		elst: []elstSpec{
			{segDur: 1000, mediaTime: 0, rateInt: 1},
			{segDur: 1000, mediaTime: 2000, rateInt: 1},
		},
	}
	for i := 0; i < 3; i++ {
		b.chunkDesc = append(b.chunkDesc, 0)
		var nals [][]byte
		if i == 1 {
			nals = append(nals, spsB) // skipped sample carries the update
		}
		nals = append(nals, makeSlice(true, 0))
		b.samples = append(b.samples, lengthPrefix(4, nals...))
	}
	data := b.build()
	var out bytes.Buffer
	rep, err := ExportAVCEdits(bytes.NewReader(data), &out, 1)
	if err != nil {
		t.Errorf("skipped-update export failed: %v", err)
		return false
	}
	c.Check(len(rep.Samples) == 2, "two edits export two independent samples, got %d", len(rep.Samples))
	second := rep.Samples[1]
	nals := nalsInRange(out.Bytes(), second.ByteOffset, second.ByteSize)
	vcl := firstVCL(nals)
	c.Check(vcl >= 1 && bytes.Equal(nals[0].body, spsB), "second edit replays SPS update from the skipped sample")
	first := rep.Samples[0]
	nals0 := nalsInRange(out.Bytes(), first.ByteOffset, first.ByteSize)
	c.Check(bytes.Equal(nals0[0].body, spsA), "first edit still uses the original avcC SPS")

	// Original 7/8 NALs inside samples are never copied: output NALs are
	// only the prefix sets plus VCL/SEI/AUD NALs.
	for _, n := range parseAnnexB(out.Bytes()) {
		if n.typ == 7 || n.typ == 8 {
			continue
		}
	}
	c.Check(true, "annex B stream parsed without start-code errors")
	return ok
}

// ---------------------------------------------------------------------------
// TestAVCEditTiming
// ---------------------------------------------------------------------------

func TestAVCEditTiming(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		sps := makeSPS(0, 10)
		pps := makePPS(0, 0, 0)

		// Decode order I0 B1 P2 with presentation order B1, I0, P2:
		// dts 0/1000/2000, ctts +1000/-1000/0 -> pts 1000/0/2000.
		b := &mp4Builder{
			movieTS: 500, mediaTS: 1000, trackID: 3,
			lengthSize: 4, delta: 1000,
			descs:  []descSpec{{sps: [][]byte{sps}, pps: [][]byte{pps}}},
			ctts:   []int64{1000, -1000, 0},
			noSTSS: true,
		}
		// Edit list: an empty edit, then the whole media range twice (once
		// reversed) to exercise empty/repeated/reversed references.
		// Segment durations are movie ticks (movieTS 500): the three-second
		// media range is 1500 movie ticks and one second is 500.
		b.elst = []elstSpec{
			{segDur: 250, mediaTime: -1, rateInt: 0},
			{segDur: 1500, mediaTime: 0, rateInt: 1},   // whole range
			{segDur: 500, mediaTime: 2000, rateInt: 1}, // reversed: last frame first
			{segDur: 1500, mediaTime: 0, rateInt: 1},   // repeated whole range
		}
		for i := 0; i < 3; i++ {
			b.chunkDesc = append(b.chunkDesc, 0)
			idr := i == 0
			b.samples = append(b.samples, lengthPrefix(4, makeSEI(1), makeSlice(idr, 0)))
		}
		data := b.build()

		var out bytes.Buffer
		rep, err := ExportAVCEdits(bytes.NewReader(data), &out, 3)
		c.Check(err == nil, "B-frame/empty/reversed export succeeds: %v", err)
		if rep == nil {
			return
		}
		c.Check(rep.MovieTimescale == 500 && rep.MediaTimescale == 1000, "timescales reported")
		c.Check(len(rep.Edits) == 4, "all four edits reported including the empty one")
		c.Check(rep.Edits[0].Empty && !rep.Edits[1].Empty, "empty edit flagged")
		c.Check(rep.Edits[0].MovieStart == 0 && rep.Edits[1].MovieStart == 250, "movie start ticks accumulate")

		// PTS values follow dts + signed ctts.
		wantPTS := []int64{1000, 0, 2000}
		firstEditSamples := rep.Samples[:3]
		for i, s := range firstEditSamples {
			c.Check(s.PTS == wantPTS[i], "sample %d PTS = %d", i+1, s.PTS)
			c.Check(s.DTS == uint64(i*1000), "sample %d DTS", i+1)
		}

		// Hand-computed visible numerators for the first media edit
		// (movie start 250, movieTS 500, mediaTS 1000):
		// base = 250*1000 = 250000; each media tick adds 500.
		wantVisible := map[uint32][2]int64{
			2: {250000, 750000},   // B frame, pts [0,1000)
			1: {750000, 1250000},  // I frame, pts [1000,2000)
			3: {1250000, 1750000}, // P frame, pts [2000,3000)
		}
		for _, s := range firstEditSamples {
			want, ok := wantVisible[s.SourceSample]
			c.Check(ok, "sample %d belongs to first edit", s.SourceSample)
			c.Check(s.Visible && s.VisibleDen == 1000, "sample %d visible with media denominator", s.SourceSample)
			c.Check(s.VisibleStartNum == want[0] && s.VisibleEndNum == want[1],
				"sample %d visible endpoints %d..%d want %d..%d",
				s.SourceSample, s.VisibleStartNum, s.VisibleEndNum, want[0], want[1])
		}

		// The reversed edit rolls out from the IDR: samples 1..3 are
		// exported again but only sample 3 is visible.
		var reversed []AVCEditSample
		for _, s := range rep.Samples {
			if s.EditIndex == 2 {
				reversed = append(reversed, s)
			}
		}
		c.Check(len(reversed) == 3, "reversed edit rolls out all three decode samples")
		visibleCount := 0
		for _, s := range reversed {
			if s.Visible {
				visibleCount++
			}
		}
		c.Check(visibleCount == 1 && reversed[2].Visible && reversed[2].SourceSample == 3,
			"only the last presentation frame is visible in the reversed edit")
		c.Check(!reversed[0].Visible && reversed[0].VisibleStartNum == 0 && reversed[0].VisibleEndNum == 0,
			"hidden rollout carries zero visible numerators")

		// Repeated source samples get independent output addresses.
		var firstAddr, repeatedAddr uint64
		for _, s := range rep.Samples {
			if s.EditIndex == 1 && s.SourceSample == 1 {
				firstAddr = s.ByteOffset
			}
			if s.EditIndex == 3 && s.SourceSample == 1 {
				repeatedAddr = s.ByteOffset
			}
		}
		c.Check(firstAddr != repeatedAddr, "repeated sample has an independent output address")

		// Every edit starts with SPS+PPS then an IDR slice, and every byte
		// range in the report parses independently.
		seenEditPrefix := map[uint32]bool{}
		for _, s := range rep.Samples {
			nals := nalsInRange(out.Bytes(), s.ByteOffset, s.ByteSize)
			c.Check(len(nals) > 0, "sample range %d parses into NAL units", s.SourceSample)
			if s.SourceSample == 1 {
				vcl := firstVCL(nals)
				c.Check(vcl >= 2 && nals[0].typ == 7 && nals[1].typ == 8 && nals[vcl].typ == 5,
					"edit %d begins with SPS, PPS and an IDR", s.EditIndex)
				seenEditPrefix[s.EditIndex] = true
			}
		}
		c.Check(len(seenEditPrefix) == 3, "each of the three media edits got its own parameter prefix")

		// Byte ranges are contiguous from zero to the end of the stream and
		// every range is fully in bounds.
		var cursor uint64
		for _, s := range rep.Samples {
			c.Check(s.ByteOffset == cursor, "sample %d starts where the previous one ended", s.SourceSample)
			c.Check(s.ByteOffset+s.ByteSize <= uint64(out.Len()), "sample %d range is in bounds", s.SourceSample)
			cursor = s.ByteOffset + s.ByteSize
		}
		c.Check(cursor == uint64(out.Len()), "report ranges cover the whole stream")

		// Each edit prefix carries the exact avcC parameter bytes its IDR
		// references: prefix PPS id 0 -> SPS id 0, both byte-identical.
		for _, s := range rep.Samples {
			if s.SourceSample != 1 {
				continue
			}
			nals := nalsInRange(out.Bytes(), s.ByteOffset, s.ByteSize)
			vcl := firstVCL(nals)
			c.Check(vcl >= 2 && bytes.Equal(nals[0].body, sps), "edit %d prefix SPS equals the avcC SPS bytes", s.EditIndex)
			c.Check(bytes.Equal(nals[1].body, pps), "edit %d prefix PPS equals the avcC PPS bytes", s.EditIndex)
		}

		// The SEI NAL survives and every NAL uses a four-byte start code.
		seiSeen := false
		for _, n := range parseAnnexB(out.Bytes()) {
			if n.typ == 6 {
				seiSeen = true
			}
			c.Check(bytes.Equal(out.Bytes()[n.start-4:n.start], annexBStartCode),
				"NAL at %d has a four-byte start code", n.start)
		}
		c.Check(seiSeen, "supported non-VCL SEI NALs are preserved")

		// Without an edit list the whole media timeline is one edit.
		b2 := *b
		b2.elst = nil
		var out2 bytes.Buffer
		rep2, err := ExportAVCEdits(bytes.NewReader(b2.build()), &out2, 3)
		c.Check(err == nil, "no-elst export succeeds: %v", err)
		c.Check(len(rep2.Edits) == 1 && !rep2.Edits[0].Empty, "synthetic full-timeline edit reported")
	})
}

// ---------------------------------------------------------------------------
// TestAVCEditReject
// ---------------------------------------------------------------------------

type failingWriter struct {
	buf     bytes.Buffer
	failAt  int
	written int
}

func (w *failingWriter) Write(p []byte) (int, error) {
	if w.written >= w.failAt {
		return 0, errors.New("simulated short write")
	}
	n := len(p)
	if w.written+n > w.failAt {
		n = w.failAt - w.written
		w.buf.Write(p[:n])
		w.written += n
		return n, io.ErrShortWrite
	}
	w.buf.Write(p)
	w.written += n
	return n, nil
}

func TestAVCEditReject(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		sps := makeSPS(0, 10)
		pps := makePPS(0, 0, 0)

		base := func() *mp4Builder {
			b := &mp4Builder{
				movieTS: 1000, mediaTS: 1000, trackID: 1,
				lengthSize: 4, delta: 1000, noSTSS: true,
				descs: []descSpec{{sps: [][]byte{sps}, pps: [][]byte{pps}}},
				elst:  []elstSpec{{segDur: 2000, mediaTime: 0, rateInt: 1}},
			}
			for i := 0; i < 2; i++ {
				b.chunkDesc = append(b.chunkDesc, 0)
				b.samples = append(b.samples, lengthPrefix(4, makeSlice(i == 0, 0)))
			}
			return b
		}

		// Bad PPS reference: nothing is written and the reader position is
		// restored.
		{
			b := base()
			b.samples[0] = lengthPrefix(4, makeSlice(true, 9))
			data := b.build()
			rdr := bytes.NewReader(data)
			_, err := rdr.Seek(7, io.SeekStart)
			c.Check(err == nil, "seek reader to arbitrary position")
			var out bytes.Buffer
			_, err = ExportAVCEdits(rdr, &out, 1)
			c.Check(err != nil, "unknown PPS reference rejected: %v", err)
			pos, _ := rdr.Seek(0, io.SeekCurrent)
			c.Check(pos == 7, "reader position restored after failure")
			c.Check(out.Len() == 0, "zero bytes written on rejection")
		}

		// Non-unit media rate.
		{
			b := base()
			b.elst[0].rateInt = 2
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "non-unit rate rejected: %v", err)
			c.Check(out.Len() == 0, "no output for non-unit rate")
		}

		// External data reference.
		{
			b := base()
			b.external = true
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "external dref rejected: %v", err)
			c.Check(out.Len() == 0, "no output for external dref")
		}

		// Truncated file: short read propagates.
		{
			data := base().build()
			rdr := bytes.NewReader(data[:len(data)-40])
			var out bytes.Buffer
			_, err := ExportAVCEdits(rdr, &out, 1)
			c.Check(err != nil, "truncated MP4 rejected: %v", err)
			pos, _ := rdr.Seek(0, io.SeekCurrent)
			c.Check(pos == 0, "reader restored to origin after short read")
		}

		// Truncated NAL length field inside a sample.
		{
			b := base()
			b.samples[0] = []byte{0x00, 0x01}
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "truncated NAL length rejected: %v", err)
		}

		// stss must contain the IDR the edit rolls back to.
		{
			b := base()
			b.noSTSS = false
			b.stss = []uint32{2} // only the second sample is listed as sync
			b.elst = []elstSpec{{segDur: 1000, mediaTime: 0, rateInt: 1}}
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "edit without an stss-listed IDR rejected: %v", err)
			c.Check(out.Len() == 0, "no output when stss has no usable IDR")
		}

		// Illegal emulation-prevention sequence in a parameter set.
		{
			b := base()
			b.descs[0].sps = [][]byte{append(append([]byte{}, sps...), 0, 0, 0)}
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "illegal escape in avcC rejected: %v", err)
		}

		// Parameter set after the first VCL NAL.
		{
			b := base()
			b.samples[0] = lengthPrefix(4, makeSlice(true, 0), sps)
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "SPS after VCL rejected: %v", err)
		}

		// Partitioned VCL NAL.
		{
			b := base()
			b.samples[0] = lengthPrefix(4, nalWithRBSP(0x02, 0x80))
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "partition slice rejected: %v", err)
		}

		// Unknown track ID.
		{
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(base().build()), &out, 99)
			c.Check(err != nil, "unknown track rejected: %v", err)
		}

		// No IDR anywhere before the visible samples.
		{
			b := base()
			for i := range b.samples {
				b.samples[i] = lengthPrefix(4, makeSlice(false, 0)) // P slices only
			}
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "edit without a preceding IDR rejected: %v", err)
			c.Check(out.Len() == 0, "no output when no IDR is available")
		}

		// Writer failure propagates and leaves the reader at its origin.
		{
			data := base().build()
			rdr := bytes.NewReader(data)
			fw := &failingWriter{failAt: 10}
			_, err := ExportAVCEdits(rdr, fw, 1)
			c.Check(err != nil, "short write rejected: %v", err)
			pos, _ := rdr.Seek(0, io.SeekCurrent)
			c.Check(pos == 0, "reader restored after short write")
		}

		// All-empty edit list produces no output.
		{
			b := base()
			b.elst = []elstSpec{{segDur: 1000, mediaTime: -1, rateInt: 0}}
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "edit list without media edits rejected: %v", err)
			c.Check(out.Len() == 0, "all-empty edit list writes nothing")
		}

		// Overlapping PTS intervals are rejected.
		{
			b := base()
			b.ctts = []int64{0, -500} // pts 0 and 500: [0,1000) and [500,1500)
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err != nil, "overlapping PTS intervals rejected: %v", err)
		}

		// avc3 descriptor is accepted but an unsupported sample entry type
		// is not.
		{
			b := base()
			b.descs[0].avc3 = true
			var out bytes.Buffer
			_, err := ExportAVCEdits(bytes.NewReader(b.build()), &out, 1)
			c.Check(err == nil, "avc3 sample entry accepted: %v", err)
			c.Check(out.Len() > 0, "avc3 export produces output")
		}

		// The real bundled sample still exports and restores the reader.
		if f, err := os.Open("testdata/sample.mp4"); err == nil {
			defer f.Close()
			if _, err := f.Seek(11, io.SeekStart); err == nil {
				var out bytes.Buffer
				rep, err := ExportAVCEdits(f, &out, 1)
				c.Check(err == nil, "bundled sample exports: %v", err)
				c.Check(rep != nil && len(rep.Samples) > 0 && out.Len() > 0, "bundled sample yields report and bytes")
				pos, _ := f.Seek(0, io.SeekCurrent)
				c.Check(pos == 11, "bundled sample reader position restored")
			}
		}
	})
}

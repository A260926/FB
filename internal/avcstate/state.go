// Package avcstate tracks the AVC parameter-set history observed while
// scanning samples in decode order. It understands the single-layer AVC
// NAL unit types needed by the edit exporter (slice NALs 1/5 and the
// parameter-set NALs 7/8) and validates the structural rules the exporter
// relies on.
package avcstate

import (
	"errors"
	"sort"
)

// AVC NAL unit types (ISO/IEC 14496-10 section 7.4.1).
const (
	NALTypeNonIDRSlice          = 1
	NALTypeSlicePartitionA      = 2
	NALTypeSlicePartitionB      = 3
	NALTypeSlicePartitionC      = 4
	NALTypeIDRSlice             = 5
	NALTypeSEI                  = 6
	NALTypeSPS                  = 7
	NALTypePPS                  = 8
	NALTypeAUD                  = 9
	NALTypeEndOfSequence        = 10
	NALTypeEndOfStream          = 11
	NALTypeFiller               = 12
	NALTypePrefixUnit           = 14
	NALTypeSubsetSPS            = 15
	NALTypeCodedSliceExtension  = 20
	NALTypeCodedSliceExtension2 = 21
)

var (
	// ErrIllegalEmulationPrevention is returned when a NAL unit contains a
	// byte sequence that violates the emulation-prevention rules.
	ErrIllegalEmulationPrevention = errors.New("illegal emulation prevention byte sequence")
	// ErrTruncatedNAL is returned when a NAL unit ends before the bits it
	// has to expose can be read.
	ErrTruncatedNAL = errors.New("truncated AVC NAL unit")
	// ErrUnsupportedNAL is returned for NAL unit types the exporter does
	// not handle.
	ErrUnsupportedNAL = errors.New("unsupported AVC NAL unit type")
	// ErrParameterSetAfterVCL is returned when a SPS/PPS follows a slice
	// NAL inside the same sample.
	ErrParameterSetAfterVCL = errors.New("parameter set NAL appears after the first VCL NAL")
	// ErrUnknownParameterSet is returned when a slice references a PPS or
	// a PPS references an SPS that is not in the active table.
	ErrUnknownParameterSet = errors.New("reference to unknown parameter set")
	// ErrInconsistentPPS is returned when the slice NALs of one sample do
	// not share the same PPS.
	ErrInconsistentPPS = errors.New("multiple slices in one sample use different PPS")
	// ErrNoVCL is returned when a sample carries no slice NAL.
	ErrNoVCL = errors.New("sample contains no VCL NAL unit")
)

// ParameterSet is one stored NAL unit (including its header byte) keyed by
// the parameter-set ID parsed from its RBSP.
type ParameterSet struct {
	ID  uint32
	NAL []byte
}

// Snapshot is an immutable copy of the parameter sets effective at one
// point of the decode-order scan.
type Snapshot struct {
	SPS    []ParameterSet
	PPS    []ParameterSet
	ppsSPS map[uint32]uint32
}

// PPSSPS returns the SPS ID referenced by the given PPS.
func (s Snapshot) PPSSPS(ppsID uint32) (uint32, bool) {
	spsID, ok := s.ppsSPS[ppsID]
	return spsID, ok
}

// Table is the mutable parameter-set history.
type Table struct {
	sps    map[uint32][]byte
	pps    map[uint32][]byte
	ppsSPS map[uint32]uint32
}

// NewTable returns an empty table.
func NewTable() *Table {
	return &Table{
		sps:    make(map[uint32][]byte),
		pps:    make(map[uint32][]byte),
		ppsSPS: make(map[uint32]uint32),
	}
}

// Clone returns an independent copy of the table.
func (t *Table) Clone() *Table {
	c := NewTable()
	for id, nal := range t.sps {
		c.sps[id] = append([]byte(nil), nal...)
	}
	for id, nal := range t.pps {
		c.pps[id] = append([]byte(nil), nal...)
	}
	for id, spsID := range t.ppsSPS {
		c.ppsSPS[id] = spsID
	}
	return c
}

// Reset drops every parameter set and installs the ones carried by an
// avcC box. The NAL units include their header byte and keep their original
// emulation-prevention bytes.
func (t *Table) Reset(spsNALs, ppsNALs [][]byte) error {
	t.sps = make(map[uint32][]byte)
	t.pps = make(map[uint32][]byte)
	t.ppsSPS = make(map[uint32]uint32)
	for _, nal := range spsNALs {
		if err := t.applyParameterSet(NALTypeSPS, nal); err != nil {
			return err
		}
	}
	for _, nal := range ppsNALs {
		if err := t.applyParameterSet(NALTypePPS, nal); err != nil {
			return err
		}
	}
	return nil
}

// SampleResult summarizes one ingested sample.
type SampleResult struct {
	IsIDR    bool
	PPSID    uint32
	HasVCL   bool
	NALTypes []uint8
	// SnapshotBeforeVCL is the parameter-set state effective immediately
	// before the sample's first VCL NAL, i.e. after the sample's own
	// pre-VCL SPS/PPS NALs have been applied.
	SnapshotBeforeVCL Snapshot
}

// IngestSample validates every NAL unit of one sample, applies the
// parameter-set updates carried inside it and verifies the slice
// references. Samples must be presented in decode order.
func (t *Table) IngestSample(nals [][]byte) (*SampleResult, error) {
	res := &SampleResult{}
	var ppsID uint32
	sawVCL := false
	for _, nal := range nals {
		if len(nal) == 0 {
			return nil, ErrTruncatedNAL
		}
		if nal[0]&0x80 != 0 {
			return nil, errors.New("forbidden_zero_bit is set in NAL header")
		}
		nalType := nal[0] & 0x1f
		res.NALTypes = append(res.NALTypes, nalType)

		switch nalType {
		case NALTypeSPS, NALTypePPS:
			if sawVCL {
				return nil, ErrParameterSetAfterVCL
			}
			if err := t.applyParameterSet(nalType, nal); err != nil {
				return nil, err
			}
		case NALTypeNonIDRSlice, NALTypeIDRSlice:
			refPPS, err := parseSlicePPSID(nal)
			if err != nil {
				return nil, err
			}
			if _, ok := t.pps[refPPS]; !ok {
				return nil, ErrUnknownParameterSet
			}
			spsID, ok := t.ppsSPS[refPPS]
			if !ok {
				return nil, ErrUnknownParameterSet
			}
			if _, ok := t.sps[spsID]; !ok {
				return nil, ErrUnknownParameterSet
			}
			if sawVCL && refPPS != ppsID {
				return nil, ErrInconsistentPPS
			}
			if !sawVCL {
				res.SnapshotBeforeVCL = t.Snapshot()
			}
			ppsID = refPPS
			sawVCL = true
			res.HasVCL = true
			if nalType == NALTypeIDRSlice {
				res.IsIDR = true
			}
		case NALTypeSlicePartitionA, NALTypeSlicePartitionB, NALTypeSlicePartitionC,
			NALTypePrefixUnit, NALTypeSubsetSPS,
			NALTypeCodedSliceExtension, NALTypeCodedSliceExtension2:
			return nil, ErrUnsupportedNAL
		case NALTypeSEI, NALTypeAUD, NALTypeEndOfSequence, NALTypeEndOfStream, NALTypeFiller:
			// Single-layer non-VCL NALs that are copied through verbatim.
			if _, err := RemoveEmulationPrevention(nal); err != nil {
				return nil, err
			}
		default:
			return nil, ErrUnsupportedNAL
		}
	}
	if !sawVCL {
		return nil, ErrNoVCL
	}
	res.PPSID = ppsID
	return res, nil
}

func (t *Table) applyParameterSet(nalType uint8, nal []byte) error {
	rbsp, err := RemoveEmulationPrevention(nal)
	if err != nil {
		return err
	}
	br := newBitReader(rbsp)
	switch nalType {
	case NALTypeSPS:
		// NAL header(8) + profile_idc(8) + constraint flags(8) + level_idc(8)
		if err := br.skipBits(32); err != nil {
			return err
		}
		id, err := br.readUE()
		if err != nil {
			return err
		}
		t.sps[id] = append([]byte(nil), nal...)
	case NALTypePPS:
		// NAL header(8), then pic_parameter_set_id
		if err := br.skipBits(8); err != nil {
			return err
		}
		id, err := br.readUE()
		if err != nil {
			return err
		}
		spsID, err := br.readUE()
		if err != nil {
			return err
		}
		t.pps[id] = append([]byte(nil), nal...)
		t.ppsSPS[id] = spsID
	default:
		return ErrUnsupportedNAL
	}
	return nil
}

// Snapshot copies the currently effective parameter sets, sorted by ID.
func (t *Table) Snapshot() Snapshot {
	snap := Snapshot{ppsSPS: make(map[uint32]uint32, len(t.ppsSPS))}
	for id := range t.sps {
		snap.SPS = append(snap.SPS, ParameterSet{ID: id, NAL: append([]byte(nil), t.sps[id]...)})
	}
	sort.Slice(snap.SPS, func(i, j int) bool { return snap.SPS[i].ID < snap.SPS[j].ID })
	for id := range t.pps {
		snap.PPS = append(snap.PPS, ParameterSet{ID: id, NAL: append([]byte(nil), t.pps[id]...)})
	}
	sort.Slice(snap.PPS, func(i, j int) bool { return snap.PPS[i].ID < snap.PPS[j].ID })
	for id, spsID := range t.ppsSPS {
		snap.ppsSPS[id] = spsID
	}
	return snap
}

// parseSlicePPSID reads first_mb_in_slice, slice_type and pic_parameter_set_id.
func parseSlicePPSID(nal []byte) (uint32, error) {
	rbsp, err := RemoveEmulationPrevention(nal)
	if err != nil {
		return 0, err
	}
	br := newBitReader(rbsp)
	if err := br.skipBits(8); err != nil { // NAL header
		return 0, err
	}
	if _, err := br.readUE(); err != nil { // first_mb_in_slice
		return 0, err
	}
	if _, err := br.readUE(); err != nil { // slice_type
		return 0, err
	}
	ppsID, err := br.readUE()
	if err != nil {
		return 0, err
	}
	return ppsID, nil
}

// RemoveEmulationPrevention validates the emulation-prevention byte
// sequences of a NAL unit (header included) and returns its RBSP. Per
// ISO/IEC 14496-10 section 7.3.1, a 0x03 byte only has to follow two zero
// bytes when the next byte is 0x00..0x03; any larger byte may follow the
// pair without an escape byte. The original (escaped) bytes must be used on
// the output path; the RBSP is only needed to read Exp-Golomb coded IDs.
func RemoveEmulationPrevention(nal []byte) ([]byte, error) {
	rbsp := make([]byte, 0, len(nal))
	for i := 0; i < len(nal); {
		if i+1 < len(nal) && nal[i] == 0x00 && nal[i+1] == 0x00 {
			if i+2 == len(nal) {
				// A trailing 0x00 0x00 (RBSP alignment padding) is legal.
				rbsp = append(rbsp, 0x00, 0x00)
				break
			}
			switch next := nal[i+2]; {
			case next == 0x03:
				if i+3 >= len(nal) {
					// A dangling emulation-prevention byte is illegal.
					return nil, ErrIllegalEmulationPrevention
				}
				rbsp = append(rbsp, 0x00, 0x00)
				i += 3
				continue
			case next <= 0x03:
				// 0x00/0x01/0x02 after two zero bytes must have been escaped.
				return nil, ErrIllegalEmulationPrevention
			}
			// next >= 0x04: the zero pair needs no escape byte.
			rbsp = append(rbsp, 0x00)
			i++
			continue
		}
		rbsp = append(rbsp, nal[i])
		i++
	}
	return rbsp, nil
}

type bitReader struct {
	data []byte
	pos  uint
}

func newBitReader(data []byte) *bitReader {
	return &bitReader{data: data}
}

func (b *bitReader) readBit() (uint32, error) {
	byteIdx := b.pos / 8
	bitIdx := 7 - b.pos%8
	if int(byteIdx) >= len(b.data) {
		return 0, ErrTruncatedNAL
	}
	b.pos++
	return uint32((b.data[byteIdx] >> bitIdx) & 1), nil
}

func (b *bitReader) skipBits(n uint) error {
	for i := uint(0); i < n; i++ {
		if _, err := b.readBit(); err != nil {
			return err
		}
	}
	return nil
}

// readUE reads one unsigned Exp-Golomb coded integer.
func (b *bitReader) readUE() (uint32, error) {
	var zeros uint
	for {
		bit, err := b.readBit()
		if err != nil {
			return 0, err
		}
		if bit == 1 {
			break
		}
		zeros++
		if zeros >= 32 {
			return 0, ErrTruncatedNAL
		}
	}
	var value uint32
	for i := uint(0); i < zeros; i++ {
		bit, err := b.readBit()
		if err != nil {
			return 0, err
		}
		value = (value << 1) | bit
	}
	return (1 << zeros) - 1 + value, nil
}

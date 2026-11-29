package mp4

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math"
	"math/big"
	"math/bits"

	"github.com/abema/go-mp4/internal/avcstate"
)

// NAL unit types the exporter handles directly; all validation lives in
// internal/avcstate.
const (
	nalTypeSPS = 7
	nalTypePPS = 8
)

var annexBStartCode = []byte{0x00, 0x00, 0x00, 0x01}

// BoxTypeAvc3 returns the BoxType of an avc3 sample entry, which the base
// package does not define as a constant.
func BoxTypeAvc3() BoxType { return StrToBoxType("avc3") }

// AVCEditReport describes an Annex B stream produced by ExportAVCEdits.
// Every edit begins with the parameter sets needed to start a decoder, so
// consumers reset their decoder at each edit boundary using EditIndex.
type AVCEditReport struct {
	MovieTimescale uint32          `json:"movie_timescale"`
	MediaTimescale uint32          `json:"media_timescale"`
	Edits          []AVCEdit       `json:"edits"`
	Samples        []AVCEditSample `json:"samples"`
}

// AVCEdit is one entry of the track edit list, in movie order. Empty edits
// (elst media_time == -1) are reported but produce no samples.
type AVCEdit struct {
	MovieStart    uint64 `json:"movie_start"`
	MovieDuration uint64 `json:"movie_duration"`
	Empty         bool   `json:"empty"`
}

// AVCEditSample is one output sample record. ByteOffset/ByteSize address the
// Annex B byte range of the sample inside the exported stream; the parameter
// sets prepended for an edit are counted into the edit's first sample.
type AVCEditSample struct {
	EditIndex       uint32 `json:"edit_index"`
	SourceSample    uint32 `json:"source_sample"`
	ByteOffset      uint64 `json:"byte_offset"`
	ByteSize        uint64 `json:"byte_size"`
	DTS             uint64 `json:"dts"`
	PTS             int64  `json:"pts"`
	Visible         bool   `json:"visible"`
	VisibleStartNum int64  `json:"visible_start_num"`
	VisibleEndNum   int64  `json:"visible_end_num"`
	VisibleDen      uint32 `json:"visible_den"`
}

// avcDescriptor is one stsd entry (avc1/avc3) with its parsed avcC.
type avcDescriptor struct {
	boxType    BoxType
	refIndex   uint16
	lengthSize int
	sps        [][]byte
	pps        [][]byte
}

// sampleMeta is the resolved, decode-order view of one source sample.
type sampleMeta struct {
	size       uint32
	fileOffset uint64
	delta      uint32
	dts        uint64
	pts        int64
	descIndex  int
	nalUnits   []nalSpan
	isIDR      bool
	snapshot   avcstate.Snapshot // state right before the sample's first VCL NAL
}

// nalSpan addresses one length-prefixed NAL unit inside a source sample.
type nalSpan struct {
	offset  uint32 // offset of the NAL header inside the source sample
	length  uint32 // NAL length excluding the length prefix
	nalType uint8
}

type mediaEdit struct {
	index         int
	movieStart    uint64
	movieDuration uint64 // movie ticks
	mediaTime     int64  // -1 for empty edits
	empty         bool
}

// ExportAVCEdits exports the AVC track selected by trackID as an Annex B
// stream whose every edit can be decoded independently. The MP4 must be a
// plain, self-contained, unencrypted file. No pixels are decoded and no NAL
// unit is re-encoded: parameter sets are replayed from the scan history and
// all other bytes are copied verbatim. All validation completes before w is
// touched, and r is always returned to its original position.
func ExportAVCEdits(r io.ReadSeeker, w io.Writer, trackID uint32) (report *AVCEditReport, err error) {
	origPos, err := r.Seek(0, io.SeekCurrent)
	if err != nil {
		return nil, err
	}
	defer func() {
		if _, seekErr := r.Seek(origPos, io.SeekStart); seekErr != nil && err == nil {
			err = seekErr
		}
	}()

	fileSize, err := r.Seek(0, io.SeekEnd)
	if err != nil {
		return nil, err
	}

	plan, err := buildExportPlan(r, fileSize, trackID)
	if err != nil {
		return nil, err
	}
	if err := writeExportPlan(r, w, plan); err != nil {
		return nil, err
	}
	return plan.report, nil
}

// exportPlan holds everything validated ahead of the actual copy.
type exportPlan struct {
	report  *AVCEditReport
	samples []*sampleMeta
	output  []outputSample
}

type outputSample struct {
	editIndex   int
	sourceIndex int
	byteOffset  uint64
	byteSize    uint64
	visible     bool
	visStartNum int64
	visEndNum   int64
	prefixNALs  [][]byte // parameter sets for the first sample of an edit
}

func buildExportPlan(r io.ReadSeeker, fileSize int64, trackID uint32) (*exportPlan, error) {
	movieTS, err := readMovieTimescale(r)
	if err != nil {
		return nil, err
	}
	if err := rejectUnsupportedTopLevel(r); err != nil {
		return nil, err
	}

	trakBI, err := findTrackBox(r, trackID)
	if err != nil {
		return nil, err
	}

	mdhd, elst, stblBoxes, err := readTrackBoxes(r, trakBI)
	if err != nil {
		return nil, err
	}
	mediaTS := mdhd.Timescale
	if mediaTS == 0 || movieTS == 0 {
		return nil, errors.New("zero timescale")
	}
	mediaDuration := mdhd.GetDuration()

	descriptors, err := readStsdDescriptors(r, stblBoxes[BoxTypeStsd()])
	if err != nil {
		return nil, err
	}
	drefCount, err := checkDataReferences(r, stblBoxes[BoxTypeDref()])
	if err != nil {
		return nil, err
	}
	for _, desc := range descriptors {
		if desc.refIndex == 0 || uint32(desc.refIndex) > drefCount {
			return nil, fmt.Errorf("sample entry references data reference %d of %d", desc.refIndex, drefCount)
		}
	}

	tables, err := readSampleTables(r, stblBoxes, len(descriptors), fileSize)
	if err != nil {
		return nil, err
	}
	samples, err := buildSampleMetadata(tables)
	if err != nil {
		return nil, err
	}
	if len(samples) == 0 {
		return nil, errors.New("track has no samples")
	}
	if err := validateTiming(samples); err != nil {
		return nil, err
	}

	edits, err := buildEdits(elst, mediaTS, movieTS, mediaDuration)
	if err != nil {
		return nil, err
	}

	if err := scanSamples(r, samples, descriptors, tables.syncSet); err != nil {
		return nil, err
	}

	plan, err := layoutEdits(edits, samples, tables.syncSet, movieTS, mediaTS)
	if err != nil {
		return nil, err
	}
	return plan, nil
}

func readMovieTimescale(r io.ReadSeeker) (uint32, error) {
	bis, err := ExtractBoxes(r, nil, []BoxPath{{BoxTypeMoov(), BoxTypeMvhd()}})
	if err != nil {
		return 0, err
	}
	if len(bis) != 1 {
		return 0, fmt.Errorf("mvhd box count %d", len(bis))
	}
	if _, err := bis[0].SeekToPayload(r); err != nil {
		return 0, err
	}
	if err := checkPayloadSize(r, bis[0]); err != nil {
		return 0, err
	}
	var mvhd Mvhd
	if _, err := Unmarshal(r, bis[0].Size-bis[0].HeaderSize, &mvhd, bis[0].Context); err != nil {
		return 0, err
	}
	return mvhd.Timescale, nil
}

func rejectUnsupportedTopLevel(r io.ReadSeeker) error {
	bis, err := ExtractBoxes(r, nil, []BoxPath{
		{BoxTypeMoof()},
		{BoxTypeMoov(), BoxTypeMvex()},
	})
	if err != nil {
		return err
	}
	for _, bi := range bis {
		switch bi.Type {
		case BoxTypeMoof():
			return errors.New("fragmented MP4 is not supported")
		case BoxTypeMvex():
			return errors.New("movie extends box (fragmented track) is not supported")
		}
	}
	return nil
}

func findTrackBox(r io.ReadSeeker, trackID uint32) (*BoxInfo, error) {
	traks, err := ExtractBoxes(r, nil, []BoxPath{{BoxTypeMoov(), BoxTypeTrak()}})
	if err != nil {
		return nil, err
	}
	for _, trak := range traks {
		tkhds, err := ExtractBoxes(r, trak, []BoxPath{{BoxTypeTkhd()}})
		if err != nil {
			return nil, err
		}
		if len(tkhds) != 1 {
			return nil, errors.New("tkhd box not found")
		}
		if _, err := tkhds[0].SeekToPayload(r); err != nil {
			return nil, err
		}
		if err := checkPayloadSize(r, tkhds[0]); err != nil {
			return nil, err
		}
		var tkhd Tkhd
		if _, err := Unmarshal(r, tkhds[0].Size-tkhds[0].HeaderSize, &tkhd, tkhds[0].Context); err != nil {
			return nil, err
		}
		if tkhd.TrackID == trackID {
			return trak, nil
		}
	}
	return nil, fmt.Errorf("track %d not found", trackID)
}

// readTrackBoxes unmarshals the track-level boxes the exporter needs and
// returns the stbl child BoxInfos keyed by box type.
func readTrackBoxes(r io.ReadSeeker, trakBI *BoxInfo) (*Mdhd, *Elst, map[BoxType]*BoxInfo, error) {
	paths := []BoxPath{
		{BoxTypeMdia(), BoxTypeMdhd()},
		{BoxTypeEdts(), BoxTypeElst()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStsd()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeDinf(), BoxTypeDref()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStts()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeCtts()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStsc()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStsz()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStco()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeCo64()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeStss()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeSaiz()},
		{BoxTypeMdia(), BoxTypeMinf(), BoxTypeStbl(), BoxTypeSaio()},
	}
	bis, err := ExtractBoxes(r, trakBI, paths)
	if err != nil {
		return nil, nil, nil, err
	}
	stblBoxes := make(map[BoxType]*BoxInfo)
	var mdhdBI *BoxInfo
	var elstBI *BoxInfo
	for _, bi := range bis {
		switch bi.Type {
		case BoxTypeMdhd():
			mdhdBI = bi
		case BoxTypeElst():
			elstBI = bi
		case BoxTypeSaiz(), BoxTypeSaio():
			return nil, nil, nil, errors.New("encrypted/auxiliary sample information is not supported")
		default:
			stblBoxes[bi.Type] = bi
		}
	}
	if mdhdBI == nil {
		return nil, nil, nil, errors.New("mdhd box not found")
	}
	if _, err := mdhdBI.SeekToPayload(r); err != nil {
		return nil, nil, nil, err
	}
	if err := checkPayloadSize(r, mdhdBI); err != nil {
		return nil, nil, nil, err
	}
	var mdhd Mdhd
	if _, err := Unmarshal(r, mdhdBI.Size-mdhdBI.HeaderSize, &mdhd, mdhdBI.Context); err != nil {
		return nil, nil, nil, err
	}

	var elst *Elst
	if elstBI != nil {
		if _, err := elstBI.SeekToPayload(r); err != nil {
			return nil, nil, nil, err
		}
		if err := checkPayloadSize(r, elstBI); err != nil {
			return nil, nil, nil, err
		}
		var e Elst
		if _, err := Unmarshal(r, elstBI.Size-elstBI.HeaderSize, &e, elstBI.Context); err != nil {
			return nil, nil, nil, err
		}
		elst = &e
	}
	return &mdhd, elst, stblBoxes, nil
}

// visualSampleEntryHeaderSize is the fixed 78 payload bytes of a visual
// sample entry before its child boxes.
const visualSampleEntryHeaderSize = 78

func readStsdDescriptors(r io.ReadSeeker, stsdBI *BoxInfo) ([]*avcDescriptor, error) {
	if stsdBI == nil {
		return nil, errors.New("stsd box not found")
	}
	if _, err := stsdBI.SeekToPayload(r); err != nil {
		return nil, err
	}
	if err := checkPayloadSize(r, stsdBI); err != nil {
		return nil, err
	}
	header := make([]byte, 8) // FullBox header + entry_count
	if _, err := io.ReadFull(r, header); err != nil {
		return nil, err
	}
	entryCount := binary.BigEndian.Uint32(header[4:8])
	if entryCount == 0 {
		return nil, errors.New("stsd has no sample entries")
	}

	stsdEnd := stsdBI.Offset + stsdBI.Size
	var descriptors []*avcDescriptor
	for i := uint32(0); i < entryCount; i++ {
		pos, err := r.Seek(0, io.SeekCurrent)
		if err != nil {
			return nil, err
		}
		if uint64(pos) >= stsdEnd {
			return nil, io.ErrUnexpectedEOF
		}
		entryBI, err := ReadBoxInfo(r)
		if err != nil {
			return nil, err
		}
		if entryBI.Offset+entryBI.Size > stsdEnd {
			return nil, errors.New("sample entry exceeds stsd")
		}
		if entryBI.Type != BoxTypeAvc1() && entryBI.Type != BoxTypeAvc3() {
			return nil, fmt.Errorf("unsupported sample entry type %s", entryBI.Type.String())
		}
		if entryBI.Size-entryBI.HeaderSize < visualSampleEntryHeaderSize {
			return nil, errors.New("truncated visual sample entry")
		}
		if _, err := entryBI.SeekToPayload(r); err != nil {
			return nil, err
		}
		entryHeader := make([]byte, visualSampleEntryHeaderSize)
		if _, err := io.ReadFull(r, entryHeader); err != nil {
			return nil, err
		}
		refIndex := binary.BigEndian.Uint16(entryHeader[6:8])

		desc := &avcDescriptor{boxType: entryBI.Type, refIndex: refIndex}
		entryEnd := entryBI.Offset + entryBI.Size
		for {
			childPos, err := r.Seek(0, io.SeekCurrent)
			if err != nil {
				return nil, err
			}
			if uint64(childPos) >= entryEnd {
				break
			}
			childBI, err := ReadBoxInfo(r)
			if err != nil {
				return nil, err
			}
			if childBI.Offset+childBI.Size > entryEnd {
				return nil, errors.New("child box exceeds sample entry")
			}
			if childBI.Type == BoxTypeAvcC() {
				if _, err := childBI.SeekToPayload(r); err != nil {
					return nil, err
				}
				if err := checkPayloadSize(r, childBI); err != nil {
					return nil, err
				}
				var avcc AVCDecoderConfiguration
				avcc.SetType(BoxTypeAvcC())
				if _, err := Unmarshal(r, childBI.Size-childBI.HeaderSize, &avcc, childBI.Context); err != nil {
					return nil, err
				}
				desc.lengthSize = int(avcc.LengthSizeMinusOne) + 1
				if desc.lengthSize < 1 || desc.lengthSize > 4 {
					return nil, fmt.Errorf("invalid avcC NAL length size %d", desc.lengthSize)
				}
				for _, ps := range avcc.SequenceParameterSets {
					desc.sps = append(desc.sps, append([]byte(nil), ps.NALUnit...))
				}
				for _, ps := range avcc.PictureParameterSets {
					desc.pps = append(desc.pps, append([]byte(nil), ps.NALUnit...))
				}
				if len(desc.sps) == 0 || len(desc.pps) == 0 {
					return nil, errors.New("avcC lacks parameter sets")
				}
			} else if childBI.Type == BoxTypeSinf() {
				return nil, errors.New("encrypted sample entry (sinf) is not supported")
			}
			if _, err := childBI.SeekToEnd(r); err != nil {
				return nil, err
			}
		}
		if desc.lengthSize == 0 {
			return nil, errors.New("sample entry has no avcC box")
		}
		descriptors = append(descriptors, desc)
	}
	return descriptors, nil
}

func checkDataReferences(r io.ReadSeeker, drefBI *BoxInfo) (uint32, error) {
	if drefBI == nil {
		return 0, errors.New("dref box not found")
	}
	if _, err := drefBI.SeekToPayload(r); err != nil {
		return 0, err
	}
	if err := checkPayloadSize(r, drefBI); err != nil {
		return 0, err
	}
	header := make([]byte, 8) // version/flags + entry_count
	if _, err := io.ReadFull(r, header); err != nil {
		return 0, err
	}
	entryCount := binary.BigEndian.Uint32(header[4:8])
	end := drefBI.Offset + drefBI.Size
	for i := uint32(0); i < entryCount; i++ {
		pos, err := r.Seek(0, io.SeekCurrent)
		if err != nil {
			return 0, err
		}
		if uint64(pos) >= end {
			return 0, io.ErrUnexpectedEOF
		}
		bi, err := ReadBoxInfo(r)
		if err != nil {
			return 0, err
		}
		if bi.Offset+bi.Size > end {
			return 0, errors.New("data reference exceeds dref")
		}
		if bi.Type != BoxTypeUrl() && bi.Type != BoxTypeUrn() {
			if _, err := bi.SeekToEnd(r); err != nil {
				return 0, err
			}
			continue
		}
		if _, err := bi.SeekToPayload(r); err != nil {
			return 0, err
		}
		if err := checkPayloadSize(r, bi); err != nil {
			return 0, err
		}
		box, _, err := UnmarshalAny(r, bi.Type, bi.Size-bi.HeaderSize, bi.Context)
		if err != nil {
			return 0, err
		}
		if !box.(IBox).CheckFlag(UrlSelfContained) {
			return 0, errors.New("external data references are not supported")
		}
	}
	return entryCount, nil
}

// sampleTables holds the expanded per-sample and per-chunk tables.
type sampleTables struct {
	deltas       []uint32
	cttsOffsets  []int64
	sizes        []uint32
	fileOffsets  []uint64
	chunkDesc    []int
	chunkSamples []uint32
	syncSet      map[uint32]struct{}
}

// readSampleTables expands stts/ctts/stsc/stsz/stco/co64/stss into
// per-sample and per-chunk tables.
func readSampleTables(r io.ReadSeeker, boxes map[BoxType]*BoxInfo, descriptorCount int, fileSize int64) (*sampleTables, error) {
	sttsBI := boxes[BoxTypeStts()]
	stscBI := boxes[BoxTypeStsc()]
	stszBI := boxes[BoxTypeStsz()]
	if sttsBI == nil || stscBI == nil || stszBI == nil {
		return nil, errors.New("stts/stsc/stsz box is missing")
	}
	coBI := boxes[BoxTypeStco()]
	if coBI == nil {
		coBI = boxes[BoxTypeCo64()]
	}
	if coBI == nil {
		return nil, errors.New("stco/co64 box is missing")
	}

	unmarshal := func(bi *BoxInfo, dst IBox) error {
		if _, err := bi.SeekToPayload(r); err != nil {
			return err
		}
		if err := checkPayloadSize(r, bi); err != nil {
			return err
		}
		_, err := Unmarshal(r, bi.Size-bi.HeaderSize, dst, bi.Context)
		return err
	}

	out := &sampleTables{}

	var stts Stts
	if err := unmarshal(sttsBI, &stts); err != nil {
		return nil, err
	}
	for _, e := range stts.Entries {
		if e.SampleCount == 0 || e.SampleDelta == 0 {
			return nil, errors.New("invalid stts entry")
		}
		for i := uint32(0); i < e.SampleCount; i++ {
			out.deltas = append(out.deltas, e.SampleDelta)
		}
	}
	sampleCount := uint32(len(out.deltas))

	if cttsBI := boxes[BoxTypeCtts()]; cttsBI != nil {
		var ctts Ctts
		if err := unmarshal(cttsBI, &ctts); err != nil {
			return nil, err
		}
		var n uint32
		for ci, e := range ctts.Entries {
			if e.SampleCount == 0 {
				return nil, errors.New("invalid ctts entry")
			}
			for i := uint32(0); i < e.SampleCount; i++ {
				out.cttsOffsets = append(out.cttsOffsets, ctts.GetSampleOffset(ci))
				n++
			}
		}
		if n != sampleCount {
			return nil, fmt.Errorf("ctts sample count %d != stts sample count %d", n, sampleCount)
		}
	}

	var stsz Stsz
	if err := unmarshal(stszBI, &stsz); err != nil {
		return nil, err
	}
	if stsz.SampleCount != sampleCount {
		return nil, fmt.Errorf("stsz sample count %d != stts sample count %d", stsz.SampleCount, sampleCount)
	}
	if stsz.SampleSize != 0 {
		out.sizes = make([]uint32, sampleCount)
		for i := range out.sizes {
			out.sizes[i] = stsz.SampleSize
		}
	} else {
		if uint32(len(stsz.EntrySize)) != sampleCount {
			return nil, errors.New("stsz entry size count mismatch")
		}
		out.sizes = append(out.sizes, stsz.EntrySize...)
	}

	var stsc Stsc
	if err := unmarshal(stscBI, &stsc); err != nil {
		return nil, err
	}
	if stsc.EntryCount == 0 || len(stsc.Entries) == 0 {
		return nil, errors.New("empty stsc")
	}

	var chunkOffsets []uint64
	if coBI.Type == BoxTypeStco() {
		var stco Stco
		if err := unmarshal(coBI, &stco); err != nil {
			return nil, err
		}
		for _, o := range stco.ChunkOffset {
			chunkOffsets = append(chunkOffsets, uint64(o))
		}
	} else {
		var co64 Co64
		if err := unmarshal(coBI, &co64); err != nil {
			return nil, err
		}
		chunkOffsets = append(chunkOffsets, co64.ChunkOffset...)
	}
	chunkCount := len(chunkOffsets)
	if chunkCount == 0 {
		return nil, errors.New("no chunks")
	}

	out.chunkDesc = make([]int, chunkCount)
	out.chunkSamples = make([]uint32, chunkCount)
	prevFirstChunk := uint32(0)
	for si, e := range stsc.Entries {
		if e.FirstChunk == 0 || e.FirstChunk <= prevFirstChunk || e.SamplesPerChunk == 0 || e.SampleDescriptionIndex == 0 {
			return nil, errors.New("invalid stsc entry")
		}
		if int(e.SampleDescriptionIndex) > descriptorCount {
			return nil, fmt.Errorf("stsc references sample description %d of %d", e.SampleDescriptionIndex, descriptorCount)
		}
		end := uint32(chunkCount)
		if si != len(stsc.Entries)-1 {
			if next := stsc.Entries[si+1].FirstChunk - 1; next < end {
				end = next
			}
		}
		for ci := e.FirstChunk - 1; ci < end; ci++ {
			out.chunkDesc[ci] = int(e.SampleDescriptionIndex) - 1
			out.chunkSamples[ci] = e.SamplesPerChunk
		}
		prevFirstChunk = e.FirstChunk
	}
	for ci, n := range out.chunkSamples {
		if n == 0 {
			return nil, fmt.Errorf("chunk %d has no stsc coverage", ci+1)
		}
	}

	var totalInChunks uint64
	for _, n := range out.chunkSamples {
		totalInChunks += uint64(n)
	}
	if totalInChunks != uint64(sampleCount) {
		return nil, fmt.Errorf("chunk sample total %d != sample count %d", totalInChunks, sampleCount)
	}

	out.fileOffsets = make([]uint64, sampleCount)
	var si uint32
	var cursor uint64
	for ci, n := range out.chunkSamples {
		cursor = chunkOffsets[ci]
		for k := uint32(0); k < n; k++ {
			if si >= sampleCount {
				return nil, errors.New("more chunk samples than declared")
			}
			sz := uint64(out.sizes[si])
			if cursor > math.MaxUint64-sz || cursor+sz > uint64(fileSize) {
				return nil, fmt.Errorf("sample %d exceeds file bounds", si+1)
			}
			out.fileOffsets[si] = cursor
			cursor += sz
			si++
		}
	}

	// syncSet stays nil when no stss box exists; an allocated but empty
	// map would wrongly enforce stss membership.
	if stssBI := boxes[BoxTypeStss()]; stssBI != nil {
		out.syncSet = make(map[uint32]struct{})
		var stss Stss
		if err := unmarshal(stssBI, &stss); err != nil {
			return nil, err
		}
		var prev uint32
		for _, n := range stss.SampleNumber {
			if n == 0 || n > sampleCount || n <= prev {
				return nil, errors.New("invalid stss entry")
			}
			out.syncSet[n] = struct{}{}
			prev = n
		}
	}
	return out, nil
}

func buildSampleMetadata(t *sampleTables) ([]*sampleMeta, error) {
	sampleCount := len(t.deltas)
	samples := make([]*sampleMeta, sampleCount)
	var dts uint64
	var si uint32
	for ci, n := range t.chunkSamples {
		for k := uint32(0); k < n; k++ {
			if t.sizes[si] == 0 {
				return nil, fmt.Errorf("sample %d has zero size", si+1)
			}
			if dts > math.MaxUint64-uint64(t.deltas[si]) {
				return nil, errors.New("DTS overflow")
			}
			var ctts int64
			if len(t.cttsOffsets) == sampleCount {
				ctts = t.cttsOffsets[si]
			}
			pts, err := addSigned(uint64ToInt64Checked(dts), ctts)
			if err != nil {
				return nil, fmt.Errorf("sample %d PTS overflow: %w", si+1, err)
			}
			samples[si] = &sampleMeta{
				size:       t.sizes[si],
				fileOffset: t.fileOffsets[si],
				delta:      t.deltas[si],
				dts:        dts,
				pts:        pts,
				descIndex:  t.chunkDesc[ci],
			}
			dts += uint64(t.deltas[si])
			si++
		}
	}
	return samples, nil
}

func uint64ToInt64Checked(v uint64) int64 {
	if v > math.MaxInt64 {
		return math.MaxInt64 // overflow is caught by the subsequent add check
	}
	return int64(v)
}

func addSigned(a, b int64) (int64, error) {
	if (b > 0 && a > math.MaxInt64-b) || (b < 0 && a < math.MinInt64-b) {
		return 0, errors.New("signed overflow")
	}
	return a + b, nil
}

// validateTiming ensures DTS is strictly increasing and the closed
// half-open PTS intervals do not overlap. Exact tiling of each media edit
// is verified separately in checkEditCoverage; gaps outside every edit are
// allowed. (The PTS span need not start at media zero nor equal
// mdhd.duration: ctts shifts move presentation relative to decode time.)
func validateTiming(samples []*sampleMeta) error {
	for i, s := range samples {
		if s.delta == 0 {
			return fmt.Errorf("sample %d has zero duration", i+1)
		}
		if i > 0 && s.dts <= samples[i-1].dts {
			return errors.New("DTS is not strictly increasing")
		}
	}
	order := presentationOrder(samples)
	for i := 1; i < len(order); i++ {
		prev := samples[order[i-1]]
		cur := samples[order[i]]
		prevEnd, err := addSigned(prev.pts, int64(prev.delta))
		if err != nil {
			return errors.New("PTS interval overflow")
		}
		if cur.pts < prevEnd {
			return errors.New("sample PTS intervals overlap")
		}
	}
	return nil
}

// buildEdits converts the elst box into movie-order media edits. Without an
// edit list the whole media timeline (zero to mdhd.duration) is one edit.
func buildEdits(elst *Elst, mediaTS, movieTS uint32, mediaDuration uint64) ([]mediaEdit, error) {
	if elst == nil {
		movieDur, err := scaleUint64(mediaDuration, movieTS, mediaTS)
		if err != nil {
			return nil, err
		}
		return []mediaEdit{{
			index:         0,
			movieStart:    0,
			movieDuration: movieDur,
			mediaTime:     0,
		}}, nil
	}

	edits := make([]mediaEdit, 0, elst.EntryCount)
	var movieStart uint64
	for i := uint32(0); i < elst.EntryCount; i++ {
		segDur := elst.GetSegmentDuration(int(i))
		mediaTime := elst.GetMediaTime(int(i))
		rateInt := elst.Entries[i].MediaRateInteger
		rateFrac := elst.Entries[i].MediaRateFraction
		if segDur == 0 {
			return nil, fmt.Errorf("elst entry %d has zero duration", i)
		}
		if rateFrac != 0 {
			return nil, errors.New("non-unit media rate is not supported")
		}
		e := mediaEdit{
			index:         int(i),
			movieStart:    movieStart,
			movieDuration: segDur,
			mediaTime:     mediaTime,
		}
		if mediaTime == -1 {
			if rateInt != 0 {
				return nil, errors.New("empty edit must carry a zero media rate")
			}
			e.empty = true
		} else {
			if mediaTime < 0 {
				return nil, errors.New("negative media_time other than -1 (empty edit) is not supported")
			}
			if rateInt != 1 {
				return nil, errors.New("non-unit media rate is not supported")
			}
			if movieStart > math.MaxUint64-segDur {
				return nil, errors.New("movie time overflow")
			}
		}
		edits = append(edits, e)
		movieStart += segDur
	}
	return edits, nil
}

func scaleUint64(v uint64, num, den uint32) (uint64, error) {
	if den == 0 {
		return 0, errors.New("zero denominator")
	}
	hi, lo := bits.Mul64(v, uint64(num))
	q, _ := bits.Div64(hi, lo, uint64(den))
	return q, nil
}

// scanSamples walks every sample in decode order, maintains the parameter
// set history and validates every NAL unit. Samples that are never exported
// are still scanned because they may update parameter sets later IDRs need.
func scanSamples(r io.ReadSeeker, samples []*sampleMeta, descriptors []*avcDescriptor, syncSet map[uint32]struct{}) error {
	table := avcstate.NewTable()
	prevDesc := -1
	buf := make([]byte, 0, 256)
	for si, s := range samples {
		desc := descriptors[s.descIndex]
		if prevDesc != s.descIndex {
			if err := table.Reset(desc.sps, desc.pps); err != nil {
				return fmt.Errorf("sample %d avcC reset failed: %w", si+1, err)
			}
			prevDesc = s.descIndex
		}

		if uint64(cap(buf)) < uint64(s.size) {
			buf = make([]byte, s.size)
		}
		buf = buf[:s.size]
		if _, err := r.Seek(int64(s.fileOffset), io.SeekStart); err != nil {
			return err
		}
		if _, err := io.ReadFull(r, buf); err != nil {
			return fmt.Errorf("sample %d short read: %w", si+1, err)
		}

		nals, err := parseLengthPrefixedNALs(buf, desc.lengthSize)
		if err != nil {
			return fmt.Errorf("sample %d: %w", si+1, err)
		}
		s.nalUnits = nals

		nalBytes := make([][]byte, len(nals))
		for i, span := range nals {
			end, overflow := addU32(span.offset, span.length)
			if overflow || end > s.size {
				return fmt.Errorf("sample %d NAL exceeds sample bounds", si+1)
			}
			nalBytes[i] = buf[span.offset:end]
		}

		res, err := table.IngestSample(nalBytes)
		if err != nil {
			return fmt.Errorf("sample %d: %w", si+1, err)
		}
		s.isIDR = res.IsIDR
		s.snapshot = res.SnapshotBeforeVCL

		// When stss exists it is the authority for random access points.
		if _, inStss := syncSet[uint32(si)+1]; inStss && !s.isIDR {
			return fmt.Errorf("stss marks sample %d as sync but it carries no IDR", si+1)
		}
	}
	return nil
}

func addU32(a, b uint32) (uint32, bool) {
	if a > math.MaxUint32-b {
		return 0, true
	}
	return a + b, false
}

// parseLengthPrefixedNALs splits one sample into NAL units using the
// descriptor's 1/2/4-byte length prefix.
func parseLengthPrefixedNALs(buf []byte, lengthSize int) ([]nalSpan, error) {
	var spans []nalSpan
	var pos uint32
	for pos < uint32(len(buf)) {
		if int(pos)+lengthSize > len(buf) {
			return nil, errors.New("truncated NAL length prefix")
		}
		var length uint32
		for i := 0; i < lengthSize; i++ {
			length = (length << 8) | uint32(buf[pos+uint32(i)])
		}
		headerPos := pos + uint32(lengthSize)
		end, overflow := addU32(headerPos, length)
		if overflow || int(end) > len(buf) {
			return nil, errors.New("NAL length exceeds sample bounds")
		}
		if length == 0 {
			return nil, errors.New("zero-length NAL unit")
		}
		spans = append(spans, nalSpan{
			offset:  headerPos,
			length:  length,
			nalType: buf[headerPos] & 0x1f,
		})
		pos = end
	}
	return spans, nil
}

// layoutEdits selects the decode-order sample range of every edit, resolves
// the visible intervals and computes every output byte offset.
func layoutEdits(edits []mediaEdit, samples []*sampleMeta, syncSet map[uint32]struct{}, movieTS, mediaTS uint32) (*exportPlan, error) {
	plan := &exportPlan{
		report: &AVCEditReport{
			MovieTimescale: movieTS,
			MediaTimescale: mediaTS,
			Edits:          make([]AVCEdit, 0, len(edits)),
		},
		samples: samples,
	}
	ptsOrder := presentationOrder(samples)

	var totalBytes uint64
	for _, e := range edits {
		plan.report.Edits = append(plan.report.Edits, AVCEdit{
			MovieStart:    e.movieStart,
			MovieDuration: e.movieDuration,
			Empty:         e.empty,
		})
		if e.empty {
			continue
		}

		// Media range covered by this edit. In media-time ticks the end is
		// the rational (mediaTime*movieTS + movieDuration*mediaTS)/movieTS.
		mStart := e.mediaTime
		mEndNum, err := mulU64U32(e.movieDuration, mediaTS)
		if err != nil {
			return nil, err
		}
		mStartScaled, err := mulInt64U32(mStart, movieTS)
		if err != nil {
			return nil, err
		}
		mEndRat := rat{num: mStartScaled + mEndNum, den: movieTS}
		mStartRat := rat{num: mStart, den: 1}

		firstVisible, lastVisible := -1, -1
		visible := make([]bool, len(samples))
		for si, s := range samples {
			sStart := rat{num: s.pts, den: 1}
			sEnd, err := addInt64(s.pts, int64(s.delta))
			if err != nil {
				return nil, err
			}
			sEndRat := rat{num: sEnd, den: 1}
			if ratCmp(sStart, mEndRat) < 0 && ratCmp(sEndRat, mStartRat) > 0 {
				visible[si] = true
				if firstVisible == -1 || si < firstVisible {
					firstVisible = si
				}
				if si > lastVisible {
					lastVisible = si
				}
			}
		}
		if firstVisible == -1 {
			return nil, fmt.Errorf("edit %d has no visible samples", e.index)
		}
		if err := checkEditCoverage(samples, visible, ptsOrder, mStartRat, mEndRat); err != nil {
			return nil, err
		}

		idrIdx, err := findEditIDR(samples, firstVisible, syncSet)
		if err != nil {
			return nil, err
		}

		prefix := buildPrefixNALs(samples[idrIdx].snapshot)
		prefixSize, err := prefixByteSize(prefix)
		if err != nil {
			return nil, err
		}

		for si := idrIdx; si <= lastVisible; si++ {
			s := samples[si]
			sampleSize, err := sampleOutputSize(s, si == idrIdx, prefix, prefixSize)
			if err != nil {
				return nil, err
			}
			if totalBytes > math.MaxUint64-sampleSize {
				return nil, errors.New("output size overflow")
			}
			out := outputSample{
				editIndex:   e.index,
				sourceIndex: si,
				byteOffset:  totalBytes,
				byteSize:    sampleSize,
				visible:     visible[si],
			}
			if si == idrIdx {
				out.prefixNALs = prefix
			}
			if visible[si] {
				startNum, endNum, err := visibleInterval(e, s, mediaTS, movieTS, mStartRat, mEndRat)
				if err != nil {
					return nil, err
				}
				out.visStartNum = startNum
				out.visEndNum = endNum
			}
			plan.output = append(plan.output, out)
			totalBytes += sampleSize
		}
	}

	plan.report.Samples = make([]AVCEditSample, len(plan.output))
	if len(plan.output) == 0 {
		return nil, errors.New("edit list contains no media edit to export")
	}
	for i, o := range plan.output {
		plan.report.Samples[i] = AVCEditSample{
			EditIndex:       uint32(o.editIndex),
			SourceSample:    uint32(o.sourceIndex) + 1,
			ByteOffset:      o.byteOffset,
			ByteSize:        o.byteSize,
			DTS:             samples[o.sourceIndex].dts,
			PTS:             samples[o.sourceIndex].pts,
			Visible:         o.visible,
			VisibleStartNum: o.visStartNum,
			VisibleEndNum:   o.visEndNum,
			VisibleDen:      0,
		}
		if o.visible {
			plan.report.Samples[i].VisibleDen = mediaTS
		}
	}
	return plan, nil
}

// presentationOrder returns sample indices sorted by PTS (insertion sort:
// presentation order is typically almost sorted in decode order).
func presentationOrder(samples []*sampleMeta) []int {
	order := make([]int, len(samples))
	for i := range order {
		order[i] = i
	}
	for i := 1; i < len(order); i++ {
		for j := i; j > 0 && samples[order[j]].pts < samples[order[j-1]].pts; j-- {
			order[j], order[j-1] = order[j-1], order[j]
		}
	}
	return order
}

// checkEditCoverage verifies the union of visible sample intervals, walked
// in presentation order, exactly covers the edit's media range. The first
// and last visible samples may cross the edit boundaries (they are clipped
// at presentation time); the interior must tile without gaps or overlaps.
func checkEditCoverage(samples []*sampleMeta, visible []bool, order []int, mStart, mEnd rat) error {
	seen := false
	var cur rat
	for _, si := range order {
		if !visible[si] {
			continue
		}
		s := samples[si]
		sStart := rat{num: s.pts, den: 1}
		sEnd, err := addInt64(s.pts, int64(s.delta))
		if err != nil {
			return err
		}
		endRat := rat{num: sEnd, den: 1}
		if !seen {
			if ratCmp(sStart, mStart) > 0 || ratCmp(endRat, mStart) <= 0 {
				return errors.New("edit media start is not covered by a visible sample")
			}
			seen = true
		} else if ratCmp(sStart, cur) != 0 {
			return errors.New("visible sample intervals are not contiguous inside the edit")
		}
		cur = endRat
		if ratCmp(cur, mEnd) >= 0 {
			return nil
		}
	}
	return errors.New("edit media range is not fully covered by visible samples")
}

// findEditIDR returns the nearest actual IDR at or before the first visible
// sample. When stss exists the chosen IDR must also be listed there.
func findEditIDR(samples []*sampleMeta, firstVisible int, syncSet map[uint32]struct{}) (int, error) {
	for si := firstVisible; si >= 0; si-- {
		if !samples[si].isIDR {
			continue
		}
		if syncSet != nil {
			if _, ok := syncSet[uint32(si)+1]; !ok {
				continue
			}
		}
		return si, nil
	}
	return -1, fmt.Errorf("no stss-listed IDR sample found before visible sample %d", firstVisible+1)
}

func buildPrefixNALs(snap avcstate.Snapshot) [][]byte {
	var prefix [][]byte
	for _, ps := range snap.SPS {
		prefix = append(prefix, ps.NAL)
	}
	for _, ps := range snap.PPS {
		prefix = append(prefix, ps.NAL)
	}
	if len(prefix) == 0 {
		// Ingest validation guarantees every slice has a known PPS/SPS.
		return nil
	}
	return prefix
}

func prefixByteSize(prefix [][]byte) (uint64, error) {
	var total uint64
	for _, nal := range prefix {
		if total > math.MaxUint64-uint64(len(nal))-4 {
			return 0, errors.New("prefix size overflow")
		}
		total += uint64(len(nal)) + 4
	}
	return total, nil
}

func sampleOutputSize(s *sampleMeta, first bool, prefix [][]byte, prefixSize uint64) (uint64, error) {
	var total uint64
	if first {
		total = prefixSize
	}
	for _, nal := range s.nalUnits {
		if nal.nalType == nalTypeSPS || nal.nalType == nalTypePPS {
			continue // re-emitted through the prefix instead
		}
		if total > math.MaxUint64-uint64(nal.length)-4 {
			return 0, errors.New("sample output size overflow")
		}
		total += uint64(nal.length) + 4
	}
	if total == 0 {
		return 0, errors.New("sample produced no output NAL units")
	}
	return total, nil
}

// visibleInterval computes the exact rational movie-tick endpoints of the
// visible part of one sample inside one edit.
func visibleInterval(e mediaEdit, s *sampleMeta, mediaTS, movieTS uint32, mStart, mEnd rat) (int64, int64, error) {
	sStart := rat{num: s.pts, den: 1}
	sEndNum, err := addInt64(s.pts, int64(s.delta))
	if err != nil {
		return 0, 0, err
	}
	sEnd := rat{num: sEndNum, den: 1}

	clipStart := maxRat(sStart, mStart)
	clipEnd := minRat(sEnd, mEnd)

	// Relative media-time endpoints, scaled to movie ticks over the media
	// denominator. mEnd clips back to the exact edit duration expression.
	relStart, err := subRat(clipStart, mStart)
	if err != nil {
		return 0, 0, err
	}
	relEnd, err := subRat(clipEnd, mStart)
	if err != nil {
		return 0, 0, err
	}
	startNum, err := relStart.movieTickNumerator(e.movieStart, movieTS, mediaTS)
	if err != nil {
		return 0, 0, err
	}
	endNum, err := relEnd.movieTickNumerator(e.movieStart, movieTS, mediaTS)
	if err != nil {
		return 0, 0, err
	}
	if endNum <= startNum {
		return 0, 0, errors.New("non-positive visible interval")
	}
	return startNum, endNum, nil
}

func writeExportPlan(r io.ReadSeeker, w io.Writer, plan *exportPlan) error {
	buf := make([]byte, 0, 256)
	for _, o := range plan.output {
		s := plan.samples[o.sourceIndex]
		for _, nal := range o.prefixNALs {
			if err := writeAll(w, annexBStartCode); err != nil {
				return err
			}
			if err := writeAll(w, nal); err != nil {
				return err
			}
		}
		if uint64(cap(buf)) < uint64(s.size) {
			buf = make([]byte, s.size)
		}
		buf = buf[:s.size]
		if _, err := r.Seek(int64(s.fileOffset), io.SeekStart); err != nil {
			return err
		}
		if _, err := io.ReadFull(r, buf); err != nil {
			return fmt.Errorf("source sample %d short read: %w", o.sourceIndex+1, err)
		}
		for _, nal := range s.nalUnits {
			if nal.nalType == nalTypeSPS || nal.nalType == nalTypePPS {
				continue
			}
			if err := writeAll(w, annexBStartCode); err != nil {
				return err
			}
			end, overflow := addU32(nal.offset, nal.length)
			if overflow || end > s.size {
				return errors.New("NAL exceeds sample bounds during copy")
			}
			if err := writeAll(w, buf[nal.offset:end]); err != nil {
				return err
			}
		}
	}
	return nil
}

func writeAll(w io.Writer, p []byte) error {
	n, err := w.Write(p)
	if err != nil {
		return err
	}
	if n != len(p) {
		return io.ErrShortWrite
	}
	return nil
}

// ---- rational arithmetic (exact, used for edit/sample boundary checks) ----

type rat struct {
	num int64
	den uint32 // always positive
}

func ratCmp(a, b rat) int {
	an := big.NewInt(a.num)
	an.Mul(an, big.NewInt(int64(b.den)))
	bn := big.NewInt(b.num)
	bn.Mul(bn, big.NewInt(int64(a.den)))
	return an.Cmp(bn)
}

func maxRat(a, b rat) rat {
	if ratCmp(a, b) >= 0 {
		return a
	}
	return b
}

func minRat(a, b rat) rat {
	if ratCmp(a, b) <= 0 {
		return a
	}
	return b
}

// subRat returns a-b reduced by their GCD. The reduced denominator is
// checked to fit in uint32 and the numerator in int64.
func subRat(a, b rat) (rat, error) {
	num := new(big.Int).Mul(big.NewInt(a.num), big.NewInt(int64(b.den)))
	num.Sub(num, new(big.Int).Mul(big.NewInt(b.num), big.NewInt(int64(a.den))))
	den := new(big.Int).Mul(big.NewInt(int64(a.den)), big.NewInt(int64(b.den)))
	if num.Sign() == 0 {
		return rat{num: 0, den: 1}, nil
	}
	g := new(big.Int).GCD(nil, nil, new(big.Int).Abs(num), den)
	num.Quo(num, g)
	den.Quo(den, g)
	if !den.IsInt64() || den.Int64() > math.MaxUint32 || den.Sign() <= 0 {
		return rat{}, errors.New("rational denominator out of range")
	}
	if !num.IsInt64() {
		return rat{}, errors.New("rational numerator out of range")
	}
	return rat{num: num.Int64(), den: uint32(den.Int64())}, nil
}

// movieTickNumerator converts a relative media-time rational into the exact
// movie-tick numerator over VisibleDen (the media timescale):
// movieStart*mediaTS + relativeMediaTime*movieTS.
func (x rat) movieTickNumerator(movieStart uint64, movieTS, mediaTS uint32) (int64, error) {
	// x = rel / x.den; multiply by movieTS and reduce against x.den.
	num, err := mulInt64U32(x.num, movieTS)
	if err != nil {
		return 0, err
	}
	if num%int64(x.den) != 0 {
		return 0, fmt.Errorf("edit boundary does not map to an exact media tick: %d/%d", x.num, x.den)
	}
	rel := num / int64(x.den)
	base, err := mulU64U32(movieStart, mediaTS)
	if err != nil {
		return 0, err
	}
	return addInt64(rel, base)
}

func mulU64U32(a uint64, b uint32) (int64, error) {
	hi, lo := bits.Mul64(a, uint64(b))
	if hi != 0 || lo > math.MaxInt64 {
		return 0, errors.New("integer overflow")
	}
	return int64(lo), nil
}

func mulInt64U32(a int64, b uint32) (int64, error) {
	if a == 0 {
		return 0, nil
	}
	neg := a < 0
	if neg {
		if a == math.MinInt64 {
			return 0, errors.New("integer overflow")
		}
		a = -a
	}
	hi, lo := bits.Mul64(uint64(a), uint64(b))
	if hi != 0 || lo > math.MaxInt64 {
		return 0, errors.New("integer overflow")
	}
	if neg {
		return -int64(lo), nil
	}
	return int64(lo), nil
}

func addInt64(a, b int64) (int64, error) {
	return addSigned(a, b)
}

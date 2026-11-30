package mp4

import (
	"encoding/binary"
	"fmt"
	"io"
)

const repackWorkBufSize = 64 * 1024

// BoxTypeSenc is the sample encryption box type from ISO/IEC 23001-7.  The
// library does not decode senc payloads, so only the type is declared here.
func BoxTypeSenc() BoxType { return StrToBoxType("senc") }

// RepackFragment rewrites the top level moof box at moofOffset, together with
// the media it references, into a compact media fragment.  The output begins
// at offset zero with a single moof box followed by a single mdat box.
//
// All tracks (traf boxes) are preserved in their original order.  Sample data
// is never decrypted or re-encoded: only the addressing metadata (tfhd, trun
// and saio) is rewritten.  The result is a media fragment, not a self
// contained file and not a complete initialization segment.
//
// RepackFragment seeks in r while planning and writing, and always restores
// r's original cursor, both on success and on failure.  Structural errors are
// detected before the first byte is written to w.  Input bytes are never
// modified.
func RepackFragment(r io.ReadSeeker, moofOffset uint64, w io.Writer) error {
	start, err := r.Seek(0, io.SeekCurrent)
	if err != nil {
		return err
	}
	defer func() {
		_, _ = r.Seek(start, io.SeekStart)
	}()

	fileSize, err := repackFileSize(r)
	if err != nil {
		return err
	}
	top, err := repackScanTopLevel(r, fileSize)
	if err != nil {
		return err
	}

	// Locate the requested moof, the media data boxes, and the (optional)
	// unique moov that provides track defaults.
	var moofInfo *BoxInfo
	var moovInfo *BoxInfo
	var mdatBodies []repackSpan
	for _, bi := range top {
		switch bi.Type {
		case BoxTypeMoof():
			if bi.Offset == moofOffset {
				if moofInfo != nil {
					return fmt.Errorf("mp4: duplicate top level moof at offset %d", moofOffset)
				}
				moofInfo = bi
			}
		case BoxTypeMdat():
			body := repackSpan{start: bi.Offset + bi.HeaderSize, end: bi.Offset + bi.Size}
			if body.start > body.end {
				return fmt.Errorf("mp4: invalid mdat at offset %d", bi.Offset)
			}
			mdatBodies = append(mdatBodies, body)
		case BoxTypeMoov():
			if moovInfo != nil {
				return fmt.Errorf("mp4: multiple moov boxes are not supported")
			}
			moovInfo = bi
		}
	}
	if moofInfo == nil {
		return fmt.Errorf("mp4: no top level moof at offset %d", moofOffset)
	}

	trex, err := repackReadTrex(r, moovInfo)
	if err != nil {
		return err
	}

	plan, err := repackBuildPlan(r, moofInfo, mdatBodies, trex)
	if err != nil {
		return err
	}
	if err := plan.layout(); err != nil {
		return err
	}
	return plan.write(r, w)
}

type repackTrexDefault struct {
	sampleDuration uint32
	sampleSize     uint32
}

// repackReadTrex collects the trex defaults from the unique moov/mvex.  A
// missing moov is accepted; it only fails if a default is actually consulted.
func repackReadTrex(r io.ReadSeeker, moov *BoxInfo) (map[uint32]repackTrexDefault, error) {
	out := make(map[uint32]repackTrexDefault)
	if moov == nil {
		return out, nil
	}
	children, err := repackScanChildren(r, moov)
	if err != nil {
		return nil, err
	}
	var mvex *BoxInfo
	for _, bi := range children {
		if bi.Type == BoxTypeMvex() {
			if mvex != nil {
				return nil, fmt.Errorf("mp4: multiple mvex boxes are not supported")
			}
			mvex = bi
		}
	}
	if mvex == nil {
		return out, nil
	}
	mvexChildren, err := repackScanChildren(r, mvex)
	if err != nil {
		return nil, err
	}
	for _, bi := range mvexChildren {
		if bi.Type != BoxTypeTrex() {
			continue
		}
		var trex Trex
		if err := repackParseBox(r, bi, &trex); err != nil {
			return nil, err
		}
		if _, ok := out[trex.TrackID]; ok {
			return nil, fmt.Errorf("mp4: duplicate trex for track %d", trex.TrackID)
		}
		out[trex.TrackID] = repackTrexDefault{
			sampleDuration: trex.DefaultSampleDuration,
			sampleSize:     trex.DefaultSampleSize,
		}
	}
	return out, nil
}

// Metadata models.

type repackSample struct {
	size uint64
	src  repackSpan // empty when size is zero
}

type repackTrun struct {
	bi      *BoxInfo
	box     *Trun
	samples []repackSample

	outStart uint64
	node     *repackNode
}

type repackTraf struct {
	bi      *BoxInfo
	trackID uint32
	base    uint64
	lastEnd uint64

	tfhd *Tfhd
	tfdt *BoxInfo

	children []*BoxInfo
	truns    []*repackTrun
	aux      *repackAux

	totalSamples uint64
	totalBytes   uint64
}

type repackPlan struct {
	moof         *BoxInfo
	moofChildren []*BoxInfo
	trafs        []*repackTraf

	totalSamples uint64
	sampleBytes  uint64
	externalSize uint64

	mdatBodySize   uint64
	mdatHeaderSize uint64

	moofNode *repackNode
}

func repackAllowedMoofChild(t BoxType) bool {
	switch t {
	case BoxTypeMfhd(), BoxTypeTraf(), BoxTypeFree():
		return true
	}
	return false
}

func repackAllowedTrafChild(t BoxType) bool {
	switch t {
	case BoxTypeTfhd(), BoxTypeTfdt(), BoxTypeTrun(), BoxTypeSaiz(), BoxTypeSaio(),
		BoxTypeSenc(), BoxTypeSgpd(), BoxTypeSbgp(), BoxTypeSdtp(), BoxTypeFree():
		return true
	}
	return false
}

func repackBuildPlan(r io.ReadSeeker, moofInfo *BoxInfo, mdatBodies []repackSpan, trex map[uint32]repackTrexDefault) (*repackPlan, error) {
	moofChildren, err := repackScanChildren(r, moofInfo)
	if err != nil {
		return nil, err
	}
	for _, bi := range moofChildren {
		if !repackAllowedMoofChild(bi.Type) {
			return nil, fmt.Errorf("mp4: unsupported box %s inside moof at offset %d", bi.Type.String(), bi.Offset)
		}
	}

	plan := &repackPlan{moof: moofInfo, moofChildren: moofChildren}
	trackIDs := make(map[uint32]bool)

	for _, trafInfo := range moofChildren {
		if trafInfo.Type != BoxTypeTraf() {
			continue
		}
		var prevEnd uint64
		hasPrev := len(plan.trafs) != 0
		if hasPrev {
			prevEnd = plan.trafs[len(plan.trafs)-1].lastEnd
		}
		traf, err := repackBuildTraf(r, trafInfo, moofInfo.Offset, mdatBodies, trex, prevEnd, hasPrev)
		if err != nil {
			return nil, err
		}
		if trackIDs[traf.trackID] {
			return nil, fmt.Errorf("mp4: duplicate track ID %d in moof", traf.trackID)
		}
		trackIDs[traf.trackID] = true
		plan.trafs = append(plan.trafs, traf)
		plan.totalSamples += traf.totalSamples
		var addOK bool
		plan.sampleBytes, addOK = repackAdd(plan.sampleBytes, traf.totalBytes)
		if !addOK {
			return nil, fmt.Errorf("mp4: output mdat size overflow")
		}
		if traf.aux != nil && !traf.aux.embedded {
			var extOK bool
			plan.externalSize, extOK = repackAdd(plan.externalSize, traf.aux.total)
			if !extOK {
				return nil, fmt.Errorf("mp4: output mdat size overflow")
			}
		}
	}

	if err := repackCheckAuxOverlaps(plan.trafs); err != nil {
		return nil, err
	}

	var ok bool
	plan.mdatBodySize, ok = repackAdd(plan.sampleBytes, plan.externalSize)
	if !ok {
		return nil, fmt.Errorf("mp4: output mdat size overflow")
	}
	plan.mdatHeaderSize, ok = repackHeaderSize(plan.mdatBodySize)
	if !ok {
		return nil, fmt.Errorf("mp4: output mdat size overflow")
	}
	return plan, nil
}

func repackBuildTraf(r io.ReadSeeker, trafInfo *BoxInfo, moofOffset uint64, mdatBodies []repackSpan, trex map[uint32]repackTrexDefault, prevEnd uint64, hasPrev bool) (*repackTraf, error) {
	children, err := repackScanChildren(r, trafInfo)
	if err != nil {
		return nil, err
	}
	for _, bi := range children {
		if !repackAllowedTrafChild(bi.Type) {
			return nil, fmt.Errorf("mp4: unsupported box %s inside traf at offset %d", bi.Type.String(), bi.Offset)
		}
	}

	traf := &repackTraf{bi: trafInfo, children: children}

	var tfhdInfo *BoxInfo
	for _, bi := range children {
		switch bi.Type {
		case BoxTypeTfhd():
			if tfhdInfo != nil {
				return nil, fmt.Errorf("mp4: duplicate tfhd at offset %d", bi.Offset)
			}
			tfhdInfo = bi
		case BoxTypeTfdt():
			if traf.tfdt != nil {
				return nil, fmt.Errorf("mp4: duplicate tfdt at offset %d", bi.Offset)
			}
			traf.tfdt = bi
		}
	}
	if tfhdInfo == nil {
		return nil, fmt.Errorf("mp4: missing tfhd in traf at offset %d", trafInfo.Offset)
	}
	var tfhd Tfhd
	if err := repackParseBox(r, tfhdInfo, &tfhd); err != nil {
		return nil, err
	}
	traf.tfhd = &tfhd
	traf.trackID = tfhd.TrackID
	if traf.trackID == 0 {
		return nil, fmt.Errorf("mp4: traf at offset %d has track ID 0", trafInfo.Offset)
	}

	hasAbs := tfhd.CheckFlag(TfhdBaseDataOffsetPresent)
	hasMoof := tfhd.CheckFlag(TfhdDefaultBaseIsMoof)
	if hasAbs && hasMoof {
		return nil, fmt.Errorf("mp4: tfhd at offset %d has both base_data_offset and default-base-is-moof", tfhdInfo.Offset)
	}
	switch {
	case hasAbs:
		traf.base = tfhd.BaseDataOffset
	case hasMoof:
		traf.base = moofOffset
	case hasPrev:
		traf.base = prevEnd
	default:
		traf.base = moofOffset
	}

	// Resolve every run against the original file coordinates.
	cursor := traf.base
	first := true
	for _, bi := range children {
		if bi.Type != BoxTypeTrun() {
			continue
		}
		var trun Trun
		if err := repackParseBox(r, bi, &trun); err != nil {
			return nil, err
		}
		if err := repackValidateTrun(&trun); err != nil {
			return nil, err
		}

		runStart := cursor
		if trun.CheckFlag(0x000001) {
			offset, ok := repackAddInt32(traf.base, trun.DataOffset)
			if !ok {
				return nil, fmt.Errorf("mp4: trun data offset out of range at offset %d", bi.Offset)
			}
			runStart = offset
		} else if first {
			runStart = traf.base
		}

		sizes, err := repackResolveSizes(&trun, &tfhd, trex, traf.trackID)
		if err != nil {
			return nil, err
		}

		run := &repackTrun{bi: bi, box: &trun}
		pos := runStart
		for _, size := range sizes {
			sample := repackSample{size: uint64(size)}
			if size > 0 {
				end, ok := repackAdd(pos, uint64(size))
				if !ok {
					return nil, fmt.Errorf("mp4: sample range overflow at trun offset %d", bi.Offset)
				}
				span := repackSpan{start: pos, end: end}
				if !repackIsMdatContained(mdatBodies, span) {
					return nil, fmt.Errorf("mp4: sample [%d,%d) is not contained in an mdat body", span.start, span.end)
				}
				sample.src = span
				pos = end
			}
			run.samples = append(run.samples, sample)
			traf.totalSamples++
		}
		traf.totalBytes += pos - runStart
		traf.truns = append(traf.truns, run)
		cursor = pos
		first = false
	}
	traf.lastEnd = cursor

	aux, err := repackBuildAux(r, traf, children, mdatBodies)
	if err != nil {
		return nil, err
	}
	traf.aux = aux
	return traf, nil
}

func repackValidateTrun(trun *Trun) error {
	if uint64(len(trun.Entries)) != uint64(trun.SampleCount) {
		return fmt.Errorf("mp4: trun sample count %d does not match %d entries", trun.SampleCount, len(trun.Entries))
	}
	return nil
}

// repackResolveSizes returns each sample size following the trun -> tfhd ->
// trex order.  Explicit zero sizes are preserved.
func repackResolveSizes(trun *Trun, tfhd *Tfhd, trex map[uint32]repackTrexDefault, trackID uint32) ([]uint32, error) {
	sizes := make([]uint32, trun.SampleCount)
	switch {
	case trun.CheckFlag(0x000200):
		for i := range sizes {
			sizes[i] = trun.Entries[i].SampleSize
		}
	case tfhd.CheckFlag(TfhdDefaultSampleSizePresent):
		for i := range sizes {
			sizes[i] = tfhd.DefaultSampleSize
		}
	default:
		def, ok := trex[trackID]
		if !ok {
			return nil, fmt.Errorf("mp4: sample size is not specified and track %d has no trex", trackID)
		}
		for i := range sizes {
			sizes[i] = def.sampleSize
		}
	}
	return sizes, nil
}

func repackIsMdatContained(bodies []repackSpan, s repackSpan) bool {
	for _, body := range bodies {
		if repackContains(body, s) {
			return true
		}
	}
	return false
}

// Auxiliary records (saiz/saio/senc).

type repackAux struct {
	traf *repackTraf

	saiz     *Saiz
	saioInfo *BoxInfo
	saizInfo *BoxInfo
	sencInfo *BoxInfo

	auxPresent bool
	auxType    [4]byte
	auxParam   uint32

	sizes []uint8
	total uint64

	// Input record range in original file coordinates.
	addr repackSpan

	embedded bool

	// Output state.
	version  uint8
	newAddr  uint64
	saioNode *repackNode
	sencNode *repackNode
}

func repackBuildAux(r io.ReadSeeker, traf *repackTraf, children []*BoxInfo, mdatBodies []repackSpan) (*repackAux, error) {
	var saizInfo, saioInfo, sencInfo *BoxInfo
	for _, bi := range children {
		switch bi.Type {
		case BoxTypeSaiz():
			if saizInfo != nil {
				return nil, fmt.Errorf("mp4: duplicate saiz at offset %d", bi.Offset)
			}
			saizInfo = bi
		case BoxTypeSaio():
			if saioInfo != nil {
				return nil, fmt.Errorf("mp4: duplicate saio at offset %d", bi.Offset)
			}
			saioInfo = bi
		case BoxTypeSenc():
			if sencInfo != nil {
				return nil, fmt.Errorf("mp4: duplicate senc at offset %d", bi.Offset)
			}
			sencInfo = bi
		}
	}

	if saizInfo == nil && saioInfo == nil {
		if sencInfo != nil {
			return nil, fmt.Errorf("mp4: orphan senc at offset %d", sencInfo.Offset)
		}
		return nil, nil
	}
	if saizInfo == nil || saioInfo == nil {
		return nil, fmt.Errorf("mp4: saiz and saio must appear together in traf at offset %d", traf.bi.Offset)
	}

	var saiz Saiz
	if err := repackParseBox(r, saizInfo, &saiz); err != nil {
		return nil, err
	}
	var saio Saio
	if err := repackParseBox(r, saioInfo, &saio); err != nil {
		return nil, err
	}

	aux := &repackAux{traf: traf, saiz: &saiz, saioInfo: saioInfo, saizInfo: saizInfo}

	if uint64(saiz.SampleCount) != traf.totalSamples {
		return nil, fmt.Errorf("mp4: saiz sample count %d does not match traf sample count %d", saiz.SampleCount, traf.totalSamples)
	}
	if saio.EntryCount != 1 {
		return nil, fmt.Errorf("mp4: saio must have exactly one offset entry, got %d", saio.EntryCount)
	}

	saizAux := saiz.CheckFlag(0x000001)
	saioAux := saio.CheckFlag(0x000001)
	if saizAux != saioAux {
		return nil, fmt.Errorf("mp4: saiz/saio aux_info_type presence mismatch")
	}
	if saizAux && (saiz.AuxInfoType != saio.AuxInfoType || saiz.AuxInfoTypeParameter != saio.AuxInfoTypeParameter) {
		return nil, fmt.Errorf("mp4: saiz/saio aux_info_type mismatch")
	}
	aux.auxPresent = saizAux
	aux.auxType = saiz.AuxInfoType
	aux.auxParam = saiz.AuxInfoTypeParameter

	aux.sizes = make([]uint8, saiz.SampleCount)
	if saiz.DefaultSampleInfoSize != 0 {
		for i := range aux.sizes {
			aux.sizes[i] = saiz.DefaultSampleInfoSize
		}
	} else {
		if uint64(len(saiz.SampleInfoSize)) != uint64(saiz.SampleCount) {
			return nil, fmt.Errorf("mp4: saiz per-sample sizes do not match sample count")
		}
		copy(aux.sizes, saiz.SampleInfoSize)
	}
	for _, size := range aux.sizes {
		var ok bool
		aux.total, ok = repackAdd(aux.total, uint64(size))
		if !ok {
			return nil, fmt.Errorf("mp4: auxiliary record size overflow")
		}
	}

	recStart, ok := repackAdd(traf.base, saio.GetOffset(0))
	if !ok {
		return nil, fmt.Errorf("mp4: saio offset overflows the traf base")
	}
	recEnd, ok := repackAdd(recStart, aux.total)
	if !ok {
		return nil, fmt.Errorf("mp4: saio record range overflow")
	}
	aux.addr = repackSpan{start: recStart, end: recEnd}

	var sencRecords repackSpan
	var sencPayloadSize uint64
	if sencInfo != nil {
		payloadSize, err := repackPayloadSize(sencInfo)
		if err != nil {
			return nil, err
		}
		if payloadSize < 8 {
			return nil, fmt.Errorf("mp4: truncated senc at offset %d", sencInfo.Offset)
		}
		sencPayloadSize = payloadSize
		aux.sencInfo = sencInfo
		count, err := repackReadU32At(r, sencInfo.Offset+sencInfo.HeaderSize+4)
		if err != nil {
			return nil, err
		}
		if uint64(count) != uint64(saiz.SampleCount) {
			return nil, fmt.Errorf("mp4: senc sample count %d does not match saiz sample count %d", count, saiz.SampleCount)
		}
		if sencPayloadSize != 8+aux.total {
			return nil, fmt.Errorf("mp4: senc payload size %d does not match saiz records %d", sencPayloadSize, aux.total)
		}
		sencRecords = repackSpan{start: sencInfo.Offset + sencInfo.HeaderSize + 8, end: sencInfo.Offset + sencInfo.Size}
	}

	// The records live either inside a top-level mdat body or inside this
	// traf's senc box, never both.
	switch {
	case repackIsMdatContained(mdatBodies, aux.addr):
		if sencInfo != nil {
			return nil, fmt.Errorf("mp4: traf has both a senc box and external auxiliary records")
		}
		aux.embedded = false
	case sencInfo != nil && aux.addr.start == sencRecords.start && aux.addr.end == sencRecords.end:
		aux.embedded = true
	case aux.total == 0 && sencInfo != nil && aux.addr.empty() && sencRecords.empty():
		// No records at all, but an empty senc is present.
		aux.embedded = true
	case aux.total == 0 && sencInfo == nil:
		// No records to migrate; rewrite the empty saio in place.
		aux.embedded = false
	default:
		return nil, fmt.Errorf("mp4: saio record range neither lies in an mdat nor matches the senc records")
	}
	return aux, nil
}

// repackCheckAuxOverlaps rejects auxiliary records that overlap samples or one
// another.
func repackCheckAuxOverlaps(trafs []*repackTraf) error {
	var auxes []*repackAux
	for _, traf := range trafs {
		if traf.aux != nil {
			auxes = append(auxes, traf.aux)
		}
	}
	for _, aux := range auxes {
		if aux.addr.empty() {
			continue
		}
		for _, traf := range trafs {
			for _, trun := range traf.truns {
				for _, sample := range trun.samples {
					if sample.size == 0 {
						continue
					}
					if repackOverlap(aux.addr, sample.src) {
						return fmt.Errorf("mp4: auxiliary record [%d,%d) overlaps sample [%d,%d)",
							aux.addr.start, aux.addr.end, sample.src.start, sample.src.end)
					}
				}
			}
		}
	}
	for i := 0; i < len(auxes); i++ {
		if auxes[i].addr.empty() {
			continue
		}
		for j := i + 1; j < len(auxes); j++ {
			if auxes[j].addr.empty() {
				continue
			}
			if repackOverlap(auxes[i].addr, auxes[j].addr) {
				return fmt.Errorf("mp4: auxiliary records overlap")
			}
		}
	}
	return nil
}

// Layout.

func (p *repackPlan) layout() error {
	if err := p.buildNodes(); err != nil {
		return err
	}

	// saio addresses depend on the moof size and vice versa (a saio version
	// change grows the box).  Iterate until the version choices are stable.
	for iter := 0; iter < 8; iter++ {
		if err := p.finalize(); err != nil {
			return err
		}
		changed := false
		if err := p.updateAux(&changed); err != nil {
			return err
		}
		if !changed {
			break
		}
		if iter == 7 {
			return fmt.Errorf("mp4: failed to converge on saio layout")
		}
	}

	sampleStart, err := p.sampleStart()
	if err != nil {
		return err
	}

	// Encode trun data offsets against the final sample start.
	cursor := sampleStart
	for _, traf := range p.trafs {
		for _, trun := range traf.truns {
			offset, ok := repackToInt32(cursor)
			if !ok {
				return fmt.Errorf("mp4: output run offset %d does not fit in int32", cursor)
			}
			trun.outStart = cursor
			trun.node.setPayload(repackEncodeTrun(trun.box, offset))
			for _, sample := range trun.samples {
				cursor, ok = repackAdd(cursor, sample.size)
				if !ok {
					return fmt.Errorf("mp4: output sample offset overflow")
				}
			}
		}
	}

	// The trun payload keeps its size, so sizes and addresses are unchanged.
	if err := p.finalize(); err != nil {
		return err
	}
	finalStart, err := p.sampleStart()
	if err != nil {
		return err
	}
	if finalStart != sampleStart {
		return fmt.Errorf("mp4: internal layout instability")
	}
	changed := false
	if err := p.updateAux(&changed); err != nil {
		return err
	}
	if changed {
		return fmt.Errorf("mp4: internal saio version instability")
	}
	return nil
}

func (p *repackPlan) finalize() error {
	if _, err := p.moofNode.finalizeSize(); err != nil {
		return err
	}
	return p.moofNode.assignOffset(0)
}

func (p *repackPlan) sampleStart() (uint64, error) {
	start, ok := repackAdd(p.moofNode.size, p.mdatHeaderSize)
	if !ok {
		return 0, fmt.Errorf("mp4: output offset overflow")
	}
	return start, nil
}

func (p *repackPlan) updateAux(changed *bool) error {
	start, err := p.sampleStart()
	if err != nil {
		return err
	}
	cursor, ok := repackAdd(start, p.sampleBytes)
	if !ok {
		return fmt.Errorf("mp4: output offset overflow")
	}
	for _, traf := range p.trafs {
		aux := traf.aux
		if aux == nil {
			continue
		}
		var addr uint64
		if aux.embedded {
			if aux.sencNode == nil {
				return fmt.Errorf("mp4: internal error: embedded records without senc")
			}
			addr, ok = repackAdd(aux.sencNode.offset, aux.sencNode.headerSize)
			if !ok {
				return fmt.Errorf("mp4: output offset overflow")
			}
			addr, ok = repackAdd(addr, 8)
			if !ok {
				return fmt.Errorf("mp4: output offset overflow")
			}
		} else {
			addr = cursor
			cursor, ok = repackAdd(cursor, aux.total)
			if !ok {
				return fmt.Errorf("mp4: output offset overflow")
			}
		}
		version := repackSaioVersion(addr)
		if version != aux.version {
			*changed = true
			aux.version = version
		}
		aux.newAddr = addr
		aux.saioNode.setPayload(repackEncodeSaio(aux, version, addr))
	}
	return nil
}

// repackSaioVersion chooses the smallest saio version that can hold addr.
func repackSaioVersion(addr uint64) uint8 {
	if addr > repackMaxUint32 {
		return 1
	}
	return 0
}

// repackEncodeSaio renders the output saio payload using the original box's
// fields and the new version/offset.
func repackEncodeSaio(aux *repackAux, version uint8, addr uint64) []byte {
	var flags uint32
	if aux.auxPresent {
		flags = 0x000001
	}
	payload := make([]byte, 0, 4+8+4+8)
	payload = append(payload, version)
	payload = append(payload, byte(flags>>16), byte(flags>>8), byte(flags))
	if aux.auxPresent {
		payload = append(payload, aux.auxType[:]...)
		payload = repackAppendU32(payload, aux.auxParam)
	}
	payload = repackAppendU32(payload, 1)
	if version == 0 {
		payload = repackAppendU32(payload, uint32(addr))
	} else {
		payload = repackAppendU64(payload, addr)
	}
	return payload
}

// tfhd rendering.

func repackEncodeTfhd(tfhd *Tfhd) []byte {
	flags := tfhd.GetFlags()
	flags &^= TfhdBaseDataOffsetPresent
	flags |= TfhdDefaultBaseIsMoof

	payload := make([]byte, 0, 4+4+4*6)
	payload = append(payload, tfhd.Version, byte(flags>>16), byte(flags>>8), byte(flags))
	payload = repackAppendU32(payload, tfhd.TrackID)
	if flags&TfhdSampleDescriptionIndexPresent != 0 {
		payload = repackAppendU32(payload, tfhd.SampleDescriptionIndex)
	}
	if flags&TfhdDefaultSampleDurationPresent != 0 {
		payload = repackAppendU32(payload, tfhd.DefaultSampleDuration)
	}
	if flags&TfhdDefaultSampleSizePresent != 0 {
		payload = repackAppendU32(payload, tfhd.DefaultSampleSize)
	}
	if flags&TfhdDefaultSampleFlagsPresent != 0 {
		payload = repackAppendU32(payload, tfhd.DefaultSampleFlags)
	}
	return payload
}

// Trun rendering.

// repackEncodeTrun renders a trun payload with the data offset always present.
func repackEncodeTrun(trun *Trun, dataOffset int32) []byte {
	flags := trun.GetFlags() | 0x000001
	payload := make([]byte, 0, 4+4+4+4+len(trun.Entries)*16)
	payload = append(payload, trun.Version, byte(flags>>16), byte(flags>>8), byte(flags))
	payload = repackAppendU32(payload, trun.SampleCount)
	payload = repackAppendU32(payload, uint32(dataOffset))
	if trun.CheckFlag(0x000004) {
		payload = repackAppendU32(payload, trun.FirstSampleFlags)
	}
	for i := range trun.Entries {
		entry := &trun.Entries[i]
		if trun.CheckFlag(0x000100) {
			payload = repackAppendU32(payload, entry.SampleDuration)
		}
		if trun.CheckFlag(0x000200) {
			payload = repackAppendU32(payload, entry.SampleSize)
		}
		if trun.CheckFlag(0x000400) {
			payload = repackAppendU32(payload, entry.SampleFlags)
		}
		if trun.CheckFlag(0x000800) {
			if trun.Version == 0 {
				payload = repackAppendU32(payload, entry.SampleCompositionTimeOffsetV0)
			} else {
				payload = repackAppendU32(payload, uint32(entry.SampleCompositionTimeOffsetV1))
			}
		}
	}
	return payload
}

// Node construction.

func (p *repackPlan) buildNodes() error {
	trafByInfo := make(map[*BoxInfo]*repackTraf, len(p.trafs))
	for _, traf := range p.trafs {
		trafByInfo[traf.bi] = traf
	}

	p.moofNode = repackContainerNode(BoxTypeMoof(), nil)
	for _, child := range p.moofChildren {
		if child.Type != BoxTypeTraf() {
			node, err := repackSourceNode(child)
			if err != nil {
				return err
			}
			p.moofNode.children = append(p.moofNode.children, node)
			continue
		}
		traf := trafByInfo[child]
		if traf == nil {
			return fmt.Errorf("mp4: internal error: unknown traf")
		}
		node := repackContainerNode(BoxTypeTraf(), nil)
		if err := buildTrafNodes(traf, node); err != nil {
			return err
		}
		p.moofNode.children = append(p.moofNode.children, node)
	}
	return nil
}

func buildTrafNodes(traf *repackTraf, node *repackNode) error {
	trunByInfo := make(map[*BoxInfo]*repackTrun, len(traf.truns))
	for _, trun := range traf.truns {
		trunByInfo[trun.bi] = trun
	}

	for _, child := range traf.children {
		switch child.Type {
		case BoxTypeTfhd():
			node.children = append(node.children, repackMemoryNode(BoxTypeTfhd(), repackEncodeTfhd(traf.tfhd)))
		case BoxTypeTrun():
			trun := trunByInfo[child]
			if trun == nil {
				return fmt.Errorf("mp4: internal error: unknown trun")
			}
			// Placeholder payload; it has the same size as the final encoding.
			trunNode := repackMemoryNode(BoxTypeTrun(), repackEncodeTrun(trun.box, 0))
			trun.node = trunNode
			node.children = append(node.children, trunNode)
		case BoxTypeSaio():
			if traf.aux == nil {
				return fmt.Errorf("mp4: internal error: saio without aux")
			}
			saioNode := repackMemoryNode(BoxTypeSaio(), repackEncodeSaio(traf.aux, 0, 0))
			traf.aux.saioNode = saioNode
			node.children = append(node.children, saioNode)
		case BoxTypeSenc():
			sencNode, err := repackSourceNode(child)
			if err != nil {
				return err
			}
			if traf.aux != nil && traf.aux.sencInfo == child {
				traf.aux.sencNode = sencNode
			}
			node.children = append(node.children, sencNode)
		default:
			srcNode, err := repackSourceNode(child)
			if err != nil {
				return err
			}
			node.children = append(node.children, srcNode)
		}
	}
	return nil
}

// Output.

func (p *repackPlan) write(r io.ReadSeeker, w io.Writer) error {
	buf := make([]byte, repackWorkBufSize)

	if err := repackWriteNode(w, p.moofNode, r, buf); err != nil {
		return err
	}

	mdatSize, ok := repackAdd(p.mdatHeaderSize, p.mdatBodySize)
	if !ok {
		return fmt.Errorf("mp4: output mdat size overflow")
	}
	mdatHeader, err := repackEncodeHeader(BoxTypeMdat(), mdatSize, p.mdatHeaderSize)
	if err != nil {
		return err
	}
	if err := repackWriteAll(w, mdatHeader); err != nil {
		return err
	}

	// Samples in traf -> trun -> sample order.
	for _, traf := range p.trafs {
		for _, trun := range traf.truns {
			for _, sample := range trun.samples {
				if sample.size == 0 {
					continue
				}
				if err := repackSeek(r, sample.src.start); err != nil {
					return err
				}
				if err := repackCopyN(w, r, sample.size, buf); err != nil {
					return err
				}
			}
		}
	}

	// External auxiliary records, after all samples, in traf order.
	for _, traf := range p.trafs {
		aux := traf.aux
		if aux == nil || aux.embedded || aux.total == 0 {
			continue
		}
		if err := repackSeek(r, aux.addr.start); err != nil {
			return err
		}
		if err := repackCopyN(w, r, aux.total, buf); err != nil {
			return err
		}
	}
	return nil
}

func repackAppendU32(dst []byte, v uint32) []byte {
	var buf [4]byte
	binary.BigEndian.PutUint32(buf[:], v)
	return append(dst, buf[:]...)
}

func repackAppendU64(dst []byte, v uint64) []byte {
	var buf [8]byte
	binary.BigEndian.PutUint64(buf[:], v)
	return append(dst, buf[:]...)
}

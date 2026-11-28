package mp4

import (
	"fmt"
	"io"
	"math"
	"math/bits"
	"sort"
)

// compactCopyBufferSize bounds the memory used while copying retained sample
// payloads from the input file to the output mdat.
const compactCopyBufferSize = 1 << 20

// CompactEditedFile rewrites the progressive MP4 read from in into the
// self-contained MP4 written to out, keeping only the media that the tracks'
// edit lists actually present. An NLE that trims a movie by editing elst
// alone leaves the unused parts of the original media in mdat; compaction
// drops those bytes, rebuilds every per-sample table and copies the retained
// payload into a fresh mdat.
//
// The input box tree and the input bytes are never modified. The movie and
// media timescales, mvhd/tkhd display durations, track IDs, track attributes
// and sample descriptions are preserved. The supported input is one
// closed-GOP video track plus an optional audio track: unencrypted,
// non-fragmented, with a single mdat, possibly interleaved chunks and
// description switches. Edit lists use positive-duration rate-1 media edits
// and media_time -1 empty edits; a track without an edit list is treated as
// one full interval from media time zero. All structural and timeline
// validation happens before anything is written to out; I/O errors are
// returned as they occur, and bytes already written are not rolled back.
func CompactEditedFile(in io.ReadSeeker, out io.Writer) error {
	parsed, err := DecodeFile(in, WithDecodeMode(DecModeLazyMdat))
	if err != nil {
		return err
	}
	if parsed.IsFragmented() {
		return fmt.Errorf("compact edited file: fragmented files are not supported")
	}
	if parsed.Moov == nil {
		return fmt.Errorf("compact edited file: no moov box found")
	}
	if parsed.Moov.Mvhd == nil {
		return fmt.Errorf("compact edited file: moov box lacks mvhd")
	}
	movieTS := parsed.Moov.Mvhd.Timescale
	if movieTS == 0 {
		return fmt.Errorf("compact edited file: mvhd has zero movie timescale")
	}
	if len(parsed.Moov.Traks) == 0 {
		return fmt.Errorf("compact edited file: moov has no tracks")
	}
	var nrMdat int
	for _, child := range parsed.Children {
		if mdat, ok := child.(*MdatBox); ok {
			if mdat.Size()-mdat.HeaderSize() > 0 {
				nrMdat++
			}
		}
	}
	if nrMdat != 1 {
		return fmt.Errorf("compact edited file: expected exactly one non-empty mdat box, got %d", nrMdat)
	}
	mdat := parsed.Mdat
	if mdat == nil || !mdat.IsLazy() {
		return fmt.Errorf("compact edited file: mdat payload must be decoded lazily")
	}
	fileSize, err := in.Seek(0, io.SeekEnd)
	if err != nil {
		return err
	}
	if fileSize < 0 {
		return fmt.Errorf("compact edited file: negative file size %d", fileSize)
	}
	payloadStart := mdat.PayloadAbsoluteOffset()
	payloadLimit := uint64(fileSize)
	if lazyEnd := mdat.PayloadAbsoluteOffset() + mdat.GetLazyDataSize(); lazyEnd < payloadLimit {
		payloadLimit = lazyEnd
	}

	plans := make([]*compactPlan, 0, len(parsed.Moov.Traks))
	for _, trak := range parsed.Moov.Traks {
		plan, perr := planTrackCompaction(trak, movieTS)
		if perr != nil {
			return perr
		}
		if verr := validatePlanByteRanges(plan, payloadStart, payloadLimit); verr != nil {
			return verr
		}
		plans = append(plans, plan)
	}

	cloneBox, err := CloneBox(parsed.Moov)
	if err != nil {
		return err
	}
	cloneMoov, ok := cloneBox.(*MoovBox)
	if !ok {
		return fmt.Errorf("compact edited file: cloned moov has type %T", cloneBox)
	}
	if len(cloneMoov.Traks) != len(plans) {
		return fmt.Errorf("compact edited file: clone kept %d tracks, planned %d", len(cloneMoov.Traks), len(plans))
	}
	for i, plan := range plans {
		if err := rebuildCompactedTrack(cloneMoov.Traks[i], plan); err != nil {
			return err
		}
	}

	// Build the output top-level layout: every input box except mdat, with the
	// rebuilt moov taking the place of the source moov, followed by the mdat.
	nonMdat := make([]Box, 0, len(parsed.Children))
	for _, child := range parsed.Children {
		switch box := child.(type) {
		case *MdatBox:
			continue
		case *MoovBox:
			nonMdat = append(nonMdat, cloneMoov)
		default:
			cloned, cerr := CloneBox(box)
			if cerr != nil {
				return cerr
			}
			nonMdat = append(nonMdat, cloned)
		}
	}
	var payloadSize uint64
	for _, plan := range plans {
		for _, chunk := range plan.chunks {
			if chunk.size > math.MaxUint64-payloadSize {
				return fmt.Errorf("compact edited file: output payload size overflows")
			}
			payloadSize += chunk.size
		}
	}
	mdatHeaderSize := uint64(boxHeaderSize)
	if payloadSize+uint64(boxHeaderSize) > math.MaxUint32 {
		mdatHeaderSize += largeSizeLen
	}
	headerSize := func() uint64 {
		var total uint64
		for _, box := range nonMdat {
			total += box.Size()
		}
		return total + mdatHeaderSize
	}
	dataStart := headerSize()
	if dataStart+payloadSize > math.MaxUint32 {
		switchToCompactCo64(cloneMoov, plans)
		dataStart = headerSize()
	}
	if err := assignCompactChunkOffsets(cloneMoov, plans, dataStart); err != nil {
		return err
	}

	// All validation and table construction is done from here on.
	for _, box := range nonMdat {
		if err := box.Encode(out); err != nil {
			return err
		}
	}
	if err := EncodeHeaderWithSize("mdat", payloadSize+mdatHeaderSize, mdatHeaderSize != boxHeaderSize, out); err != nil {
		return err
	}
	return copyCompactPayload(in, out, plans)
}

// planTrackCompaction performs the full structural and timeline analysis of
// one track and returns its compaction plan without mutating any input box.
func planTrackCompaction(trak *TrakBox, movieTS uint32) (*compactPlan, error) {
	if trak == nil || trak.Tkhd == nil || trak.Mdia == nil || trak.Mdia.Mdhd == nil || trak.Mdia.Hdlr == nil {
		return nil, fmt.Errorf("compact edited file: trak box lacks tkhd, mdhd or hdlr")
	}
	trackID := trak.Tkhd.TrackID
	mediaTS := trak.Mdia.Mdhd.Timescale
	if mediaTS == 0 {
		return nil, fmt.Errorf("track %d: mdhd has zero media timescale", trackID)
	}
	if err := trak.CheckDataIsSelfContained(); err != nil {
		return nil, err
	}
	if stbl := trak.Mdia.Minf.Stbl; stbl != nil && stbl.Stsd != nil {
		// encv/enca sample entries carry encrypted sample data, which is outside the supported input.
		for _, sampleEntry := range stbl.Stsd.Children {
			switch sampleEntry.Type() {
			case "encv", "enca":
				return nil, fmt.Errorf("track %d: encrypted sample entry %q is not supported", trackID, sampleEntry.Type())
			}
		}
	}
	layout, err := buildSourceLayout(trak)
	if err != nil {
		return nil, err
	}
	isVideo := trak.Mdia.Hdlr.HandlerType == "vide"
	intervals, err := layout.displayIntervals(trackID, isVideo)
	if err != nil {
		return nil, err
	}
	edits, err := normalizeMediaEdits(trak, movieTS, mediaTS, layout)
	if err != nil {
		return nil, err
	}
	plan := &compactPlan{trak: trak, isVideo: isVideo, nrSources: layout.nrSamples}
	if len(edits) == 0 {
		// No edit list: the whole media timeline from zero is presented.
		if layout.nrSamples > 0 {
			plan.ranges = []compactRange{{first: 1, last: layout.nrSamples}}
		}
	} else {
		var rawRanges []compactRange
		for _, edit := range edits {
			if edit.empty {
				continue // empty edits present no media and own no samples
			}
			r, err := retainedRangeForEdit(trackID, edit, layout, intervals, isVideo)
			if err != nil {
				return nil, err
			}
			rawRanges = append(rawRanges, r)
		}
		plan.ranges = mergeSampleRanges(rawRanges)
	}
	plan.mediaEnd, err = assignShifts(plan.ranges, layout)
	if err != nil {
		return nil, err
	}
	if len(edits) > 0 {
		// Each non-empty edit is shifted by the shift of the union component
		// holding its first visible sample, so repeated and out-of-order edits
		// never point at an earlier, similar-looking fragment.
		plan.editShifts = make([]int64, 0, len(edits))
		for _, edit := range edits {
			if edit.empty {
				continue
			}
			firstVisible, ferr := firstVisibleSampleNr(trackID, edit, layout, intervals)
			if ferr != nil {
				return nil, ferr
			}
			shift, ferr := shiftForSample(plan.ranges, firstVisible+1)
			if ferr != nil {
				return nil, ferr
			}
			plan.editShifts = append(plan.editShifts, shift)
		}
	}
	plan.samples = make([]compactSample, 0, layout.nrSamples)
	for i := range plan.ranges {
		r := &plan.ranges[i]
		r.sampleStart = len(plan.samples)
		for nr := r.first; nr <= r.last; nr++ {
			idx := nr - 1
			plan.samples = append(plan.samples, compactSample{
				srcNr: nr,
				dts:   layout.dts[idx],
				dur:   layout.dur[idx],
				size:  layout.size[idx],
				cts:   layout.cts[idx],
				sync:  layout.sync[idx],
				sdi:   layout.sdi[idx],
			})
		}
	}
	buildPlanChunks(plan, layout)
	if uint64(len(plan.samples)) > math.MaxUint32 {
		return nil, fmt.Errorf("track %d: %d retained samples do not fit a sample table", trackID, len(plan.samples))
	}
	return plan, nil
}

// normalizeMediaEdits converts the edit list of trak into media-timeline
// edits, validating rates, signs, durations, exact timescale conversion and
// media extent. A nil result means the track has no edit list.
func normalizeMediaEdits(trak *TrakBox, movieTS, mediaTS uint32, layout *sourceLayout) ([]mediaEdit, error) {
	trackID := trak.Tkhd.TrackID
	if trak.Edts == nil || len(trak.Edts.Elst) == 0 {
		return nil, nil
	}
	var mediaEnd uint64
	if layout.nrSamples > 0 {
		last := layout.nrSamples - 1
		mediaEnd = layout.dts[last] + uint64(layout.dur[last])
	}
	var edits []mediaEdit
	for _, elst := range trak.Edts.Elst {
		for entryIdx, entry := range elst.Entries {
			if entry.MediaRateInteger != 1 || entry.MediaRateFraction != 0 {
				return nil, fmt.Errorf("track %d edit %d: only rate 1.0 edits are supported, got %d+%d/65536",
					trackID, entryIdx+1, entry.MediaRateInteger, entry.MediaRateFraction)
			}
			if entry.MediaTime == -1 {
				if entry.SegmentDuration == 0 {
					return nil, fmt.Errorf("track %d edit %d: empty edit has zero duration", trackID, entryIdx+1)
				}
				edits = append(edits, mediaEdit{empty: true})
				continue
			}
			if entry.MediaTime < 0 {
				return nil, fmt.Errorf("track %d edit %d: unsupported negative media time %d",
					trackID, entryIdx+1, entry.MediaTime)
			}
			if entry.SegmentDuration == 0 {
				return nil, fmt.Errorf("track %d edit %d: media edit has zero segment duration", trackID, entryIdx+1)
			}
			mediaDur, err := movieTicksToMedia(trackID, entryIdx+1, entry.SegmentDuration, movieTS, mediaTS)
			if err != nil {
				return nil, err
			}
			start := uint64(entry.MediaTime)
			if mediaDur > math.MaxUint64-start {
				return nil, fmt.Errorf("track %d edit %d: media interval overflows", trackID, entryIdx+1)
			}
			end := start + mediaDur
			if end > mediaEnd {
				return nil, fmt.Errorf("track %d edit %d: media interval [%d,%d) exceeds media extent %d",
					trackID, entryIdx+1, start, end, mediaEnd)
			}
			edits = append(edits, mediaEdit{
				mediaTime: entry.MediaTime,
				mediaDur:  mediaDur,
			})
		}
	}
	return edits, nil
}

// movieTicksToMedia converts a movie-tick duration to media ticks, requiring
// an exact conversion so that edit endpoints stay on sample boundaries.
func movieTicksToMedia(trackID uint32, editNr int, movieDur uint64, movieTS, mediaTS uint32) (uint64, error) {
	hi, lo := bits.Mul64(movieDur, uint64(mediaTS))
	if hi != 0 {
		return 0, fmt.Errorf("track %d edit %d: duration %d overflows the media timescale", trackID, editNr, movieDur)
	}
	den := uint64(movieTS)
	if lo%den != 0 {
		return 0, fmt.Errorf("track %d edit %d: segment duration %d in movie timescale %d does not divide "+
			"into media timescale %d", trackID, editNr, movieDur, movieTS, mediaTS)
	}
	return lo / den, nil
}

// firstVisibleSampleNr returns the zero-based index of the first sample whose
// composition interval intersects a media edit, or an error if none does.
func firstVisibleSampleNr(trackID uint32, edit mediaEdit, layout *sourceLayout,
	intervals []displayInterval) (uint32, error) {
	lo := int64(edit.mediaTime)
	hi := lo + int64(edit.mediaDur)
	for i := uint32(0); i < layout.nrSamples; i++ {
		iv := intervals[i]
		if iv.lo < hi && iv.hi > lo {
			return i, nil
		}
	}
	return 0, fmt.Errorf("track %d: edit at media time %d covers no samples", trackID, edit.mediaTime)
}

// shiftForSample returns the shift of the union component that contains
// source sample nr (1-based).
func shiftForSample(ranges []compactRange, nr uint32) (int64, error) {
	idx := sort.Search(len(ranges), func(n int) bool { return ranges[n].first > nr }) - 1
	if idx < 0 || ranges[idx].last < nr {
		return 0, fmt.Errorf("sample %d is outside the retained media", nr)
	}
	return ranges[idx].shift, nil
}

// retainedRangeForEdit returns the decode-order sample range that one media
// edit requires. Video edits extend the visible range backward to the nearest
// sync sample; audio packets are independent.
func retainedRangeForEdit(trackID uint32, edit mediaEdit, layout *sourceLayout,
	intervals []displayInterval, isVideo bool) (compactRange, error) {
	lo := int64(edit.mediaTime)
	hi := lo + int64(edit.mediaDur)
	// Visible samples need not be contiguous in decode order when composition
	// offsets reorder the display, so collect the intersecting samples first.
	var visible []displayInterval
	firstVisible := -1
	lastVisible := -1
	for i := uint32(0); i < layout.nrSamples; i++ {
		iv := intervals[i]
		if iv.lo < hi && iv.hi > lo {
			visible = append(visible, iv)
			if firstVisible < 0 {
				firstVisible = int(i)
			}
			lastVisible = int(i)
		}
	}
	if firstVisible < 0 {
		return compactRange{}, fmt.Errorf("track %d: edit at media time %d covers no samples", trackID, edit.mediaTime)
	}
	if isVideo {
		// The visible composition intervals must tile the edit interval exactly.
		sort.Slice(visible, func(a, b int) bool { return visible[a].lo < visible[b].lo })
		cursor := lo
		for _, iv := range visible {
			if iv.lo != cursor {
				return compactRange{}, fmt.Errorf("track %d: edit [%d,%d) is not fully covered by sample intervals",
					trackID, lo, hi)
			}
			cursor = iv.hi
		}
		if cursor != hi {
			return compactRange{}, fmt.Errorf("track %d: edit [%d,%d) is not fully covered by sample intervals",
				trackID, lo, hi)
		}
		syncStart := firstVisible
		for syncStart > 0 && !layout.sync[syncStart] {
			syncStart--
		}
		if !layout.sync[syncStart] {
			return compactRange{}, fmt.Errorf("track %d: no sync sample at or before the first visible sample %d",
				trackID, firstVisible+1)
		}
		return compactRange{first: uint32(syncStart + 1), last: uint32(lastVisible + 1)}, nil
	}
	return compactRange{first: uint32(firstVisible + 1), last: uint32(lastVisible + 1)}, nil
}

// validatePlanByteRanges checks that every retained payload range lies inside
// the lazy mdat payload of the input file.
func validatePlanByteRanges(plan *compactPlan, payloadStart, payloadLimit uint64) error {
	trackID := plan.trak.Tkhd.TrackID
	for _, chunk := range plan.chunks {
		for _, r := range chunk.ranges {
			if r.offset < payloadStart {
				return fmt.Errorf("track %d: sample payload at offset %d is before the mdat payload start %d",
					trackID, r.offset, payloadStart)
			}
			if r.size > payloadLimit-r.offset {
				return fmt.Errorf("track %d: sample payload at offset %d with %d bytes extends beyond the mdat data",
					trackID, r.offset, r.size)
			}
		}
	}
	return nil
}

// rebuildCompactedTrack replaces the per-sample tables of the cloned track
// with tables synthesized from the plan, updates the edit-list media times
// and the media header duration, and keeps every other box as decoded.
func rebuildCompactedTrack(cloneTrak *TrakBox, plan *compactPlan) error {
	trackID := plan.trak.Tkhd.TrackID
	stbl := cloneTrak.Mdia.Minf.Stbl
	stts := buildCompactStts(plan.samples)
	if len(plan.samples) == 0 {
		// A track without samples keeps a zero-entry stts rather than an
		// empty box, so the output stays a progressive file on re-decode:
		// a stts box with no entries is the marker for a fragmented moov.
		stts.SampleCount = []uint32{0}
		stts.SampleTimeDelta = []uint32{0}
	}
	ctts := buildCompactCtts(plan.samples)
	stsc, err := buildCompactStsc(plan.chunks)
	if err != nil {
		return fmt.Errorf("track %d stsc: %w", trackID, err)
	}
	stsz := buildCompactStsz(plan.samples)
	stss := buildCompactStss(plan.samples)
	stco := &StcoBox{ChunkOffset: make([]uint32, len(plan.chunks))}

	stbl.Stts = stts
	stbl.Ctts = ctts
	stbl.Stsc = stsc
	stbl.Stsz = stsz
	stbl.Stss = stss
	stbl.Stco = stco
	stbl.Co64 = nil
	children := []Box{stbl.Stsd, stts}
	if ctts != nil {
		children = append(children, ctts)
	}
	children = append(children, stsc, stsz)
	if stss != nil {
		children = append(children, stss)
	}
	children = append(children, stco)
	stbl.Children = children

	mdhd := cloneTrak.Mdia.Mdhd
	mdhd.Duration = plan.mediaEnd
	if mdhd.Duration > math.MaxUint32 {
		mdhd.Version = 1
	}
	if cloneTrak.Edts != nil {
		if err := rebaseCompactEdits(cloneTrak, plan); err != nil {
			return err
		}
	}
	return nil
}

// rebaseCompactEdits shifts every media edit onto the rebased media timeline
// using the shift computed from the component holding its first visible
// sample. Empty edits keep media_time -1, segment durations and order are
// preserved.
func rebaseCompactEdits(cloneTrak *TrakBox, plan *compactPlan) error {
	trackID := plan.trak.Tkhd.TrackID
	shiftNr := 0
	for _, elst := range cloneTrak.Edts.Elst {
		for i := range elst.Entries {
			entry := &elst.Entries[i]
			if entry.MediaTime == -1 {
				continue
			}
			if entry.MediaTime < 0 {
				return fmt.Errorf("track %d edit %d: unsupported negative media time %d", trackID, i+1, entry.MediaTime)
			}
			if shiftNr >= len(plan.editShifts) {
				return fmt.Errorf("track %d edit %d: no retained media for media time %d",
					trackID, i+1, entry.MediaTime)
			}
			shift := plan.editShifts[shiftNr]
			shiftNr++
			if (shift > 0 && entry.MediaTime > math.MaxInt64-shift) ||
				(shift < 0 && entry.MediaTime < math.MinInt64-shift) {
				return fmt.Errorf("track %d edit %d: rebased media time overflows", trackID, i+1)
			}
			newTime := entry.MediaTime + shift
			if newTime < 0 {
				return fmt.Errorf("track %d edit %d: rebased media time %d is negative and cannot be mixed "+
					"with the -1 of empty edits", trackID, i+1, newTime)
			}
			entry.MediaTime = newTime
		}
		if elst.Version == 0 && elst.needs64Bits() {
			elst.Version = 1
		}
	}
	return nil
}

// switchToCompactCo64 replaces every track's stco box with a co64 box when
// the output layout needs 64-bit chunk offsets.
func switchToCompactCo64(moov *MoovBox, plans []*compactPlan) {
	for i, plan := range plans {
		stbl := moov.Traks[i].Mdia.Minf.Stbl
		co64 := &Co64Box{ChunkOffset: make([]uint64, len(plan.chunks))}
		for j, child := range stbl.Children {
			if child == Box(stbl.Stco) {
				stbl.Children[j] = co64
			}
		}
		stbl.Stco = nil
		stbl.Co64 = co64
	}
}

// assignCompactChunkOffsets fills the cloned tracks' offset tables with the
// output absolute chunk positions, with each track's chunks grouped.
func assignCompactChunkOffsets(moov *MoovBox, plans []*compactPlan, dataStart uint64) error {
	offset := dataStart
	for i, plan := range plans {
		stbl := moov.Traks[i].Mdia.Minf.Stbl
		for j := range plan.chunks {
			chunk := &plan.chunks[j]
			chunk.offset = offset
			if chunk.size > math.MaxUint64-offset {
				return fmt.Errorf("track %d: chunk offset overflows", plan.trak.Tkhd.TrackID)
			}
			if stbl.Stco != nil {
				if offset > math.MaxUint32 {
					return fmt.Errorf("track %d: chunk offset %d does not fit stco", plan.trak.Tkhd.TrackID, offset)
				}
				stbl.Stco.ChunkOffset[j] = uint32(offset)
			} else {
				stbl.Co64.ChunkOffset[j] = offset
			}
			offset += chunk.size
		}
	}
	return nil
}

// copyCompactPayload streams every retained chunk from the input ReadSeeker
// to out with a bounded buffer, never holding a full mdat in memory.
func copyCompactPayload(in io.ReadSeeker, out io.Writer, plans []*compactPlan) error {
	buf := make([]byte, compactCopyBufferSize)
	for _, plan := range plans {
		for _, chunk := range plan.chunks {
			for _, r := range chunk.ranges {
				if _, err := in.Seek(int64(r.offset), io.SeekStart); err != nil {
					return err
				}
				n, err := io.CopyBuffer(out, io.LimitReader(in, int64(r.size)), buf)
				if err != nil {
					return err
				}
				if uint64(n) != r.size {
					return io.ErrUnexpectedEOF
				}
			}
		}
	}
	return nil
}

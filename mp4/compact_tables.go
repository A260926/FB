package mp4

import (
	"fmt"
	"math"
	"sort"
)

// compactSample holds the source-table metadata of one sample that survives
// compaction. srcNr is the one-based sample number in the source track.
type compactSample struct {
	srcNr uint32
	dts   uint64 // decode time in source media ticks
	dur   uint32
	size  uint32
	cts   int32
	sync  bool
	sdi   uint32 // sample description index (1-based)
}

// compactRange is one component of the retained union on the source decode
// timeline: every source sample from first to last (1-based, inclusive) is
// kept. Components are disjoint and ordered by source decode time. shift is
// added to a source DTS of this component to get its output DTS. sampleStart
// is the index of the first retained sample in compactPlan.samples.
type compactRange struct {
	first       uint32
	last        uint32
	shift       int64
	sampleStart int
}

// compactByteRange is a payload range in the input file, absolute offsets.
type compactByteRange struct {
	offset uint64
	size   uint64
}

// compactChunk is one output chunk. The output layout uses one chunk per
// retained sample, so every chunk carries a single sample.
type compactChunk struct {
	sample compactSample
	ranges []compactByteRange // usually one range; several only for split source data
	size   uint64
	offset uint64 // output absolute chunk offset, assigned before writing
}

// compactPlan is everything compaction computed for one track, before any
// output box is mutated.
type compactPlan struct {
	trak      *TrakBox
	isVideo   bool
	nrSources uint32
	samples   []compactSample // retained samples in output order
	ranges    []compactRange  // retained union components on the source timeline
	chunks    []compactChunk
	mediaEnd  uint64 // output media duration in media ticks
	// editShifts holds the DTS shift to apply to each non-empty elst entry, in
	// the order the entries are traversed. Empty edits have no shift entry.
	editShifts []int64
}

// sourceLayout is the per-sample layout derived from the source sample tables.
type sourceLayout struct {
	nrSamples uint32
	dts       []uint64
	dur       []uint32
	size      []uint32
	cts       []int32
	sync      []bool
	sdi       []uint32
	offset    []uint64 // absolute input offset of every sample's payload
}

// mediaEdit is a normalized edit-list entry on the media timeline. Empty
// edits (media_time == -1) carry empty == true and no media interval.
type mediaEdit struct {
	empty     bool
	mediaTime int64
	mediaDur  uint64 // segment duration converted to media ticks
}

// supportedCompactStblBoxes are the only per-sample boxes that compaction
// knows how to rebuild. Every other stbl child carrying per-sample indexes is
// rejected so that no stale index can survive into the output.
var supportedCompactStblBoxes = map[string]bool{
	"stsd": true,
	"stts": true,
	"ctts": true,
	"stss": true,
	"stsz": true,
	"stsc": true,
	"stco": true,
	"co64": true,
}

// ignoredCompactStblBoxes are stbl children without per-sample indexes. free
// and skip only pad the box, so they are accepted on input and dropped when
// the stbl children are rebuilt.
var ignoredCompactStblBoxes = map[string]bool{
	"free": true,
	"skip": true,
}

// buildSourceLayout validates the source sample tables and turns them into
// per-sample arrays, including each sample's absolute payload offset.
func buildSourceLayout(trak *TrakBox) (*sourceLayout, error) {
	trackID := trak.Tkhd.TrackID
	stbl, err := trak.getSampleTable()
	if err != nil {
		return nil, err
	}
	if stbl.Stsd == nil {
		return nil, fmt.Errorf("track %d has no stsd box", trackID)
	}
	if stbl.Stts == nil {
		return nil, fmt.Errorf("track %d has no stts box", trackID)
	}
	if stbl.Stsc == nil {
		return nil, fmt.Errorf("track %d has no stsc box", trackID)
	}
	if stbl.Stsz == nil {
		return nil, fmt.Errorf("track %d has no stsz box", trackID)
	}
	if stbl.Stco == nil && stbl.Co64 == nil {
		return nil, fmt.Errorf("track %d has neither stco nor co64 box", trackID)
	}
	for _, child := range stbl.Children {
		if supportedCompactStblBoxes[child.Type()] || ignoredCompactStblBoxes[child.Type()] {
			continue
		}
		return nil, fmt.Errorf("track %d: unsupported per-sample box %q in stbl", trackID, child.Type())
	}
	nrSamples := stbl.Stsz.GetNrSamples()
	durs, err := stbl.Stts.SampleDurations(nrSamples)
	if err != nil {
		return nil, fmt.Errorf("track %d stts: %w", trackID, err)
	}
	ctss := make([]int32, nrSamples)
	if stbl.Ctts != nil {
		if ctss, err = stbl.Ctts.CompositionTimeOffsets(nrSamples); err != nil {
			return nil, fmt.Errorf("track %d ctts: %w", trackID, err)
		}
	}
	sync := make([]bool, nrSamples)
	if stbl.Stss == nil {
		for i := range sync {
			sync[i] = true // a missing stss means every sample is a sync sample
		}
	} else if sync, err = stbl.Stss.SampleIsSync(nrSamples); err != nil {
		return nil, fmt.Errorf("track %d stss: %w", trackID, err)
	}
	sizes := make([]uint32, nrSamples)
	for i := range sizes {
		sizes[i] = stbl.Stsz.GetSampleSize(int(i + 1))
	}
	layout := &sourceLayout{
		nrSamples: nrSamples,
		dts:       make([]uint64, nrSamples),
		dur:       durs,
		size:      sizes,
		cts:       ctss,
		sync:      sync,
		sdi:       make([]uint32, nrSamples),
		offset:    make([]uint64, nrSamples),
	}
	dts := uint64(0)
	for i := uint32(0); i < nrSamples; i++ {
		layout.dts[i] = dts
		if uint64(durs[i]) > math.MaxUint64-dts {
			return nil, fmt.Errorf("track %d: decode timeline overflows at sample %d", trackID, i+1)
		}
		dts += uint64(durs[i])
	}
	if err := layout.fillChunks(stbl, trackID); err != nil {
		return nil, err
	}
	return layout, nil
}

// fillChunks walks the source chunk tables and records the sample description
// index and absolute payload offset of every sample, checking that the chunks
// cover exactly the declared samples.
func (l *sourceLayout) fillChunks(stbl *StblBox, trackID uint32) error {
	var nrChunks int
	var getOffset func(int) (uint64, error)
	if stbl.Stco != nil {
		nrChunks = len(stbl.Stco.ChunkOffset)
		getOffset = stbl.Stco.GetOffset
	} else {
		nrChunks = len(stbl.Co64.ChunkOffset)
		getOffset = stbl.Co64.GetOffset
	}
	stsc := stbl.Stsc
	if len(stsc.Entries) == 0 {
		if l.nrSamples != 0 {
			return fmt.Errorf("track %d: stsc has no entries but stsz declares %d samples", trackID, l.nrSamples)
		}
		return nil
	}
	if stsc.Entries[0].FirstChunk != 1 {
		return fmt.Errorf("track %d: first stsc entry starts at chunk %d, not 1", trackID, stsc.Entries[0].FirstChunk)
	}
	sampleNr := uint32(0) // zero-based
	entryNr := 0
	for chunkNr := 1; chunkNr <= nrChunks; chunkNr++ {
		for entryNr+1 < len(stsc.Entries) && stsc.Entries[entryNr+1].FirstChunk <= uint32(chunkNr) {
			entryNr++
		}
		entry := stsc.Entries[entryNr]
		if entry.SamplesPerChunk == 0 {
			return fmt.Errorf("track %d: stsc entry for chunk %d has samplesPerChunk == 0", trackID, chunkNr)
		}
		nrInChunk := entry.SamplesPerChunk
		if nrInChunk > l.nrSamples-sampleNr {
			return fmt.Errorf("track %d: chunk %d declares %d samples, but %d remain",
				trackID, chunkNr, nrInChunk, l.nrSamples-sampleNr)
		}
		chunkOffset, err := getOffset(chunkNr)
		if err != nil {
			return fmt.Errorf("track %d: %w", trackID, err)
		}
		sdi := stsc.GetSampleDescriptionID(chunkNr)
		if sdi == 0 || uint64(sdi) > uint64(len(stbl.Stsd.Children)) {
			return fmt.Errorf("track %d: chunk %d uses sample description %d, but stsd has %d entries",
				trackID, chunkNr, sdi, len(stbl.Stsd.Children))
		}
		offset := chunkOffset
		for j := uint32(0); j < nrInChunk; j++ {
			idx := sampleNr + j
			l.sdi[idx] = sdi
			l.offset[idx] = offset
			size := uint64(l.size[idx])
			if size > math.MaxUint64-offset {
				return fmt.Errorf("track %d: sample %d payload overflows the file offset range", trackID, idx+1)
			}
			offset += size
		}
		sampleNr += nrInChunk
	}
	if sampleNr != l.nrSamples {
		return fmt.Errorf("track %d: chunks cover %d samples, stsz declares %d", trackID, sampleNr, l.nrSamples)
	}
	return nil
}

// displayInterval is a half-open composition interval [lo, hi) in media ticks.
type displayInterval struct {
	lo int64
	hi int64
}

// displayIntervals returns the composition intervals of all source samples.
// Video intervals must not overlap. Audio packets are independent, so the
// same computation is used without the overlap requirement.
func (l *sourceLayout) displayIntervals(trackID uint32, checkOverlap bool) ([]displayInterval, error) {
	intervals := make([]displayInterval, l.nrSamples)
	for i := uint32(0); i < l.nrSamples; i++ {
		if l.dts[i] > math.MaxInt64 {
			return nil, fmt.Errorf("track %d: decode time %d is too large for a composition interval",
				trackID, l.dts[i])
		}
		lo := int64(l.dts[i]) + int64(l.cts[i])
		hi := lo + int64(l.dur[i])
		if hi < lo {
			return nil, fmt.Errorf("track %d: sample %d composition interval overflows", trackID, i+1)
		}
		intervals[i] = displayInterval{lo, hi}
	}
	if checkOverlap {
		order := make([]uint32, l.nrSamples)
		for i := range order {
			order[i] = uint32(i)
		}
		sort.Slice(order, func(a, b int) bool {
			return intervals[order[a]].lo < intervals[order[b]].lo
		})
		prevHi := int64(math.MinInt64)
		for _, idx := range order {
			if intervals[idx].lo < prevHi {
				return nil, fmt.Errorf("track %d: composition intervals of samples %d and others overlap",
					trackID, idx+1)
			}
			prevHi = intervals[idx].hi
		}
	}
	return intervals, nil
}

// mergeSampleRanges unions half-open decode-order sample ranges, merging
// overlapping and adjacent components. The input ranges need not be sorted.
func mergeSampleRanges(ranges []compactRange) []compactRange {
	if len(ranges) == 0 {
		return nil
	}
	merged := append([]compactRange{}, ranges...)
	sort.Slice(merged, func(i, j int) bool { return merged[i].first < merged[j].first })
	out := merged[:1]
	for _, r := range merged[1:] {
		last := &out[len(out)-1]
		if r.first <= last.last+1 {
			if r.last > last.last {
				last.last = r.last
			}
			continue
		}
		out = append(out, r)
	}
	return out
}

// assignShifts gives every union component its DTS shift so that the first
// component starts at zero and the following ones continue directly after the
// previous component's output end. It also returns the output media end.
func assignShifts(ranges []compactRange, layout *sourceLayout) (uint64, error) {
	if len(ranges) == 0 {
		return 0, nil
	}
	outputEnd := uint64(0)
	for i := range ranges {
		r := &ranges[i]
		firstDTS := layout.dts[r.first-1]
		lastDTS := layout.dts[r.last-1]
		lastDur := uint64(layout.dur[r.last-1])
		if lastDTS < firstDTS {
			return 0, fmt.Errorf("component %d ends before it starts on the decode timeline", i+1)
		}
		span := lastDTS - firstDTS + lastDur
		var shift int64
		if i == 0 {
			if firstDTS > math.MaxInt64 {
				return 0, fmt.Errorf("first retained decode time %d is too large to rebase to zero", firstDTS)
			}
			shift = -int64(firstDTS)
		} else {
			shift = int64(outputEnd) - int64(firstDTS)
		}
		if shift > 0 && firstDTS < uint64(shift) {
			return 0, fmt.Errorf("rebase shift for samples %d-%d produces a negative decode time", r.first, r.last)
		}
		r.shift = shift
		if span > math.MaxUint64-outputEnd {
			return 0, fmt.Errorf("output media duration overflows after sample %d", r.last)
		}
		outputEnd += span
	}
	return outputEnd, nil
}

// buildPlanChunks creates one output chunk per retained sample, in component
// order, with each sample's source byte range.
func buildPlanChunks(plan *compactPlan, layout *sourceLayout) {
	plan.chunks = make([]compactChunk, 0, len(plan.samples))
	for _, s := range plan.samples {
		idx := s.srcNr - 1
		plan.chunks = append(plan.chunks, compactChunk{
			sample: s,
			size:   uint64(s.size),
			ranges: []compactByteRange{{offset: layout.offset[idx], size: uint64(s.size)}},
		})
	}
}

// buildCompactStts run-length encodes the retained sample durations.
func buildCompactStts(samples []compactSample) *SttsBox {
	stts := &SttsBox{}
	for _, s := range samples {
		if n := len(stts.SampleCount); n > 0 && stts.SampleTimeDelta[n-1] == s.dur {
			stts.SampleCount[n-1]++
			continue
		}
		stts.SampleCount = append(stts.SampleCount, 1)
		stts.SampleTimeDelta = append(stts.SampleTimeDelta, s.dur)
	}
	return stts
}

// buildCompactCtts run-length encodes the composition offsets. It returns nil
// when every offset is zero, and picks version 1 when an offset is negative.
func buildCompactCtts(samples []compactSample) *CttsBox {
	ctts := &CttsBox{}
	var counts []uint32
	var offsets []int32
	anyCTS := false
	for _, s := range samples {
		if s.cts != 0 {
			anyCTS = true
		}
		if s.cts < 0 {
			ctts.Version = 1
		}
		if n := len(offsets); n > 0 && offsets[n-1] == s.cts {
			counts[n-1]++
			continue
		}
		counts = append(counts, 1)
		offsets = append(offsets, s.cts)
	}
	if !anyCTS {
		return nil
	}
	// AddSampleCountsAndOffset only fails on mismatched lengths, which cannot happen here.
	_ = ctts.AddSampleCountsAndOffset(counts, offsets)
	return ctts
}

// buildCompactStss lists the retained sync samples with their new 1-based
// numbers. It returns nil when every retained sample is a sync sample, since
// a missing stss means exactly that.
func buildCompactStss(samples []compactSample) *StssBox {
	stss := &StssBox{}
	for i, s := range samples {
		if s.sync {
			stss.SampleNumber = append(stss.SampleNumber, uint32(i+1))
		}
	}
	if len(stss.SampleNumber) == len(samples) {
		return nil
	}
	return stss
}

// buildCompactStsz uses the compact uniform-size form when every retained
// sample has the same nonzero size, and individual sizes otherwise.
func buildCompactStsz(samples []compactSample) *StszBox {
	stsz := &StszBox{SampleNumber: uint32(len(samples))}
	uniform := len(samples) > 0
	for _, s := range samples {
		if s.size != samples[0].size || s.size == 0 {
			uniform = false
			break
		}
	}
	if uniform {
		stsz.SampleUniformSize = samples[0].size
		return stsz
	}
	stsz.SampleSize = make([]uint32, len(samples))
	for i, s := range samples {
		stsz.SampleSize[i] = s.size
	}
	return stsz
}

// buildCompactStsc builds the sample-to-chunk table for one chunk per sample,
// run-length encoding entries that share a sample description index.
func buildCompactStsc(chunks []compactChunk) (*StscBox, error) {
	stsc := &StscBox{}
	var lastSDI uint32
	for i, chunk := range chunks {
		sdi := chunk.sample.sdi
		if i > 0 && lastSDI == sdi {
			continue
		}
		if err := stsc.AddEntry(uint32(i+1), 1, sdi); err != nil {
			return nil, err
		}
		lastSDI = sdi
	}
	return stsc, nil
}

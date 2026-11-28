package mp4_test

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"testing"

	"github.com/Eyevinn/mp4ff/mp4"
	"github.com/Eyevinn/mp4ff/task_support/taskcheck"
)

// sampleSpec describes one source sample for the synthetic dual-track files.
type sampleSpec struct {
	dur  uint32
	cts  int32
	sync bool
	sdi  uint32 // 1-based sample description index
	tag  byte   // payload is the tag repeated
}

// payload returns the distinctive byte marker of a sample.
func (s sampleSpec) payload() []byte {
	return bytes.Repeat([]byte{s.tag}, int(s.dur))
}

// trackSpec is one independently assembled track of a synthetic file.
type trackSpec struct {
	handler string
	trackID uint32
	mediaTS uint32
	samples []sampleSpec
	elst    []mp4.ElstEntry
	desc    []mp4.Box // sample description entries
}

// buildEditedMP4 assembles a progressive, unencrypted MP4 from independent
// track specs. Every sample is its own chunk, and the chunks of the tracks are
// interleaved physically in the mdat while the chunk offsets stay in
// sample-table order, so the tracks do not rely on contiguous payload.
func buildEditedMP4(t *testing.T, movieTS uint32, tracks []trackSpec) []byte {
	t.Helper()
	f := mp4.NewFile()
	f.AddChild(mp4.NewFtyp("isom", 0, []string{"isom", "mp42"}), 0)
	moov := mp4.NewMoovBox()
	f.AddChild(moov, 0)
	mvhd := mp4.CreateMvhd()
	mvhd.Timescale = movieTS
	moov.AddChild(mvhd)

	type chunkInfo struct {
		trackIdx  int
		sampleIdx int
		payload   []byte
	}
	for ti := range tracks {
		spec := &tracks[ti]
		trak := buildSpecTrak(t, spec)
		moov.AddChild(trak)
		for range spec.samples {
			trak.Mdia.Minf.Stbl.Stco.ChunkOffset =
				append(trak.Mdia.Minf.Stbl.Stco.ChunkOffset, 0)
		}
	}
	// Interleave the physical chunk order of the tracks instead of keeping
	// each track contiguous, exercising non-contiguous chunk addresses.
	var physical []chunkInfo
	counts := make([]int, len(tracks))
	for {
		progress := false
		for ti := range tracks {
			if counts[ti] < len(tracks[ti].samples) {
				idx := counts[ti]
				physical = append(physical, chunkInfo{
					trackIdx: ti, sampleIdx: idx, payload: tracks[ti].samples[idx].payload(),
				})
				counts[ti]++
				progress = true
			}
		}
		if !progress {
			break
		}
	}

	var head bytes.Buffer
	if err := f.Encode(&head); err != nil {
		t.Fatal(err)
	}
	payloadStart := uint64(head.Len()) + 8 // after the mdat header
	offset := payloadStart
	for _, chunk := range physical {
		stbl := moov.Traks[chunk.trackIdx].Mdia.Minf.Stbl
		stbl.Stco.ChunkOffset[chunk.sampleIdx] = uint32(offset)
		offset += uint64(len(chunk.payload))
	}
	var out bytes.Buffer
	if err := f.Encode(&out); err != nil {
		t.Fatal(err)
	}
	if err := mp4.EncodeHeaderWithSize("mdat", offset-payloadStart+8, false, &out); err != nil {
		t.Fatal(err)
	}
	for _, chunk := range physical {
		out.Write(chunk.payload)
	}
	return out.Bytes()
}

// buildSpecTrak creates the full trak tree of a trackSpec with an empty stco.
func buildSpecTrak(t *testing.T, spec *trackSpec) *mp4.TrakBox {
	t.Helper()
	trak := mp4.NewTrakBox()
	tkhd := mp4.CreateTkhd()
	tkhd.TrackID = spec.trackID
	trak.AddChild(tkhd)
	if len(spec.elst) > 0 {
		edts := &mp4.EdtsBox{}
		edts.AddChild(&mp4.ElstBox{Entries: append([]mp4.ElstEntry{}, spec.elst...)})
		trak.AddChild(edts)
	}
	mdia := mp4.NewMdiaBox()
	trak.AddChild(mdia)
	mdhd := &mp4.MdhdBox{Timescale: spec.mediaTS}
	mdhd.SetLanguage("und")
	mdia.AddChild(mdhd)
	hdlr, err := mp4.CreateHdlr(spec.handler)
	if err != nil {
		t.Fatal(err)
	}
	mdia.AddChild(hdlr)
	minf := mp4.NewMinfBox()
	mdia.AddChild(minf)
	if spec.handler == "vide" {
		minf.AddChild(mp4.CreateVmhd())
	} else {
		minf.AddChild(mp4.CreateSmhd())
	}
	dinf := &mp4.DinfBox{}
	dinf.AddChild(mp4.CreateDref())
	minf.AddChild(dinf)
	stbl := mp4.NewStblBox()
	minf.AddChild(stbl)
	stsd := mp4.NewStsdBox()
	for _, d := range spec.desc {
		stsd.AddChild(d)
	}
	stbl.AddChild(stsd)

	stts := &mp4.SttsBox{}
	var cttsCounts []uint32
	var cttsOffsets []int32
	anyCTS := false
	anyNonSync := false
	stsc := &mp4.StscBox{}
	stsz := &mp4.StszBox{SampleNumber: uint32(len(spec.samples)), SampleSize: make([]uint32, len(spec.samples))}
	stss := &mp4.StssBox{}
	dts := uint64(0)
	for i, s := range spec.samples {
		if n := len(stts.SampleCount); n > 0 && stts.SampleTimeDelta[n-1] == s.dur {
			stts.SampleCount[n-1]++
		} else {
			stts.SampleCount = append(stts.SampleCount, 1)
			stts.SampleTimeDelta = append(stts.SampleTimeDelta, s.dur)
		}
		if s.cts != 0 {
			anyCTS = true
		}
		if n := len(cttsOffsets); n > 0 && cttsOffsets[n-1] == s.cts {
			cttsCounts[n-1]++
		} else {
			cttsCounts = append(cttsCounts, 1)
			cttsOffsets = append(cttsOffsets, s.cts)
		}
		if s.sync {
			stss.SampleNumber = append(stss.SampleNumber, uint32(i+1))
		} else {
			anyNonSync = true
		}
		if i == 0 || spec.samples[i-1].sdi != s.sdi {
			if err := stsc.AddEntry(uint32(i+1), 1, s.sdi); err != nil {
				t.Fatal(err)
			}
		}
		stsz.SampleSize[i] = uint32(len(s.payload()))
		dts += uint64(s.dur)
	}
	stbl.AddChild(stts)
	if anyCTS {
		ctts := &mp4.CttsBox{}
		if cttsOffsetsHasNegative(cttsOffsets) {
			ctts.Version = 1
		}
		if err := ctts.AddSampleCountsAndOffset(cttsCounts, cttsOffsets); err != nil {
			t.Fatal(err)
		}
		stbl.AddChild(ctts)
	}
	if anyNonSync {
		stbl.AddChild(stss)
	}
	stbl.AddChild(stsc)
	stbl.AddChild(stsz)
	stbl.AddChild(&mp4.StcoBox{})
	mdhd.Duration = dts
	tkhd.Duration = dts
	return trak
}

func cttsOffsetsHasNegative(offsets []int32) bool {
	for _, o := range offsets {
		if o < 0 {
			return true
		}
	}
	return false
}

// expectedSample is one retained sample with the identity it must keep and the
// output timeline position it must get.
type expectedSample struct {
	srcNr  uint32 // 1-based source sample number
	outDTS uint64
	outPTS int64
	sync   bool
	sdi    uint32
}

// decodeLazy decodes data with a lazy mdat so payload sizes and absolute
// offsets stay available without loading the media data.
func decodeLazy(t *testing.T, data []byte) *mp4.File {
	t.Helper()
	f, err := mp4.DecodeFile(bytes.NewReader(data), mp4.WithDecodeMode(mp4.DecModeLazyMdat))
	if err != nil {
		t.Fatal(err)
	}
	return f
}

// compactBytes runs CompactEditedFile on data and returns the output bytes.
func compactBytes(t *testing.T, data []byte) []byte {
	t.Helper()
	rs := bytes.NewReader(data)
	var out bytes.Buffer
	if err := mp4.CompactEditedFile(rs, &out); err != nil {
		t.Fatalf("CompactEditedFile: %v", err)
	}
	return out.Bytes()
}

// compactFile runs compaction and lazily decodes the resulting file.
func compactFile(t *testing.T, data []byte) ([]byte, *mp4.File) {
	t.Helper()
	outData := compactBytes(t, data)
	return outData, decodeLazy(t, outData)
}

// readSamplePayload reads the payload of sample nr (1-based) from data through
// the track's chunk tables.
func readSamplePayload(t *testing.T, data []byte, trak *mp4.TrakBox, nr uint32) []byte {
	t.Helper()
	ranges, err := trak.GetRangesForSampleInterval(nr, nr)
	if err != nil {
		t.Fatal(err)
	}
	var buf bytes.Buffer
	for _, r := range ranges {
		buf.Write(data[r.Offset : r.Offset+r.Size])
	}
	return buf.Bytes()
}

// decodeTimes returns the DTS and PTS of every sample of trak.
func decodeTimes(t *testing.T, trak *mp4.TrakBox) (dts []uint64, pts []int64) {
	t.Helper()
	n := trak.GetNrSamples()
	stbl := trak.Mdia.Minf.Stbl
	dts = make([]uint64, n)
	pts = make([]int64, n)
	for nr := uint32(1); nr <= n; nr++ {
		dec, _, err := stbl.Stts.GetDecodeTime(nr)
		if err != nil {
			t.Fatal(err)
		}
		var cto int32
		if stbl.Ctts != nil {
			cto = stbl.Ctts.GetCompositionTimeOffset(nr)
		}
		dts[nr-1] = dec
		pts[nr-1] = int64(dec) + int64(cto)
	}
	return dts, pts
}

// videoDescs returns two distinct video sample descriptions.
func videoDescs() []mp4.Box {
	return []mp4.Box{
		mp4.CreateVisualSampleEntryBox("avc1", 320, 240, nil),
		mp4.CreateVisualSampleEntryBox("avc3", 320, 240, nil),
	}
}

// audioDescs returns two distinct audio sample descriptions.
func audioDescs() []mp4.Box {
	return []mp4.Box{
		mp4.CreateAudioSampleEntryBox("mp4a", 2, 16, 44100, nil),
		mp4.CreateAudioSampleEntryBox("mp4a", 2, 16, 48000, nil),
	}
}

// dualTrackSpecs builds the rich dual-track scenario used by the main tests:
// different movie/media timescales, B-frames with signed offsets, description
// switches, intersecting, reversed and repeated edits.
func dualTrackSpecs() []trackSpec {
	// Video timescale 1200, 12 samples of 100 ticks in three closed GOPs.
	// Decode order per GOP is I, P, B, B with composition offsets
	// 0, +200, -100, -100, so the display order is I, B, B, P: the display
	// intervals stay disjoint and tile the GOP. Sync samples are 1, 5 and 9.
	video := make([]sampleSpec, 12)
	cts := []int32{0, 200, -100, -100, 0, 200, -100, -100, 0, 200, -100, -100}
	for i := range video {
		video[i] = sampleSpec{
			dur:  100,
			cts:  cts[i],
			sync: i%4 == 0,
			sdi:  uint32(1 + i%2),
			tag:  byte(0x10 + i),
		}
	}
	// Audio timescale 600, 12 packets of 50 ticks, with a description switch
	// on every third packet.
	audio := make([]sampleSpec, 12)
	for i := range audio {
		sdi := uint32(1)
		if i%3 == 2 {
			sdi = 2
		}
		audio[i] = sampleSpec{dur: 50, sync: true, sdi: sdi, tag: byte(0x40 + i)}
	}
	return []trackSpec{
		{
			handler: "vide", trackID: 1, mediaTS: 1200, samples: video,
			desc: videoDescs(),
			// Movie timescale 600: 200 media ticks = 100 movie ticks.
			// Empty edit, reversed order, repeated reference, intersecting edits.
			elst: []mp4.ElstEntry{
				{SegmentDuration: 25, MediaTime: -1, MediaRateInteger: 1},
				{SegmentDuration: 100, MediaTime: 800, MediaRateInteger: 1}, // media [800,1000)
				{SegmentDuration: 100, MediaTime: 400, MediaRateInteger: 1}, // reversed: [400,600)
				{SegmentDuration: 100, MediaTime: 800, MediaRateInteger: 1}, // repeat of the first
			},
		},
		{
			handler: "soun", trackID: 2, mediaTS: 600, samples: audio,
			desc: audioDescs(),
			elst: []mp4.ElstEntry{
				{SegmentDuration: 50, MediaTime: 200, MediaRateInteger: 1}, // packet 5, [200,250)
				{SegmentDuration: 50, MediaTime: 100, MediaRateInteger: 1}, // reversed, packet 3, [100,150)
				{SegmentDuration: 50, MediaTime: 200, MediaRateInteger: 1}, // repeated
			},
		},
	}
}

// expectRetained computes the retained samples of one track in output order,
// mirroring the compaction selection rules independently of the implementation.
// movieTS is the movie timescale; edit segment durations are in movie ticks
// and are converted to media ticks exactly as the production code requires.
func expectRetained(movieTS uint32, spec trackSpec) []expectedSample {
	n := uint32(len(spec.samples))
	dts := make([]uint64, n)
	acc := uint64(0)
	for i, s := range spec.samples {
		dts[i] = acc
		acc += uint64(s.dur)
	}
	type iv struct{ lo, hi int64 }
	intervals := make([]iv, n)
	for i := range spec.samples {
		lo := int64(dts[i]) + int64(spec.samples[i].cts)
		intervals[i] = iv{lo, lo + int64(spec.samples[i].dur)}
	}
	visible := map[uint32]bool{}
	for _, e := range spec.elst {
		if e.MediaTime == -1 {
			continue
		}
		mediaDur := e.SegmentDuration * uint64(spec.mediaTS) / uint64(movieTS)
		lo := e.MediaTime
		hi := lo + int64(mediaDur)
		for i := uint32(0); i < n; i++ {
			if intervals[i].lo < hi && intervals[i].hi > lo {
				visible[i+1] = true
			}
		}
	}
	kept := map[uint32]bool{}
	for nr := range visible {
		if spec.handler == "vide" {
			// Walk back in decode order to the nearest sync sample at or
			// before the visible sample, exactly as the implementation does.
			start := nr
			for start > 1 && !spec.samples[start-1].sync {
				start--
			}
			for k := start; k <= nr; k++ {
				kept[k] = true
			}
		} else {
			kept[nr] = true
		}
	}
	var ordered []uint32
	for nr := uint32(1); nr <= n; nr++ {
		if kept[nr] {
			ordered = append(ordered, nr)
		}
	}
	var components [][]uint32
	for _, nr := range ordered {
		if len(components) == 0 || nr > components[len(components)-1][len(components[len(components)-1])-1]+1 {
			components = append(components, []uint32{nr})
		} else {
			components[len(components)-1] = append(components[len(components)-1], nr)
		}
	}
	shiftOf := map[uint32]int64{}
	outEnd := uint64(0)
	for ci, comp := range components {
		first := comp[0]
		var shift int64
		if ci == 0 {
			shift = -int64(dts[first-1])
		} else {
			shift = int64(outEnd) - int64(dts[first-1])
		}
		for _, nr := range comp {
			shiftOf[nr] = shift
		}
		last := comp[len(comp)-1]
		outEnd += (dts[last-1] - dts[first-1]) + uint64(spec.samples[last-1].dur)
	}
	want := make([]expectedSample, 0, len(ordered))
	for _, nr := range ordered {
		newDTS := uint64(int64(dts[nr-1]) + shiftOf[nr])
		want = append(want, expectedSample{
			srcNr:  nr,
			outDTS: newDTS,
			outPTS: int64(newDTS) + int64(spec.samples[nr-1].cts),
			sync:   spec.samples[nr-1].sync,
			sdi:    spec.samples[nr-1].sdi,
		})
	}
	return want
}

// TestCompactReachability checks which source samples survive compaction:
// each retained source sample appears at most once, with the right bytes, and
// the output is physically smaller, on the rich dual-track file.
func TestCompactReachability(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		specs := dualTrackSpecs()
		data := buildEditedMP4(t, 600, specs)
		src, err := mp4.DecodeFile(bytes.NewReader(data))
		if err != nil {
			t.Fatal(err)
		}
		outData := compactBytes(t, data)
		out := decodeLazy(t, outData)
		c.Check(!out.IsFragmented(), "output is a progressive file")
		c.Check(len(out.Moov.Traks) == 2, "output keeps both tracks")

		// Video edits present media [800,1000) twice and [400,600) once.
		// Visible samples are 5, 7, 9, 11; sync lead-in keeps 6 and 10 as
		// well, giving union components [5,7] and [9,11], six samples total.
		videoSrc := src.Moov.Traks[0]
		videoOut := out.Moov.Traks[0]
		wantVideo := map[uint32]bool{5: true, 6: true, 7: true, 9: true, 10: true, 11: true}
		c.Check(videoOut.GetNrSamples() == uint32(len(wantVideo)),
			"video retained %d samples, want %d", videoOut.GetNrSamples(), len(wantVideo))
		seen := map[uint32]int{}
		for nr := uint32(1); nr <= videoOut.GetNrSamples(); nr++ {
			payload := readSamplePayload(t, outData, videoOut, nr)
			matched := uint32(0)
			for srcNr := range wantVideo {
				if bytes.Equal(payload, readSamplePayload(t, data, videoSrc, srcNr)) {
					matched = srcNr
				}
			}
			c.Check(matched != 0, "output video sample %d matches a retained source sample", nr)
			seen[matched]++
		}
		allOnce := len(seen) == len(wantVideo)
		for nr := range wantVideo {
			if seen[nr] != 1 {
				allOnce = false
			}
		}
		c.Check(allOnce, "every retained video source sample appears exactly once, got %v", seen)

		// Audio edits touch packets 3 and 5, repeated references stay single.
		audioSrc := src.Moov.Traks[1]
		audioOut := out.Moov.Traks[1]
		wantAudio := map[uint32]bool{3: true, 5: true}
		c.Check(audioOut.GetNrSamples() == uint32(len(wantAudio)),
			"audio retained %d samples, want 2", audioOut.GetNrSamples())
		audioSeen := map[uint32]int{}
		for nr := uint32(1); nr <= audioOut.GetNrSamples(); nr++ {
			payload := readSamplePayload(t, outData, audioOut, nr)
			matched := uint32(0)
			for srcNr := range wantAudio {
				if bytes.Equal(payload, readSamplePayload(t, data, audioSrc, srcNr)) {
					matched = srcNr
				}
			}
			c.Check(matched != 0, "output audio sample %d matches a retained source sample", nr)
			audioSeen[matched]++
		}
		c.Check(len(audioSeen) == 2 && audioSeen[3] == 1 && audioSeen[5] == 1,
			"audio keeps packets 3 and 5 once each, got %v", audioSeen)

		// The output mdat is physically smaller than the source mdat.
		c.Check(len(outData) < len(data), "compacted file %d is smaller than source %d", len(outData), len(data))

		// The independently generated example output is checked as well when
		// task_support/run.sh has produced it.
		checkExampleOutput(t, c)
	})
}

// checkExampleOutput independently verifies the file the editcompact example
// writes from task_support/edited_tracks.mp4. It uses the repo-relative paths
// of task_support/run.sh and skips when the example has not run.
func checkExampleOutput(t *testing.T, c *taskcheck.C) {
	t.Helper()
	inPath := filepath.Join("..", "task_support", "edited_tracks.mp4")
	outPath := filepath.Join("..", ".task-build", "compact.mp4")
	inInfo, errIn := os.Stat(inPath)
	outInfo, errOut := os.Stat(outPath)
	if errIn != nil || errOut != nil || inInfo.Size() == 0 || outInfo.Size() == 0 {
		return
	}
	srcData, err := os.ReadFile(inPath)
	if err != nil {
		t.Fatal(err)
	}
	src := decodeLazy(t, srcData)
	outData, err := os.ReadFile(outPath)
	if err != nil {
		t.Fatal(err)
	}
	out := decodeLazy(t, outData)
	c.Check(!out.IsFragmented(), "example output reopens as a progressive file")
	c.Check(len(out.Moov.Traks) == len(src.Moov.Traks), "example output keeps every track")
	c.Check(len(outData) < len(srcData), "example output drops unused media bytes")
	for ti := range src.Moov.Traks {
		srcTrak := src.Moov.Traks[ti]
		outTrak := out.Moov.Traks[ti]
		c.Check(outTrak.Tkhd.TrackID == srcTrak.Tkhd.TrackID, "example keeps track ID")
		c.Check(outTrak.GetNrSamples() <= srcTrak.GetNrSamples(), "example does not add samples")
		c.Check(outTrak.Mdia.Mdhd.Timescale == srcTrak.Mdia.Mdhd.Timescale, "example keeps media timescale")
		c.Check(outTrak.Mdia.Minf.Stbl.Stco != nil || outTrak.Mdia.Minf.Stbl.Co64 != nil,
			"example track %d has chunk offsets", ti+1)
		for nr := uint32(1); nr <= outTrak.GetNrSamples(); nr++ {
			got := readSamplePayload(t, outData, outTrak, nr)
			found := false
			for srcNr := uint32(1); srcNr <= srcTrak.GetNrSamples(); srcNr++ {
				if bytes.Equal(got, readSamplePayload(t, srcData, srcTrak, srcNr)) {
					found = true
					break
				}
			}
			c.Check(found, "example output sample %d of track %d is source media", nr, ti+1)
		}
	}
}

// TestCompactRoundTrip runs the full dual-track scenario and checks source
// sample identity, real output addresses, DTS/PTS, descriptions and edits.
func TestCompactRoundTrip(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		specs := dualTrackSpecs()
		data := buildEditedMP4(t, 600, specs)
		src, err := mp4.DecodeFile(bytes.NewReader(data))
		if err != nil {
			t.Fatal(err)
		}
		outData := compactBytes(t, data)
		out := decodeLazy(t, outData)

		// Movie-level preservation.
		c.Check(out.Moov.Mvhd.Timescale == src.Moov.Mvhd.Timescale, "movie timescale preserved")
		c.Check(out.Moov.Mvhd.Duration == src.Moov.Mvhd.Duration, "mvhd display duration preserved")
		c.Check(out.Ftyp != nil && out.Ftyp.MajorBrand() == src.Ftyp.MajorBrand(), "ftyp preserved")

		for ti, spec := range specs {
			srcTrak := src.Moov.Traks[ti]
			outTrak := out.Moov.Traks[ti]
			c.Check(outTrak.Tkhd.TrackID == spec.trackID, "track ID preserved")
			c.Check(outTrak.Tkhd.Duration == srcTrak.Tkhd.Duration, "tkhd display duration preserved")
			c.Check(outTrak.Mdia.Hdlr.HandlerType == spec.handler, "handler type preserved")
			c.Check(len(outTrak.Mdia.Minf.Stbl.Stsd.Children) == len(spec.desc),
				"sample descriptions preserved")

			want := expectRetained(600, spec)
			c.Check(outTrak.GetNrSamples() == uint32(len(want)),
				"track %d retained %d samples, want %d", ti+1, outTrak.GetNrSamples(), len(want))

			dts, pts := decodeTimes(t, outTrak)
			stbl := outTrak.Mdia.Minf.Stbl
			mdatStart := out.Mdat.PayloadAbsoluteOffset()
			mdatEnd := mdatStart + out.Mdat.GetLazyDataSize()
			for i, exp := range want {
				nr := uint32(i + 1)
				c.Check(dts[i] == exp.outDTS, "track %d sample %d DTS %d, want %d", ti+1, nr, dts[i], exp.outDTS)
				c.Check(pts[i] == exp.outPTS, "track %d sample %d PTS %d, want %d", ti+1, nr, pts[i], exp.outPTS)
				c.Check(stbl.Stsc.GetSampleDescriptionID(int(nr)) == exp.sdi,
					"track %d sample %d description index %d, want %d",
					ti+1, nr, stbl.Stsc.GetSampleDescriptionID(int(nr)), exp.sdi)
				if stbl.Stss == nil {
					c.Check(exp.sync, "track %d sample %d is sync without stss", ti+1, nr)
				} else {
					c.Check(stbl.Stss.IsSyncSample(nr) == exp.sync, "track %d sample %d sync flag", ti+1, nr)
				}
				// Real output addresses point inside the new mdat, never at a
				// source address carried over unchanged.
				ranges, rerr := outTrak.GetRangesForSampleInterval(nr, nr)
				if rerr != nil {
					t.Fatal(rerr)
				}
				for _, r := range ranges {
					c.Check(r.Offset >= mdatStart && r.Offset < mdatEnd,
						"track %d sample %d address %d is in the new mdat", ti+1, nr, r.Offset)
					c.Check(r.Offset+r.Size <= mdatEnd,
						"track %d sample %d stays inside the mdat payload", ti+1, nr)
				}
				// No source address survives into the output tables.
				srcRanges, serr := srcTrak.GetRangesForSampleInterval(exp.srcNr, exp.srcNr)
				if serr != nil {
					t.Fatal(serr)
				}
				for _, sr := range srcRanges {
					for _, r := range ranges {
						c.Check(r.Offset != sr.Offset, "track %d output chunk offset %d is not a source address",
							ti+1, r.Offset)
					}
				}
				// Payload identity against the source sample.
				got := readSamplePayload(t, outData, outTrak, nr)
				wantPayload := readSamplePayload(t, data, srcTrak, exp.srcNr)
				c.Check(bytes.Equal(got, wantPayload),
					"track %d sample %d carries source sample %d bytes", ti+1, nr, exp.srcNr)
			}

			// Edit list: segment durations and order preserved, media times
			// rebased onto the new timeline, empty edit stays -1.
			c.Check(outTrak.Edts != nil && len(outTrak.Edts.Elst) == 1, "track %d keeps its edit list", ti+1)
			gotEntries := outTrak.Edts.Elst[0].Entries
			c.Check(len(gotEntries) == len(spec.elst), "track %d keeps every edit", ti+1)
			for i, entry := range gotEntries {
				c.Check(entry.SegmentDuration == spec.elst[i].SegmentDuration,
					"track %d edit %d segment duration", ti+1, i+1)
				if spec.elst[i].MediaTime == -1 {
					c.Check(entry.MediaTime == -1, "empty edit keeps media_time -1")
					continue
				}
				c.Check(entry.MediaTime >= 0, "track %d edit %d media time is non-negative", ti+1, i+1)
				c.Check(entry.MediaRateInteger == 1 && entry.MediaRateFraction == 0, "edit rate stays 1.0")
			}
			// Every non-empty output edit lands on a retained sample's DTS,
			// including the repeated reference which must resolve identically
			// rather than to the first similar-looking fragment.
			outDTS, _ := decodeTimes(t, outTrak)
			nonEmpty := 0
			for _, entry := range gotEntries {
				if entry.MediaTime == -1 {
					continue
				}
				hit := false
				for _, d := range outDTS {
					if d == uint64(entry.MediaTime) {
						hit = true
					}
				}
				c.Check(hit, "track %d edit %d media time %d lands on a retained sample",
					ti+1, nonEmpty+1, entry.MediaTime)
				nonEmpty++
			}
			c.Check(nonEmpty == len(gotEntries)-countEmptyEdits(spec.elst), "all media edits resolved")
		}

		// A track without an edit list presents the full original interval.
		noEdit := []trackSpec{
			{handler: "vide", trackID: 1, mediaTS: 1000, samples: specs[0].samples, desc: videoDescs()},
		}
		plainOut := decodeLazy(t, compactBytes(t, buildEditedMP4(t, 1000, noEdit)))
		c.Check(plainOut.Moov.Traks[0].GetNrSamples() == uint32(len(specs[0].samples)),
			"a track without elst keeps every sample")
		plainDTS, plainPTS := decodeTimes(t, plainOut.Moov.Traks[0])
		c.Check(plainDTS[0] == 0, "no-elst track starts DTS at zero")
		c.Check(plainPTS[0] == int64(specs[0].samples[0].cts), "no-elst track keeps the first PTS")
	})
}

func countEmptyEdits(entries []mp4.ElstEntry) int {
	n := 0
	for _, e := range entries {
		if e.MediaTime == -1 {
			n++
		}
	}
	return n
}

// TestCompactReject covers every documented rejection and the special
// zero-sample, signed-ctts and v1-field cases.
func TestCompactReject(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		base := func() []trackSpec {
			video := []sampleSpec{
				{dur: 100, sync: true, sdi: 1, tag: 1},
				{dur: 100, sync: false, sdi: 1, tag: 2},
				{dur: 100, sync: true, sdi: 2, tag: 3},
				{dur: 100, sync: true, sdi: 1, tag: 4},
			}
			return []trackSpec{{
				handler: "vide", trackID: 1, mediaTS: 1000, samples: video,
				desc: videoDescs(),
				elst: []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: 100, MediaRateInteger: 1}},
			}}
		}
		reject := func(data []byte) bool {
			return mp4.CompactEditedFile(bytes.NewReader(data), &bytes.Buffer{}) != nil
		}

		// Non-unit media rate.
		specs := base()
		specs[0].elst = []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: 100, MediaRateInteger: 2}}
		c.Check(reject(buildEditedMP4(t, 1000, specs)), "non-unit rate is rejected")

		// Non-divisible cut: movie timescale 300 against media 1000, 100 movie
		// ticks do not convert to whole media ticks.
		specs = base()
		c.Check(reject(buildEditedMP4(t, 300, specs)), "non-divisible edit conversion is rejected")

		// Negative media time other than the -1 empty edit.
		specs = base()
		specs[0].elst = []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: -2, MediaRateInteger: 1}}
		c.Check(reject(buildEditedMP4(t, 1000, specs)), "negative media time is rejected")

		// Media interval beyond the media extent.
		specs = base()
		specs[0].elst = []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: 3900, MediaRateInteger: 1}}
		c.Check(reject(buildEditedMP4(t, 1000, specs)), "out-of-bounds media interval is rejected")

		data := buildEditedMP4(t, 1000, base())
		decode := func() *mp4.File {
			f, err := mp4.DecodeFile(bytes.NewReader(data))
			if err != nil {
				t.Fatal(err)
			}
			return f
		}
		encode := func(f *mp4.File) []byte {
			var buf bytes.Buffer
			if err := f.Encode(&buf); err != nil {
				t.Fatal(err)
			}
			return buf.Bytes()
		}

		// Zero movie timescale.
		f := decode()
		f.Moov.Mvhd.Timescale = 0
		c.Check(reject(encode(f)), "zero movie timescale is rejected")

		// Zero media timescale.
		f = decode()
		f.Moov.Traks[0].Mdia.Mdhd.Timescale = 0
		c.Check(reject(encode(f)), "zero media timescale is rejected")

		// Inconsistent tables: stts covers fewer samples than stsz.
		f = decode()
		f.Moov.Traks[0].Mdia.Minf.Stbl.Stts.SampleCount[0]--
		c.Check(reject(encode(f)), "stts/stsz coverage mismatch is rejected")

		// stss entry outside the declared sample count.
		f = decode()
		f.Moov.Traks[0].Mdia.Minf.Stbl.Stss.SampleNumber = append(
			f.Moov.Traks[0].Mdia.Minf.Stbl.Stss.SampleNumber, 99)
		c.Check(reject(encode(f)), "stss outside the sample count is rejected")

		// ctts covering the wrong number of samples.
		f = decode()
		stbl := f.Moov.Traks[0].Mdia.Minf.Stbl
		ctts := &mp4.CttsBox{}
		if err := ctts.AddSampleCountsAndOffset([]uint32{1}, []int32{7}); err != nil {
			t.Fatal(err)
		}
		stbl.AddChild(ctts)
		c.Check(reject(encode(f)), "ctts coverage mismatch is rejected")

		// External data reference.
		f = decode()
		url := f.Moov.Traks[0].Mdia.Minf.Dinf.Dref.Children[0].(*mp4.URLBox)
		url.Flags = 0
		url.Location = "other.mp4"
		url.NoLocation = false
		c.Check(reject(encode(f)), "external data reference is rejected")

		// Unsupported per-sample stbl extension.
		f = decode()
		f.Moov.Traks[0].Mdia.Minf.Stbl.AddChild(mp4.CreateUnknownBox("sbgp", 12, []byte{0, 0, 0, 0}))
		c.Check(reject(encode(f)), "unsupported stbl box is rejected")

		// No sync sample before the first visible sample.
		noSync := base()
		for i := range noSync[0].samples {
			noSync[0].samples[i].sync = false
		}
		noSync[0].elst = []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: 200, MediaRateInteger: 1}}
		c.Check(reject(buildEditedMP4(t, 1000, noSync)), "missing sync point is rejected")

		// Fragmented input is rejected (an empty stts marks a fragmented moov).
		init := mp4.CreateEmptyInit()
		init.Moov.Mvhd.Timescale = 1000
		init.AddEmptyTrack(1000, "video", "und")
		var frag bytes.Buffer
		if err := init.Encode(&frag); err != nil {
			t.Fatal(err)
		}
		c.Check(reject(frag.Bytes()), "fragmented input is rejected")

		// Short read: a reader that fails halfway through the input.
		good := buildEditedMP4(t, 1000, base())
		short := &shortReadSeeker{data: good, failAfter: len(good) / 2}
		c.Check(mp4.CompactEditedFile(short, &bytes.Buffer{}) != nil, "short read is reported")

		// All-empty track: zero retained samples, but the output reopens.
		empty := base()
		empty[0].elst = []mp4.ElstEntry{{SegmentDuration: 100, MediaTime: -1, MediaRateInteger: 1}}
		emptyFile := decodeLazy(t, compactBytes(t, buildEditedMP4(t, 1000, empty)))
		c.Check(!emptyFile.IsFragmented(), "all-empty output is still progressive")
		c.Check(emptyFile.Moov.Traks[0].GetNrSamples() == 0, "all-empty track has zero samples")
		c.Check(emptyFile.Moov.Traks[0].Edts.Elst[0].Entries[0].MediaTime == -1, "empty edit survives")
		c.Check(emptyFile.Mdat != nil, "all-empty output still carries an mdat box")

		// Signed (negative) ctts is rebuilt as version 1. A single-B-frame GOP
		// keeps the display intervals disjoint and tiled: decode order I, P, B
		// gets offsets 0, +100, -100.
		signed := base()
		signed[0].samples = []sampleSpec{
			{dur: 100, sync: true, sdi: 1, tag: 1, cts: 0},
			{dur: 100, sync: false, sdi: 1, tag: 2, cts: 100},
			{dur: 100, sync: true, sdi: 2, tag: 3, cts: -100},
			{dur: 100, sync: true, sdi: 1, tag: 4, cts: 0},
		}
		signed[0].elst = []mp4.ElstEntry{{SegmentDuration: 200, MediaTime: 0, MediaRateInteger: 1}}
		signedOut := decodeLazy(t, compactBytes(t, buildEditedMP4(t, 1000, signed)))
		cttsBox := signedOut.Moov.Traks[0].Mdia.Minf.Stbl.Ctts
		c.Check(cttsBox != nil && cttsBox.Version == 1, "negative ctts produces a version 1 ctts")

		// v1 time fields survive. Bumping a header to version 1 grows the moov,
		// so the chunk offsets, which point at absolute file positions, are
		// shifted by the same delta before the file is re-encoded.
		v1File := decode()
		v1Stbl := v1File.Moov.Traks[0].Mdia.Minf.Stbl
		const mdhdV1Growth = 12 // mdhd grows from 32 to 44 bytes
		for i := range v1Stbl.Stco.ChunkOffset {
			v1Stbl.Stco.ChunkOffset[i] += mdhdV1Growth
		}
		v1File.Moov.Traks[0].Mdia.Mdhd.Version = 1
		v1Out := decodeLazy(t, compactBytes(t, encode(v1File)))
		c.Check(v1Out.Moov.Traks[0].Mdia.Mdhd.Version == 1, "mdhd version 1 is preserved")

		// A version 1 edit list stays version 1 when its entries still fit.
		elstV1 := decode()
		elstStbl := elstV1.Moov.Traks[0].Mdia.Minf.Stbl
		const elstV1Growth = 8 // one entry grows from 12 to 20 bytes
		for i := range elstStbl.Stco.ChunkOffset {
			elstStbl.Stco.ChunkOffset[i] += elstV1Growth
		}
		elstV1.Moov.Traks[0].Edts.Elst[0].Version = 1
		elstOut := decodeLazy(t, compactBytes(t, encode(elstV1)))
		c.Check(elstOut.Moov.Traks[0].Edts.Elst[0].Version == 1, "elst version 1 is preserved")

		// The input box tree and bytes are not modified by a successful run.
		original := buildEditedMP4(t, 1000, base())
		before := bytes.Clone(original)
		if err := mp4.CompactEditedFile(bytes.NewReader(original), &bytes.Buffer{}); err != nil {
			t.Fatal(err)
		}
		c.Check(bytes.Equal(original, before), "input bytes are unchanged")
	})
}

// shortReadSeeker serves data but returns an error once failAfter bytes have
// been read, simulating a truncated input file.
type shortReadSeeker struct {
	data      []byte
	pos       int64
	failAfter int
}

func (s *shortReadSeeker) Read(p []byte) (int, error) {
	if int(s.pos) >= s.failAfter {
		return 0, io.ErrUnexpectedEOF
	}
	n := copy(p, s.data[s.pos:])
	s.pos += int64(n)
	if int(s.pos) >= s.failAfter {
		return n, io.ErrUnexpectedEOF
	}
	return n, nil
}

func (s *shortReadSeeker) Seek(offset int64, whence int) (int64, error) {
	switch whence {
	case io.SeekStart:
		s.pos = offset
	case io.SeekCurrent:
		s.pos += offset
	case io.SeekEnd:
		s.pos = int64(len(s.data)) + offset
	}
	if s.pos < 0 || s.pos > int64(len(s.data)) {
		return s.pos, fmt.Errorf("seek out of range")
	}
	return s.pos, nil
}

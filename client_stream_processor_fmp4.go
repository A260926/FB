package gohlslib

import (
	"bytes"
	"context"
	"fmt"
	"sync"

	"github.com/bluenviron/mediacommon/v2/pkg/formats/fmp4"
	"golang.org/x/sync/errgroup"

	"github.com/bluenviron/gohlslib/v2/pkg/playlist"
)

func fmp4PickLeadingTrack(init *fmp4.Init) int {
	// pick first video track
	for _, track := range init.Tracks {
		if track.Codec.IsVideo() {
			return track.ID
		}
	}

	// otherwise, pick first track
	return init.Tracks[0].ID
}

func findFirstPartTrackOfLeadingTrack(parts []*fmp4.Part, leadingTrackID int) *fmp4.PartTrack {
	for _, part := range parts {
		for _, partTrack := range part.Tracks {
			if partTrack.ID == leadingTrackID {
				return partTrack
			}
		}
	}
	return nil
}

func findTimeScaleOfLeadingTrack(tracks []*fmp4.InitTrack, leadingTrackID int) uint32 {
	for _, track := range tracks {
		if track.ID == leadingTrackID {
			return track.TimeScale
		}
	}
	return 0
}

type clientStreamProcessorFMP4 struct {
	errGroupCtx  context.Context
	isLeading    bool
	rendition    *playlist.MultivariantRendition
	initFile     []byte
	segmentQueue *clientSegmentQueue
	errGroup     *errgroup.Group
	parent       clientStreamProcessorParent

	init               fmp4.Init
	leadingTrackID     int
	trackProcessors    map[int]*clientTrackProcessorFMP4
	clientStreamTracks []*clientTrack
	timeConv           *clientTimeConvFMP4
	segmentWaitGroup   *sync.WaitGroup

	// discontinuity epoch mode (nil when disabled)
	epochs    *clientFMP4EpochManager
	trackByID map[int]*clientTrack
	leadRate  int

	epochSet     bool
	epochSeq     int
	deliveredEnd map[int]int64
}

func (p *clientStreamProcessorFMP4) initialize() {
}

func (p *clientStreamProcessorFMP4) run(errGroupCtx context.Context) error {
	err := p.init.Unmarshal(bytes.NewReader(p.initFile))
	if err != nil {
		return err
	}

	if !p.isLeading && len(p.init.Tracks) != 1 {
		return fmt.Errorf("rendition playlists with multiple tracks are not supported")
	}

	p.leadingTrackID = fmp4PickLeadingTrack(&p.init)

	tracks := make([]*Track, len(p.init.Tracks))

	for i, track := range p.init.Tracks {
		tracks[i] = &Track{
			Codec:     fromFMP4(track.Codec),
			ClockRate: int(track.TimeScale),
			Name: func() string {
				if !p.isLeading {
					return p.rendition.Name
				}
				return ""
			}(),
			Language: func() string {
				if !p.isLeading {
					return p.rendition.Language
				}
				return ""
			}(),
			IsDefault: func() bool {
				if !p.isLeading {
					return p.rendition.Default
				}
				return false
			}(),
		}
	}

	if len(tracks) > clientMaxTracksPerStream {
		return fmt.Errorf("too many tracks per stream")
	}

	var ok bool
	p.clientStreamTracks, ok = p.parent.setTracks(p.errGroupCtx, tracks)
	if !ok {
		return fmt.Errorf("terminated")
	}

	if p.epochs != nil {
		p.trackByID = make(map[int]*clientTrack, len(p.init.Tracks))
		for i, initTrack := range p.init.Tracks {
			p.trackByID[initTrack.ID] = p.clientStreamTracks[i]
			if initTrack.ID == p.leadingTrackID {
				p.leadRate = int(initTrack.TimeScale)
			}
		}
		p.deliveredEnd = make(map[int]int64)
	}

	for {
		var seg *segmentData
		seg, ok = p.segmentQueue.pull(errGroupCtx)
		if !ok {
			return fmt.Errorf("terminated")
		}

		if seg.err != nil {
			p.onEOS()
			p.parent.onProcessorError(errGroupCtx, seg.err)
			<-errGroupCtx.Done()
			return fmt.Errorf("terminated")
		}

		err = p.processSegment(errGroupCtx, seg)
		if err != nil {
			p.onEOS()
			return err
		}
	}
}

func (p *clientStreamProcessorFMP4) onEOS() {
	if p.epochs != nil {
		p.epochs.markEOS(p.clientStreamTracks, p.isLeading)
	}
}

func (p *clientStreamProcessorFMP4) processSegment(errGroupCtx context.Context, seg *segmentData) error {
	if p.epochs != nil {
		return p.processSegmentEpoch(errGroupCtx, seg)
	}

	var parts fmp4.Parts
	err := parts.Unmarshal(seg.payload)
	if err != nil {
		return err
	}

	leadingPartTrack := findFirstPartTrackOfLeadingTrack(parts, p.leadingTrackID)
	if leadingPartTrack == nil {
		return fmt.Errorf("could not find data of leading track")
	}

	if p.trackProcessors == nil {
		err = p.initializeTrackProcessors(errGroupCtx)
		if err != nil {
			return err
		}

		err = p.initializeTimeConv(errGroupCtx, leadingPartTrack)
		if err != nil {
			return err
		}
	}

	if p.isLeading {
		if seg.dateTime != nil {
			leadingPartTrackProc := p.trackProcessors[leadingPartTrack.ID]
			dts := p.timeConv.
				convert(int64(leadingPartTrack.BaseTime), leadingPartTrackProc.track.track.ClockRate)
			p.timeConv.
				setNTP(*seg.dateTime, dts, leadingPartTrackProc.track.track.ClockRate)
		}
		p.timeConv.setLeadingNTPReceived()
	}

	p.segmentWaitGroup = &sync.WaitGroup{}

	for _, part := range parts {
		for _, partTrack := range part.Tracks {
			trackProc, ok := p.trackProcessors[partTrack.ID]
			if !ok {
				continue
			}

			dts := p.timeConv.convert(int64(partTrack.BaseTime), trackProc.track.track.ClockRate)
			ntp := p.timeConv.getNTP(errGroupCtx, dts, trackProc.track.track.ClockRate)

			p.segmentWaitGroup.Add(1)

			err = trackProc.push(errGroupCtx, &procEntryFMP4{
				partTrack: partTrack,
				dts:       dts,
				ntp:       ntp,
			})
			if err != nil {
				p.segmentWaitGroup.Done()
				return err
			}
		}
	}

	p.segmentWaitGroup.Wait()

	return nil
}

// fmp4EpochPartTrack groups the preprocessed samples of a part track.
type fmp4EpochPartTrack struct {
	partTrack *fmp4.PartTrack
	track     *Track
	decoded   [][][]byte
}

func (p *clientStreamProcessorFMP4) processSegmentEpoch(
	errGroupCtx context.Context,
	seg *segmentData,
) error {
	var parts fmp4.Parts
	err := parts.Unmarshal(seg.payload)
	if err != nil {
		return err
	}

	leadingPartTrack := findFirstPartTrackOfLeadingTrack(parts, p.leadingTrackID)
	if leadingPartTrack == nil {
		return fmt.Errorf("could not find data of leading track")
	}
	if len(leadingPartTrack.Samples) == 0 {
		return fmt.Errorf("leading track has no samples")
	}

	if p.trackProcessors == nil {
		err = p.initializeTrackProcessors(errGroupCtx)
		if err != nil {
			return err
		}
	}

	if !seg.hasEpoch {
		return fmt.Errorf("segment without discontinuity sequence information")
	}

	isNew := !p.epochSet || seg.epoch != p.epochSeq

	if isNew && seg.dateTime == nil {
		return fmt.Errorf("missing PROGRAM-DATE-TIME at a discontinuity")
	}

	// Decode the whole segment before anything is delivered, so that a
	// corrupt segment is rejected without any partial callback.
	epochParts, err := p.decodeEpochSegment(parts)
	if err != nil {
		return err
	}
	if len(epochParts) == 0 {
		return fmt.Errorf("segment has no supported tracks")
	}

	req := &fmp4EpochRequest{
		tracks:        p.clientStreamTracks,
		leadingStream: p.isLeading,
		sequence:      seg.epoch,
		base:          int64(leadingPartTrack.BaseTime),
		leadClockRate: p.leadRate,
	}
	if seg.dateTime != nil {
		req.q = *seg.dateTime
	}

	// The first DTS of every track must not go backwards with respect to the
	// samples already delivered. The check runs inside the manager, before
	// the shared anchors are updated.
	backwards := func(ref *fmp4EpochRef) error {
		conv := &clientTimeConvFMP4Epoch{ref: ref}
		for _, ep := range epochParts {
			dts := conv.convert(int64(ep.partTrack.BaseTime), ep.track.ClockRate)
			if end, ok := p.deliveredEnd[ep.partTrack.ID]; ok && dts < end {
				return fmt.Errorf(
					"first DTS of epoch %d (track %d) goes backwards: %d < %d",
					seg.epoch, ep.partTrack.ID, dts, end)
			}
		}
		return nil
	}

	// This also covers a segment that is read again inside the same epoch:
	// it must not overlap what was already delivered.
	req.validate = backwards

	ref, err := p.epochs.begin(errGroupCtx, req)
	if err != nil {
		return err
	}

	if isNew {
		p.epochSet = true
		p.epochSeq = seg.epoch
	}

	return p.deliverEpochSegment(errGroupCtx, seg, epochParts, ref)
}

// decodeEpochSegment decodes every sample of every track of the segment.
func (p *clientStreamProcessorFMP4) decodeEpochSegment(parts fmp4.Parts) ([]*fmp4EpochPartTrack, error) {
	var epochParts []*fmp4EpochPartTrack

	for _, part := range parts {
		for _, partTrack := range part.Tracks {
			trackProc, ok := p.trackProcessors[partTrack.ID]
			if !ok {
				continue
			}

			decoded := make([][][]byte, len(partTrack.Samples))
			for i, sample := range partTrack.Samples {
				var err error
				decoded[i], err = trackProc.decodePayload(sample)
				if err != nil {
					return nil, err
				}
			}

			epochParts = append(epochParts, &fmp4EpochPartTrack{
				partTrack: partTrack,
				track:     trackProc.track.track,
				decoded:   decoded,
			})
		}
	}

	return epochParts, nil
}

// deliverEpochSegment converts and pushes the samples of the segment.
func (p *clientStreamProcessorFMP4) deliverEpochSegment(
	errGroupCtx context.Context,
	seg *segmentData,
	epochParts []*fmp4EpochPartTrack,
	ref *fmp4EpochRef,
) error {
	conv := &clientTimeConvFMP4Epoch{ref: ref}

	p.segmentWaitGroup = &sync.WaitGroup{}

	for _, ep := range epochParts {
		clockRate := ep.track.ClockRate
		dts := conv.convert(int64(ep.partTrack.BaseTime), clockRate)

		if seg.epoch == p.epochSeq {
			// already-queued samples of the same epoch still carry their
			// original time; a later segment must not overlap them.
			if end, ok := p.deliveredEnd[ep.partTrack.ID]; ok && dts < end {
				return fmt.Errorf(
					"time went backwards in epoch %d (track %d): %d < %d",
					seg.epoch, ep.partTrack.ID, dts, end)
			}
		}

		samples := make([]*fmp4PreparedSample, len(ep.partTrack.Samples))
		for i, sample := range ep.partTrack.Samples {
			samples[i] = &fmp4PreparedSample{
				dts:      dts,
				pts:      dts + int64(sample.PTSOffset),
				absolute: conv.absoluteTime(dts, clockRate),
				data:     ep.decoded[i],
			}
			dts += int64(sample.Duration)
		}

		p.deliveredEnd[ep.partTrack.ID] = dts

		p.segmentWaitGroup.Add(1)
		err := p.trackProcessors[ep.partTrack.ID].push(errGroupCtx, &procEntryFMP4{
			samples: samples,
		})
		if err != nil {
			p.segmentWaitGroup.Done()
			return err
		}
	}

	p.segmentWaitGroup.Wait()

	return nil
}

func (p *clientStreamProcessorFMP4) onPartTrackProcessed() {
	p.segmentWaitGroup.Done()
}

func (p *clientStreamProcessorFMP4) initializeTrackProcessors(errGroupCtx context.Context) error {
	p.trackProcessors = make(map[int]*clientTrackProcessorFMP4)

	for i, track := range p.clientStreamTracks {
		trackProc := &clientTrackProcessorFMP4{
			track:           track,
			streamProcessor: p,
		}
		err := trackProc.initialize()
		if err != nil {
			return err
		}

		p.errGroup.Go(func() error {
			return trackProc.run(errGroupCtx)
		})

		p.trackProcessors[p.init.Tracks[i].ID] = trackProc
	}

	return nil
}

func (p *clientStreamProcessorFMP4) initializeTimeConv(
	errGroupCtx context.Context,
	leadingPartTrack *fmp4.PartTrack,
) error {
	if p.isLeading {
		timeScale := findTimeScaleOfLeadingTrack(p.init.Tracks, p.leadingTrackID)

		p.timeConv = &clientTimeConvFMP4{
			leadingTimeScale: int64(timeScale),
			leadingBaseTime:  int64(leadingPartTrack.BaseTime),
		}
		p.timeConv.initialize()

		p.parent.setTimeConv(p.timeConv)
	} else {
		tmp, ok := p.parent.waitTimeConv(errGroupCtx)
		if !ok {
			return fmt.Errorf("terminated")
		}

		p.timeConv, ok = tmp.(*clientTimeConvFMP4)
		if !ok {
			return fmt.Errorf("stream playlists are mixed MPEG-TS/fMP4")
		}
	}

	return nil
}

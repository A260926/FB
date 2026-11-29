package gohlslib_test

import (
	"bytes"
	"context"
	"fmt"
	"io"
	"net/http"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/bluenviron/mediacommon/v2/pkg/codecs/mpeg4audio"
	"github.com/bluenviron/mediacommon/v2/pkg/formats/fmp4"
	"github.com/bluenviron/mediacommon/v2/pkg/formats/fmp4/seekablebuffer"
	mp4codecs "github.com/bluenviron/mediacommon/v2/pkg/formats/mp4/codecs"

	"github.com/bluenviron/gohlslib/v2"
	"github.com/bluenviron/gohlslib/v2/pkg/codecs"
	"github.com/bluenviron/gohlslib/v2/task_support/offlinefixture"
	"github.com/bluenviron/gohlslib/v2/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// fixture: fMP4 streams and their media playlists
// ---------------------------------------------------------------------------

var epochT0 = time.Date(2020, 1, 2, 3, 4, 5, 0, time.UTC)

type epochTrackSpec struct {
	id        int
	timescale uint32
	codec     mp4codecs.Codec
}

type epochSampleSpec struct {
	duration  uint32
	ptsOffset int32
	payload   []byte
}

type epochSegSpec struct {
	id       int
	dateTime *time.Time
	disc     bool
	bases    map[int]uint64
	samples  map[int][]epochSampleSpec

	// when not nil, the segment payload is replaced by these bytes.
	corrupt []byte
}

type epochStreamSpec struct {
	name   string
	tracks []epochTrackSpec
	segs   []*epochSegSpec
}

type epochObjects struct {
	mu      sync.Mutex
	objects map[string][]byte
}

func (o *epochObjects) set(path string, value []byte) {
	o.mu.Lock()
	defer o.mu.Unlock()
	o.objects[path] = value
}

func (o *epochObjects) get(path string) ([]byte, bool) {
	o.mu.Lock()
	defer o.mu.Unlock()
	data, ok := o.objects[path]
	return data, ok
}

func epochBuildObjects(streams []*epochStreamSpec) *epochObjects {
	objects := &epochObjects{objects: make(map[string][]byte)}

	for _, stream := range streams {
		var ib seekablebuffer.Buffer
		init := fmp4.Init{}

		for _, track := range stream.tracks {
			init.Tracks = append(init.Tracks, &fmp4.InitTrack{
				ID:        track.id,
				TimeScale: track.timescale,
				Codec:     track.codec,
			})
		}
		if err := init.Marshal(&ib); err != nil {
			panic(err)
		}
		objects.set("/"+stream.name+"_init.mp4", append([]byte(nil), ib.Bytes()...))

		for _, seg := range stream.segs {
			if seg.corrupt != nil {
				objects.set(fmt.Sprintf("/%s/s%d.mp4", stream.name, seg.id), seg.corrupt)
				continue
			}

			part := fmp4.Part{SequenceNumber: uint32(seg.id + 1)}
			for _, track := range stream.tracks {
				partTrack := &fmp4.PartTrack{
					ID:       track.id,
					BaseTime: seg.bases[track.id],
				}
				for _, sample := range seg.samples[track.id] {
					partTrack.Samples = append(partTrack.Samples, &fmp4.Sample{
						Duration:  sample.duration,
						PTSOffset: sample.ptsOffset,
						Payload:   sample.payload,
					})
				}
				part.Tracks = append(part.Tracks, partTrack)
			}

			var pb seekablebuffer.Buffer
			if err := part.Marshal(&pb); err != nil {
				panic(err)
			}
			objects.set(fmt.Sprintf("/%s/s%d.mp4", stream.name, seg.id),
				append([]byte(nil), pb.Bytes()...))
		}
	}

	return objects
}

func epochVideoCodec() mp4codecs.Codec {
	return &mp4codecs.H264{
		SPS: testH264SPS,
		PPS: []byte{0x08},
	}
}

func epochAudioCodec() mp4codecs.Codec {
	return &mp4codecs.MPEG4Audio{
		Config: mpeg4audio.AudioSpecificConfig{
			Type:          2,
			SampleRate:    48000,
			ChannelConfig: 2,
		},
	}
}

func epochVideoPayload(nal byte) []byte {
	// AVCC: 4 byte length prefix followed by a NAL unit.
	return []byte{0, 0, 0, 2, 0x09, nal}
}

func epochAudioPayload(b byte) []byte {
	return []byte{b, 0}
}

// ---------------------------------------------------------------------------
// fixture: HTTP transport and playlists
// ---------------------------------------------------------------------------

type epochServer struct {
	objects *epochObjects
	streams []*epochStreamSpec
	window  int

	// called before serving a request. It can block; it is used to control
	// the ordering of the streams without sleeping. The request context is
	// provided so that the hook can respond to cancellation.
	before func(path string, ctx context.Context)

	// dseq returns the EXT-X-DISCONTINUITY-SEQUENCE base of a media playlist
	// given the number of playlists already served for that stream.
	dseq func(name string, served int) int

	mu     sync.Mutex
	counts map[string]int
}

func newEpochServer(streams []*epochStreamSpec, window int) *epochServer {
	return &epochServer{
		objects: epochBuildObjects(streams),
		streams: streams,
		window:  window,
		counts:  make(map[string]int),
	}
}

func (s *epochServer) streamByName(name string) *epochStreamSpec {
	for _, stream := range s.streams {
		if stream.name == name {
			return stream
		}
	}
	return nil
}

func epochAbsoluteSequence(stream *epochStreamSpec, pos int) int {
	sequence := 0
	for i := 0; i <= pos && i < len(stream.segs); i++ {
		if stream.segs[i].disc {
			sequence++
		}
	}
	return sequence
}

func (s *epochServer) mediaPlaylist(stream *epochStreamSpec) []byte {
	s.mu.Lock()
	n := s.counts[stream.name]
	s.counts[stream.name]++
	s.mu.Unlock()

	total := len(stream.segs)
	start := n
	ended := false

	if start >= total {
		start = total - s.window
		if start < 0 {
			start = 0
		}
		ended = true
	}
	end := start + s.window
	if end > total {
		end = total
	}

	// DSEQ must express the absolute epoch of every segment of the view.
	dseq := epochAbsoluteSequence(stream, start)
	if stream.segs[start].disc {
		dseq--
	}
	if s.dseq != nil {
		dseq += s.dseq(stream.name, n)
	}

	var ret strings.Builder
	ret.WriteString("#EXTM3U\n")
	ret.WriteString("#EXT-X-VERSION:7\n")
	ret.WriteString("#EXT-X-TARGETDURATION:2\n")
	fmt.Fprintf(&ret, "#EXT-X-MEDIA-SEQUENCE:%d\n", stream.segs[start].id)
	fmt.Fprintf(&ret, "#EXT-X-DISCONTINUITY-SEQUENCE:%d\n", dseq)
	fmt.Fprintf(&ret, "#EXT-X-MAP:URI=\"%s_init.mp4\"\n", stream.name)

	for _, seg := range stream.segs[start:end] {
		if seg.disc {
			ret.WriteString("#EXT-X-DISCONTINUITY\n")
		}
		if seg.dateTime != nil {
			ret.WriteString("#EXT-X-PROGRAM-DATE-TIME:" +
				seg.dateTime.Format(time.RFC3339Nano) + "\n")
		}
		ret.WriteString("#EXTINF:1.000,\n")
		fmt.Fprintf(&ret, "%s/s%d.mp4\n", stream.name, seg.id)
	}

	if ended {
		ret.WriteString("#EXT-X-ENDLIST\n")
	}

	return []byte(ret.String())
}

func (s *epochServer) multivariantPlaylist() []byte {
	var ret strings.Builder
	ret.WriteString("#EXTM3U\n")
	ret.WriteString("#EXT-X-VERSION:7\n")
	ret.WriteString("#EXT-X-INDEPENDENT-SEGMENTS\n")
	ret.WriteString("#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aud\",NAME=\"a\",DEFAULT=YES,URI=\"a.m3u8\"\n")
	ret.WriteString("#EXT-X-STREAM-INF:BANDWIDTH=100000,CODECS=\"avc1.42c028,mp4a.40.2\",AUDIO=\"aud\"\n")
	ret.WriteString("v.m3u8\n")
	return []byte(ret.String())
}

func (s *epochServer) bodyFor(path string) ([]byte, bool) {
	switch path {
	case "/main.m3u8":
		return s.multivariantPlaylist(), true
	}

	for _, stream := range s.streams {
		if path == "/"+stream.name+".m3u8" {
			return s.mediaPlaylist(stream), true
		}
	}

	return s.objects.get(path)
}

func (s *epochServer) RoundTrip(req *http.Request) (*http.Response, error) {
	select {
	case <-req.Context().Done():
		return nil, req.Context().Err()
	default:
	}

	if s.before != nil {
		s.before(req.URL.Path, req.Context())
	}

	select {
	case <-req.Context().Done():
		return nil, req.Context().Err()
	default:
	}

	body, ok := s.bodyFor(req.URL.Path)
	if !ok {
		return nil, fmt.Errorf("unlisted object %s", req.URL.Path)
	}

	return &http.Response{
		StatusCode: http.StatusOK,
		Header:     make(http.Header),
		Body:       io.NopCloser(bytes.NewReader(body)),
		Request:    req,
	}, nil
}

// ---------------------------------------------------------------------------
// recorder of Client callbacks
// ---------------------------------------------------------------------------

type epochEvent struct {
	kind     string
	pts      int64
	dts      int64
	payload  byte
	absolute time.Time
	hasAbs   bool
}

type epochRecorder struct {
	mu      sync.Mutex
	events  []epochEvent
	changed chan struct{}
}

func newEpochRecorder() *epochRecorder {
	return &epochRecorder{changed: make(chan struct{})}
}

func (r *epochRecorder) add(ev epochEvent) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.events = append(r.events, ev)
	close(r.changed)
	r.changed = make(chan struct{})
}

func (r *epochRecorder) snapshot() []epochEvent {
	r.mu.Lock()
	defer r.mu.Unlock()
	return append([]epochEvent(nil), r.events...)
}

func (r *epochRecorder) waitFor(
	t *testing.T,
	what string,
	pred func([]epochEvent) bool,
) []epochEvent {
	t.Helper()

	// the timer is only a deadlock guard, it never decides the ordering.
	deadline := time.After(30 * time.Second)

	for {
		r.mu.Lock()
		events := append([]epochEvent(nil), r.events...)
		ch := r.changed
		r.mu.Unlock()

		if pred(events) {
			return events
		}

		select {
		case <-ch:
		case <-deadline:
			t.Fatalf("%s: timed out, events: %v", what, events)
		}
	}
}

func epochFilter(events []epochEvent, kind string) []epochEvent {
	var ret []epochEvent
	for _, ev := range events {
		if ev.kind == kind {
			ret = append(ret, ev)
		}
	}
	return ret
}

// epochClient wraps a Client and records its callbacks.
type epochClient struct {
	c   *gohlslib.Client
	rec *epochRecorder

	mu           sync.Mutex
	onTracksCall int
	tracks       []*gohlslib.Track
	trackByKind  map[string]*gohlslib.Track
	trackErr     error
}

func newEpochClient(
	uri string,
	server *epochServer,
	configure func(*gohlslib.Client),
) *epochClient {
	ec := &epochClient{
		rec:         newEpochRecorder(),
		trackByKind: make(map[string]*gohlslib.Track),
	}

	ec.c = &gohlslib.Client{
		URI:        uri,
		HTTPClient: &http.Client{Transport: server},
	}
	if configure != nil {
		configure(ec.c)
	}

	ec.c.OnTracks = func(tracks []*gohlslib.Track) error {
		ec.mu.Lock()
		ec.onTracksCall++
		ec.tracks = tracks

		for _, track := range tracks {
			switch track.Codec.(type) {
			case *codecs.H264:
				ec.trackByKind["video"] = track
				videoTrack := track
				ec.c.OnDataH26x(track, func(pts int64, dts int64, au [][]byte) {
					abs, ok := ec.c.AbsoluteTime(videoTrack)
					ec.rec.add(epochEvent{
						kind: "video", pts: pts, dts: dts,
						payload: au[0][len(au[0])-1], absolute: abs, hasAbs: ok,
					})
				})

			case *codecs.MPEG4Audio:
				ec.trackByKind["audio"] = track
				audioTrack := track
				ec.c.OnDataMPEG4Audio(track, func(pts int64, aus [][]byte) {
					abs, ok := ec.c.AbsoluteTime(audioTrack)
					ec.rec.add(epochEvent{
						kind: "audio", pts: pts, dts: pts,
						payload: aus[0][0], absolute: abs, hasAbs: ok,
					})
				})
			}
		}
		ec.mu.Unlock()
		return nil
	}

	return ec
}

func (ec *epochClient) start(t *testing.T) {
	t.Helper()
	if err := ec.c.Start(); err != nil {
		t.Fatalf("start: %v", err)
	}
}

func (ec *epochClient) wait(t *testing.T) error {
	t.Helper()

	done := make(chan error, 1)
	go func() {
		done <- ec.c.Wait2()
	}()

	select {
	case err := <-done:
		ec.c.Close()
		return err
	case <-time.After(30 * time.Second):
		t.Fatalf("client did not terminate")
		return nil
	}
}

func (ec *epochClient) onTracksCalls() int {
	ec.mu.Lock()
	defer ec.mu.Unlock()
	return ec.onTracksCall
}

// ---------------------------------------------------------------------------
// timeline fixture
// ---------------------------------------------------------------------------

func epochTimelineSegs() []*epochSegSpec {
	var segs []*epochSegSpec

	for id := 0; id <= 8; id++ {
		epoch := id / 3
		idx := id % 3

		var pdt *time.Time
		if idx == 0 {
			d := epochT0.Add(time.Duration(epoch) * 3 * time.Second)
			pdt = &d
		}

		segs = append(segs, &epochSegSpec{
			id:       id,
			dateTime: pdt,
			disc:     id == 3 || id == 6,
			bases: map[int]uint64{
				// video: 90000 Hz, audio: 48000 Hz. Both restart from 0 on
				// every discontinuity.
				1: uint64(epoch)*uint64(0) + uint64(180000+idx*90000),
				2: uint64(epoch)*uint64(0) + uint64(96000+idx*48000),
			},
			samples: map[int][]epochSampleSpec{
				1: {
					{duration: 30000, payload: epochVideoPayload(0x10 + byte(id))},
					{duration: 30000, payload: epochVideoPayload(0x30 + byte(id))},
					{duration: 30000, payload: epochVideoPayload(0x50 + byte(id))},
				},
				2: {
					{duration: 24000, payload: epochAudioPayload(0x70 + byte(id))},
					{duration: 24000, payload: epochAudioPayload(0x90 + byte(id))},
				},
			},
		})
	}

	return segs
}

func epochTimelineStream() *epochStreamSpec {
	return &epochStreamSpec{
		name: "m",
		tracks: []epochTrackSpec{
			{id: 1, timescale: 90000, codec: epochVideoCodec()},
			{id: 2, timescale: 48000, codec: epochAudioCodec()},
		},
		segs: epochTimelineSegs(),
	}
}

// ---------------------------------------------------------------------------
// TestEpochTimeline
// ---------------------------------------------------------------------------

func TestEpochTimeline(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("reset_and_window", func(t *testing.T) {
			stream := epochTimelineStream()
			// negative composition offset of the first sample: it must be
			// dropped by the usual rule, without shifting the others.
			stream.segs[0].samples[1][0].ptsOffset = -30000
			// non-zero composition offset on the following sample.
			stream.segs[0].samples[1][1].ptsOffset = 1500

			server := newEpochServer([]*epochStreamSpec{stream}, 3)
			ec := newEpochClient("http://offline.invalid/m.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err == gohlslib.ErrClientEOS, "unexpected error: %v", err)

			events := ec.rec.snapshot()
			video := epochFilter(events, "video")

			// 9 segments, 3 samples each = 27 samples; the first one has a
			// negative PTS and is dropped.
			c.Check(len(video) == 26, "video callbacks: %d", len(video))

			// the dropped sample is the very first one
			c.Check(video[0].dts == 30000, "first video dts: %d", video[0].dts)
			c.Check(video[0].payload == 0x30, "first video payload: %#x", video[0].payload)

			// the second delivered sample carries the non-zero PTSOffset
			c.Check(video[0].pts == 31500, "first video pts: %d", video[0].pts)

			// third sample keeps the raw position
			c.Check(video[1].dts == 60000, "second video dts: %d", video[1].dts)
			c.Check(video[1].pts == 60000, "second video pts: %d", video[1].pts)

			// segment 1 continues from the epoch media origin
			c.Check(video[2].dts == 90000, "segment 1 video dts: %d", video[2].dts)

			// segment 3 begins a new epoch: the raw tfdt restarts from zero,
			// while the delivered timeline continues.
			// events: seg0 (2 delivered), seg1 (3), seg2 (3) => index 8.
			seg3 := video[8]
			c.Check(seg3.payload == 0x13, "segment 3 payload: %#x", seg3.payload)
			c.Check(seg3.dts == 270000, "segment 3 video dts: %d", seg3.dts)

			// segment 4 is read when the discontinuity tag has already left
			// the sliding window and has no PROGRAM-DATE-TIME: it must keep
			// using the anchors of epoch 1 instead of restarting.
			// events: seg3 (3) => index 11.
			seg4 := video[11]
			c.Check(seg4.payload == 0x14, "segment 4 payload: %#x", seg4.payload)
			c.Check(seg4.dts == 360000, "segment 4 video dts: %d", seg4.dts)

			audio := epochFilter(events, "audio")
			// 9 segments, 2 samples each = 18 samples.
			c.Check(len(audio) == 18, "audio callbacks: %d", len(audio))

			// audio uses the same media origin, scaled to 48000 Hz.
			c.Check(audio[0].dts == 0, "audio dts: %d", audio[0].dts)
			c.Check(audio[1].dts == 24000, "audio dts: %d", audio[1].dts)
			c.Check(audio[2].dts == 48000, "audio dts: %d", audio[2].dts)

			// epoch 1: raw tfdt restarts from zero, timeline continues.
			// events per segment: 2 => seg3 starts at 6.
			c.Check(audio[6].dts == 144000, "epoch 1 audio dts: %d", audio[6].dts)

			// epoch 2
			c.Check(audio[12].dts == 288000, "epoch 2 audio dts: %d", audio[12].dts)

			// absolute times are anchored to PROGRAM-DATE-TIME
			c.Check(audio[0].hasAbs, "audio absolute time missing")
			if audio[0].hasAbs {
				c.Check(audio[0].absolute.Equal(epochT0), "audio absolute: %v", audio[0].absolute)
			}
			if audio[6].hasAbs {
				c.Check(audio[6].absolute.Equal(epochT0.Add(3*time.Second)),
					"epoch 1 audio absolute: %v", audio[6].absolute)
			}
			if audio[12].hasAbs {
				c.Check(audio[12].absolute.Equal(epochT0.Add(6*time.Second)),
					"epoch 2 audio absolute: %v", audio[12].absolute)
			}

			// video absolute times use the 90000 Hz clock exactly.
			if seg3.hasAbs {
				c.Check(seg3.absolute.Equal(epochT0.Add(3*time.Second)),
					"epoch 1 video absolute: %v", seg3.absolute)
			}
			c.Check(ec.onTracksCalls() == 1, "OnTracks calls: %d", ec.onTracksCalls())
			c.Check(len(ec.tracks) == 2, "tracks: %d", len(ec.tracks))
		})

		t.Run("corrupt_segment_is_rejected", func(t *testing.T) {
			stream := epochTimelineStream()
			stream.segs[1].corrupt = []byte{0, 0, 0, 1, 'x'}

			server := newEpochServer([]*epochStreamSpec{stream}, 3)
			ec := newEpochClient("http://offline.invalid/m.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err != nil && err != gohlslib.ErrClientEOS,
				"corrupt segment was not reported: %v", err)

			events := ec.rec.snapshot()
			// segment 0 was delivered, nothing from the corrupt segment.
			c.Check(len(events) == 5, "callbacks after corrupt segment: %d", len(events))
			for _, ev := range events {
				if ev.payload == 0x11 || ev.payload == 0x71 {
					c.Check(false, "payload of the corrupt segment was delivered: %#x", ev.payload)
				}
			}
		})

		t.Run("missing_pdt_is_rejected", func(t *testing.T) {
			stream := epochTimelineStream()
			stream.segs[3].dateTime = nil

			server := newEpochServer([]*epochStreamSpec{stream}, 3)
			ec := newEpochClient("http://offline.invalid/m.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err != nil && err != gohlslib.ErrClientEOS,
				"missing PDT was not reported: %v", err)

			events := ec.rec.snapshot()
			c.Check(len(epochFilter(events, "video")) == 9,
				"video callbacks: %d", len(epochFilter(events, "video")))
			for _, ev := range events {
				if ev.kind == "video" && (ev.payload&0x0f) >= 3 {
					c.Check(false, "sample after the missing PDT was delivered: %#x", ev.payload)
				}
			}
		})

		t.Run("epoch_jump_is_rejected", func(t *testing.T) {
			stream := epochTimelineStream()

			// The server jumps the discontinuity sequence forward by two at
			// the epoch 1 transition: epoch 1 is skipped altogether.
			server := newEpochServer([]*epochStreamSpec{stream}, 3)
			server.dseq = func(_ string, served int) int {
				if served >= 3 {
					return 2
				}
				return 0
			}

			ec := newEpochClient("http://offline.invalid/m.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err != nil && err != gohlslib.ErrClientEOS,
				"epoch jump was not reported: %v", err)
			c.Check(err != nil && strings.Contains(err.Error(), "jumped"),
				"unexpected error: %v", err)

			events := ec.rec.snapshot()
			// only the three epoch 0 segments were delivered
			c.Check(len(epochFilter(events, "video")) == 9,
				"video callbacks: %d", len(epochFilter(events, "video")))
			for _, ev := range events {
				if ev.kind == "video" && (ev.payload&0x0f) >= 3 {
					c.Check(false, "sample after the epoch jump was delivered: %#x", ev.payload)
				}
			}
		})

		t.Run("backwards_segment_is_rejected", func(t *testing.T) {
			stream := epochTimelineStream()
			// epoch 1 is announced 1 second too early: its first DTS would
			// be lower than the end of epoch 0.
			d := epochT0.Add(2 * time.Second)
			stream.segs[3].dateTime = &d

			server := newEpochServer([]*epochStreamSpec{stream}, 3)
			ec := newEpochClient("http://offline.invalid/m.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err != nil && err != gohlslib.ErrClientEOS,
				"backwards segment was not reported: %v", err)

			events := ec.rec.snapshot()
			// only the 3 epoch 0 segments were delivered; the rejected epoch
			// did not update the anchors nor deliver anything.
			c.Check(len(epochFilter(events, "video")) == 9,
				"video callbacks: %d", len(epochFilter(events, "video")))
			for _, ev := range events {
				if ev.payload >= 0x13 && ev.payload <= 0x15 {
					c.Check(false, "sample of the rejected epoch was delivered: %#x", ev.payload)
				}
			}
		})
	})
}

// ---------------------------------------------------------------------------
// renditions fixture
// ---------------------------------------------------------------------------

func epochVideoStream() *epochStreamSpec {
	var segs []*epochSegSpec
	for id := 0; id <= 8; id++ {
		epoch := id / 3
		idx := id % 3

		var pdt *time.Time
		if idx == 0 {
			d := epochT0.Add(time.Duration(epoch) * 3 * time.Second)
			pdt = &d
		}

		segs = append(segs, &epochSegSpec{
			id:       id,
			dateTime: pdt,
			disc:     id == 3 || id == 6,
			bases: map[int]uint64{
				1: uint64(180000 + idx*90000),
			},
			samples: map[int][]epochSampleSpec{
				1: {
					{duration: 30000, payload: epochVideoPayload(0x10 + byte(id))},
					{duration: 30000, payload: epochVideoPayload(0x30 + byte(id))},
					{duration: 30000, payload: epochVideoPayload(0x50 + byte(id))},
				},
			},
		})
	}

	return &epochStreamSpec{
		name:   "v",
		tracks: []epochTrackSpec{{id: 1, timescale: 90000, codec: epochVideoCodec()}},
		segs:   segs,
	}
}

func epochAudioStream() *epochStreamSpec {
	var segs []*epochSegSpec
	for id := 0; id <= 8; id++ {
		epoch := id / 3
		idx := id % 3

		var pdt *time.Time
		if idx == 0 {
			// audio PROGRAM-DATE-TIME is a little ahead of the video one.
			d := epochT0.Add(time.Duration(epoch)*3*time.Second + 100*time.Millisecond)
			pdt = &d
		}

		segs = append(segs, &epochSegSpec{
			id:       id,
			dateTime: pdt,
			disc:     id == 3 || id == 6,
			bases: map[int]uint64{
				// B is completely different from the video one.
				1: uint64(96000 + idx*48000),
			},
			samples: map[int][]epochSampleSpec{
				1: {
					{duration: 24000, payload: epochAudioPayload(0x70 + byte(id))},
					// non-zero composition offset
					{duration: 24000, ptsOffset: 960, payload: epochAudioPayload(0x90 + byte(id))},
				},
			},
		})
	}

	return &epochStreamSpec{
		name:   "a",
		tracks: []epochTrackSpec{{id: 1, timescale: 48000, codec: epochAudioCodec()}},
		segs:   segs,
	}
}

// ---------------------------------------------------------------------------
// TestEpochRenditions
// ---------------------------------------------------------------------------

func TestEpochRenditions(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("audio_lags_one_epoch", func(t *testing.T) {
			video := epochVideoStream()
			audio := epochAudioStream()

			server := newEpochServer([]*epochStreamSpec{video, audio}, 3)

			// the audio rendition is held before its first segment until the
			// video stream has delivered its first epoch 1 segment.
			releaseAudio := make(chan struct{})
			var releaseOnce sync.Once
			server.before = func(path string, _ context.Context) {
				if path == "/a/s0.mp4" {
					<-releaseAudio
				}
			}

			ec := newEpochClient("http://offline.invalid/main.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
					// give the streams a whole segment of distance so that
					// both of them are consumed independently.
					cl.StartDistance = 3
				})
			ec.start(t)

			// wait until video has delivered the first sample of epoch 1
			ec.rec.waitFor(t, "video epoch 1", func(events []epochEvent) bool {
				for _, ev := range epochFilter(events, "video") {
					if ev.payload == 0x13 {
						return true
					}
				}
				return false
			})

			releaseOnce.Do(func() { close(releaseAudio) })

			err := ec.wait(t)
			c.Check(err == gohlslib.ErrClientEOS, "unexpected error: %v", err)

			events := ec.rec.snapshot()
			v := epochFilter(events, "video")
			a := epochFilter(events, "audio")

			c.Check(len(v) == 27, "video callbacks: %d", len(v))
			c.Check(len(a) == 18, "audio callbacks: %d", len(a))

			// Each stream has its own media origin: the first sample of the
			// audio stream is at dts (Q-T0)*48000, because its own leading
			// tfdt is B.
			c.Check(a[0].pts == 4800, "audio seg0 pts: %d", a[0].pts)
			c.Check(a[2].pts == 52800, "audio seg1 pts: %d", a[2].pts)
			c.Check(a[4].pts == 100800, "audio seg2 pts: %d", a[4].pts)

			// non-zero PTSOffset is preserved.
			c.Check(a[1].pts == 29760, "audio offset pts: %d", a[1].pts)

			// audio catches up with epoch 1; its own Q (100 ms ahead of the
			// video one) is used for the conversion, and its own leading tfdt.
			c.Check(a[6].payload == 0x73, "audio epoch 1 payload: %#x", a[6].payload)
			c.Check(a[6].pts == 148800, "audio epoch 1 pts: %d", a[6].pts)

			// epoch 2 of audio
			c.Check(a[12].payload == 0x76, "audio epoch 2 payload: %#x", a[12].payload)
			c.Check(a[12].pts == 292800, "audio epoch 2 pts: %d", a[12].pts)

			// AbsoluteTime: epoch 0 of the audio stream is anchored to its own
			// Q, which is 100 ms ahead of T0; the sample at its first DTS is
			// therefore aligned with T0.
			c.Check(a[0].hasAbs, "audio absolute missing")
			if a[0].hasAbs {
				c.Check(a[0].absolute.Equal(epochT0.Add(100*time.Millisecond)),
					"audio absolute: %v", a[0].absolute)
			}
			if a[6].hasAbs {
				c.Check(a[6].absolute.Equal(epochT0.Add(3*time.Second+100*time.Millisecond)),
					"audio epoch 1 absolute: %v", a[6].absolute)
			}
			if a[12].hasAbs {
				c.Check(a[12].absolute.Equal(epochT0.Add(6*time.Second+100*time.Millisecond)),
					"audio epoch 2 absolute: %v", a[12].absolute)
			}

			// video epoch 1 absolute
			for _, ev := range v {
				if ev.payload == 0x13 {
					c.Check(ev.dts == 270000, "video epoch 1 dts: %d", ev.dts)
					if ev.hasAbs {
						c.Check(ev.absolute.Equal(epochT0.Add(3*time.Second)),
							"video epoch 1 absolute: %v", ev.absolute)
					}
				}
			}

			c.Check(ec.onTracksCalls() == 1, "OnTracks calls: %d", ec.onTracksCalls())
			c.Check(len(ec.tracks) == 2, "tracks: %d", len(ec.tracks))
		})

		t.Run("two_epoch_limit_backpressure", func(t *testing.T) {
			video := epochVideoStream()
			audio := epochAudioStream()

			server := newEpochServer([]*epochStreamSpec{video, audio}, 3)

			// audio is held before its epoch 1 segment, so it stays in epoch 0
			// while video tries to publish epoch 2.
			audioEpoch1 := make(chan struct{})
			var releaseOnce sync.Once
			server.before = func(path string, _ context.Context) {
				if path == "/a/s3.mp4" {
					<-audioEpoch1
				}
			}

			ec := newEpochClient("http://offline.invalid/main.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			// video reaches epoch 1 and cannot evict epoch 0 while audio is
			// still using it: epoch 2 cannot be delivered yet.
			ec.rec.waitFor(t, "video epoch 1", func(events []epochEvent) bool {
				for _, ev := range epochFilter(events, "video") {
					if ev.payload == 0x15 {
						return true
					}
				}
				return false
			})

			// release audio; it moves to epoch 1 and frees epoch 0.
			releaseOnce.Do(func() { close(audioEpoch1) })

			err := ec.wait(t)
			c.Check(err == gohlslib.ErrClientEOS, "unexpected error: %v", err)

			events := ec.rec.snapshot()
			v := epochFilter(events, "video")
			a := epochFilter(events, "audio")

			c.Check(len(v) == 27, "video callbacks: %d", len(v))
			c.Check(len(a) == 18, "audio callbacks: %d", len(a))

			// ordering: the first audio epoch 1 sample was delivered before
			// the first video epoch 2 sample. The video stream had to wait
			// for the audio stream to leave epoch 0.
			audioEpoch1Index := -1
			videoEpoch2Index := -1
			for i, ev := range events {
				if ev.kind == "audio" && ev.payload == 0x73 && audioEpoch1Index < 0 {
					audioEpoch1Index = i
				}
				if ev.kind == "video" && ev.payload == 0x18 && videoEpoch2Index < 0 {
					videoEpoch2Index = i
				}
			}
			c.Check(audioEpoch1Index >= 0, "audio epoch 1 not delivered")
			c.Check(videoEpoch2Index >= 0, "video epoch 2 not delivered")
			c.Check(audioEpoch1Index >= 0 && videoEpoch2Index > audioEpoch1Index,
				"video epoch 2 (%d) was delivered before audio epoch 1 (%d)",
				videoEpoch2Index, audioEpoch1Index)

			// and the timeline of epoch 2 is still correct
			for _, ev := range v {
				if ev.payload == 0x16 {
					c.Check(ev.dts == 540000, "video epoch 2 dts: %d", ev.dts)
				}
			}
		})

		t.Run("flag_disabled_keeps_legacy_behavior", func(t *testing.T) {
			// The continuous fixture must be unchanged when the option is off.
			res, err := offlinefixture.Run([]uint64{240000, 240048}, false, nil)
			c.Check(err == nil, "continuous stream error: %v", err)
			c.Check(len(res.PTS) == 2, "continuous callbacks: %d", len(res.PTS))
			if len(res.PTS) == 2 {
				c.Check(res.PTS[0] == 0 && res.PTS[1] == 48,
					"continuous pts: %v", res.PTS)
			}
		})
	})
}

// ---------------------------------------------------------------------------
// TestEpochCancel
// ---------------------------------------------------------------------------

func TestEpochCancel(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("waiting_anchor_is_canceled", func(t *testing.T) {
			video := epochVideoStream()
			audio := epochAudioStream()

			server := newEpochServer([]*epochStreamSpec{video, audio}, 3)

			// the audio stream never receives its epoch 1 segment, so the
			// video stream blocks while waiting for epoch 2 to be evictable.
			audioEpoch1 := make(chan struct{})
			server.before = func(path string, ctx context.Context) {
				if path == "/a/s3.mp4" {
					select {
					case <-audioEpoch1:
					case <-ctx.Done():
					}
				}
			}

			ec := newEpochClient("http://offline.invalid/main.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			// wait until the video stream is blocked waiting for epoch 2:
			// its last epoch 1 segment (segment 5) has been delivered.
			events := ec.rec.waitFor(t, "video epoch 1 end", func(events []epochEvent) bool {
				for _, ev := range epochFilter(events, "video") {
					if ev.payload == 0x15 {
						return true
					}
				}
				return false
			})
			c.Check(true, "video reached epoch boundary")
			_ = events

			// Close() must cancel the waiting anchor and the blocked
			// download; it must not deadlock.
			ec.c.Close()

			// no epoch 2 sample was delivered: epoch 2 segments have ids 6-8,
			// and every video payload keeps the segment id in its low bits.
			for _, ev := range epochFilter(ec.rec.snapshot(), "video") {
				id := ev.payload & 0x0f
				c.Check(id < 6, "epoch 2 sample delivered after cancel: %#x", ev.payload)
			}

			close(audioEpoch1)
			c.Check(true, "cancel returned")
		})

		t.Run("close_while_idle", func(t *testing.T) {
			video := epochVideoStream()

			server := newEpochServer([]*epochStreamSpec{video}, 3)
			ec := newEpochClient("http://offline.invalid/v.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			ec.rec.waitFor(t, "first video", func(events []epochEvent) bool {
				return len(events) > 0
			})

			ec.c.Close()
			c.Check(true, "close returned")
		})

		t.Run("error_releases_waiters", func(t *testing.T) {
			video := epochVideoStream()
			audio := epochAudioStream()

			// the video stream breaks in epoch 1; the audio stream must not
			// stay blocked forever waiting for anchors that will never come.
			video.segs[3].corrupt = []byte{0, 0, 0, 1, 'x'}

			server := newEpochServer([]*epochStreamSpec{video, audio}, 3)
			ec := newEpochClient("http://offline.invalid/main.m3u8", server,
				func(cl *gohlslib.Client) {
					cl.EnableFMP4Discontinuities = true
				})
			ec.start(t)

			err := ec.wait(t)
			c.Check(err != nil && err != gohlslib.ErrClientEOS,
				"error was not reported: %v", err)
		})
	})
}

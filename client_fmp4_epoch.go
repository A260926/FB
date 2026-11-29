package gohlslib

import (
	"context"
	"fmt"
	"sync"
	"time"

	"github.com/bluenviron/gohlslib/v2/pkg/playlist"
)

// clientMaxFMP4Epochs is the maximum number of adjacent discontinuity
// epochs that are kept at the same time. A stream that wants to move
// further ahead must wait until every other stream that is not in EOS has
// left the oldest epoch.
const clientMaxFMP4Epochs = 2

// fmp4EpochAnchor contains the information needed to convert the timestamps
// of a stream inside a given epoch. q is the PROGRAM-DATE-TIME of the first
// segment of the stream in the epoch, while base is the tfdt of the first
// sample of the leading track of the stream in the same segment.
type fmp4EpochAnchor struct {
	q             time.Time
	base          int64
	leadClockRate int
}

type fmp4Epoch struct {
	sequence int
	anchors  map[*clientTrack]*fmp4EpochAnchor

	// PROGRAM-DATE-TIME used by the stream that published the epoch
	anchorsQ time.Time
}

// fmp4EpochMaxPDTDiff is the maximum difference between the PROGRAM-DATE-TIME
// values of two streams of the same epoch. Renditions may start a little
// apart, but not by a whole segment.
const fmp4EpochMaxPDTDiff = 1500 * time.Millisecond

// epochQCompatible reports whether two PROGRAM-DATE-TIME values can describe
// the same epoch.
func epochQCompatible(a, b time.Time) bool {
	if a.IsZero() || b.IsZero() {
		return true
	}
	d := a.Sub(b)
	if d < 0 {
		d = -d
	}
	return d <= fmp4EpochMaxPDTDiff
}

type fmp4EpochTrackState struct {
	current int
	started bool
	eos     bool
}

// fmp4EpochRef is an immutable snapshot of the epoch anchors returned by the
// manager. It is safe to use after the manager has moved on, so a lagging
// stream keeps using its own epoch even when another stream publishes the
// next one.
type fmp4EpochRef struct {
	t0     time.Time
	anchor fmp4EpochAnchor
}

// clientFMP4EpochManager coordinates the discontinuity epochs of all the
// streams of a Client. It is only used when EnableFMP4Discontinuities is on.
type clientFMP4EpochManager struct {
	mutex   sync.Mutex
	changed chan struct{}

	initialSet bool
	initialSeq int
	t0         time.Time
	leaderEOS  bool

	epochs []*fmp4Epoch
	tracks map[*clientTrack]*fmp4EpochTrackState
	closed bool
}

func newClientFMP4EpochManager() *clientFMP4EpochManager {
	return &clientFMP4EpochManager{
		changed: make(chan struct{}),
		tracks:  make(map[*clientTrack]*fmp4EpochTrackState),
	}
}

func (m *clientFMP4EpochManager) notifyLocked() {
	close(m.changed)
	m.changed = make(chan struct{})
}

func (m *clientFMP4EpochManager) register(track *clientTrack) {
	m.mutex.Lock()
	defer m.mutex.Unlock()

	if m.closed {
		return
	}
	if _, ok := m.tracks[track]; !ok {
		m.tracks[track] = &fmp4EpochTrackState{}
	}
}

func (m *clientFMP4EpochManager) close() {
	m.mutex.Lock()
	defer m.mutex.Unlock()

	if !m.closed {
		m.closed = true
		m.notifyLocked()
	}
}

func (m *clientFMP4EpochManager) markEOS(tracks []*clientTrack, leadingStream bool) {
	m.mutex.Lock()
	defer m.mutex.Unlock()

	for _, track := range tracks {
		if st, ok := m.tracks[track]; ok {
			st.eos = true
		}
	}
	if leadingStream {
		m.leaderEOS = true
	}
	m.notifyLocked()
}

func (m *clientFMP4EpochManager) findEpochLocked(sequence int) *fmp4Epoch {
	for _, ep := range m.epochs {
		if ep.sequence == sequence {
			return ep
		}
	}
	return nil
}

func (m *clientFMP4EpochManager) setAnchorsLocked(
	ep *fmp4Epoch,
	tracks []*clientTrack,
	q time.Time,
	base int64,
	leadClockRate int,
) {
	for _, track := range tracks {
		// the first segment of a stream in an epoch wins: a repeated
		// segment of the same epoch must not re-anchor it.
		if _, ok := ep.anchors[track]; !ok {
			ep.anchors[track] = &fmp4EpochAnchor{
				q:             q,
				base:          base,
				leadClockRate: leadClockRate,
			}
		}
	}
}

func (m *clientFMP4EpochManager) advanceLocked(tracks []*clientTrack, sequence int) {
	for _, track := range tracks {
		if st, ok := m.tracks[track]; ok {
			st.current = sequence
			st.started = true
		}
	}
}

// canEvictLocked reports whether the epoch with the given sequence can be
// discarded. It can be discarded only when every stream that is not in EOS
// and is not requesting the eviction has already moved past it.
func (m *clientFMP4EpochManager) canEvictLocked(sequence int, requester []*clientTrack) bool {
	isRequester := make(map[*clientTrack]struct{}, len(requester))
	for _, track := range requester {
		isRequester[track] = struct{}{}
	}

	for track, st := range m.tracks {
		if st.eos {
			continue
		}
		if _, ok := isRequester[track]; ok {
			continue
		}
		if !st.started || st.current <= sequence {
			return false
		}
	}
	return true
}

// waitChangeLocked releases the mutex, waits for a state change or for the
// context to be canceled, and acquires the mutex again.
func (m *clientFMP4EpochManager) waitChangeLocked(ctx context.Context) error {
	ch := m.changed
	m.mutex.Unlock()

	select {
	case <-ch:
		m.mutex.Lock()
		return nil

	case <-ctx.Done():
		m.mutex.Lock()
		return fmt.Errorf("terminated")
	}
}

// fmp4EpochRequest describes the epoch that a stream is about to process.
type fmp4EpochRequest struct {
	tracks        []*clientTrack
	leadingStream bool
	sequence      int

	// q and base are mandatory: they are used only when the epoch is new.
	q             time.Time
	base          int64
	leadClockRate int

	// validate is called with the reference before any shared state is
	// updated. Returning an error aborts the segment without leaving any
	// trace in the manager.
	validate fmp4EpochValidate
}

// anchorForLocked returns the anchor of a stream inside an epoch. When the
// stream does not have one yet, a new anchor is built from its own
// PROGRAM-DATE-TIME and tfdt. The anchor is not stored in the epoch until
// validation succeeds.
func (m *clientFMP4EpochManager) anchorForLocked(
	ep *fmp4Epoch,
	track *clientTrack,
	req *fmp4EpochRequest,
) (*fmp4EpochAnchor, bool) {
	if anchor := ep.anchors[track]; anchor != nil {
		return anchor, false
	}

	return &fmp4EpochAnchor{
		q:             req.q,
		base:          req.base,
		leadClockRate: req.leadClockRate,
	}, true
}

func (m *clientFMP4EpochManager) storeAnchorLocked(
	ep *fmp4Epoch,
	tracks []*clientTrack,
	anchor *fmp4EpochAnchor,
) {
	for _, track := range tracks {
		if _, ok := ep.anchors[track]; !ok {
			ep.anchors[track] = &fmp4EpochAnchor{
				q:             anchor.q,
				base:          anchor.base,
				leadClockRate: anchor.leadClockRate,
			}
		}
	}
}

// fmp4EpochValidate is the prototype of the callback used by begin to check a
// segment before shared state is updated.
type fmp4EpochValidate func(*fmp4EpochRef) error

// begin returns the reference that must be used to convert the timestamps of
// a segment. Shared state is updated only after validate succeeds, so a
// rejected segment leaves no trace.
func (m *clientFMP4EpochManager) begin(
	ctx context.Context,
	req *fmp4EpochRequest,
) (*fmp4EpochRef, error) {
	m.mutex.Lock()
	defer m.mutex.Unlock()

	if len(req.tracks) == 0 {
		return nil, fmt.Errorf("fMP4 epoch: no tracks")
	}

	requester := req.tracks[0]

	if req.validate == nil {
		req.validate = func(*fmp4EpochRef) error { return nil }
	}

	for {
		if m.closed {
			return nil, fmt.Errorf("terminated")
		}

		if !m.initialSet {
			if !req.leadingStream {
				if m.leaderEOS {
					return nil, fmt.Errorf("fMP4 discontinuity sequence without a leading stream")
				}
				// the leading stream defines the global T0 first
				if err := m.waitChangeLocked(ctx); err != nil {
					return nil, err
				}
				continue
			}

			ref := &fmp4EpochRef{
				t0: req.q,
				anchor: fmp4EpochAnchor{
					q:             req.q,
					base:          req.base,
					leadClockRate: req.leadClockRate,
				},
			}
			if err := req.validate(ref); err != nil {
				return nil, err
			}

			m.initialSet = true
			m.initialSeq = req.sequence
			m.t0 = req.q

			ep := &fmp4Epoch{
				sequence: req.sequence,
				anchors:  make(map[*clientTrack]*fmp4EpochAnchor),
				anchorsQ: req.q,
			}
			for _, track := range req.tracks {
				ep.anchors[track] = &fmp4EpochAnchor{
					q:             req.q,
					base:          req.base,
					leadClockRate: req.leadClockRate,
				}
			}
			m.epochs = append(m.epochs, ep)
			m.advanceLocked(req.tracks, req.sequence)
			m.notifyLocked()

			return ref, nil
		}

		st, ok := m.tracks[requester]
		if !ok {
			return nil, fmt.Errorf("fMP4 epoch: unregistered track")
		}

		if !st.started {
			if req.sequence != m.initialSeq {
				return nil, fmt.Errorf(
					"fMP4 discontinuity sequence mismatch: got %d, expected %d",
					req.sequence, m.initialSeq)
			}

			ep := m.findEpochLocked(req.sequence)
			if ep == nil {
				if m.leaderEOS {
					return nil, fmt.Errorf("fMP4 discontinuity sequence without a leading stream")
				}
				// the leading stream has not published this epoch yet
				if err := m.waitChangeLocked(ctx); err != nil {
					return nil, err
				}
				continue
			}

			// This is the first segment of the stream in the epoch. Each
			// stream records its own PROGRAM-DATE-TIME and leading tfdt,
			// because renditions may have different values.
			anchor, anchorIsNew := m.anchorForLocked(ep, requester, req)
			ref := &fmp4EpochRef{t0: m.t0, anchor: *anchor}

			if err := req.validate(ref); err != nil {
				return nil, err
			}
			if anchorIsNew {
				m.storeAnchorLocked(ep, req.tracks, anchor)
			}

			m.advanceLocked(req.tracks, req.sequence)
			m.notifyLocked()

			return ref, nil
		}

		if req.sequence == st.current {
			ep := m.findEpochLocked(req.sequence)
			if ep == nil {
				return nil, fmt.Errorf("fMP4 epoch %d is no longer retained", req.sequence)
			}

			// Reading another segment of the current epoch must not re-anchor
			// it: the stored anchor is used as-is.
			anchor := ep.anchors[requester]
			if anchor == nil {
				return nil, fmt.Errorf("fMP4 epoch %d has no anchor for this stream", req.sequence)
			}

			ref := &fmp4EpochRef{t0: m.t0, anchor: *anchor}
			if err := req.validate(ref); err != nil {
				return nil, err
			}
			return ref, nil
		}

		if req.sequence != st.current+1 {
			return nil, fmt.Errorf(
				"fMP4 discontinuity sequence jumped from %d to %d",
				st.current, req.sequence)
		}

		ep := m.findEpochLocked(req.sequence)
		if ep == nil {
			// Validate before changing anything. In particular, an epoch is
			// never evicted for a segment that is going to be rejected.
			ref := &fmp4EpochRef{
				t0: m.t0,
				anchor: fmp4EpochAnchor{
					q:             req.q,
					base:          req.base,
					leadClockRate: req.leadClockRate,
				},
			}
			if err := req.validate(ref); err != nil {
				return nil, err
			}

			if len(m.epochs) >= clientMaxFMP4Epochs {
				oldest := m.epochs[0]
				if !m.canEvictLocked(oldest.sequence, req.tracks) {
					// another stream is still using the oldest epoch
					if err := m.waitChangeLocked(ctx); err != nil {
						return nil, err
					}
					continue
				}
				m.epochs = m.epochs[1:]
			}

			ep = &fmp4Epoch{
				sequence: req.sequence,
				anchors:  make(map[*clientTrack]*fmp4EpochAnchor),
				anchorsQ: req.q,
			}
			for _, track := range req.tracks {
				ep.anchors[track] = &fmp4EpochAnchor{
					q:             req.q,
					base:          req.base,
					leadClockRate: req.leadClockRate,
				}
			}
			m.epochs = append(m.epochs, ep)
			m.advanceLocked(req.tracks, req.sequence)
			m.notifyLocked()

			return ref, nil
		}

		// The epoch was already published by another stream: do not replace
		// its anchors. A stream that enters this epoch for the first time
		// records its own anchor from its own PROGRAM-DATE-TIME and tfdt.
		// The two must belong to the same epoch, i.e. they must describe the
		// same absolute instant at their respective media origins.
		if existing := ep.anchors[requester]; existing == nil && !req.q.IsZero() {
			if !ep.anchorsQ.Equal(req.q) && !epochQCompatible(ep.anchorsQ, req.q) {
				return nil, fmt.Errorf(
					"fMP4 epoch %d was published with a different PROGRAM-DATE-TIME",
					req.sequence)
			}
		}
		anchor, anchorIsNew := m.anchorForLocked(ep, requester, req)
		ref := &fmp4EpochRef{t0: m.t0, anchor: *anchor}

		if err := req.validate(ref); err != nil {
			return nil, err
		}
		if anchorIsNew {
			m.storeAnchorLocked(ep, req.tracks, anchor)
		}

		m.advanceLocked(req.tracks, req.sequence)
		m.notifyLocked()

		return ref, nil
	}
}

// multiplyAndDivideFloor returns floor(v*m/d) using integer arithmetic only.
// The divisor must be positive; negative values are rounded towards minus
// infinity.
func multiplyAndDivideFloor(v, m, d int64) int64 {
	secs := v / d
	rem := v % d
	if rem < 0 {
		secs--
		rem += d
	}
	return secs*m + rem*m/d
}

// fmp4EpochOffset returns floor((q-t0) * clockRate / 1s).
func fmp4EpochOffset(q time.Time, t0 time.Time, clockRate int) int64 {
	return multiplyAndDivideFloor(int64(q.Sub(t0)), int64(clockRate), int64(time.Second))
}

// fmp4ScaleBase converts a tfdt expressed in the timescale of the leading
// track into the timescale of another track.
func fmp4ScaleBase(base int64, clockRate int, leadClockRate int) int64 {
	return multiplyAndDivideFloor(base, int64(clockRate), int64(leadClockRate))
}

// fmp4TimestampToDuration converts a timestamp into a duration, rounding
// negative values towards minus infinity.
func fmp4TimestampToDuration(v int64, clockRate int) time.Duration {
	return time.Duration(multiplyAndDivideFloor(v, int64(time.Second), int64(clockRate)))
}

// fmp4AddTimestamp returns base plus the media offset of the given
// timestamp. The conversion is exact for common clock rates and keeps
// sub-nanosecond precision by working in the time domain when needed.
func fmp4EpochAbsoluteTime(q time.Time, mediaOffset int64, clockRate int) time.Time {
	secs := mediaOffset / int64(clockRate)
	rem := mediaOffset % int64(clockRate)
	if rem < 0 {
		secs--
		rem += int64(clockRate)
	}

	return q.
		Add(time.Duration(secs) * time.Second).
		Add(time.Duration(rem) * time.Second / time.Duration(clockRate))
}

// fmp4AbsoluteEpoch returns the absolute discontinuity sequence of the
// segment at position segPos. It is the EXT-X-DISCONTINUITY-SEQUENCE
// (0 when missing) plus the number of EXT-X-DISCONTINUITY tags up to and
// including the segment itself.
func fmp4AbsoluteEpoch(pl *playlist.Media, segPos int) int {
	sequence := 0
	if pl.DiscontinuitySequence != nil {
		sequence = *pl.DiscontinuitySequence
	}

	for i := 0; i <= segPos && i < len(pl.Segments); i++ {
		if pl.Segments[i].Discontinuity {
			sequence++
		}
	}

	return sequence
}

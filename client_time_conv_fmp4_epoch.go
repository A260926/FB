package gohlslib

import "time"

// clientTimeConvFMP4Epoch converts the timestamps of a stream through the
// anchors of a discontinuity epoch. Unlike clientTimeConvFMP4, the media
// origin is not the tfdt of the leading stream's first segment: every epoch
// has its own PROGRAM-DATE-TIME (Q) and leading-track tfdt (B), so that
// timestamps can restart from zero after a discontinuity.
type clientTimeConvFMP4Epoch struct {
	ref *fmp4EpochRef
}

// epochOffset returns floor((Q-T0) * clockRate / 1s).
func (ts *clientTimeConvFMP4Epoch) epochOffset(clockRate int) int64 {
	return fmp4EpochOffset(ts.ref.anchor.q, ts.ref.t0, clockRate)
}

// convert converts a raw tfdt into the epoch timeline. rawBaseTime is the
// tfdt of the track, expressed in its own timescale.
func (ts *clientTimeConvFMP4Epoch) convert(rawBaseTime int64, clockRate int) int64 {
	return ts.epochOffset(clockRate) +
		rawBaseTime -
		fmp4ScaleBase(ts.ref.anchor.base, clockRate, ts.ref.anchor.leadClockRate)
}

// absoluteTime returns Q plus the media offset of the sample inside the
// epoch.
func (ts *clientTimeConvFMP4Epoch) absoluteTime(dts int64, clockRate int) time.Time {
	return fmp4EpochAbsoluteTime(ts.ref.anchor.q, dts-ts.epochOffset(clockRate), clockRate)
}

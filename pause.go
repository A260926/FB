package cron

import (
	"errors"
	"time"
)

// MaxCatchupLimit is the hard upper bound on the number of missed activations
// that a single Resume may replay. Limits supplied above this value are
// clamped to it; this keeps the replay work bounded no matter how long an
// entry stays paused.
const MaxCatchupLimit = 1000

// CatchupPolicy decides what happens with activations whose scheduled time
// passed while an entry was paused.
type CatchupPolicy int

const (
	// CatchupNone discards every missed activation. The entry simply resumes
	// normal scheduling from the first activation after the resume time.
	CatchupNone CatchupPolicy = iota

	// CatchupAll replays every missed activation recorded on the schedule's
	// real calendar sequence, capped at MaxCatchupLimit.
	CatchupAll

	// CatchupLastN replays only the most recent at-most-limit missed
	// activations; earlier ones are discarded.
	CatchupLastN
)

// ResumeOptions controls how a paused entry catches up when it is resumed.
type ResumeOptions struct {
	// Policy selects which missed activations are replayed.
	Policy CatchupPolicy

	// Limit is N for CatchupLastN and is ignored by the other policies.
	// Values above MaxCatchupLimit are clamped, and non-positive values mean
	// CatchupNone semantics (nothing is replayed).
	Limit int
}

// entryControl carries a Pause or Resume request from the public API to the
// scheduler goroutine.
type entryControl struct {
	id      EntryID
	pause   bool
	resume  bool
	options ResumeOptions
	reply   chan error
}

// ErrEntryNotFound is returned by Pause/Resume when no entry with the given ID
// exists (including entries that have been removed).
var ErrEntryNotFound = errors.New("cron: entry not found")

// ErrInvalidState is returned by Pause when the entry is already paused or by
// Resume when the entry is not paused.
var ErrInvalidState = errors.New("cron: entry is in an invalid state for this operation")

// missedActivations walks the schedule's real calendar sequence with
// Schedule.Next, starting strictly after from and collecting every activation
// at or before until. Because each time is produced by Schedule.Next itself,
// time zones, daylight-saving fall-backs and uneven custom schedules are all
// honored exactly; no duration division is involved.
//
// The walk stops after limit Schedule.Next iterations. When more than limit
// activations fit in the window, the most recent limit are returned (the
// oldest ones are dropped as it goes), which matches the "last N" resume
// semantics even for very long pauses. A zero or unsatisfiable Next terminates
// the walk early.
func missedActivations(schedule Schedule, from, until time.Time, limit int) []time.Time {
	if limit <= 0 {
		return nil
	}
	var times []time.Time
	t := from
	for i := 0; i < limit; i++ {
		next := schedule.Next(t)
		if next.IsZero() || next.After(until) {
			break
		}
		if len(times) == limit {
			// Window is full: keep the most recent limit activations.
			copy(times, times[1:])
			times[limit-1] = next
		} else {
			times = append(times, next)
		}
		t = next
	}
	return times
}

// selectCatchups applies the resume policy to the full list of missed
// activation times (ordered earliest first).
func selectCatchups(missed []time.Time, opts ResumeOptions) []time.Time {
	switch opts.Policy {
	case CatchupNone:
		return nil
	case CatchupLastN:
		n := opts.Limit
		if n <= 0 {
			return nil
		}
		if n > MaxCatchupLimit {
			n = MaxCatchupLimit
		}
		if n >= len(missed) {
			return missed
		}
		return missed[len(missed)-n:]
	case CatchupAll:
		if len(missed) > MaxCatchupLimit {
			return missed[len(missed)-MaxCatchupLimit:]
		}
		return missed
	default:
		return nil
	}
}

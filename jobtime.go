package cron

import "time"

// JobWithTime is implemented by jobs that need to know the scheduled time of
// each invocation. When a job implements this interface, the scheduler calls
// RunAt before every invocation, including catch-up invocations made when a
// paused entry is resumed. The time passed to RunAt is the activation time
// produced by Schedule.Next (the time the job was originally due), never the
// wall-clock time at which a paused entry happens to be resumed.
//
// A job typically implements both Job and JobWithTime with identical logic.
// The built-in Chain wrappers (Recover, SkipIfStillRunning,
// DelayIfStillRunning) propagate the scheduled time to jobs implementing this
// interface; custom JobWrappers that wish to preserve it should implement
// JobWithTime as well.
type JobWithTime interface {
	RunAt(scheduledTime time.Time)
}

// runJobAt invokes j, passing t as the scheduled time when j supports
// JobWithTime, and falling back to an ordinary Run otherwise.
func runJobAt(j Job, t time.Time) {
	if jt, ok := j.(JobWithTime); ok {
		jt.RunAt(t)
	} else {
		j.Run()
	}
}

// timeCarrier is the per-invocation wrapper used to bind a scheduled time to
// the entry's (possibly chained) WrappedJob. It is created afresh for every
// invocation, so concurrently running invocations never share mutable state.
// Its Run forwards the time through any JobWithTime-aware chain layers until
// it reaches the user's job; plain Job layers are traversed via their ordinary
// Run method.
type timeCarrier struct {
	job           Job
	scheduledTime time.Time
}

func (c *timeCarrier) Run() {
	runJobAt(c.job, c.scheduledTime)
}

// withScheduledTime wraps job so that running it delivers scheduledTime to a
// JobWithTime nested inside the wrapper chain.
func withScheduledTime(job Job, scheduledTime time.Time) Job {
	return &timeCarrier{job: job, scheduledTime: scheduledTime}
}

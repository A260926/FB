package cron

import (
	"fmt"
	"runtime"
	"sync"
	"time"
)

// JobWrapper decorates the given Job with some behavior.
type JobWrapper func(Job) Job

// Chain is a sequence of JobWrappers that decorates submitted jobs with
// cross-cutting behaviors like logging or synchronization.
type Chain struct {
	wrappers []JobWrapper
}

// NewChain returns a Chain consisting of the given JobWrappers.
func NewChain(c ...JobWrapper) Chain {
	return Chain{c}
}

// Then decorates the given job with all JobWrappers in the chain.
//
// This:
//     NewChain(m1, m2, m3).Then(job)
// is equivalent to:
//     m1(m2(m3(job)))
func (c Chain) Then(j Job) Job {
	for i := range c.wrappers {
		j = c.wrappers[len(c.wrappers)-i-1](j)
	}
	return j
}

// Recover panics in wrapped jobs and log them with the provided logger.
func Recover(logger Logger) JobWrapper {
	return func(j Job) Job {
		return &recoverJob{job: j, logger: logger}
	}
}

type recoverJob struct {
	job    Job
	logger Logger
}

func (r *recoverJob) run(j Job) {
	defer func() {
		if rec := recover(); rec != nil {
			const size = 64 << 10
			buf := make([]byte, size)
			buf = buf[:runtime.Stack(buf, false)]
			err, ok := rec.(error)
			if !ok {
				err = fmt.Errorf("%v", rec)
			}
			r.logger.Error(err, "panic", "stack", "...\n"+string(buf))
		}
	}()
	j.Run()
}

func (r *recoverJob) Run() { r.run(r.job) }

// RunAt preserves the scheduled time while keeping panic recovery in place.
func (r *recoverJob) RunAt(t time.Time) {
	r.run(withScheduledTime(r.job, t))
}

// DelayIfStillRunning serializes jobs, delaying subsequent runs until the
// previous one is complete. Jobs running after a delay of more than a minute
// have the delay logged at Info.
func DelayIfStillRunning(logger Logger) JobWrapper {
	return func(j Job) Job {
		return &delayJob{job: j, logger: logger}
	}
}

type delayJob struct {
	job    Job
	logger Logger
	mu     sync.Mutex
}

func (d *delayJob) run(j Job) {
	start := time.Now()
	d.mu.Lock()
	defer d.mu.Unlock()
	if dur := time.Since(start); dur > time.Minute {
		d.logger.Info("delay", "duration", dur)
	}
	j.Run()
}

func (d *delayJob) Run() { d.run(d.job) }

// RunAt serializes scheduled-time invocations under the same mutex as plain
// runs, so catch-up jobs cooperate with ordinary invocations.
func (d *delayJob) RunAt(t time.Time) {
	d.run(withScheduledTime(d.job, t))
}

// SkipIfStillRunning skips an invocation of the Job if a previous invocation is
// still running. It logs skips to the given logger at Info level.
func SkipIfStillRunning(logger Logger) JobWrapper {
	return func(j Job) Job {
		ch := make(chan struct{}, 1)
		ch <- struct{}{}
		return &skipJob{job: j, logger: logger, ch: ch}
	}
}

type skipJob struct {
	job    Job
	logger Logger
	ch     chan struct{}
}

func (s *skipJob) run(j Job) {
	select {
	case v := <-s.ch:
		defer func() { s.ch <- v }()
		j.Run()
	default:
		s.logger.Info("skip")
	}
}

func (s *skipJob) Run() { s.run(s.job) }

// RunAt applies the same still-running check to scheduled-time invocations, so
// catch-up jobs are skipped when the previous invocation has not finished.
func (s *skipJob) RunAt(t time.Time) {
	s.run(withScheduledTime(s.job, t))
}

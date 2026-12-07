package cron

import (
	"context"
	"sort"
	"sync"
	"time"
)

// Cron keeps track of any number of entries, invoking the associated func as
// specified by the schedule. It may be started, stopped, and the entries may
// be inspected while running.
type Cron struct {
	entries   []*Entry
	chain     Chain
	stop      chan struct{}
	add       chan *Entry
	remove    chan EntryID
	control   chan *entryControl
	snapshot  chan chan []Entry
	running   bool
	logger    Logger
	runningMu sync.Mutex
	location  *time.Location
	parser    ScheduleParser
	clock     Clock
	nextID    EntryID
	jobWaiter sync.WaitGroup
}

// ScheduleParser is an interface for schedule spec parsers that return a Schedule
type ScheduleParser interface {
	Parse(spec string) (Schedule, error)
}

// Job is an interface for submitted cron jobs.
type Job interface {
	Run()
}

// Schedule describes a job's duty cycle.
type Schedule interface {
	// Next returns the next activation time, later than the given time.
	// Next is invoked initially, and then each time the job is run.
	Next(time.Time) time.Time
}

// EntryID identifies an entry within a Cron instance
type EntryID int

// Entry consists of a schedule and the func to execute on that schedule.
type Entry struct {
	// ID is the cron-assigned ID of this entry, which may be used to look up a
	// snapshot or remove it.
	ID EntryID

	// Schedule on which this job should be run.
	Schedule Schedule

	// Next time the job will run, or the zero time if Cron has not been
	// started or this entry's schedule is unsatisfiable.
	//
	// While the entry is paused this time is frozen at the activation that was
	// pending when Pause was called; after Resume it is advanced to the first
	// ordinary activation that follows the resume time, which is always later
	// than every queued catch-up time.
	Next time.Time

	// Prev is the last time this job was run, or the zero time if never.
	// Catch-up invocations update Prev with their original scheduled time.
	Prev time.Time

	// WrappedJob is the thing to run when the Schedule is activated.
	WrappedJob Job

	// Job is the thing that was submitted to cron.
	// It is kept around so that user code that needs to get at the job later,
	// e.g. via Entries() can do so.
	Job Job

	// Paused reports whether the entry is currently paused. A paused entry
	// starts no new invocations, but an invocation already running when Pause
	// was called continues to completion.
	Paused bool

	// PendingCatchups is the number of missed activations queued for replay
	// after a Resume. It is zero while the entry is paused (replays are
	// computed at resume time) and drains as the catch-up invocations start.
	PendingCatchups int

	// catchups holds the original scheduled times of queued catch-up
	// invocations, ordered earliest first. Unexported so snapshots cannot
	// mutate scheduler state.
	catchups []time.Time
}

// Valid returns true if this is not the zero entry.
func (e Entry) Valid() bool { return e.ID != 0 }

// byTime is a wrapper for sorting the entry array by time
// (with zero time at the end).
type byTime []*Entry

func (s byTime) Len() int      { return len(s) }
func (s byTime) Swap(i, j int) { s[i], s[j] = s[j], s[i] }
func (s byTime) Less(i, j int) bool {
	// Two zero times should return false.
	// Otherwise, zero is "greater" than any other time.
	// (To sort it at the end of the list.)
	if s[i].Next.IsZero() {
		return false
	}
	if s[j].Next.IsZero() {
		return true
	}
	return s[i].Next.Before(s[j].Next)
}

// New returns a new Cron job runner, modified by the given options.
//
// Available Settings
//
//   Time Zone
//     Description: The time zone in which schedules are interpreted
//     Default:     time.Local
//
//   Parser
//     Description: Parser converts cron spec strings into cron.Schedules.
//     Default:     Accepts this spec: https://en.wikipedia.org/wiki/Cron
//
//   Chain
//     Description: Wrap submitted jobs to customize behavior.
//     Default:     A chain that recovers panics and logs them to stderr.
//
// See "cron.With*" to modify the default behavior.
func New(opts ...Option) *Cron {
	c := &Cron{
		entries:   nil,
		chain:     NewChain(),
		add:       make(chan *Entry),
		stop:      make(chan struct{}),
		snapshot:  make(chan chan []Entry),
		remove:    make(chan EntryID),
		control:   make(chan *entryControl),
		running:   false,
		runningMu: sync.Mutex{},
		logger:    DefaultLogger,
		location:  time.Local,
		parser:    standardParser,
		clock:     realClock{},
	}
	for _, opt := range opts {
		opt(c)
	}
	return c
}

// FuncJob is a wrapper that turns a func() into a cron.Job
type FuncJob func()

func (f FuncJob) Run() { f() }

// AddFunc adds a func to the Cron to be run on the given schedule.
// The spec is parsed using the time zone of this Cron instance as the default.
// An opaque ID is returned that can be used to later remove it.
func (c *Cron) AddFunc(spec string, cmd func()) (EntryID, error) {
	return c.AddJob(spec, FuncJob(cmd))
}

// AddJob adds a Job to the Cron to be run on the given schedule.
// The spec is parsed using the time zone of this Cron instance as the default.
// An opaque ID is returned that can be used to later remove it.
func (c *Cron) AddJob(spec string, cmd Job) (EntryID, error) {
	schedule, err := c.parser.Parse(spec)
	if err != nil {
		return 0, err
	}
	return c.Schedule(schedule, cmd), nil
}

// Schedule adds a Job to the Cron to be run on the given schedule.
// The job is wrapped with the configured Chain.
func (c *Cron) Schedule(schedule Schedule, cmd Job) EntryID {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	c.nextID++
	entry := &Entry{
		ID:         c.nextID,
		Schedule:   schedule,
		WrappedJob: c.chain.Then(cmd),
		Job:        cmd,
	}
	if !c.running {
		c.entries = append(c.entries, entry)
	} else {
		c.add <- entry
	}
	return entry.ID
}

// Entries returns a snapshot of the cron entries.
func (c *Cron) Entries() []Entry {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	if c.running {
		replyChan := make(chan []Entry, 1)
		c.snapshot <- replyChan
		return <-replyChan
	}
	return c.entrySnapshot()
}

// Location gets the time zone location
func (c *Cron) Location() *time.Location {
	return c.location
}

// Entry returns a snapshot of the given entry, or nil if it couldn't be found.
func (c *Cron) Entry(id EntryID) Entry {
	for _, entry := range c.Entries() {
		if id == entry.ID {
			return entry
		}
	}
	return Entry{}
}

// Remove an entry from being run in the future. Any catch-up invocations that
// have not started yet are discarded and will never run.
func (c *Cron) Remove(id EntryID) {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	if c.running {
		c.remove <- id
	} else {
		c.removeEntry(id)
	}
}

// Pause suspends the entry with the given ID without removing it. While
// paused, no new invocation is started; an invocation that was already running
// keeps running to completion. The entry's schedule and Job are untouched, so
// Resume continues the same entry rather than recreating it. Pausing an
// already-paused entry returns ErrInvalidState; an unknown ID returns
// ErrEntryNotFound.
func (c *Cron) Pause(id EntryID) error {
	return c.sendControl(&entryControl{id: id, pause: true, reply: make(chan error, 1)})
}

// Resume reactivates a paused entry. opts controls which activations missed
// during the pause are replayed (see ResumeOptions); every replay carries its
// original scheduled time. Resuming an entry that is not paused returns
// ErrInvalidState; an unknown ID returns ErrEntryNotFound.
func (c *Cron) Resume(id EntryID, opts ResumeOptions) error {
	return c.sendControl(&entryControl{id: id, resume: true, options: opts, reply: make(chan error, 1)})
}

// sendControl delivers a pause/resume request to the scheduler goroutine, or
// applies it directly when the scheduler is not running (in which case the
// entries slice is only touched by the caller under runningMu).
func (c *Cron) sendControl(req *entryControl) error {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	if !c.running {
		return c.handleControl(req, c.now())
	}
	c.control <- req
	return <-req.reply
}

// Start the cron scheduler in its own goroutine, or no-op if already started.
func (c *Cron) Start() {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	if c.running {
		return
	}
	c.running = true
	go c.run()
}

// Run the cron scheduler, or no-op if already running.
func (c *Cron) Run() {
	c.runningMu.Lock()
	if c.running {
		c.runningMu.Unlock()
		return
	}
	c.running = true
	c.runningMu.Unlock()
	c.run()
}

// run the scheduler.. this is private just due to the need to synchronize
// access to the 'running' state variable.
func (c *Cron) run() {
	c.logger.Info("start")

	// Figure out the next activation times for each entry. Entries paused
	// before Start keep the Next frozen by their pre-Start Resume/Pause
	// history (it may already hold a scheduled activation, or be the zero
	// time if they were paused before ever being scheduled); recomputing it
	// would discard that state.
	now := c.now()
	for _, entry := range c.entries {
		if entry.Paused {
			c.logger.Info("schedule paused", "now", now, "entry", entry.ID, "next", entry.Next)
			continue
		}
		entry.Next = entry.Schedule.Next(now)
		c.logger.Info("schedule", "now", now, "entry", entry.ID, "next", entry.Next)
	}

	for {
		// Determine the next entry to run.
		sort.Sort(byTime(c.entries))

		var timer Timer
		if next := c.earliestNext(); next.IsZero() {
			// If there is nothing runnable yet, just sleep - it still handles
			// new entries, control requests and stop requests.
			timer = c.clock.NewTimer(100000 * time.Hour)
		} else {
			timer = c.clock.NewTimer(next.Sub(now))
		}

		for {
			select {
			case now = <-timer.Chan():
				now = now.In(c.location)
				c.logger.Info("wake", "now", now)

				// Replay due catch-ups first: their original scheduled times
				// always precede the entry's ordinary Next, so starting them
				// first keeps Prev bookkeeping chronological.
				c.runDueCatchups(now)

				// Run every entry whose next time was less than now
				for _, e := range c.entries {
					if e.Next.After(now) || e.Next.IsZero() {
						break
					}
					if e.Paused {
						// A paused entry never fires on its own. Its Next is
						// left frozen so Resume can reconstruct the missed
						// part of the calendar sequence.
						continue
					}
					c.startEntry(e, e.Next)
					e.Prev = e.Next
					e.Next = e.Schedule.Next(now)
					c.logger.Info("run", "now", now, "entry", e.ID, "next", e.Next)
				}

			case newEntry := <-c.add:
				timer.Stop()
				now = c.now()
				newEntry.Next = newEntry.Schedule.Next(now)
				c.entries = append(c.entries, newEntry)
				c.logger.Info("added", "now", now, "entry", newEntry.ID, "next", newEntry.Next)

			case replyChan := <-c.snapshot:
				replyChan <- c.entrySnapshot()
				continue

			case <-c.stop:
				timer.Stop()
				c.logger.Info("stop")
				return

			case id := <-c.remove:
				timer.Stop()
				now = c.now()
				c.removeEntry(id)
				c.logger.Info("removed", "entry", id)

			case req := <-c.control:
				timer.Stop()
				now = c.now()
				req.reply <- c.handleControl(req, now)
			}

			break
		}
	}
}

// earliestNext returns the soonest time the scheduler must wake for: the
// earliest ordinary activation of a non-paused entry or the head of any
// catch-up queue. Paused entries (including their frozen Next and queued
// catch-ups) and unsatisfiable schedules are ignored, so a paused entry
// carrying a stale (past) time cannot make the timer fire in a tight loop.
func (c *Cron) earliestNext() time.Time {
	var earliest time.Time
	consider := func(t time.Time) {
		if t.IsZero() {
			return
		}
		if earliest.IsZero() || t.Before(earliest) {
			earliest = t
		}
	}
	for _, e := range c.entries {
		if !e.Paused {
			consider(e.Next)
			if len(e.catchups) > 0 {
				consider(e.catchups[0])
			}
		}
	}
	return earliest
}

// runDueCatchups starts every queued catch-up whose scheduled time has arrived.
// A catch-up is dequeued before its job is started, so once Stop or Remove
// happens nothing can revive the ones that never started. Catch-ups of a
// paused entry stay frozen until the entry is resumed again.
func (c *Cron) runDueCatchups(now time.Time) {
	for _, e := range c.entries {
		if e.Paused {
			continue
		}
		for len(e.catchups) > 0 && !e.catchups[0].After(now) {
			scheduled := e.catchups[0]
			e.catchups = e.catchups[1:]
			c.startEntry(e, scheduled)
			e.Prev = scheduled
			c.logger.Info("catchup", "now", now, "entry", e.ID, "scheduled", scheduled)
		}
	}
}

// handleControl applies a Pause/Resume request. It runs on the scheduler
// goroutine (or directly under runningMu when the scheduler is stopped) and is
// the single place where pause state and catch-up queues are mutated.
func (c *Cron) handleControl(req *entryControl, now time.Time) error {
	e := c.entryByID(req.id)
	if e == nil {
		return ErrEntryNotFound
	}
	if req.pause {
		if e.Paused {
			return ErrInvalidState
		}
		e.Paused = true
		c.logger.Info("pause", "now", now, "entry", e.ID, "next", e.Next)
		return nil
	}

	if !e.Paused {
		return ErrInvalidState
	}
	e.Paused = false

	// Reconstruct the missed part of the real calendar sequence. The frozen
	// Next is the first candidate; further points come straight from
	// Schedule.Next, so time zones, DST fall-backs and uneven custom
	// schedules are all reproduced exactly. The walk always covers the whole
	// pause window (bounded by MaxCatchupLimit); the resume policy decides
	// afterwards which of those points are actually replayed, so CatchupLastN
	// really returns the most recent N rather than the first N encountered.
	var missed []time.Time
	if !e.Next.IsZero() && !e.Next.After(now) {
		missed = append(missed, e.Next)
		missed = append(missed, missedActivations(e.Schedule, e.Next, now, MaxCatchupLimit)...)
	}
	// Catch-ups left over from a resume followed by another Pause are kept;
	// the newly computed ones are all at or before now as well.
	e.catchups = append(e.catchups, selectCatchups(missed, req.options)...)

	// Advance ordinary scheduling past the resume instant. Every queued
	// catch-up is at or before now, so the new Next can never duplicate one.
	// A zero Next (e.g. an entry paused before the scheduler ever started it)
	// is seeded from the schedule at the resume time.
	if e.Next.IsZero() || !e.Next.After(now) {
		e.Next = e.Schedule.Next(now)
	}
	c.logger.Info("resume", "now", now, "entry", e.ID, "next", e.Next,
		"catchups", len(e.catchups))
	return nil
}

func (c *Cron) entryByID(id EntryID) *Entry {
	for _, e := range c.entries {
		if e.ID == id {
			return e
		}
	}
	return nil
}

// startEntry runs the entry's wrapped job, binding the time it was scheduled
// for (an ordinary activation or a catch-up's original scheduled time).
func (c *Cron) startEntry(e *Entry, scheduledTime time.Time) {
	c.startJob(withScheduledTime(e.WrappedJob, scheduledTime))
}

// startJob runs the given job in a new goroutine.
func (c *Cron) startJob(j Job) {
	c.jobWaiter.Add(1)
	go func() {
		defer c.jobWaiter.Done()
		j.Run()
	}()
}

// now returns current time in c location
func (c *Cron) now() time.Time {
	return c.clock.Now().In(c.location)
}

// Stop stops the cron scheduler if it is running; otherwise it does nothing.
// A context is returned so the caller can wait for running jobs to complete.
// Catch-up invocations that have not started are discarded with the scheduler
// and will not run if the Cron is started again.
func (c *Cron) Stop() context.Context {
	c.runningMu.Lock()
	defer c.runningMu.Unlock()
	if c.running {
		c.stop <- struct{}{}
		c.running = false
	}
	// The scheduler goroutine has exited, so touching entries here is safe.
	// Drop every replay that never started; jobs already started are tracked
	// separately by jobWaiter and still complete below.
	for _, e := range c.entries {
		e.catchups = nil
	}
	ctx, cancel := context.WithCancel(context.Background())
	go func() {
		c.jobWaiter.Wait()
		cancel()
	}()
	return ctx
}

// entrySnapshot returns a copy of the current cron entry list.
func (c *Cron) entrySnapshot() []Entry {
	var entries = make([]Entry, len(c.entries))
	for i, e := range c.entries {
		entries[i] = *e
		entries[i].PendingCatchups = len(e.catchups)
		// Never share the internal catch-up slice through a snapshot.
		entries[i].catchups = nil
	}
	return entries
}

func (c *Cron) removeEntry(id EntryID) {
	var entries []*Entry
	for _, e := range c.entries {
		if e.ID == id {
			// Catch-ups that have not started are dropped with the entry and
			// cannot be reached by the scheduler anymore.
			e.catchups = nil
			continue
		}
		entries = append(entries, e)
	}
	c.entries = entries
}

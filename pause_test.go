package cron

import (
	"runtime"
	"sort"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// recordingJob records the scheduled time of every invocation. It implements
// JobWithTime, so catch-up invocations deliver their original scheduled time.
// When block is non-nil, RunAt blocks until the channel is closed, which lets
// tests observe an in-flight invocation across Pause.
type recordingJob struct {
	mu      sync.Mutex
	times   []time.Time
	started int32
	done    int32
	block   chan struct{}
	once    sync.Once
}

func (j *recordingJob) Run() { j.RunAt(time.Time{}) }

func (j *recordingJob) RunAt(t time.Time) {
	atomic.AddInt32(&j.started, 1)
	if j.block != nil {
		<-j.block
	}
	j.mu.Lock()
	j.times = append(j.times, t)
	j.mu.Unlock()
	atomic.AddInt32(&j.done, 1)
}

func (j *recordingJob) Times() []time.Time {
	j.mu.Lock()
	defer j.mu.Unlock()
	out := make([]time.Time, len(j.times))
	copy(out, j.times)
	return out
}

// sortedTimes returns a copy of the recorded times in chronological order.
// Invocations run in separate goroutines, so capture order is not guaranteed;
// tests compare the (multi-)set of scheduled times rather than append order.
func (j *recordingJob) sortedTimes() []time.Time {
	out := j.Times()
	sort.Slice(out, func(i, k int) bool { return out[i].Before(out[k]) })
	return out
}

func (j *recordingJob) Started() int { return int(atomic.LoadInt32(&j.started)) }
func (j *recordingJob) Done() int    { return int(atomic.LoadInt32(&j.done)) }

func (j *recordingJob) releaseOnce() {
	if j.block != nil {
		j.once.Do(func() { close(j.block) })
	}
}

// everyMinute is a seconds-enabled cron spec firing at second 0 of every
// minute in the cron's location.
const everyMinute = "0 * * * * ?"

func newFakeCron(fc *fakeClock, loc *time.Location, wrappers ...JobWrapper) *Cron {
	return New(WithClock(fc), WithLocation(loc),
		WithParser(secondParser), WithChain(wrappers...))
}

// yield briefly lets scheduler and job goroutines make progress without any
// real wall-clock waiting.
func yield() {
	for i := 0; i < 100; i++ {
		runtime.Gosched()
	}
}

// pumpUntil repeatedly pumps any already-due timers (letting the scheduler
// re-arm and process cascading events such as consecutive catch-ups) until
// cond becomes true or the short deadline elapses. The clock is never moved
// forward here.
func pumpUntil(t *testing.T, fc *fakeClock, what string, cond func() bool) {
	t.Helper()
	deadline := time.Now().Add(2 * time.Second)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		fc.Pump()
		runtime.Gosched()
		time.Sleep(time.Millisecond)
	}
	t.Fatalf("timed out waiting for %s", what)
}

// waitFor polls cond until it becomes true or the (short) deadline elapses.
func waitFor(t *testing.T, what string, cond func() bool) {
	t.Helper()
	deadline := time.Now().Add(2 * time.Second)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		runtime.Gosched()
		time.Sleep(time.Millisecond)
	}
	t.Fatalf("timed out waiting for %s", what)
}

// TestPauseThreeMissedCatchupLastTwo is the headline scenario: a pause spans
// three scheduled activations, and Resume with CatchupLastN(2) replays only
// the two most recent ones, each at its original scheduled time. Time is
// driven entirely by the fake clock.
func TestPauseThreeMissedCatchupLastTwo(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)

	// Let the scheduler compute the first Next (10:01).
	yield()
	if got := c.Entry(id).Next; !got.Equal(base.Add(time.Minute)) {
		t.Fatalf("initial Next = %v, want 10:01", got)
	}

	fc.Advance(30 * time.Second) // 10:00:30, nothing due yet
	if err := c.Pause(id); err != nil {
		t.Fatalf("Pause: %v", err)
	}
	if !c.Entry(id).Paused {
		t.Fatal("entry should report Paused")
	}

	// Cross the 10:01, 10:02 and 10:03 activations while paused.
	fc.Advance(3 * time.Minute) // 10:03:30
	yield()
	if n := job.Started(); n != 0 {
		t.Fatalf("paused entry started %d jobs, want 0", n)
	}

	if err := c.Resume(id, ResumeOptions{Policy: CatchupLastN, Limit: 2}); err != nil {
		t.Fatalf("Resume: %v", err)
	}

	// Before the clock pumps, the snapshot exposes the queued catch-ups and
	// the separate, non-duplicated planned Next.
	snap := c.Entry(id)
	if snap.Paused {
		t.Fatal("entry should no longer be paused")
	}
	if snap.PendingCatchups != 2 {
		t.Fatalf("PendingCatchups = %d, want 2", snap.PendingCatchups)
	}
	if want := base.Add(4 * time.Minute); !snap.Next.Equal(want) {
		t.Fatalf("planned Next = %v, want %v (must not collide with catch-ups)", snap.Next, want)
	}

	pumpUntil(t, fc, "two catch-up invocations", func() bool { return job.Started() == 2 })

	want := []time.Time{
		base.Add(2 * time.Minute), // 10:02, original scheduled time
		base.Add(3 * time.Minute), // 10:03, original scheduled time
	}
	assertScheduledTimes(t, job.sortedTimes(), want)
	if c.Entry(id).PendingCatchups != 0 {
		t.Fatal("catch-up queue should be drained")
	}

	// The next ordinary activation fires normally and is not replayed twice.
	fc.Advance(30 * time.Second) // 10:04:00
	pumpUntil(t, fc, "the ordinary 10:04 run", func() bool { return job.Started() == 3 })
	last := job.sortedTimes()[2]
	if want := base.Add(4 * time.Minute); !last.Equal(want) {
		t.Fatalf("ordinary run scheduled at %v, want %v", last, want)
	}
}

// TestPauseResumeCatchupNone verifies that missed activations are dropped and
// the entry resumes from the first activation after resume time.
func TestPauseResumeCatchupNone(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute) // 10:03:30
	if err := c.Resume(id, ResumeOptions{Policy: CatchupNone}); err != nil {
		t.Fatal(err)
	}
	fc.Pump()
	yield()
	if n := job.Started(); n != 0 {
		t.Fatalf("CatchupNone replayed %d missed runs, want 0", n)
	}

	fc.Advance(30 * time.Second) // 10:04:00
	pumpUntil(t, fc, "first post-resume run", func() bool { return job.Started() == 1 })
	if got, want := job.Times()[0], base.Add(4*time.Minute); !got.Equal(want) {
		t.Fatalf("first run after resume at %v, want %v", got, want)
	}
}

// TestPauseResumeCatchupAll replays the whole missed calendar sequence.
func TestPauseResumeCatchupAll(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute) // 10:03:30, misses 10:01, 10:02, 10:03
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "three catch-up invocations", func() bool { return job.Started() == 3 })

	want := []time.Time{
		base.Add(1 * time.Minute),
		base.Add(2 * time.Minute),
		base.Add(3 * time.Minute),
	}
	assertScheduledTimes(t, job.sortedTimes(), want)
}

// TestInFlightJobContinuesWhilePaused proves Pause never cancels an already
// started invocation: the running job finishes even though new activations are
// withheld.
func TestInFlightJobContinuesWhilePaused(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{block: make(chan struct{})}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(time.Minute) // 10:01:00, job starts and blocks
	pumpUntil(t, fc, "the 10:01 job to start", func() bool { return job.Started() == 1 })

	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	// More activations pass while paused; the blocked job is untouched.
	fc.Advance(3 * time.Minute)
	yield()
	if job.Done() != 0 {
		t.Fatal("in-flight job must still be running while paused")
	}
	if job.Started() != 1 {
		t.Fatalf("no new job may start while paused, got started=%d", job.Started())
	}

	job.releaseOnce()
	waitFor(t, "the in-flight job to finish", func() bool { return job.Done() == 1 })

	if err := c.Resume(id, ResumeOptions{Policy: CatchupNone}); err != nil {
		t.Fatal(err)
	}
	fc.Pump()
	yield()
	// Still only the original invocation; nothing was replayed.
	if job.Started() != 1 {
		t.Fatalf("started=%d, want exactly the original in-flight run", job.Started())
	}
}

// TestStopDiscardsPendingCatchups ensures catch-ups that never started do not
// run after the Cron is stopped.
func TestStopDiscardsPendingCatchups(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute)
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	// Stop before any queued catch-up gets a chance to start.
	ctx := c.Stop()
	<-ctx.Done()
	fc.Pump()
	yield()

	if n := job.Started(); n != 0 {
		t.Fatalf("stopped cron ran %d pending catch-ups, want 0", n)
	}
	if n := c.Entry(id).PendingCatchups; n != 0 {
		t.Fatalf("PendingCatchups after Stop = %d, want 0", n)
	}
}

// TestRemoveDiscardsPendingCatchups ensures removing an entry drops its
// unstarted catch-ups.
func TestRemoveDiscardsPendingCatchups(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute)
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	c.Remove(id)
	fc.Pump()
	yield()

	if n := job.Started(); n != 0 {
		t.Fatalf("removed entry ran %d pending catch-ups, want 0", n)
	}
	if c.Entry(id).Valid() {
		t.Fatal("removed entry should no longer appear in Entries")
	}
}

// TestSkipIfStillRunningWithCatchup verifies queued catch-ups flow through the
// SkipIfStillRunning chain: while one invocation runs, further catch-ups are
// skipped rather than overlapping.
func TestSkipIfStillRunningWithCatchup(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc, SkipIfStillRunning(DiscardLogger))
	c.Start()
	defer c.Stop()

	job := &recordingJob{block: make(chan struct{})}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute)
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "first catch-up to start", func() bool { return job.Started() == 1 })
	// Let the remaining queued catch-ups be evaluated and dropped by the
	// SkipIfStillRunning wrapper while the first one is still running.
	pumpUntil(t, fc, "catch-up queue to drain", func() bool {
		return c.Entry(id).PendingCatchups == 0
	})
	if job.Started() != 1 {
		t.Fatalf("SkipIfStillRunning allowed %d overlapping catch-ups, want 1", job.Started())
	}

	job.releaseOnce()
	// Wait until the running invocation fully returns its token, otherwise the
	// ordinary 10:04 run could itself be legitimately skipped and never retried.
	waitFor(t, "first invocation to complete", func() bool { return job.Done() == 1 })

	// After the worker frees up, the next ordinary scheduled run is allowed.
	fc.Advance(30 * time.Second) // 10:04:00
	pumpUntil(t, fc, "the ordinary post-catch-up run", func() bool { return job.Started() == 2 })
}

// TestDelayIfStillRunningWithCatchup verifies catch-ups serialize through
// DelayIfStillRunning: later invocations wait instead of overlapping.
func TestDelayIfStillRunningWithCatchup(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc, DelayIfStillRunning(DiscardLogger))
	c.Start()
	defer c.Stop()

	job := &recordingJob{block: make(chan struct{})}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute)
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "first catch-up to start", func() bool { return job.Started() == 1 })
	if job.Started() != 1 {
		t.Fatalf("DelayIfStillRunning saw %d overlapping starts, want 1", job.Started())
	}

	job.releaseOnce()
	// The remaining two invocations were already queued behind the mutex; they
	// only need goroutine scheduling once the first one releases.
	waitFor(t, "all three serialized catch-ups to run", func() bool { return job.Started() == 3 })
	want := []time.Time{
		base.Add(1 * time.Minute),
		base.Add(2 * time.Minute),
		base.Add(3 * time.Minute),
	}
	assertScheduledTimes(t, job.sortedTimes(), want)
}

// unevenSchedule returns activation points with deliberately irregular gaps,
// exercising custom schedules that duration division cannot approximate.
type unevenSchedule struct {
	points []time.Time
}

func (u *unevenSchedule) Next(t time.Time) time.Time {
	for _, p := range u.points {
		if p.After(t) {
			return p
		}
	}
	return time.Time{}
}

func TestUnevenScheduleCatchupUsesCalendarSequence(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	points := []time.Time{
		base.Add(1 * time.Minute),  // 10:01
		base.Add(3 * time.Minute),  // 10:03 (2 min gap)
		base.Add(10 * time.Minute), // 10:10 (7 min gap)
		base.Add(11 * time.Minute), // 10:11
	}
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(&unevenSchedule{points: points}, job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(10 * time.Minute) // 10:10:30; missed 10:01, 10:03, 10:10
	if err := c.Resume(id, ResumeOptions{Policy: CatchupLastN, Limit: 2}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "two uneven-schedule catch-ups", func() bool { return job.Started() == 2 })

	want := []time.Time{points[1], points[2]} // most recent two: 10:03 and 10:10
	assertScheduledTimes(t, job.sortedTimes(), want)
	if next := c.Entry(id).Next; !next.Equal(points[3]) {
		t.Fatalf("Next after catch-up = %v, want %v", next, points[3])
	}
}

// TestDSTFallbackCatchup proves the real Schedule.Next sequence distinguishes
// the two repeated wall-clock hours during a daylight-saving fall-back.
func TestDSTFallbackCatchup(t *testing.T) {
	loc, err := time.LoadLocation("America/New_York")
	if err != nil {
		t.Skip("time zone database unavailable")
	}
	base := time.Date(2025, 11, 2, 0, 30, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, "0 0 * * * ?"), job) // top of every hour
	yield()

	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	// Jump by local wall time to 03:30 EST (unambiguous, after the 02:00
	// fall-back). Moving by an absolute duration would mis-land because the
	// fall-back shortens the night by an hour.
	fc.Set(time.Date(2025, 11, 2, 3, 30, 0, 0, loc))
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "all fall-back catch-ups", func() bool { return job.Started() == 4 })

	times := job.Times()
	// Expect 01:00 EDT, 01:00 EST, 02:00 EST, 03:00 EST: the repeated 01:00
	// wall time corresponds to two distinct absolute instants.
	var oneOClock []time.Time
	for _, tm := range times {
		if tm.Hour() == 1 && tm.Minute() == 0 {
			oneOClock = append(oneOClock, tm)
		}
	}
	if len(oneOClock) != 2 {
		t.Fatalf("expected two distinct 01:00 activations across fall-back, got %d: %v",
			len(oneOClock), times)
	}
	if oneOClock[0].Unix() == oneOClock[1].Unix() {
		t.Fatal("the two 01:00 activations must be different absolute instants")
	}
	_, off0 := oneOClock[0].Zone()
	_, off1 := oneOClock[1].Zone()
	if off0 == off1 {
		t.Fatalf("expected EDT and EST offsets, both got %d", off0)
	}
}

// TestPauseResumeErrors checks the state and lookup error contracts.
func TestPauseResumeErrors(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	id := c.Schedule(mustParseSchedule(t, everyMinute), &recordingJob{})
	yield()
	const unknown EntryID = 9999

	if err := c.Pause(unknown); err != ErrEntryNotFound {
		t.Fatalf("Pause(unknown) err = %v, want ErrEntryNotFound", err)
	}
	if err := c.Resume(unknown, ResumeOptions{}); err != ErrEntryNotFound {
		t.Fatalf("Resume(unknown) err = %v, want ErrEntryNotFound", err)
	}
	if err := c.Pause(id); err != nil {
		t.Fatalf("Pause: %v", err)
	}
	if err := c.Pause(id); err != ErrInvalidState {
		t.Fatalf("double Pause err = %v, want ErrInvalidState", err)
	}
	if err := c.Resume(id, ResumeOptions{}); err != nil {
		t.Fatalf("Resume: %v", err)
	}
	if err := c.Resume(id, ResumeOptions{}); err != ErrInvalidState {
		t.Fatalf("Resume when active err = %v, want ErrInvalidState", err)
	}

	c.Remove(id)
	if err := c.Pause(id); err != ErrEntryNotFound {
		t.Fatalf("Pause after Remove err = %v, want ErrEntryNotFound", err)
	}
}

// TestPauseBeforeStart verifies pause state set while the scheduler is stopped
// is honored when it later starts.
func TestPauseBeforeStart(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	if err := c.Pause(id); err != nil {
		t.Fatalf("Pause before Start: %v", err)
	}
	if !c.Entry(id).Paused {
		t.Fatal("entry should be paused before Start")
	}

	c.Start()
	defer c.Stop()
	yield()
	fc.Advance(3 * time.Minute)
	yield()
	if job.Started() != 0 {
		t.Fatalf("pre-start paused entry ran %d times, want 0", job.Started())
	}

	if err := c.Resume(id, ResumeOptions{Policy: CatchupNone}); err != nil {
		t.Fatal(err)
	}
	fc.Advance(time.Minute) // first activation at or after resume
	pumpUntil(t, fc, "first run after resume", func() bool { return job.Started() == 1 })
}

// TestSelectCatchupsClamp directly verifies the hard limit and policy
// selection without constructing thousands of schedule points.
func TestSelectCatchupsClamp(t *testing.T) {
	missed := make([]time.Time, MaxCatchupLimit+5)
	for i := range missed {
		missed[i] = time.Unix(int64(i), 0)
	}

	if got := selectCatchups(missed, ResumeOptions{Policy: CatchupAll}); len(got) != MaxCatchupLimit {
		t.Fatalf("CatchupAll length = %d, want capped %d", len(got), MaxCatchupLimit)
	} else if !got[0].Equal(missed[5]) {
		t.Fatal("CatchupAll must keep the most recent activations after the cap")
	}

	got := selectCatchups(missed, ResumeOptions{Policy: CatchupLastN, Limit: MaxCatchupLimit + 50})
	if len(got) != MaxCatchupLimit {
		t.Fatalf("LastN oversize length = %d, want clamped %d", len(got), MaxCatchupLimit)
	}

	got = selectCatchups(missed, ResumeOptions{Policy: CatchupLastN, Limit: 3})
	if len(got) != 3 || !got[0].Equal(missed[len(missed)-3]) {
		t.Fatalf("LastN(3) = %v, want the final three", got)
	}

	if got := selectCatchups(missed, ResumeOptions{Policy: CatchupLastN, Limit: 0}); got != nil {
		t.Fatalf("LastN(0) = %v, want nil", got)
	}
	if got := selectCatchups(missed, ResumeOptions{Policy: CatchupNone}); got != nil {
		t.Fatalf("CatchupNone = %v, want nil", got)
	}
}

// TestSnapshotDistinguishesState verifies the snapshot carries the planned
// next activation, paused flag and queued catch-up count independently.
func TestSnapshotDistinguishesState(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	id := c.Schedule(mustParseSchedule(t, everyMinute), &recordingJob{})
	yield()

	active := c.Entry(id)
	if active.Paused || active.PendingCatchups != 0 || !active.Next.Equal(base.Add(time.Minute)) {
		t.Fatalf("unexpected active snapshot: %+v", active)
	}

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	paused := c.Entry(id)
	if !paused.Paused || paused.PendingCatchups != 0 {
		t.Fatalf("unexpected paused snapshot: %+v", paused)
	}
	if !paused.Next.Equal(base.Add(time.Minute)) {
		t.Fatalf("paused Next = %v, want frozen at 10:01", paused.Next)
	}

	fc.Advance(3 * time.Minute)
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	resumed := c.Entry(id)
	if resumed.Paused || resumed.PendingCatchups != 3 {
		t.Fatalf("unexpected resumed snapshot: %+v", resumed)
	}
	if !resumed.Next.Equal(base.Add(4 * time.Minute)) {
		t.Fatalf("planned Next = %v, want 10:04 separate from catch-ups", resumed.Next)
	}
}

// TestMultiplePauseResumeCycles exercises three pause/resume cycles driven by
// the fake clock. Across the whole run the entry misses five activations, and
// the final resume (CatchupLastN(2)) replays only the two most recent ones,
// while ordinary runs happen normally whenever the entry is active.
func TestMultiplePauseResumeCycles(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	// Cycle 1: active through 10:01 (ordinary run), then pause.
	fc.Advance(time.Minute) // 10:01
	pumpUntil(t, fc, "the 10:01 ordinary run", func() bool { return job.Started() == 1 })
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(time.Minute) // 10:02 missed
	if err := c.Resume(id, ResumeOptions{Policy: CatchupNone}); err != nil {
		t.Fatal(err)
	}

	// Cycle 2: active through 10:03 (ordinary run), then pause.
	fc.Advance(time.Minute) // 10:03
	pumpUntil(t, fc, "the 10:03 ordinary run", func() bool { return job.Started() == 2 })
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(time.Minute) // 10:04 missed
	if err := c.Resume(id, ResumeOptions{Policy: CatchupNone}); err != nil {
		t.Fatal(err)
	}

	// Cycle 3: active through 10:05 (ordinary run), then pause across 10:06/10:07.
	fc.Advance(time.Minute) // 10:05
	pumpUntil(t, fc, "the 10:05 ordinary run", func() bool { return job.Started() == 3 })
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(2 * time.Minute) // 10:07; 10:06 and 10:07 missed
	if err := c.Resume(id, ResumeOptions{Policy: CatchupLastN, Limit: 2}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "the two final catch-ups", func() bool { return job.Started() == 5 })

	assertScheduledTimes(t, job.sortedTimes(), []time.Time{
		base.Add(1 * time.Minute), // ordinary 10:01
		base.Add(3 * time.Minute), // ordinary 10:03
		base.Add(5 * time.Minute), // ordinary 10:05
		base.Add(6 * time.Minute), // catch-up for 10:06
		base.Add(7 * time.Minute), // catch-up for 10:07
	})
}

// TestRePauseFreezesQueuedCatchups verifies that pausing an entry again after
// a resume stops catch-ups that had not started yet from running; a later
// resume drains them, and Stop finally discards whatever remains.
func TestRePauseFreezesQueuedCatchups(t *testing.T) {
	loc := time.UTC
	base := time.Date(2026, 1, 1, 10, 0, 0, 0, loc)
	fc := newFakeClock(base)
	c := newFakeCron(fc, loc)
	c.Start()
	defer c.Stop()

	job := &recordingJob{}
	id := c.Schedule(mustParseSchedule(t, everyMinute), job)
	yield()

	fc.Advance(30 * time.Second)
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	fc.Advance(3 * time.Minute) // 10:03:30, misses 10:01..10:03
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	// Immediately pause again before the scheduler pumps the due catch-ups.
	if err := c.Pause(id); err != nil {
		t.Fatal(err)
	}
	if n := c.Entry(id).PendingCatchups; n != 3 {
		t.Fatalf("re-pause should keep 3 queued catch-ups, got %d", n)
	}
	fc.Pump()
	yield()
	if n := job.Started(); n != 0 {
		t.Fatalf("frozen catch-ups must not run while paused, got %d starts", n)
	}

	// Resume again; the same original scheduled times are now delivered.
	if err := c.Resume(id, ResumeOptions{Policy: CatchupAll}); err != nil {
		t.Fatal(err)
	}
	pumpUntil(t, fc, "the frozen catch-ups to drain", func() bool {
		return job.Started() == 3 && c.Entry(id).PendingCatchups == 0
	})
	assertScheduledTimes(t, job.sortedTimes(), []time.Time{
		base.Add(1 * time.Minute),
		base.Add(2 * time.Minute),
		base.Add(3 * time.Minute),
	})
}

func mustParseSchedule(t *testing.T, spec string) Schedule {
	t.Helper()
	s, err := secondParser.Parse(spec)
	if err != nil {
		t.Fatalf("parse %q: %v", spec, err)
	}
	return s
}

// assertScheduledTimes compares the recorded invocation times against the
// expected original scheduled times as an ordered (after sorting) multiset.
func assertScheduledTimes(t *testing.T, got, want []time.Time) {
	t.Helper()
	if len(got) != len(want) {
		t.Fatalf("got %d scheduled times %v, want %d %v", len(got), got, len(want), want)
	}
	gotSorted := append([]time.Time(nil), got...)
	wantSorted := append([]time.Time(nil), want...)
	sort.Slice(gotSorted, func(i, j int) bool { return gotSorted[i].Before(gotSorted[j]) })
	sort.Slice(wantSorted, func(i, j int) bool { return wantSorted[i].Before(wantSorted[j]) })
	for i := range wantSorted {
		if !gotSorted[i].Equal(wantSorted[i]) {
			t.Fatalf("scheduled times %v, want original times %v", gotSorted, wantSorted)
		}
	}
}

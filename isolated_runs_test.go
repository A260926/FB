package gotaskflow_test

import (
	"bytes"
	"encoding/json"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	gtf "github.com/noneback/go-taskflow"
	"github.com/noneback/go-taskflow/task_support/taskcheck"
)

type traceEvent struct {
	Name string            `json:"name"`
	Cat  string            `json:"cat"`
	Args map[string]string `json:"args"`
}

func traceEvents(t *testing.T, h gtf.RunHandle) []traceEvent {
	t.Helper()
	var buf bytes.Buffer
	if err := h.Trace(&buf); err != nil {
		t.Fatalf("trace: %v", err)
	}
	var events []traceEvent
	if err := json.Unmarshal(buf.Bytes(), &events); err != nil {
		t.Fatalf("decode trace %q: %v", buf.String(), err)
	}
	return events
}

func names(events []traceEvent) []string {
	out := make([]string, len(events))
	for i, e := range events {
		out[i] = e.Name
	}
	return out
}

func has(events []traceEvent, name string) bool {
	for _, e := range events {
		if e.Name == name {
			return true
		}
	}
	return false
}

func parentOf(events []traceEvent, name string) string {
	for _, e := range events {
		if e.Name == name {
			return e.Args["parent"]
		}
	}
	return "<missing>"
}

func depsOf(events []traceEvent, name string) string {
	for _, e := range events {
		if e.Name == name {
			return e.Args["dependents"]
		}
	}
	return "<missing>"
}

func waitAll(t *testing.T, handles ...gtf.RunHandle) []error {
	t.Helper()
	errs := make([]error, len(handles))
	var wg sync.WaitGroup
	for i, h := range handles {
		wg.Add(1)
		go func(i int, h gtf.RunHandle) {
			defer wg.Done()
			errs[i] = h.Wait()
		}(i, h)
	}
	done := make(chan struct{})
	go func() { wg.Wait(); close(done) }()
	select {
	case <-done:
	case <-time.After(5 * time.Second):
		t.Fatalf("handles did not finish (possible hang)")
	}
	return errs
}

// TestIsolatedRuns starts two overlapping runs of one definition. The first
// run is parked inside a parallel check; the second must complete completely
// and return from Wait while the first is still blocked. The first run then
// finishes with its own branch selection and its own observations.
func TestIsolatedRuns(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		ex := gtf.NewExecutor(8, gtf.WithTracer(), gtf.WithProfiler())
		tf := gtf.NewTaskFlow("approval")

		var prepared atomic.Int32
		var parked atomic.Bool
		parkedCh := make(chan struct{})
		release := make(chan struct{})
		checksDone := make(chan struct{}, 4)
		choices := make(chan uint, 2)
		choices <- 0
		choices <- 1
		var published atomic.Int32

		prepare := tf.NewTask("prepare", func() { prepared.Add(1) })
		var review *gtf.Task
		review = tf.NewSubflow("review", func(sf *gtf.Subflow) {
			// Two parallel checks feeding one condition. The first run that
			// arrives parks in check_a; a later run passes straight through.
			checkA := sf.NewTask("check_a", func() {
				if parked.CompareAndSwap(false, true) {
					close(parkedCh)
					<-release
				}
				checksDone <- struct{}{}
			})
			checkB := sf.NewTask("check_b", func() { checksDone <- struct{}{} })
			branch := sf.NewCondition("branch", func() uint { return <-choices })
			left := sf.NewTask("left_path", func() {})
			right := sf.NewTask("right_path", func() {})
			checkA.Precede(branch)
			checkB.Precede(branch)
			branch.Precede(left, right)
		})
		publish := tf.NewTask("publish", func() { published.Add(1) })
		prepare.Precede(review)
		review.Precede(publish)

		h1 := ex.Start(tf)
		select {
		case <-parkedCh:
		case <-time.After(5 * time.Second):
			t.Fatal("first run never parked in a check")
		}
		h2 := ex.Start(tf)

		// Wait for both runs' checks to leave the pool and for run 2 to
		// finish. Run 1 remains parked inside check_a.
		done2 := make(chan error, 1)
		go func() { done2 <- h2.Wait() }()
		select {
		case err := <-done2:
			c.Check(err == nil, "second run failed: %v", err)
		case <-time.After(5 * time.Second):
			t.Fatal("second run blocked behind the first")
		}
		// Wait until both runs' check_b (and run 2's check_a) have completed.
		// Run 1 stays parked inside its check_a, so its trace already recorded
		// prepare, review and its own check_b, but never anything from run 2's
		// branch.
		for i := 0; i < 3; i++ {
			select {
			case <-checksDone:
			case <-time.After(5 * time.Second):
				t.Fatal("checks did not complete")
			}
		}

		// While run 1 is still parked, its observations are stable and never
		// receive events from run 2.
		before := traceEvents(t, h1)
		b0 := len(before)
		c.Check(b0 == 3, "run1 trace before release = %v, want prepare/review/check_b", names(before))
		c.Check(has(before, "check_b"), "run1's own parallel check missing: %v", names(before))
		time.Sleep(20 * time.Millisecond)
		again := traceEvents(t, h1)
		c.Check(len(again) == b0, "run1 trace grew while another run finished (%d -> %d)", b0, len(again))
		c.Check(!has(again, "left_path") && !has(again, "right_path"), "run1 observed branch events before its own branch ran: %v", names(again))

		// Run 1 must not be considered done yet.
		select {
		case <-doneOrSignal(h1):
			c.Check(false, "first Wait returned before its parked callback was released")
		case <-time.After(100 * time.Millisecond):
		}

		close(release)

		done1 := make(chan error, 1)
		go func() { done1 <- h1.Wait() }()
		select {
		case err := <-done1:
			c.Check(err == nil, "first run failed: %v", err)
		case <-time.After(5 * time.Second):
			t.Fatal("first run did not finish after release")
		}

		c.Check(prepared.Load() == 2, "prepare ran %d times, want 2", prepared.Load())
		c.Check(published.Load() == 2, "publish ran %d times, want 2", published.Load())

		e1 := traceEvents(t, h1)
		e2 := traceEvents(t, h2)
		// Same graph, different per-run condition choice.
		c.Check(has(e1, "left_path") != has(e1, "right_path"), "run1 did not pick exactly one branch: %v", names(e1))
		c.Check(has(e2, "left_path") != has(e2, "right_path"), "run2 did not pick exactly one branch: %v", names(e2))
		c.Check(has(e1, "left_path") != has(e2, "left_path"), "runs chose the same branch instead of opposite ones: %v / %v", names(e1), names(e2))

		// Observations are per-run: run 2's completion must not bleed into run
		// 1's trace, and repeated reads of each finished run are stable.
		c.Check(len(traceEvents(t, h1)) == len(e1), "run1 trace changed after completion")
		c.Check(len(traceEvents(t, h2)) == len(e2), "run2 trace changed after completion")
		var p1a, p1b, p2 bytes.Buffer
		c.Check(h1.Profile(&p1a) == nil, "run1 profile failed")
		c.Check(h1.Profile(&p1b) == nil, "run1 profile reread failed")
		c.Check(h2.Profile(&p2) == nil, "run2 profile failed")
		c.Check(bytes.Equal(p1a.Bytes(), p1b.Bytes()), "run1 profile changed between reads")
		c.Check(p1a.Len() > 0 && p2.Len() > 0, "expected per-run profiles, got %d and %d bytes", p1a.Len(), p2.Len())

		// --- panic isolation ---
		// The same definition is used for two runs; a deep task panics only in
		// the first run while the second run completes normally. The panicking
		// run's Wait must stop further dispatch, wait for already-started
		// callbacks to exit, and report the task name and panic reason.
		ex3 := gtf.NewExecutor(8, gtf.WithTracer())
		tf3 := gtf.NewTaskFlow("panic-flow")

		var firstParked atomic.Bool
		gateParked := make(chan struct{})
		gateRelease := make(chan struct{})
		tokens := make(chan uint, 2)
		slowStarted := make(chan struct{}, 2)
		releaseSlow := make(chan struct{})
		var published3 atomic.Int32

		head3 := tf3.NewTask("prepare", func() {})
		var review3 *gtf.Task
		review3 = tf3.NewSubflow("review", func(sf *gtf.Subflow) {
			gate := sf.NewTask("gate", func() {
				if firstParked.CompareAndSwap(false, true) {
					close(gateParked)
					<-gateRelease
				}
			})
			route := sf.NewCondition("route", func() uint { return <-tokens })
			panicHub := sf.NewTask("panic_hub", func() {})
			boom := sf.NewTask("boom", func() {
				<-slowStarted // make sure the sibling callback is already running
				panic("kaboom")
			})
			slow := sf.NewTask("slow_check", func() {
				slowStarted <- struct{}{}
				<-releaseSlow
			})
			okPath := sf.NewTask("ok_path", func() {})
			gate.Precede(route)
			panicHub.Precede(boom, slow)
			route.Precede(panicHub, okPath)
		})
		publish3 := tf3.NewTask("publish", func() { published3.Add(1) })
		head3.Precede(review3)
		review3.Precede(publish3)

		hp := ex3.Start(tf3)
		select {
		case <-gateParked:
		case <-time.After(5 * time.Second):
			t.Fatal("panicking run never reached the gate")
		}
		tokens <- 1 // the second (normal) run takes the ok path
		hn := ex3.Start(tf3)
		nerr := waitOnly(t, hn)
		c.Check(nerr == nil, "normal run failed while sibling panicked: %v", nerr)

		tokens <- 0 // the parked run takes the panic path
		close(gateRelease)

		// The panic run must remain blocked until its already-started sibling
		// callback exits; it must not return early.
		select {
		case <-doneOrSignal(hp):
			c.Check(false, "panicking run returned before its running callback exited")
		case <-time.After(100 * time.Millisecond):
		}
		close(releaseSlow)

		perr := waitOnly(t, hp)
		c.Check(perr != nil, "panicking run reported success")
		if perr != nil {
			msg := perr.Error()
			c.Check(strings.Contains(msg, "boom"), "panic error missing task name: %q", msg)
			c.Check(strings.Contains(msg, "kaboom"), "panic error missing reason: %q", msg)
		}
		// Dispatch stopped after the panic: the panicking run never reached
		// publish, while the normal run did.
		c.Check(published3.Load() == 1, "publish ran %d times, want 1 (normal run only)", published3.Load())
		c.Check(has(traceEvents(t, hn), "ok_path"), "normal run did not complete its branch")
	})
}

// waitOnly waits for one handle and fails the test on timeout.
func waitOnly(t *testing.T, h gtf.RunHandle) error {
	t.Helper()
	ch := make(chan error, 1)
	go func() { ch <- h.Wait() }()
	select {
	case err := <-ch:
		return err
	case <-time.After(5 * time.Second):
		t.Fatal("handle did not finish (possible hang)")
		return nil
	}
}

func doneOrSignal(h gtf.RunHandle) <-chan struct{} {
	ch := make(chan struct{})
	go func() { _ = h.Wait(); close(ch) }()
	return ch
}

// TestLazyRunGraph races two cold starts against a two-level nested subflow.
// The instantiate callback of each definition must run exactly once and both
// runs must execute a complete subgraph.
func TestLazyRunGraph(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		ex := gtf.NewExecutor(8, gtf.WithTracer())
		tf := gtf.NewTaskFlow("lazy")

		var outerRuns, innerRuns atomic.Int32
		var reached atomic.Int32
		gate := make(chan struct{})

		head := tf.NewTask("prepare", func() { reached.Add(1) })
		review := tf.NewSubflow("review", func(sf *gtf.Subflow) {
			outerRuns.Add(1)
			<-gate // widen the window where both runs race the cold outer subflow
			start := sf.NewTask("review_start", func() { reached.Add(1) })
			inspect := sf.NewSubflow("inspect", func(sf2 *gtf.Subflow) {
				innerRuns.Add(1)
				a := sf2.NewTask("check_a", func() { reached.Add(1) })
				b := sf2.NewTask("check_b", func() { reached.Add(1) })
				a.Precede(b)
			})
			start.Precede(inspect)
		})
		tail := tf.NewTask("publish", func() { reached.Add(1) })
		head.Precede(review)
		review.Precede(tail)

		h1 := ex.Start(tf)
		h2 := ex.Start(tf)
		time.Sleep(20 * time.Millisecond) // let both runs reach the cold subflow
		close(gate)

		errs := waitAll(t, h1, h2)
		c.Check(errs[0] == nil && errs[1] == nil, "lazy runs failed: %v / %v", errs[0], errs[1])
		c.Check(outerRuns.Load() == 1, "outer instantiate ran %d times, want 1", outerRuns.Load())
		c.Check(innerRuns.Load() == 1, "nested instantiate ran %d times, want 1", innerRuns.Load())
		c.Check(reached.Load() == 10, "task executions = %d, want 10 (2 runs x 5 tasks)", reached.Load())

		// Neither run may observe a half-built subgraph: both traces list the
		// full graph, and the nested task's parent is the subflow span.
		e1 := traceEvents(t, h1)
		e2 := traceEvents(t, h2)
		c.Check(len(e1) == 7, "run1 events = %v, want 7", names(e1))
		c.Check(len(e2) == 7, "run2 events = %v, want 7", names(e2))
		c.Check(has(e1, "check_a") && has(e1, "check_b") && has(e2, "check_a") && has(e2, "check_b"),
			"nested tasks missing from a run: %v / %v", names(e1), names(e2))
		c.Check(parentOf(e1, "check_a") == "inspect" && parentOf(e2, "check_a") == "inspect",
			"nested parent identity lost: %q / %q", parentOf(e1, "check_a"), parentOf(e2, "check_a"))
	})
}

// TestRunObservations checks per-run observation isolation, dependency and
// parent identity, per-run branch decisions, and the shared concurrency
// budget across overlapping runs.
func TestRunObservations(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		ex := gtf.NewExecutor(8, gtf.WithTracer(), gtf.WithProfiler())
		tf := gtf.NewTaskFlow("observations")

		// An unbuffered channel makes each run's choice deterministic while
		// still exercising the shared definition: the sender blocks until the
		// branch callback of the run started just before it consumes the value.
		choices := make(chan uint)

		prepare := tf.NewTask("prepare", func() {})
		review := tf.NewSubflow("review", func(sf *gtf.Subflow) {
			check := sf.NewTask("check", func() {})
			branch := sf.NewCondition("branch", func() uint { return <-choices })
			left := sf.NewTask("left", func() {})
			right := sf.NewTask("right", func() {})
			check.Precede(branch)
			branch.Precede(left, right)
		})
		publish := tf.NewTask("publish", func() {})
		prepare.Precede(review)
		review.Precede(publish)

		h1 := ex.Start(tf)
		choices <- 0 // run 1's branch consumes this and takes the left path
		h2 := ex.Start(tf)
		choices <- 1 // run 2's branch consumes this and takes the right path
		errs := waitAll(t, h1, h2)
		c.Check(errs[0] == nil && errs[1] == nil, "observation runs failed: %v / %v", errs[0], errs[1])

		e1 := traceEvents(t, h1)
		e2 := traceEvents(t, h2)

		// Same definition, per-run condition selections: the deterministic
		// channel makes run 1 take left and run 2 take right.
		c.Check(has(e1, "left") && !has(e1, "right"), "run1 did not take left: %v", names(e1))
		c.Check(has(e2, "right") && !has(e2, "left"), "run2 did not take right: %v", names(e2))

		// Parent and dependency identity point at this run's actual relations,
		// matched by definition identity rather than merged task names.
		c.Check(parentOf(e1, "check") == "review" && parentOf(e2, "check") == "review",
			"check parent = %q / %q, want review", parentOf(e1, "check"), parentOf(e2, "check"))
		c.Check(depsOf(e1, "review") == "prepare" && depsOf(e2, "review") == "prepare",
			"review deps = %q / %q, want prepare", depsOf(e1, "review"), depsOf(e2, "review"))
		c.Check(depsOf(e1, "publish") == "review" && depsOf(e2, "publish") == "review",
			"publish deps = %q / %q, want review", depsOf(e1, "publish"), depsOf(e2, "publish"))
		c.Check(depsOf(e1, "left") == "branch" || depsOf(e1, "right") == "branch",
			"chosen branch lost its condition dependency: %v", names(e1))

		// Per-run traces are disjoint: the branch run1 did not take appears in
		// exactly one of the two traces.
		leftCount := 0
		for _, e := range [][]traceEvent{e1, e2} {
			if has(e, "left") {
				leftCount++
			}
		}
		c.Check(leftCount == 1, "left branch ran in %d traces, want exactly 1", leftCount)
		// Completed observations are stable across repeated reads.
		var t1a, t1b, p1a, p1b bytes.Buffer
		c.Check(h1.Trace(&t1a) == nil && h1.Trace(&t1b) == nil, "run1 trace failed")
		c.Check(h1.Profile(&p1a) == nil && h1.Profile(&p1b) == nil, "run1 profile failed")
		c.Check(bytes.Equal(t1a.Bytes(), t1b.Bytes()), "run1 trace changed between reads")
		c.Check(bytes.Equal(p1a.Bytes(), p1b.Bytes()), "run1 profile changed between reads")
		c.Check(t1a.Len() > 0, "run1 trace is empty")

		// A separate executor with a small budget: two overlapping runs share
		// the worker slots, so the peak simultaneous callbacks never exceeds
		// the configured concurrency.
		conc := gtf.NewExecutor(2)
		ctf := gtf.NewTaskFlow("budget")
		var inFlight, peak atomic.Int32
		work := make([]*gtf.Task, 4)
		for i := range work {
			work[i] = ctf.NewTask(strings.Join([]string{"work", string(rune('a' + i))}, "_"), func() {
				now := inFlight.Add(1)
				for {
					cur := peak.Load()
					if now <= cur || peak.CompareAndSwap(cur, now) {
						break
					}
				}
				time.Sleep(5 * time.Millisecond)
				inFlight.Add(-1)
			})
		}
		start := ctf.NewTask("start", func() {})
		join := ctf.NewTask("join", func() {})
		start.Precede(work...)
		for _, w := range work {
			w.Precede(join)
		}
		ch1 := conc.Start(ctf)
		ch2 := conc.Start(ctf)
		cerrs := waitAll(t, ch1, ch2)
		c.Check(cerrs[0] == nil && cerrs[1] == nil, "budget runs failed: %v / %v", cerrs[0], cerrs[1])
		c.Check(peak.Load() <= 2, "peak callbacks = %d, concurrency budget 2 exceeded", peak.Load())
		c.Check(peak.Load() >= 1, "no callbacks observed")
	})
}

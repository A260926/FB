package gotestrunner_test

// Contract tests for the keyed fuzzing controller (StartFuzzSession and
// friends). Scheduling is driven by a helper `go` shell script that EMULATES
// `go test -fuzz` output: it prints the engine's line shapes, takes SIGINT
// like the real tool, and is released or observed through files and inherited
// output pipes. No test guesses a timing window with a sleep: every helper
// either blocks on an ack file or on SIGINT, and the test waits on a marker
// the helper published. The one deliberate exception is the real-tool check,
// which runs the bundled benign FuzzEcho through `go test -fuzz`.

import (
	"context"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/mvrahden/go-test/internal/gotestrunner"
	"github.com/mvrahden/go-test/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// A `go test -fuzz` emulator: a POSIX shell script on PATH.
// ---------------------------------------------------------------------------

const (
	envFuzzScenario  = "GOTEST_FUZZ_SCENARIO"
	envFuzzHolder    = "GOTEST_FUZZ_HOLDER"
	envFuzzHolderSay = "GOTEST_FUZZ_HOLDER_SAY"
)

// emulatorSh is the fake `go` the tests install. It extracts the target from
// `-fuzz=^Name$`, publishes a started marker, sources the target's start
// script, and — if SIGINT arrived while the script waited — sources its
// signal script. A child run as a holder inherits the output pipes, ignores
// SIGINT, and exits when its ack file appears.
const emulatorSh = `#!/bin/sh
EMU_SELF="$0"
scenario="$GOTEST_FUZZ_SCENARIO"
if [ -n "$GOTEST_FUZZ_HOLDER" ]; then
  trap '' INT
  : > "$GOTEST_FUZZ_HOLDER.started"
  while [ ! -f "$GOTEST_FUZZ_HOLDER" ]; do sleep 0.005; done
  if [ -n "$GOTEST_FUZZ_HOLDER_SAY" ]; then printf '%s\n' "$GOTEST_FUZZ_HOLDER_SAY"; fi
  exit 0
fi
fn=""
for a in "$@"; do
  case "$a" in -fuzz=*) fn="${a#-fuzz=}";; esac
done
fn="${fn#^}"
fn="${fn%\$}"
if [ -z "$fn" ]; then exit 2; fi
: > "$scenario/$fn.started"
emu_sigint=0
trap 'emu_sigint=1' INT
EMU_SIGINT_FILE="$scenario/$fn.sigint.sh"
EMU_SET_FILE="$scenario/$fn.setsig.sh"
emu_out() { printf '%s\n' "$1"; }
emu_err() { printf '%s\n' "$1" >&2; }
emu_partial_out() { printf '%s' "$1"; }
emu_partial_err() { printf '%s' "$1" >&2; }
emu_progress() { printf 'fuzz: elapsed: 1s, execs: %s (1/sec), new interesting: %s (total: %s)\n' "$1" "$2" "$2"; }
emu_mark() { : > "$1"; }
emu_handle_sigint() { : > "$scenario/$fn.killed"; emu_run_sigint; }
emu_run_sigint() {
  emu_in_sigint=1
  if [ -f "$EMU_SIGINT_FILE" ]; then . "$EMU_SIGINT_FILE"; fi
  exit "$emu_sigint_rc"
}
emu_wait() {
  while [ ! -f "$1" ]; do
    if [ "$emu_sigint" = 1 ] && [ "$emu_in_sigint" != 1 ]; then emu_handle_sigint; fi
    sleep 0.005
  done
}
emu_set_sigint() { emu_sigint_rc=$1; }
emu_wait_sigint() {
  while :; do
    if [ -f "$EMU_SET_FILE" ]; then . "$EMU_SET_FILE"; fi
    if [ "$emu_sigint" = 1 ]; then emu_handle_sigint; fi
    sleep 0.005
  done
}
emu_spawn_holder() {
  GOTEST_FUZZ_HOLDER="$1" GOTEST_FUZZ_HOLDER_SAY="$2" "$EMU_SELF" >&1 2>&2 &
}
emu_sigint_rc=0
emu_in_sigint=0
if [ -f "$scenario/$fn.start.sh" ]; then . "$scenario/$fn.start.sh"; fi
exit 0
`

// emuScript accumulates the shell lines of one scenario script.
type emuScript struct{ lines []string }

func (s *emuScript) add(line string) *emuScript { s.lines = append(s.lines, line); return s }

func (s *emuScript) out(text string) *emuScript { return s.add("emu_out " + shQuote(text)) }
func (s *emuScript) err(text string) *emuScript { return s.add("emu_err " + shQuote(text)) }
func (s *emuScript) partialOut(t string) *emuScript {
	return s.add("emu_partial_out " + shQuote(t))
}
func (s *emuScript) partialErr(t string) *emuScript {
	return s.add("emu_partial_err " + shQuote(t))
}
func (s *emuScript) wait(path string) *emuScript { return s.add("emu_wait " + shQuote(path)) }
func (s *emuScript) waitSigint() *emuScript      { return s.add("emu_wait_sigint") }
func (s *emuScript) mark(path string) *emuScript { return s.add("emu_mark " + shQuote(path)) }
func (s *emuScript) exit(code int) *emuScript    { return s.add(fmt.Sprintf("exit %d", code)) }
func (s *emuScript) setSigint(rc int) *emuScript { return s.add(fmt.Sprintf("emu_set_sigint %d", rc)) }
func (s *emuScript) spawnHolder(ack, say string) *emuScript {
	return s.add("emu_spawn_holder " + shQuote(ack) + " " + shQuote(say))
}
func (s *emuScript) progress(execs int64, interesting int) *emuScript {
	return s.add(fmt.Sprintf("emu_progress %d %d", execs, interesting))
}
func (s *emuScript) String() string { return strings.Join(s.lines, "\n") + "\n" }

func shQuote(s string) string { return "'" + strings.ReplaceAll(s, "'", `'\''`) + "'" }

// scenarioFiles are the start and signal scripts of one emulated target.
type scenarioFiles struct {
	start  *emuScript
	sigint *emuScript
}

func quiet() *emuScript { return &emuScript{} }

func writeEmuScenario(t *testing.T, scenario, fn string, files scenarioFiles) {
	t.Helper()
	write := func(suffix, body string) {
		if err := os.WriteFile(filepath.Join(scenario, fn+suffix), []byte(body), 0o600); err != nil {
			t.Fatalf("write scenario %s%s: %v", fn, suffix, err)
		}
	}
	if files.start == nil {
		files.start = quiet()
	}
	write(".start.sh", files.start.String())
	if files.sigint != nil {
		write(".sigint.sh", files.sigint.String())
	}
}

// ---------------------------------------------------------------------------
// Test-side plumbing: scenario dir, controller, markers, event recording.
// ---------------------------------------------------------------------------

// startEmuSession installs the fake `go` on PATH and starts a controller
// against it.
func startEmuSession(t *testing.T, scenario string, jobs int, sink func(gotestrunner.FuzzEvent)) *gotestrunner.FuzzController {
	t.Helper()
	if runtime.GOOS == "windows" {
		t.Skip("the fuzz-output emulator is a POSIX shell script")
	}
	fakeDir := t.TempDir()
	if err := os.WriteFile(filepath.Join(fakeDir, "go"), []byte(emulatorSh), 0o755); err != nil { //nolint:gosec // G306: an executable launcher is the point
		t.Fatalf("write fake go: %v", err)
	}
	t.Setenv(envFuzzScenario, scenario)
	t.Setenv("PATH", fakeDir+string(os.PathListSeparator)+os.Getenv("PATH"))
	return gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{
		Jobs:       jobs,
		BuildFlags: []string{"-fuzztime=20x", "-parallel=1"},
	}, sink)
}

// ackPath returns scenario/name and releases it at cleanup, so a failing test
// never leaves a helper holding forever.
func ackPath(t *testing.T, scenario, name string) string {
	t.Helper()
	p := filepath.Join(scenario, name)
	t.Cleanup(func() { markFile(p) })
	return p
}

func markFile(path string) { _ = os.WriteFile(path, nil, 0o600) }

func emuTarget(scenario, fn string) gotestrunner.FuzzTarget {
	return gotestrunner.FuzzTarget{Package: ".", Dir: scenario, Func: fn, Suite: "Emu"}
}

func marker(scenario, fn, suffix string) string {
	return filepath.Join(scenario, fn+"."+suffix)
}

func waitFile(t *testing.T, path string, what string) {
	t.Helper()
	deadline := time.Now().Add(20 * time.Second)
	for {
		if _, err := os.Stat(path); err == nil {
			return
		}
		if time.Now().After(deadline) {
			t.Fatalf("timed out waiting for %s (%s)", what, path)
		}
		time.Sleep(time.Millisecond)
	}
}

func waitStarted(t *testing.T, scenario, fn string) {
	t.Helper()
	waitFile(t, marker(scenario, fn, "started"), fn+" to start")
}

// waitStopped waits until the runner has signaled the emulator to stop, so an
// observation made afterwards is past a possible cancellation. It does not
// wait for the retiree to exit: that is the window under test.
func waitStopped(t *testing.T, scenario, fn string) {
	t.Helper()
	waitFile(t, marker(scenario, fn, "killed"), fn+" to receive its stop")
}

func assertNotStarted(t *testing.T, scenario, fn, when string) {
	t.Helper()
	if _, err := os.Stat(marker(scenario, fn, "started")); err == nil {
		t.Fatalf("%s started, but %s", fn, when)
	}
}

type eventRecorder struct {
	mu     sync.Mutex
	events []gotestrunner.FuzzEvent
}

func (r *eventRecorder) sink(ev gotestrunner.FuzzEvent) {
	r.mu.Lock()
	r.events = append(r.events, ev)
	r.mu.Unlock()
}

func (r *eventRecorder) snapshot() []gotestrunner.FuzzEvent {
	r.mu.Lock()
	defer r.mu.Unlock()
	return append([]gotestrunner.FuzzEvent(nil), r.events...)
}

func waitEvent(t *testing.T, r *eventRecorder, pred func(gotestrunner.FuzzEvent) bool) gotestrunner.FuzzEvent {
	t.Helper()
	deadline := time.Now().Add(20 * time.Second)
	for {
		for _, ev := range r.snapshot() {
			if pred(ev) {
				return ev
			}
		}
		if time.Now().After(deadline) {
			t.Fatalf("timed out waiting for an event; have %v", r.snapshot())
		}
		time.Sleep(time.Millisecond)
	}
}

func attemptEvents(r *eventRecorder, a gotestrunner.FuzzAttempt) []gotestrunner.FuzzEvent {
	var out []gotestrunner.FuzzEvent
	for _, ev := range r.snapshot() {
		if ev.Attempt == a {
			out = append(out, ev)
		}
	}
	return out
}

func findOutcome(t *testing.T, res gotestrunner.FuzzSessionResult, key string, gen uint64) gotestrunner.FuzzAttemptOutcome {
	t.Helper()
	for _, a := range res.Attempts {
		if a.Attempt.Key == key && a.Attempt.Generation == gen {
			return a
		}
	}
	t.Fatalf("no outcome for %s generation %d in %+v", key, gen, res.Attempts)
	return gotestrunner.FuzzAttemptOutcome{}
}

func ticket(key string, gen uint64) gotestrunner.FuzzAttempt {
	return gotestrunner.FuzzAttempt{Key: key, Generation: gen}
}

// ---------------------------------------------------------------------------
// TestFuzzReplacement
// ---------------------------------------------------------------------------

func TestFuzzReplacement(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("the fuzz-output emulator is a POSIX shell script")
	}
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("queued replacements coalesce into one runnable generation", func(t *testing.T) {
			scenario := t.TempDir()
			releaseX := ackPath(t, scenario, "x.ack")
			writeEmuScenario(t, scenario, "FuzzEmuHoldX", scenarioFiles{
				start:  quiet().out("x-ready").wait(releaseX),
				sigint: quiet().out("x-late").exit(1),
			})
			for _, fn := range []string{"FuzzEmuA1", "FuzzEmuA2", "FuzzEmuA3"} {
				writeEmuScenario(t, scenario, fn, scenarioFiles{start: quiet().out(fn + "-line").exit(0)})
			}
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			if _, err := session.Submit("x", emuTarget(scenario, "FuzzEmuHoldX")); err != nil {
				t.Fatalf("submit x: %v", err)
			}
			waitStarted(t, scenario, "FuzzEmuHoldX")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "x-ready" })

			a1, err := session.Submit("a", emuTarget(scenario, "FuzzEmuA1"))
			if err != nil {
				t.Fatalf("submit a1: %v", err)
			}
			a2, err := session.Submit("a", emuTarget(scenario, "FuzzEmuA2"))
			if err != nil {
				t.Fatalf("submit a2: %v", err)
			}
			a3, err := session.Submit("a", emuTarget(scenario, "FuzzEmuA3"))
			if err != nil {
				t.Fatalf("submit a3: %v", err)
			}
			c.Check(a1.Generation == 1 && a2.Generation == 2 && a3.Generation == 3, "generations increase per key: %v %v %v", a1, a2, a3)

			// All three are queued behind x; none may have started.
			for _, fn := range []string{"FuzzEmuA1", "FuzzEmuA2", "FuzzEmuA3"} {
				assertNotStarted(t, scenario, fn, "while the only slot was held")
			}

			markFile(releaseX)
			waitStarted(t, scenario, "FuzzEmuA3")
			res := session.Wait()

			c.Check(len(res.Attempts) == 4, "every accepted ticket has one outcome, got %d", len(res.Attempts))
			x := findOutcome(t, res, "x", 1)
			gotA1 := findOutcome(t, res, "a", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			gotA3 := findOutcome(t, res, "a", 3)
			c.Check(!x.Superseded && !x.Outcome.Skipped && x.Outcome.EffectiveExitCode() == 0, "x ran healthily: %+v", x)
			c.Check(gotA1.Superseded && gotA1.Outcome.Skipped, "a1 was superseded before starting and skipped: %+v", gotA1)
			c.Check(gotA2.Superseded && gotA2.Outcome.Skipped, "a2 was superseded before starting and skipped: %+v", gotA2)
			c.Check(!gotA3.Superseded && !gotA3.Outcome.Skipped && gotA3.Outcome.EffectiveExitCode() == 0, "a3 ran healthily: %+v", gotA3)
			order := []gotestrunner.FuzzAttempt{res.Attempts[0].Attempt, res.Attempts[1].Attempt, res.Attempts[2].Attempt, res.Attempts[3].Attempt}
			c.Check(order[0] == ticket("x", 1) && order[1] == a1 && order[2] == a2 && order[3] == a3, "outcomes are in global admission order: %v", order)
			for _, fn := range []string{"FuzzEmuA1", "FuzzEmuA2"} {
				if _, err := os.Stat(marker(scenario, fn, "started")); err == nil {
					c.Check(false, "%s started despite being superseded while queued", fn)
				}
			}
		})

		t.Run("same-key successor waits for old tree and drained output; another key continues", func(t *testing.T) {
			scenario := t.TempDir()
			childAck := ackPath(t, scenario, "drain-child.ack")
			rootAck := ackPath(t, scenario, "drain-root.ack")
			writeEmuScenario(t, scenario, "FuzzEmuDrain", scenarioFiles{
				start: quiet().
					out("drain-ready").
					spawnHolder(childAck, "drain-child-late").
					setSigint(1).
					wait(rootAck),
				// On SIGINT, keep the output stream draining until the
				// inherited-pipe child is released, then say a late line.
				sigint: quiet().out("drain-late").wait(childAck).exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuQuickB", scenarioFiles{start: quiet().out("b-line").exit(0)})
			writeEmuScenario(t, scenario, "FuzzEmuA2", scenarioFiles{start: quiet().out("a2-line").exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 2, rec.sink)

			if _, err := session.Submit("a", emuTarget(scenario, "FuzzEmuDrain")); err != nil {
				t.Fatalf("submit a1: %v", err)
			}
			waitStarted(t, scenario, "FuzzEmuDrain")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "drain-ready" })
			// The holder child is up and holds the old output pipe.
			waitFile(t, childAck+".started", "the holder child")

			b1, err := session.Submit("b", emuTarget(scenario, "FuzzEmuQuickB"))
			if err != nil {
				t.Fatalf("submit b1: %v", err)
			}
			_ = b1
			waitStarted(t, scenario, "FuzzEmuQuickB")

			a2, err := session.Submit("a", emuTarget(scenario, "FuzzEmuA2"))
			if err != nil {
				t.Fatalf("submit a2: %v", err)
			}
			_ = a2
			gotestrunner.ExportWaitSinkQuiesced(session)
			cutoff := len(rec.snapshot())

			// a2 must not start while a1's tree (the holder child) and its
			// output stream are still there, even though b1 ran and freed a
			// slot: a1 still holds one, and its key cannot start a successor
			// before its tree and readers are gone.
			waitFile(t, marker(scenario, "FuzzEmuQuickB", "started"), "the unrelated key to run")
			assertNotStarted(t, scenario, "FuzzEmuA2", "while the old generation still held its tree/output")

			markFile(childAck)
			waitStarted(t, scenario, "FuzzEmuA2")
			res := session.Wait()

			gotA1 := findOutcome(t, res, "a", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			gotB1 := findOutcome(t, res, "b", 1)
			c.Check(gotA1.Superseded, "the replaced ticket is superseded: %+v", gotA1)
			c.Check(gotA1.Outcome.Canceled, "the replaced running ticket was canceled: %+v", gotA1.Outcome)
			c.Check(!gotA2.Superseded && gotA2.Outcome.EffectiveExitCode() == 0, "the successor ran healthily: %+v", gotA2)
			c.Check(!gotB1.Superseded && gotB1.Outcome.EffectiveExitCode() == 0, "the unrelated key continued: %+v", gotB1)

			all := rec.snapshot()
			for i := cutoff; i < len(all); i++ {
				c.Check(all[i].Attempt != gotA1.Attempt, "no callback for the replaced ticket may start after Submit returned: %+v", all[i])
			}
			for _, ev := range all {
				c.Check(ev.Text != "drain-late" && ev.Text != "drain-child-late", "late output of the retired generation must not be delivered: %+v", ev)
			}
		})

		t.Run("a retiring generation keeps its real process slot", func(t *testing.T) {
			scenario := t.TempDir()
			lingerRelease := ackPath(t, scenario, "linger-release.ack")
			writeEmuScenario(t, scenario, "FuzzEmuLinger", scenarioFiles{
				start:  quiet().out("linger-ready").setSigint(1).waitSigint(),
				sigint: quiet().wait(lingerRelease).exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuQuickB", scenarioFiles{start: quiet().out("b-line").exit(0)})
			writeEmuScenario(t, scenario, "FuzzEmuA2", scenarioFiles{start: quiet().out("a2-line").exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			a1, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuLinger"))
			waitStarted(t, scenario, "FuzzEmuLinger")
			b1, _ := session.Submit("b", emuTarget(scenario, "FuzzEmuQuickB"))
			a2, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuA2"))
			// a1 was canceled by the replacement and lingers in its tree: the
			// stop has been delivered, but its SIGINT script waits for the
			// release, so the tree is provably still up.
			waitStopped(t, scenario, "FuzzEmuLinger")
			assertNotStarted(t, scenario, "FuzzEmuQuickB", "while a retiree held the only slot")
			assertNotStarted(t, scenario, "FuzzEmuA2", "while a retiree held the only slot")

			markFile(lingerRelease)
			waitStarted(t, scenario, "FuzzEmuQuickB") // first admitted of the queue
			waitStarted(t, scenario, "FuzzEmuA2")
			res := session.Wait()

			gotA1 := findOutcome(t, res, "a", 1)
			gotB1 := findOutcome(t, res, "b", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			c.Check(gotA1.Superseded && gotA1.Outcome.Canceled, "the retiree is superseded and canceled: %+v", gotA1)
			c.Check(!gotB1.Superseded && !gotB1.Outcome.Skipped, "the queued other key ran: %+v", gotB1)
			c.Check(!gotA2.Superseded && !gotA2.Outcome.Skipped, "the successor ran: %+v", gotA2)
			c.Check(gotA1.Attempt == a1 && gotB1.Attempt == b1 && gotA2.Attempt == a2, "tickets keep their identity")
		})

		t.Run("continuous replacement leaves a terminal record for every ticket", func(t *testing.T) {
			scenario := t.TempDir()
			lingerRelease := ackPath(t, scenario, "linger-release.ack")
			writeEmuScenario(t, scenario, "FuzzEmuLinger", scenarioFiles{
				start:  quiet().out("linger-ready").setSigint(1).waitSigint(),
				sigint: quiet().wait(lingerRelease).exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuA2", scenarioFiles{start: quiet().out("a2-line").exit(0)})
			writeEmuScenario(t, scenario, "FuzzEmuA3", scenarioFiles{start: quiet().out("a3-line").exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			a1, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuLinger"))
			waitStarted(t, scenario, "FuzzEmuLinger")
			a2, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuA2")) // replaces running a1
			a3, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuA3")) // replaces queued a2
			waitStopped(t, scenario, "FuzzEmuLinger")
			assertNotStarted(t, scenario, "FuzzEmuA2", "as the queued generation replaced before the old tree was gone")
			assertNotStarted(t, scenario, "FuzzEmuA3", "while the old tree was still retiring")

			markFile(lingerRelease)
			waitStarted(t, scenario, "FuzzEmuA3")
			res := session.Wait()
			c.Check(len(res.Attempts) == 3, "three tickets, three outcomes: %d", len(res.Attempts))
			gotA1 := findOutcome(t, res, "a", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			gotA3 := findOutcome(t, res, "a", 3)
			c.Check(gotA1.Superseded && gotA1.Outcome.Canceled, "a1 retired as canceled: %+v", gotA1)
			c.Check(gotA2.Superseded && gotA2.Outcome.Skipped && !gotA2.Outcome.Canceled, "a2 coalesced as superseded-skipped: %+v", gotA2)
			c.Check(!gotA3.Superseded && gotA3.Outcome.EffectiveExitCode() == 0, "a3 ran: %+v", gotA3)
			c.Check(gotA1.Attempt == a1 && gotA2.Attempt == a2 && gotA3.Attempt == a3, "ticket identities survive coalescing")
		})
	})
}

// ---------------------------------------------------------------------------
// TestFuzzCancellation
// ---------------------------------------------------------------------------

func TestFuzzCancellation(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("the fuzz-output emulator is a POSIX shell script")
	}
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("Cancel only touches the exact current unfinished ticket", func(t *testing.T) {
			scenario := t.TempDir()
			a2Release := ackPath(t, scenario, "a2-release.ack")
			writeEmuScenario(t, scenario, "FuzzEmuA1", scenarioFiles{
				start:  quiet().out("a1-ready").setSigint(1).waitSigint(),
				sigint: quiet().out("a1-late").exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuA2", scenarioFiles{start: quiet().out("a2-ready").wait(a2Release).exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 2, rec.sink)

			a1, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuA1"))
			waitStarted(t, scenario, "FuzzEmuA1")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "a1-ready" })
			a2, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuA2"))
			waitStarted(t, scenario, "FuzzEmuA2")

			c.Check(!session.Cancel(a1), "a replaced ticket cannot be canceled")
			c.Check(!session.Cancel(gotestrunner.FuzzAttempt{Key: "a", Generation: 99}), "a ticket that never existed cannot be canceled")
			// The stale cancel left the current generation alone.
			markFile(a2Release)
			res := session.Wait()
			gotA1 := findOutcome(t, res, "a", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			c.Check(gotA1.Superseded, "a1 is superseded: %+v", gotA1)
			c.Check(!gotA2.Superseded && gotA2.Outcome.EffectiveExitCode() == 0, "a2 was unaffected by the stale cancel: %+v", gotA2)
			c.Check(gotA2.Attempt == a2, "the surviving generation keeps its identity")
			c.Check(!session.Cancel(a1) && !session.Cancel(a2), "completed tickets cannot be canceled")
		})

		t.Run("canceling a queued ticket yields Skipped and Canceled without starting", func(t *testing.T) {
			scenario := t.TempDir()
			releaseX := ackPath(t, scenario, "x.ack")
			writeEmuScenario(t, scenario, "FuzzEmuHoldX", scenarioFiles{start: quiet().out("x-ready").wait(releaseX)})
			writeEmuScenario(t, scenario, "FuzzEmuQ", scenarioFiles{start: quiet().out("q-line").exit(0)})
			session := startEmuSession(t, scenario, 1, nil)

			_, _ = session.Submit("x", emuTarget(scenario, "FuzzEmuHoldX"))
			waitStarted(t, scenario, "FuzzEmuHoldX")
			q, err := session.Submit("q", emuTarget(scenario, "FuzzEmuQ"))
			if err != nil {
				t.Fatalf("submit q: %v", err)
			}
			c.Check(session.Cancel(q), "canceling the current queued ticket succeeds")
			c.Check(!session.Cancel(q), "the same ticket cannot be canceled twice")
			assertNotStarted(t, scenario, "FuzzEmuQ", "after being canceled while queued")

			markFile(releaseX)
			res := session.Wait()
			gotQ := findOutcome(t, res, "q", 1)
			c.Check(gotQ.Outcome.Skipped && gotQ.Outcome.Canceled, "queued canceled ticket is Skipped and Canceled: %+v", gotQ)
			c.Check(!gotQ.Superseded, "a plain cancel is not a replacement: %+v", gotQ)
		})

		t.Run("canceling a running ticket revokes its output and keeps its raw outcome", func(t *testing.T) {
			scenario := t.TempDir()
			writeEmuScenario(t, scenario, "FuzzEmuR", scenarioFiles{
				start:  quiet().out("r-before").setSigint(1).waitSigint(),
				sigint: quiet().out("r-late").exit(1),
			})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			r, _ := session.Submit("r", emuTarget(scenario, "FuzzEmuR"))
			waitStarted(t, scenario, "FuzzEmuR")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "r-before" })

			c.Check(session.Cancel(r), "canceling the current running ticket succeeds")
			gotestrunner.ExportWaitSinkQuiesced(session)
			cutoff := len(rec.snapshot())
			c.Check(!session.Cancel(r), "the running ticket cannot be canceled twice")
			res := session.Wait()

			gotR := findOutcome(t, res, "r", 1)
			c.Check(gotR.Outcome.Canceled, "the canceled running ticket is Canceled: %+v", gotR.Outcome)
			c.Check(gotR.Outcome.ExitCode != 0, "its genuine raw exit code is kept: %+v", gotR.Outcome)
			c.Check(!gotR.Outcome.Skipped && !gotR.Superseded, "it ran and was not superseded: %+v", gotR)
			all := rec.snapshot()
			for i := cutoff; i < len(all); i++ {
				c.Check(all[i].Attempt != gotR.Attempt, "no callback for a canceled ticket may start after Cancel returned: %+v", all[i])
			}
			for _, ev := range all {
				c.Check(ev.Text != "r-late", "late output of a canceled ticket is not delivered: %+v", ev)
			}
		})

		t.Run("parent cancellation stops queued work and never starts it", func(t *testing.T) {
			scenario := t.TempDir()
			writeEmuScenario(t, scenario, "FuzzEmuHoldX", scenarioFiles{
				start:  quiet().out("x-ready").setSigint(1).waitSigint(),
				sigint: quiet().out("x-late").exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuQ", scenarioFiles{start: quiet().out("q-line").exit(0)})

			fakeDir := t.TempDir()
			if err := os.WriteFile(filepath.Join(fakeDir, "go"), []byte(emulatorSh), 0o755); err != nil { //nolint:gosec // G306: executable launcher
				t.Fatalf("write fake go: %v", err)
			}
			t.Setenv(envFuzzScenario, scenario)
			t.Setenv("PATH", fakeDir+string(os.PathListSeparator)+os.Getenv("PATH"))

			ctx, cancel := context.WithCancel(context.Background())
			session := gotestrunner.StartFuzzSession(ctx, gotestrunner.FuzzRunConfig{Jobs: 1}, nil)

			_, _ = session.Submit("x", emuTarget(scenario, "FuzzEmuHoldX"))
			waitStarted(t, scenario, "FuzzEmuHoldX")
			if _, err := session.Submit("q", emuTarget(scenario, "FuzzEmuQ")); err != nil {
				t.Fatalf("submit q: %v", err)
			}
			cancel()
			res := session.Wait()

			gotQ := findOutcome(t, res, "q", 1)
			c.Check(gotQ.Outcome.Skipped && gotQ.Outcome.Canceled, "a queued ticket at parent cancellation is Skipped and Canceled: %+v", gotQ)
			assertNotStarted(t, scenario, "FuzzEmuQ", "after the parent context was canceled")
			gotX := findOutcome(t, res, "x", 1)
			c.Check(gotX.Outcome.Canceled, "the running ticket was canceled by the parent: %+v", gotX.Outcome)
			if _, err := session.Submit("late", emuTarget(scenario, "FuzzEmuQ")); err == nil {
				c.Check(false, "Submit after parent cancellation must fail")
			}
			c.Check(!session.Cancel(gotQ.Attempt), "Cancel after parent cancellation cannot succeed")
		})

		t.Run("invalid and sealed submissions change nothing", func(t *testing.T) {
			scenario := t.TempDir()
			writeEmuScenario(t, scenario, "FuzzEmuQuick", scenarioFiles{start: quiet().out("quick-line").exit(0)})
			session := startEmuSession(t, scenario, 1, nil)

			if _, err := session.Submit("", emuTarget(scenario, "FuzzEmuQuick")); err == nil {
				c.Check(false, "an empty key must be rejected")
			}
			if _, err := session.Submit("k", gotestrunner.FuzzTarget{Package: ".", Dir: scenario}); err == nil {
				c.Check(false, "a target without Func must be rejected")
			}
			if _, err := session.Submit("k", gotestrunner.FuzzTarget{Package: ".", Func: "FuzzEmuQuick"}); err == nil {
				c.Check(false, "a target without Dir must be rejected")
			}

			first, err := session.Submit("k", emuTarget(scenario, "FuzzEmuQuick"))
			if err != nil {
				t.Fatalf("first valid submit: %v", err)
			}
			c.Check(first.Generation == 1, "rejected submissions do not consume a generation: %v", first)
			res := session.Wait()
			c.Check(len(res.Attempts) == 1, "rejected submissions are absent from results: %d", len(res.Attempts))
			waitStarted(t, scenario, "FuzzEmuQuick")
			got := findOutcome(t, res, "k", 1)
			c.Check(got.Outcome.EffectiveExitCode() == 0, "the accepted submission ran: %+v", got)

			if _, err := session.Submit("sealed", emuTarget(scenario, "FuzzEmuQuick")); err == nil {
				c.Check(false, "Submit after Wait must fail")
			}
			c.Check(!session.Cancel(first), "Cancel after Wait cannot succeed")
			again := session.Wait()
			c.Check(len(again.Attempts) == len(res.Attempts), "a repeated Wait returns the same snapshot size")
		})
	})
}

// ---------------------------------------------------------------------------
// TestFuzzAttribution
// ---------------------------------------------------------------------------

func TestFuzzAttribution(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("the fuzz-output emulator is a POSIX shell script")
	}
	taskcheck.Run(t, func(c *taskcheck.C) {
		t.Run("partial stdout and stderr stay per attempt with one sequence", func(t *testing.T) {
			scenario := t.TempDir()
			finish := ackPath(t, scenario, "partial.ack")
			writeEmuScenario(t, scenario, "FuzzEmuPartial", scenarioFiles{start: quiet().
				partialOut("outpart").
				partialErr("errpart").
				wait(finish).
				partialOut(" rest\n").
				partialErr(" errrest\n").
				out("after").
				partialOut("tail-without-newline").
				exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			part, err := session.Submit("p", emuTarget(scenario, "FuzzEmuPartial"))
			if err != nil {
				t.Fatalf("submit partial: %v", err)
			}
			waitStarted(t, scenario, "FuzzEmuPartial")
			markFile(finish)
			res := session.Wait()
			got := findOutcome(t, res, "p", 1)
			c.Check(got.Outcome.EffectiveExitCode() == 0, "the partial-stream target ran: %+v", got)

			events := attemptEvents(rec, part)
			stdout := textsOn(events, "stdout")
			stderr := textsOn(events, "stderr")
			c.Check(strings.Join(stdout, "|") == "outpart rest|after|tail-without-newline", "stdout payloads split on newlines and flush the tail: %q", stdout)
			c.Check(strings.Join(stderr, "|") == "errpart errrest", "stderr payloads are attributed to stderr: %q", stderr)
			seq := uint64(0)
			monotone := true
			for _, ev := range events {
				if ev.Sequence <= seq {
					monotone = false
				}
				seq = ev.Sequence
				if strings.Contains(ev.Text, "\n") {
					c.Check(false, "event text carries no final newline: %q", ev.Text)
				}
				if ev.Stream != "stdout" && ev.Stream != "stderr" {
					c.Check(false, "stream is stdout or stderr, got %q", ev.Stream)
				}
			}
			c.Check(monotone && len(events) > 0 && events[0].Sequence == 1, "sequence increases from 1 across both streams: last %d", seq)
		})

		t.Run("late progress of a retired generation never reaches the successor", func(t *testing.T) {
			scenario := t.TempDir()
			writeEmuScenario(t, scenario, "FuzzEmuProgA1", scenarioFiles{
				start:  quiet().progress(7, 1).out("a1-prog").setSigint(1).waitSigint(),
				sigint: quiet().progress(99, 9).out("a1-late-progress").exit(1),
			})
			writeEmuScenario(t, scenario, "FuzzEmuProgB1", scenarioFiles{start: quiet().progress(5, 2).out("b1-prog").exit(0)})
			writeEmuScenario(t, scenario, "FuzzEmuProgA2", scenarioFiles{start: quiet().progress(3, 1).out("a2-prog").exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 2, rec.sink)

			a1, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuProgA1"))
			waitStarted(t, scenario, "FuzzEmuProgA1")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "a1-prog" })
			b1, _ := session.Submit("b", emuTarget(scenario, "FuzzEmuProgB1"))
			waitStarted(t, scenario, "FuzzEmuProgB1")

			a2, _ := session.Submit("a", emuTarget(scenario, "FuzzEmuProgA2"))
			gotestrunner.ExportWaitSinkQuiesced(session)
			cutoff := len(rec.snapshot())
			res := session.Wait()

			gotA1 := findOutcome(t, res, "a", 1)
			gotA2 := findOutcome(t, res, "a", 2)
			gotB1 := findOutcome(t, res, "b", 1)
			c.Check(gotA1.Outcome.Execs == 99 && gotA1.Outcome.Interesting == 9, "the retiree keeps its own late raw progress: %+v", gotA1.Outcome)
			c.Check(gotA2.Outcome.Execs == 3 && gotA2.Outcome.Interesting == 1, "the successor reports only its own progress: %+v", gotA2.Outcome)
			c.Check(gotB1.Outcome.Execs == 5, "the unrelated key keeps its own progress: %+v", gotB1.Outcome)
			c.Check(gotA1.Attempt == a1 && gotA2.Attempt == a2 && gotB1.Attempt == b1, "progress stays attached to its ticket")
			all := rec.snapshot()
			for i := cutoff; i < len(all); i++ {
				c.Check(all[i].Attempt != gotA1.Attempt, "no old callback after replacement returned: %+v", all[i])
			}
			for _, ev := range all {
				if ev.Attempt == gotA2.Attempt {
					c.Check(!strings.Contains(ev.Text, "execs: 99") && !strings.Contains(ev.Text, "a1-late-progress"), "old output is never delivered under the successor: %+v", ev)
				}
			}
		})

		t.Run("Wait seals without canceling healthy work; snapshots are independent", func(t *testing.T) {
			scenario := t.TempDir()
			release := ackPath(t, scenario, "healthy.ack")
			writeEmuScenario(t, scenario, "FuzzEmuHealthy", scenarioFiles{start: quiet().
				out("healthy-ready").wait(release).out("healthy-done").exit(0)})
			rec := &eventRecorder{}
			session := startEmuSession(t, scenario, 1, rec.sink)

			target, err := session.Submit("h", emuTarget(scenario, "FuzzEmuHealthy"))
			if err != nil {
				t.Fatalf("submit healthy: %v", err)
			}
			waitStarted(t, scenario, "FuzzEmuHealthy")
			waitEvent(t, rec, func(ev gotestrunner.FuzzEvent) bool { return ev.Text == "healthy-ready" })

			results := make(chan gotestrunner.FuzzSessionResult, 3)
			for range 3 {
				go func() { results <- session.Wait() }()
			}
			markFile(release)
			var all []gotestrunner.FuzzSessionResult
			for range 3 {
				all = append(all, <-results)
			}

			for i, r := range all {
				c.Check(len(r.Attempts) == 1, "Wait %d sees one outcome: %+v", i, r)
				got := findOutcome(t, r, "h", 1)
				c.Check(!got.Outcome.Canceled && !got.Outcome.Skipped && got.Outcome.EffectiveExitCode() == 0, "Wait did not cancel healthy work: %+v", got)
				c.Check(got.Attempt == target, "the ticket identity is stable: %+v", got)
			}
			// Mutating one snapshot must not touch another.
			all[0].Attempts[0].Target.Func = "mutated"
			all[0].Attempts[0].Outcome.NewCrashers = append(all[0].Attempts[0].Outcome.NewCrashers, "x")
			c.Check(all[1].Attempts[0].Target.Func == "FuzzEmuHealthy", "snapshots are independent values: %+v", all[1].Attempts[0])
			again := session.Wait()
			c.Check(len(again.Attempts) == 1 && again.Attempts[0].Target.Func == "FuzzEmuHealthy", "a repeated Wait is an equivalent fresh snapshot: %+v", again)
		})

		t.Run("the bundled benign FuzzEcho runs through the new and the batch API", func(t *testing.T) {
			dir, err := filepath.Abs(filepath.Join("..", "..", "task_support", "benign"))
			if err != nil {
				t.Fatalf("benign dir: %v", err)
			}
			buildFlags := []string{"-fuzztime=20x", "-parallel=1"}
			target := gotestrunner.FuzzTarget{Package: ".", Dir: dir, Func: "FuzzEcho", Suite: "Echo"}

			rec := &eventRecorder{}
			session := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{
				Jobs: 1, BuildFlags: buildFlags,
			}, rec.sink)
			ticket, err := session.Submit("real", target)
			if err != nil {
				t.Fatalf("submit real: %v", err)
			}
			res := session.Wait()
			got := findOutcome(t, res, "real", 1)
			c.Check(!got.Superseded && !got.Outcome.Skipped, "the real target ran exactly once: %+v", got)
			c.Check(got.Outcome.EffectiveExitCode() == 0, "real FuzzEcho exits 0: %+v", got.Outcome)
			c.Check(got.Outcome.Execs >= 20, "real FuzzEcho executed its budget: %+v", got.Outcome)
			var sawEngineLine bool
			for _, ev := range attemptEvents(rec, ticket) {
				if strings.HasPrefix(ev.Text, "fuzz: elapsed:") {
					sawEngineLine = true
				}
			}
			c.Check(len(rec.snapshot()) > 0 && sawEngineLine, "the real engine's progress reached the sink: %d events", len(rec.snapshot()))

			// The old batch API keeps its outcome and its console contract.
			var runResult gotestrunner.FuzzRunResult
			out, errOut := captureConsole(t, func() {
				runResult = gotestrunner.RunFuzzTargets(context.Background(), []gotestrunner.FuzzTarget{target}, gotestrunner.FuzzRunConfig{
					Jobs: 1, BuildFlags: buildFlags,
				})
			})
			c.Check(len(runResult.Outcomes) == 1 && runResult.ExitCode() == 0, "RunFuzzTargets still reports the healthy outcome: %+v", runResult)
			c.Check(runResult.Outcomes[0].Execs >= 20, "RunFuzzTargets still runs the target: %+v", runResult.Outcomes[0])
			combined := out + errOut
			c.Check(strings.Contains(combined, "[FuzzEcho]"), "RunFuzzTargets still streams prefixed console output: %q", combined)
			c.Check(strings.Contains(combined, "fuzz: elapsed:"), "RunFuzzTargets still streams engine progress: %q", combined)
		})
	})
}

// textsOn returns the event texts of one stream, in delivery order.
func textsOn(events []gotestrunner.FuzzEvent, stream string) []string {
	var out []string
	for _, ev := range events {
		if ev.Stream == stream {
			out = append(out, ev.Text)
		}
	}
	return out
}

// captureConsole runs fn with os.Stdout/os.Stderr replaced by pipes, returning
// what the batch API printed. The race with ManagedProcess is why the pipes
// are replaced before fn and closed after it.
func captureConsole(t *testing.T, fn func()) (stdout, stderr string) {
	t.Helper()
	oldOut, oldErr := os.Stdout, os.Stderr
	ro, wo, err := os.Pipe()
	if err != nil {
		t.Fatalf("stdout pipe: %v", err)
	}
	re, we, err := os.Pipe()
	if err != nil {
		t.Fatalf("stderr pipe: %v", err)
	}
	os.Stdout, os.Stderr = wo, we
	outCh := make(chan string, 1)
	errCh := make(chan string, 1)
	go func() { b, _ := io.ReadAll(ro); outCh <- string(b) }()
	go func() { b, _ := io.ReadAll(re); errCh <- string(b) }()
	defer func() {
		os.Stdout, os.Stderr = oldOut, oldErr
	}()

	fn()
	_ = wo.Close()
	_ = we.Close()
	stdout = <-outCh
	stderr = <-errCh
	_ = ro.Close()
	_ = re.Close()
	return stdout, stderr
}

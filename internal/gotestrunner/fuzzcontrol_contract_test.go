package gotestrunner_test

// Contract tests for the keyed fuzzing controller (StartFuzzSession). Most
// scenarios drive a stand-in for the `go test -fuzz` subprocess — the test
// binary re-executed with envFuzzHelperScript set, acting out a JSON script
// — so cancellation, drain and queue windows are held open by file gates and
// acknowledged by the shared lifecycle log, never guessed from sleeps. The
// stand-in emulates go's output and its graceful stop on interrupt; it is
// labeled as such. One scenario runs the bundled harmless FuzzEcho with the
// real go tool.

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/mvrahden/go-test/internal/gotestrunner"
	"github.com/mvrahden/go-test/task_support/taskcheck"
)

// envFuzzHelperScript names the env var that turns a re-executed test binary
// into the stand-in `go test -fuzz` process; TestMain dispatches on it.
const envFuzzHelperScript = "GOTESTRUNNER_FUZZ_HELPER_SCRIPT"

// fuzzHelperScript is what the stand-in acts out: chunks of output on its
// two streams, gated on files, then either an exit or, like go on Ctrl-C, a
// graceful stop with final output when interrupted.
type fuzzHelperScript struct {
	ID       string            `json:"id"`
	Log      string            `json:"log"`     // shared lifecycle log, appended as "<event> <id>"
	GateDir  string            `json:"gateDir"` // gates are files appearing in this directory
	Chunks   []fuzzHelperChunk `json:"chunks"`
	OnSignal *fuzzHelperPhase  `json:"onSignal,omitempty"`
	Exit     int               `json:"exit"`
}

// fuzzHelperPhase is the part of a script acted out once the process is
// interrupted: go test -fuzz saves and exits on Ctrl-C; the stand-in writes
// its final chunks and exits with the given code.
type fuzzHelperPhase struct {
	Chunks []fuzzHelperChunk `json:"chunks"`
	Exit   int               `json:"exit"`
}

// fuzzHelperChunk is one scripted step: wait for a gate, then write raw
// bytes (base64) to a stream, or spawn a detached grandchild re-running the
// stand-in with a sibling script of the given name.
type fuzzHelperChunk struct {
	Gate   string `json:"gate,omitempty"`
	Stream string `json:"stream,omitempty"` // "stdout" or "stderr"
	Data   string `json:"data,omitempty"`   // base64 of the exact bytes to write
	Spawn  string `json:"spawn,omitempty"`
}

// fuzzHelperMain is the stand-in `go test -fuzz` subprocess: it emulates
// go's output and graceful stop from a script, for exact cancellation, drain
// and queue windows. It is not the go tool and never builds anything.
func fuzzHelperMain() int {
	data, err := os.ReadFile(os.Getenv(envFuzzHelperScript)) //nolint:gosec // G304: the test's own script
	if err != nil {
		fmt.Fprintln(os.Stderr, "fuzz helper: read script:", err)
		return 90
	}
	var script fuzzHelperScript
	if err := json.Unmarshal(data, &script); err != nil {
		fmt.Fprintln(os.Stderr, "fuzz helper: parse script:", err)
		return 90
	}
	helperLog(script, "started")
	if !runFuzzHelperChunks(script, script.Chunks) {
		return 91
	}
	if script.OnSignal == nil {
		helperLog(script, "exit")
		return script.Exit
	}
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt)
	<-sig
	helperLog(script, "signal")
	if !runFuzzHelperChunks(script, script.OnSignal.Chunks) {
		return 91
	}
	helperLog(script, "exit")
	return script.OnSignal.Exit
}

func runFuzzHelperChunks(script fuzzHelperScript, chunks []fuzzHelperChunk) bool { //nolint:gocritic // hugeParam: helper
	for _, c := range chunks {
		if c.Gate != "" && !awaitFile(filepath.Join(script.GateDir, c.Gate), 30*time.Second) {
			helperLog(script, "gate-timeout "+c.Gate)
			return false
		}
		if c.Spawn != "" {
			if !spawnFuzzHelper(c.Spawn) {
				return false
			}
			continue
		}
		if c.Data == "" {
			continue
		}
		raw, err := base64.StdEncoding.DecodeString(c.Data)
		if err != nil {
			fmt.Fprintln(os.Stderr, "fuzz helper: bad data:", err)
			return false
		}
		w := os.Stdout
		if c.Stream == "stderr" {
			w = os.Stderr
		}
		if _, err := w.Write(raw); err != nil {
			return false
		}
	}
	return true
}

// spawnFuzzHelper starts the detached grandchild of a drain scenario: the
// stand-in again, holding its parent's output streams open past the parent's
// exit, as a detached grandchild of a real run would.
func spawnFuzzHelper(name string) bool {
	sibling := filepath.Join(filepath.Dir(os.Getenv(envFuzzHelperScript)), name+".json")
	exe, err := os.Executable()
	if err != nil {
		return false
	}
	cmd := exec.Command(exe) //nolint:gosec // G204: the test binary itself
	cmd.Env = []string{envFuzzHelperScript + "=" + sibling}
	cmd.Stdout = os.Stdout
	cmd.Stderr = os.Stderr
	return cmd.Start() == nil // never waited on: it outlives its parent
}

func helperLog(script fuzzHelperScript, event string) { //nolint:gocritic // hugeParam: helper
	appendLogLine(script.Log, event+" "+script.ID)
}

// awaitFile waits for path to exist, polling; it never guesses with sleeps.
func awaitFile(path string, bound time.Duration) bool {
	if _, err := os.Stat(path); err == nil {
		return true
	}
	tick := time.NewTicker(5 * time.Millisecond)
	defer tick.Stop()
	timer := time.NewTimer(bound)
	defer timer.Stop()
	for {
		select {
		case <-tick.C:
			if _, err := os.Stat(path); err == nil {
				return true
			}
		case <-timer.C:
			return false
		}
	}
}

// --- test-side scripting environment ---

// fuzzScriptEnv builds helper scripts and routes the controller's command
// construction to the stand-in, recording every start in the shared
// lifecycle log alongside the helpers' own events.
type fuzzScriptEnv struct {
	t       *testing.T
	dir     string
	gateDir string
	log     string
	scripts map[string]string // Func → script path
}

func newFuzzScriptEnv(t *testing.T) *fuzzScriptEnv {
	t.Helper()
	dir := t.TempDir()
	gateDir := filepath.Join(dir, "gates")
	if err := os.MkdirAll(gateDir, 0o750); err != nil {
		t.Fatal(err)
	}
	return &fuzzScriptEnv{
		t:       t,
		dir:     dir,
		gateDir: gateDir,
		log:     filepath.Join(dir, "lifecycle.log"),
		scripts: map[string]string{},
	}
}

// script writes a helper script for id and returns the fuzz target whose
// submission runs it. Grandchild scripts are registered the same way and
// simply never submitted.
func (e *fuzzScriptEnv) script(id string, s fuzzHelperScript) gotestrunner.FuzzTarget { //nolint:gocritic // hugeParam: test builder
	e.t.Helper()
	s.ID = id
	s.Log = e.log
	s.GateDir = e.gateDir
	data, err := json.Marshal(s)
	if err != nil {
		e.t.Fatal(err)
	}
	path := filepath.Join(e.dir, id+".json")
	if err := os.WriteFile(path, data, 0o600); err != nil {
		e.t.Fatal(err)
	}
	e.scripts[id] = path
	return gotestrunner.FuzzTarget{Package: ".", Dir: e.dir, Func: id, Suite: "Fake"}
}

// openGate lets the helpers waiting for the named gate pass; the opening is
// logged so the lifecycle log orders it against helper events.
func (e *fuzzScriptEnv) openGate(name string) {
	e.t.Helper()
	appendLogLine(e.log, "gate "+name)
	if err := os.WriteFile(filepath.Join(e.gateDir, name), []byte("go"), 0o600); err != nil {
		e.t.Fatal(err)
	}
}

// install routes fuzz command construction to the stand-in until the
// returned restore runs.
func (e *fuzzScriptEnv) install() (restore func()) {
	e.t.Helper()
	return gotestrunner.ExportStubFuzzCommand(func(ctx context.Context, target gotestrunner.FuzzTarget, _ gotestrunner.FuzzRunConfig, _ time.Duration) *exec.Cmd {
		script, ok := e.scripts[target.Func]
		if !ok {
			e.t.Errorf("no helper script registered for %s", target.Func)
		}
		appendLogLine(e.log, "start "+target.Func)
		exe, err := os.Executable()
		if err != nil {
			e.t.Errorf("os.Executable: %v", err)
			exe = "/nonexistent"
		}
		cmd := exec.CommandContext(ctx, exe) //nolint:gosec // G204: the test binary itself
		cmd.Env = []string{envFuzzHelperScript + "=" + script}
		return cmd
	})
}

// --- script chunk builders ---

func out(text string) fuzzHelperChunk {
	return fuzzHelperChunk{Stream: "stdout", Data: base64.StdEncoding.EncodeToString([]byte(text))}
}

func errOut(text string) fuzzHelperChunk {
	return fuzzHelperChunk{Stream: "stderr", Data: base64.StdEncoding.EncodeToString([]byte(text))}
}

func gate(name string) fuzzHelperChunk { return fuzzHelperChunk{Gate: name} }

func gateOut(name, text string) fuzzHelperChunk {
	c := out(text)
	c.Gate = name
	return c
}

func gateErr(name, text string) fuzzHelperChunk {
	c := errOut(text)
	c.Gate = name
	return c
}

func spawn(name string) fuzzHelperChunk { return fuzzHelperChunk{Spawn: name} }

// --- log and event utilities ---

func appendLogLine(path, line string) {
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err != nil {
		return
	}
	defer func() { _ = f.Close() }()
	_, _ = fmt.Fprintln(f, line)
}

func logLines(path string) []string {
	data, err := os.ReadFile(path) //nolint:gosec // G304: the test's own log
	trimmed := strings.TrimRight(string(data), "\n")
	if err != nil || trimmed == "" {
		return nil
	}
	return strings.Split(trimmed, "\n")
}

func logHas(path, line string) bool {
	return logIndex(logLines(path), line) >= 0
}

func logIndex(lines []string, want string) int {
	for i, l := range lines {
		if l == want {
			return i
		}
	}
	return -1
}

func waitFor(t *testing.T, what string, cond func() bool) {
	t.Helper()
	if cond() {
		return
	}
	tick := time.NewTicker(5 * time.Millisecond)
	defer tick.Stop()
	timer := time.NewTimer(60 * time.Second)
	defer timer.Stop()
	for !cond() {
		select {
		case <-tick.C:
		case <-timer.C:
			t.Fatalf("timed out waiting for %s", what)
		}
	}
}

// eventRecorder is a session sink collecting every delivered event.
type eventRecorder struct {
	mu     sync.Mutex
	events []gotestrunner.FuzzEvent
}

func (r *eventRecorder) sink(ev gotestrunner.FuzzEvent) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.events = append(r.events, ev)
}

func (r *eventRecorder) count() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return len(r.events)
}

func (r *eventRecorder) get() []gotestrunner.FuzzEvent {
	r.mu.Lock()
	defer r.mu.Unlock()
	return append([]gotestrunner.FuzzEvent(nil), r.events...)
}

func eventsFor(evs []gotestrunner.FuzzEvent, a gotestrunner.FuzzAttempt) []gotestrunner.FuzzEvent {
	var out []gotestrunner.FuzzEvent
	for _, ev := range evs {
		if ev.Attempt == a {
			out = append(out, ev)
		}
	}
	return out
}

// lastEventIndex is the position of a's last event in evs, -1 when none.
func lastEventIndex(evs []gotestrunner.FuzzEvent, a gotestrunner.FuzzAttempt) int {
	last := -1
	for i, ev := range evs {
		if ev.Attempt == a {
			last = i
		}
	}
	return last
}

// TestFuzzReplacement covers keyed replacement: the retiring generation
// keeps its slot until its process tree has stopped and its streams have
// drained, queued generations coalesce with an identified terminal state,
// unrelated keys keep running, and the queue stays admission-fair.
func TestFuzzReplacement(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		env := newFuzzScriptEnv(t)
		restore := env.install()
		defer restore()

		// Phase 1: a replaced generation drains while another key runs, and
		// a retiree still occupies a real slot of cfg.Jobs.
		alpha1Target := env.script("FuzzAlpha1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("alpha one\n")},
			OnSignal: &fuzzHelperPhase{
				Chunks: []fuzzHelperChunk{
					gateOut("alpha1-late", "fuzz: elapsed: 9s, execs: 777 (70/sec), new interesting: 3 (total: 4)\n"),
					gate("alpha1-exit"),
				},
				Exit: 0,
			},
		})
		alpha2Target := env.script("FuzzAlpha2", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("alpha two\n"), gate("alpha2-exit")},
			Exit:   0,
		})
		beta1Target := env.script("FuzzBeta1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("beta one\n"), gate("beta1-exit")},
			Exit:   0,
		})
		gamma1Target := env.script("FuzzGamma1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("gamma one\n")},
			Exit:   0,
		})

		rec := &eventRecorder{}
		session := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 2}, rec.sink)

		a1, err := session.Submit("alpha", alpha1Target)
		c.Check(err == nil, "submit alpha1: %v", err)
		c.Check(a1 == gotestrunner.FuzzAttempt{Key: "alpha", Generation: 1}, "first ticket is generation 1, got %+v", a1)
		waitFor(t, "alpha1 started", func() bool { return logHas(env.log, "started FuzzAlpha1") })
		waitFor(t, "alpha1 first line delivered", func() bool { return rec.count() >= 1 })

		a2, err := session.Submit("alpha", alpha2Target)
		c.Check(err == nil, "submit alpha2: %v", err)
		c.Check(a2 == gotestrunner.FuzzAttempt{Key: "alpha", Generation: 2}, "replacement bumps the generation, got %+v", a2)
		// Submit has returned: no alpha1 callback may be in flight or start again.
		alpha1EventsAtSubmit := rec.count()

		b1, err := session.Submit("beta", beta1Target)
		c.Check(err == nil, "submit beta1: %v", err)
		waitFor(t, "beta1 started while alpha1 drains", func() bool { return logHas(env.log, "started FuzzBeta1") })

		g1, err := session.Submit("gamma", gamma1Target)
		c.Check(err == nil, "submit gamma1: %v", err)
		waitFor(t, "alpha1 interrupted", func() bool { return logHas(env.log, "signal FuzzAlpha1") })

		// alpha1 is interrupted and draining on its gates; with beta1 running
		// both slots (Jobs=2) are taken, one of them by the retiree.
		lines := logLines(env.log)
		c.Check(!logHas(env.log, "start FuzzAlpha2"), "alpha2 started before alpha1 drained: %v", lines)
		c.Check(!logHas(env.log, "start FuzzGamma1"), "gamma1 started while a retiree held a slot: %v", lines)

		env.openGate("alpha1-late") // the late progress line is written now, past revocation
		env.openGate("alpha1-exit") // alpha1's tree stops and its streams drain
		waitFor(t, "alpha2 started after alpha1 drained", func() bool { return logHas(env.log, "start FuzzAlpha2") })
		c.Check(!logHas(env.log, "start FuzzGamma1"), "gamma1 started before beta1 freed its slot: %v", logLines(env.log))

		env.openGate("beta1-exit")
		waitFor(t, "gamma1 started after a slot freed", func() bool { return logHas(env.log, "start FuzzGamma1") })
		env.openGate("alpha2-exit")

		result := session.Wait()
		c.Check(len(result.Attempts) == 4, "four admitted attempts, got %d", len(result.Attempts))
		if len(result.Attempts) == 4 {
			c.Check(result.Attempts[0].Attempt == a1 && result.Attempts[1].Attempt == a2 &&
				result.Attempts[2].Attempt == b1 && result.Attempts[3].Attempt == g1,
				"results are in global admission order: %+v", result.Attempts)
		}
		if len(result.Attempts) > 0 {
			o := result.Attempts[0]
			c.Check(o.Superseded, "alpha1 is marked superseded")
			c.Check(o.Outcome.Canceled && !o.Outcome.Skipped, "alpha1 was canceled while running: %+v", o.Outcome)
			c.Check(o.Outcome.Execs == 777 && o.Outcome.Interesting == 3,
				"alpha1 keeps its own late progress: execs=%d interesting=%d", o.Outcome.Execs, o.Outcome.Interesting)
			c.Check(o.Outcome.EffectiveExitCode() == 0, "alpha1's genuine exit was clean: %+v", o.Outcome)
		}
		if len(result.Attempts) > 1 {
			o := result.Attempts[1]
			c.Check(!o.Superseded && !o.Outcome.Canceled && !o.Outcome.Skipped, "alpha2 ran clean: %+v", o.Outcome)
			c.Check(o.Outcome.Execs == 0, "none of alpha1's progress leaked into alpha2: %d", o.Outcome.Execs)
		}

		lines = logLines(env.log)
		c.Check(logIndex(lines, "exit FuzzAlpha1") >= 0 &&
			logIndex(lines, "exit FuzzAlpha1") < logIndex(lines, "start FuzzAlpha2"),
			"alpha2 started only after alpha1 exited: %v", lines)
		c.Check(logIndex(lines, "started FuzzBeta1") >= 0 &&
			logIndex(lines, "started FuzzBeta1") < logIndex(lines, "exit FuzzAlpha1"),
			"beta ran while alpha was still draining: %v", lines)
		c.Check(logIndex(lines, "exit FuzzBeta1") >= 0 &&
			logIndex(lines, "exit FuzzBeta1") < logIndex(lines, "start FuzzGamma1"),
			"gamma1 started only after a slot really freed: %v", lines)
		c.Check(logIndex(lines, "start FuzzAlpha2") >= 0 &&
			logIndex(lines, "start FuzzAlpha2") < logIndex(lines, "start FuzzGamma1"),
			"eligible keys start in admission order: %v", lines)

		evs := rec.get()
		alpha1Evs := eventsFor(evs, a1)
		c.Check(len(alpha1Evs) == 1 && alpha1Evs[0].Text == "alpha one" &&
			alpha1Evs[0].Stream == "stdout" && alpha1Evs[0].Sequence == 1,
			"alpha1 delivered exactly its pre-replacement line: %+v", alpha1Evs)
		c.Check(lastEventIndex(evs, a1) >= 0 && lastEventIndex(evs, a1) < alpha1EventsAtSubmit,
			"no alpha1 event arrived after the replacing Submit returned")
		for _, ev := range evs {
			c.Check(!strings.Contains(ev.Text, "execs: 777"), "alpha1's drained line was never emitted: %+v", ev)
		}
		c.Check(len(eventsFor(evs, a2)) == 1 && eventsFor(evs, a2)[0].Text == "alpha two", "alpha2's events: %+v", eventsFor(evs, a2))
		c.Check(len(eventsFor(evs, b1)) == 1 && eventsFor(evs, b1)[0].Text == "beta one", "beta1's events: %+v", eventsFor(evs, b1))
		c.Check(len(eventsFor(evs, g1)) == 1 && eventsFor(evs, g1)[0].Text == "gamma one", "gamma1's events: %+v", eventsFor(evs, g1))

		// Phase 2: consecutive same-key replacements coalesce a queued
		// generation, which still leaves an identified terminal state.
		k1Target := env.script("FuzzK1", fuzzHelperScript{
			Chunks:   []fuzzHelperChunk{out("k one\n")},
			OnSignal: &fuzzHelperPhase{Chunks: []fuzzHelperChunk{gate("k1-exit")}, Exit: 0},
		})
		k2Target := env.script("FuzzK2", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("k two\n")},
			Exit:   0,
		})
		k3Target := env.script("FuzzK3", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("k three\n")},
			Exit:   0,
		})

		rec2 := &eventRecorder{}
		session2 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, rec2.sink)
		k1, err := session2.Submit("k", k1Target)
		c.Check(err == nil, "submit k1: %v", err)
		waitFor(t, "k1 started", func() bool { return logHas(env.log, "started FuzzK1") })
		k2, err := session2.Submit("k", k2Target)
		c.Check(err == nil && k2.Generation == 2, "k2 is generation 2: %+v %v", k2, err)
		waitFor(t, "k1 interrupted", func() bool { return logHas(env.log, "signal FuzzK1") })
		k3, err := session2.Submit("k", k3Target)
		c.Check(err == nil && k3.Generation == 3, "k3 is generation 3: %+v %v", k3, err)
		c.Check(!logHas(env.log, "start FuzzK2"), "k2 was superseded while queued and must not start: %v", logLines(env.log))
		env.openGate("k1-exit")
		waitFor(t, "k3 started after k1 drained", func() bool { return logHas(env.log, "start FuzzK3") })

		result2 := session2.Wait()
		c.Check(len(result2.Attempts) == 3, "every accepted ticket has exactly one outcome, got %d", len(result2.Attempts))
		if len(result2.Attempts) == 3 {
			c.Check(result2.Attempts[0].Attempt == k1 && result2.Attempts[0].Superseded &&
				result2.Attempts[0].Outcome.Canceled && !result2.Attempts[0].Outcome.Skipped,
				"k1 was superseded while running: %+v", result2.Attempts[0])
			c.Check(result2.Attempts[1].Attempt == k2 && result2.Attempts[1].Superseded &&
				result2.Attempts[1].Outcome.Skipped && !result2.Attempts[1].Outcome.Canceled,
				"k2 never started and is skipped+superseded: %+v", result2.Attempts[1])
			c.Check(result2.Attempts[2].Attempt == k3 && !result2.Attempts[2].Superseded &&
				!result2.Attempts[2].Outcome.Skipped && result2.Attempts[2].Outcome.EffectiveExitCode() == 0,
				"k3 ran clean: %+v", result2.Attempts[2])
		}
		c.Check(!logHas(env.log, "start FuzzK2"), "k2 never started: %v", logLines(env.log))
		c.Check(len(eventsFor(rec2.get(), k2)) == 0, "k2 has no events: %+v", eventsFor(rec2.get(), k2))

		// Phase 3: a successor waits for the old process tree AND its output
		// streams — here a detached grandchild holds the stream open past the
		// root's exit, and its late bytes are drained without being emitted.
		env.script("FuzzD1gc", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{gateOut("gc-go", "gc late\n")},
			Exit:   0,
		})
		d1Target := env.script("FuzzD1", fuzzHelperScript{
			Chunks:   []fuzzHelperChunk{out("d one\n")},
			OnSignal: &fuzzHelperPhase{Chunks: []fuzzHelperChunk{spawn("FuzzD1gc")}, Exit: 0},
		})
		d2Target := env.script("FuzzD2", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("d two\n")},
			Exit:   0,
		})

		rec3 := &eventRecorder{}
		session3 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, rec3.sink)
		d1, err := session3.Submit("d", d1Target)
		c.Check(err == nil, "submit d1: %v", err)
		waitFor(t, "d1 started", func() bool { return logHas(env.log, "started FuzzD1") })
		d2, err := session3.Submit("d", d2Target)
		c.Check(err == nil, "submit d2: %v", err)
		waitFor(t, "d1 root exited", func() bool { return logHas(env.log, "exit FuzzD1") })
		waitFor(t, "grandchild holding the stream", func() bool { return logHas(env.log, "started FuzzD1gc") })
		// d1's root has exited but its stdout is still open in the grandchild:
		// the generation is still draining and d2 must not start.
		c.Check(!logHas(env.log, "start FuzzD2"), "d2 started before d1's streams drained: %v", logLines(env.log))
		env.openGate("gc-go")
		waitFor(t, "d2 started after the stream drained", func() bool { return logHas(env.log, "start FuzzD2") })

		result3 := session3.Wait()
		c.Check(len(result3.Attempts) == 2, "two attempts, got %d", len(result3.Attempts))
		if len(result3.Attempts) == 2 {
			c.Check(result3.Attempts[0].Attempt == d1 && result3.Attempts[0].Superseded &&
				result3.Attempts[0].Outcome.Canceled, "d1 was superseded while draining: %+v", result3.Attempts[0])
			c.Check(result3.Attempts[1].Attempt == d2 && !result3.Attempts[1].Superseded &&
				result3.Attempts[1].Outcome.EffectiveExitCode() == 0, "d2 ran clean: %+v", result3.Attempts[1])
		}
		lines = logLines(env.log)
		c.Check(logIndex(lines, "exit FuzzD1gc") >= 0 &&
			logIndex(lines, "exit FuzzD1gc") < logIndex(lines, "start FuzzD2"),
			"d2 started only after the stream really ended: %v", lines)
		evs3 := rec3.get()
		c.Check(len(eventsFor(evs3, d1)) == 1 && eventsFor(evs3, d1)[0].Text == "d one",
			"d1 delivered only its pre-replacement line: %+v", eventsFor(evs3, d1))
		for _, ev := range evs3 {
			c.Check(ev.Text != "gc late", "the obsolete stream was drained, not emitted: %+v", ev)
		}

		// Phase 4: replacing a key whose previous generation already finished
		// still records Superseded for it, with its genuine outcome untouched.
		e1Target := env.script("FuzzE1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("e one\n")},
			Exit:   0,
		})
		f1Target := env.script("FuzzF1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("f one\n")},
			Exit:   0,
		})
		e2Target := env.script("FuzzE2", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("e two\n")},
			Exit:   0,
		})
		rec4 := &eventRecorder{}
		session4 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, rec4.sink)
		e1, err := session4.Submit("e", e1Target)
		c.Check(err == nil, "submit e1: %v", err)
		waitFor(t, "e1 finished", func() bool { return logHas(env.log, "exit FuzzE1") })
		// f1 can only start once e1's slot freed, i.e. once e1 fully retired.
		f1, err := session4.Submit("f", f1Target)
		c.Check(err == nil, "submit f1: %v", err)
		waitFor(t, "f1 started after e1 retired", func() bool { return logHas(env.log, "start FuzzF1") })
		e2, err := session4.Submit("e", e2Target)
		c.Check(err == nil && e2 == gotestrunner.FuzzAttempt{Key: "e", Generation: 2},
			"e2 is the next generation: %+v %v", e2, err)

		result4 := session4.Wait()
		c.Check(len(result4.Attempts) == 3, "three attempts, got %d", len(result4.Attempts))
		if len(result4.Attempts) == 3 {
			o := result4.Attempts[0]
			c.Check(o.Attempt == e1 && o.Superseded, "the finished e1 is still marked superseded: %+v", o)
			c.Check(!o.Outcome.Canceled && !o.Outcome.Skipped && o.Outcome.ExitCode == 0,
				"e1's genuine outcome is untouched: %+v", o.Outcome)
			c.Check(result4.Attempts[1].Attempt == f1 && !result4.Attempts[1].Superseded,
				"f1 is unrelated to e's replacement: %+v", result4.Attempts[1])
			c.Check(result4.Attempts[2].Attempt == e2 && !result4.Attempts[2].Superseded &&
				result4.Attempts[2].Outcome.EffectiveExitCode() == 0, "e2 ran clean: %+v", result4.Attempts[2])
		}
	})
}

// TestFuzzCancellation covers ticket cancellation: exact-current-ticket and
// once-only semantics, stale tickets, queued and running cancellation,
// invalid and sealed submissions, parent cancellation and Wait sealing.
func TestFuzzCancellation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		env := newFuzzScriptEnv(t)
		restore := env.install()
		defer restore()

		// Scenario A: canceling a running ticket revokes its output at once,
		// is once-only, and a stale ticket cannot touch the next generation.
		a1Target := env.script("FuzzA1", fuzzHelperScript{
			Chunks:   []fuzzHelperChunk{out("a one\n")},
			OnSignal: &fuzzHelperPhase{Chunks: []fuzzHelperChunk{gateOut("a1-late", "a late\n")}, Exit: 0},
		})
		a2Target := env.script("FuzzA2", fuzzHelperScript{
			Chunks:   []fuzzHelperChunk{out("a two\n")},
			OnSignal: &fuzzHelperPhase{Exit: 0},
		})
		recA := &eventRecorder{}
		sessionA := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, recA.sink)
		a1, err := sessionA.Submit("a", a1Target)
		c.Check(err == nil, "submit a1: %v", err)
		waitFor(t, "a1 started", func() bool { return logHas(env.log, "started FuzzA1") })
		waitFor(t, "a1 first line delivered", func() bool { return recA.count() >= 1 })

		c.Check(sessionA.Cancel(a1), "canceling the current running ticket succeeds")
		a1EventsAtCancel := recA.count()
		c.Check(!sessionA.Cancel(a1), "canceling the same ticket twice fails")

		a2, err := sessionA.Submit("a", a2Target)
		c.Check(err == nil && a2.Generation == 2, "a2 is the next generation: %+v %v", a2, err)
		env.openGate("a1-late") // a1's late line is written past revocation
		waitFor(t, "a2 started after a1 retired", func() bool { return logHas(env.log, "start FuzzA2") })
		c.Check(!sessionA.Cancel(a1), "the stale ticket cannot cancel the new generation")
		waitFor(t, "a2 delivered a line", func() bool { return len(eventsFor(recA.get(), a2)) >= 1 })
		c.Check(sessionA.Cancel(a2), "canceling the new current ticket succeeds")

		resultA := sessionA.Wait()
		c.Check(len(resultA.Attempts) == 2, "two attempts, got %d", len(resultA.Attempts))
		if len(resultA.Attempts) == 2 {
			o1 := resultA.Attempts[0]
			c.Check(o1.Attempt == a1 && o1.Outcome.Canceled && !o1.Outcome.Skipped,
				"a1 is canceled with its genuine outcome: %+v", o1)
			c.Check(o1.Superseded, "a1 was then superseded by a2: %+v", o1)
			c.Check(o1.Outcome.EffectiveExitCode() == 0, "a1's genuine exit was clean: %+v", o1.Outcome)
			o2 := resultA.Attempts[1]
			c.Check(o2.Attempt == a2 && o2.Outcome.Canceled && !o2.Superseded,
				"a2 is canceled in its own right: %+v", o2)
		}
		evsA := recA.get()
		a1Evs := eventsFor(evsA, a1)
		c.Check(len(a1Evs) == 1 && a1Evs[0].Text == "a one", "a1 delivered exactly its pre-cancel line: %+v", a1Evs)
		c.Check(lastEventIndex(evsA, a1) >= 0 && lastEventIndex(evsA, a1) < a1EventsAtCancel,
			"no a1 event arrived after Cancel returned")
		for _, ev := range evsA {
			c.Check(ev.Text != "a late", "a1's revoked late line was never emitted: %+v", ev)
		}
		c.Check(len(eventsFor(evsA, a2)) == 1 && eventsFor(evsA, a2)[0].Text == "a two", "a2's events: %+v", eventsFor(evsA, a2))

		// Scenario B: canceling a queued ticket settles it skipped+canceled;
		// invalid submissions change nothing and consume no generation.
		b1Target := env.script("FuzzB1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("b one\n"), gate("b1-exit")},
			Exit:   0,
		})
		c1Target := env.script("FuzzC1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("c one\n")},
			Exit:   0,
		})
		x1Target := env.script("FuzzX1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("x one\n")},
			Exit:   0,
		})
		recB := &eventRecorder{}
		sessionB := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, recB.sink)
		b1, err := sessionB.Submit("b", b1Target)
		c.Check(err == nil, "submit b1: %v", err)
		waitFor(t, "b1 started", func() bool { return logHas(env.log, "started FuzzB1") })
		c1, err := sessionB.Submit("c", c1Target)
		c.Check(err == nil, "submit c1: %v", err)
		c.Check(sessionB.Cancel(c1), "canceling the queued ticket succeeds")
		c.Check(!sessionB.Cancel(c1), "canceling it twice fails")
		c.Check(!sessionB.Cancel(gotestrunner.FuzzAttempt{Key: "c", Generation: 9}), "an unknown ticket fails")
		c.Check(!sessionB.Cancel(gotestrunner.FuzzAttempt{Key: "b", Generation: 2}), "a ticket never admitted fails")

		validTarget := gotestrunner.FuzzTarget{Package: ".", Dir: env.dir, Func: "FuzzNever", Suite: "Fake"}
		_, err = sessionB.Submit("", validTarget)
		c.Check(err != nil, "an empty key is rejected")
		_, err = sessionB.Submit("x", gotestrunner.FuzzTarget{Package: ".", Dir: env.dir, Suite: "Fake"})
		c.Check(err != nil, "a target without Func is rejected")
		_, err = sessionB.Submit("x", gotestrunner.FuzzTarget{Package: ".", Func: "FuzzNever", Suite: "Fake"})
		c.Check(err != nil, "a target without Dir is rejected")
		x1, err := sessionB.Submit("x", x1Target)
		c.Check(err == nil && x1 == gotestrunner.FuzzAttempt{Key: "x", Generation: 1},
			"rejected submissions consumed no generation: %+v %v", x1, err)

		env.openGate("b1-exit")
		waitFor(t, "x1 started after b1 finished", func() bool { return logHas(env.log, "start FuzzX1") })
		resultB := sessionB.Wait()
		c.Check(len(resultB.Attempts) == 3, "three admitted attempts, got %d", len(resultB.Attempts))
		if len(resultB.Attempts) == 3 {
			c.Check(resultB.Attempts[0].Attempt == b1 && !resultB.Attempts[0].Outcome.Canceled &&
				resultB.Attempts[0].Outcome.EffectiveExitCode() == 0,
				"b1 finished untouched by the other tickets: %+v", resultB.Attempts[0])
			c.Check(resultB.Attempts[1].Attempt == c1 && resultB.Attempts[1].Outcome.Skipped &&
				resultB.Attempts[1].Outcome.Canceled && !resultB.Attempts[1].Superseded,
				"c1 is skipped+canceled: %+v", resultB.Attempts[1])
			c.Check(resultB.Attempts[2].Attempt == x1 && resultB.Attempts[2].Outcome.EffectiveExitCode() == 0,
				"x1 ran as generation 1: %+v", resultB.Attempts[2])
		}
		c.Check(!logHas(env.log, "start FuzzC1"), "c1 never started: %v", logLines(env.log))

		// Scenario C: the parent context ending cancels all admitted work and
		// nothing starts afterwards.
		pctx, pcancel := context.WithCancel(context.Background())
		defer pcancel()
		p1Target := env.script("FuzzP1", fuzzHelperScript{
			Chunks:   []fuzzHelperChunk{out("p one\n")},
			OnSignal: &fuzzHelperPhase{Exit: 0},
		})
		q1Target := env.script("FuzzQ1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("q one\n")},
			Exit:   0,
		})
		recC := &eventRecorder{}
		sessionC := gotestrunner.StartFuzzSession(pctx, gotestrunner.FuzzRunConfig{Jobs: 1}, recC.sink)
		p1, err := sessionC.Submit("p", p1Target)
		c.Check(err == nil, "submit p1: %v", err)
		waitFor(t, "p1 started", func() bool { return logHas(env.log, "started FuzzP1") })
		q1, err := sessionC.Submit("q", q1Target)
		c.Check(err == nil, "submit q1: %v", err)
		pcancel()
		_, err = sessionC.Submit("r", validTarget)
		c.Check(err != nil, "submission after parent cancellation fails")
		resultC := sessionC.Wait()
		c.Check(len(resultC.Attempts) == 2, "two admitted attempts, got %d", len(resultC.Attempts))
		if len(resultC.Attempts) == 2 {
			c.Check(resultC.Attempts[0].Attempt == p1 && resultC.Attempts[0].Outcome.Canceled &&
				!resultC.Attempts[0].Outcome.Skipped, "p1 was canceled by the parent: %+v", resultC.Attempts[0])
			c.Check(resultC.Attempts[1].Attempt == q1 && resultC.Attempts[1].Outcome.Skipped &&
				resultC.Attempts[1].Outcome.Canceled, "q1 was canceled before it started: %+v", resultC.Attempts[1])
		}
		c.Check(!logHas(env.log, "start FuzzQ1"), "q1 never started after the parent ended: %v", logLines(env.log))

		// Scenario D: Wait seals admission without stopping healthy admitted
		// work; afterwards submissions and stale cancels fail.
		h1Target := env.script("FuzzH1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("h one\n"), gate("h1-exit")},
			Exit:   0,
		})
		recD := &eventRecorder{}
		sessionD := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, recD.sink)
		h1, err := sessionD.Submit("h", h1Target)
		c.Check(err == nil, "submit h1: %v", err)
		waitFor(t, "h1 started", func() bool { return logHas(env.log, "started FuzzH1") })
		waitResult := make(chan gotestrunner.FuzzSessionResult, 1)
		go func() { waitResult <- sessionD.Wait() }()
		select {
		case <-waitResult:
			c.Check(false, "Wait returned while healthy work was still admitted")
		default:
		}
		env.openGate("h1-exit")
		var resultD gotestrunner.FuzzSessionResult
		waitFor(t, "Wait to return once h1 finished", func() bool {
			select {
			case resultD = <-waitResult:
				return true
			default:
				return false
			}
		})
		c.Check(len(resultD.Attempts) == 1, "one attempt, got %d", len(resultD.Attempts))
		if len(resultD.Attempts) == 1 {
			c.Check(resultD.Attempts[0].Attempt == h1 && !resultD.Attempts[0].Outcome.Canceled &&
				resultD.Attempts[0].Outcome.EffectiveExitCode() == 0,
				"Wait left the healthy work alone: %+v", resultD.Attempts[0])
		}
		lines := logLines(env.log)
		c.Check(logIndex(lines, "gate h1-exit") >= 0 && logIndex(lines, "gate h1-exit") < logIndex(lines, "exit FuzzH1"),
			"h1 exited on its own gate, not on Wait: %v", lines)
		_, err = sessionD.Submit("late", validTarget)
		c.Check(err != nil, "submission after Wait sealed fails")
		c.Check(!sessionD.Cancel(h1), "canceling a completed ticket fails")

		// Scenario E: the controller is safe for concurrent callers; every
		// admitted key settles with its own first-generation ticket.
		const callers = 8
		g1Targets := map[string]gotestrunner.FuzzTarget{}
		for i := 0; i < callers; i++ {
			id := fmt.Sprintf("FuzzG%d", i)
			g1Targets[id] = env.script(id, fuzzHelperScript{
				Chunks: []fuzzHelperChunk{out("g one\n")},
				Exit:   0,
			})
		}
		sessionE := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 2}, nil)
		tickets := make([]gotestrunner.FuzzAttempt, callers)
		errs := make([]error, callers)
		var wgE sync.WaitGroup
		for i := 0; i < callers; i++ {
			wgE.Add(1)
			go func(i int) {
				defer wgE.Done()
				key := fmt.Sprintf("g%d", i)
				tickets[i], errs[i] = sessionE.Submit(key, g1Targets[fmt.Sprintf("FuzzG%d", i)])
			}(i)
		}
		wgE.Wait()
		for i := range errs {
			c.Check(errs[i] == nil, "concurrent submit %d: %v", i, errs[i])
			c.Check(tickets[i].Generation == 1 && tickets[i].Key == fmt.Sprintf("g%d", i),
				"concurrent submit %d got its first generation: %+v", i, tickets[i])
		}
		resultE := sessionE.Wait()
		c.Check(len(resultE.Attempts) == callers, "every concurrent admission settled, got %d", len(resultE.Attempts))
		for _, a := range resultE.Attempts {
			c.Check(a.Outcome.EffectiveExitCode() == 0 && !a.Superseded, "concurrent attempt ran clean: %+v", a)
		}
	})
}

// TestFuzzAttribution covers output attribution: every event belongs to its
// admitted ticket with per-attempt sequencing across both streams, partial
// lines and capped lines behave as in the batch path, late progress stays
// with its own generation, Wait snapshots are independent, and the real go
// tool runs the bundled harmless FuzzEcho through both the controller and
// the unchanged batch path.
func TestFuzzAttribution(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		env := newFuzzScriptEnv(t)
		restore := env.install()
		defer restore()

		// Scenario 1: event identity, sequencing across streams, partial
		// lines flushed at close, engine advice filtered, progress parsed.
		s1Target := env.script("FuzzS1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{
				out("alpha line\n"),
				gateOut("s1-g2", "fuzz: elapsed: 1s, execs: 42 (42/sec), new interesting: 2 (total: 5)\n"),
				gateOut("s1-g3", "    To re-run:\n    go test -run=FuzzS1/abc\n"),
				gateErr("s1-g4", "beta line\n"),
				gateOut("s1-g5", "tail"),
				gateErr("s1-g6", "errtail"),
			},
			Exit: 0,
		})
		rec1 := &eventRecorder{}
		session1 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, rec1.sink)
		s1, err := session1.Submit("s", s1Target)
		c.Check(err == nil, "submit s1: %v", err)
		waitFor(t, "first event", func() bool { return rec1.count() >= 1 })
		env.openGate("s1-g2")
		waitFor(t, "progress event", func() bool { return rec1.count() >= 2 })
		env.openGate("s1-g3") // the re-run advice lines are dropped, not delivered
		env.openGate("s1-g4")
		waitFor(t, "stderr event", func() bool { return rec1.count() >= 3 })
		env.openGate("s1-g5") // an unterminated stdout line is held
		env.openGate("s1-g6") // an unterminated stderr line is held
		waitFor(t, "partials flushed at close", func() bool { return rec1.count() >= 5 })

		// Scenario 1b: an overlong line is force-flushed in capped chunks
		// with the continuation marker, the rest on close.
		maxBuf := gotestrunner.ExportLineWriterMaxBuf
		big1Target := env.script("FuzzBig1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out(strings.Repeat("x", maxBuf+10))},
			Exit:   0,
		})
		big1, err := session1.Submit("big", big1Target)
		c.Check(err == nil, "submit big1: %v", err)

		result1 := session1.Wait()
		c.Check(len(result1.Attempts) == 2, "two attempts, got %d", len(result1.Attempts))
		if len(result1.Attempts) > 0 {
			o := result1.Attempts[0].Outcome
			c.Check(o.Execs == 42 && o.Interesting == 2, "progress was parsed: execs=%d interesting=%d", o.Execs, o.Interesting)
			c.Check(o.EffectiveExitCode() == 0, "clean exit: %+v", o)
		}
		s1Evs := eventsFor(rec1.get(), s1)
		wantS1 := []struct{ stream, text string }{
			{"stdout", "alpha line"},
			{"stdout", "fuzz: elapsed: 1s, execs: 42 (42/sec), new interesting: 2 (total: 5)"},
			{"stderr", "beta line"},
			{"stdout", "tail"},
			{"stderr", "errtail"},
		}
		c.Check(len(s1Evs) == len(wantS1), "s1 delivered %d events, want %d: %+v", len(s1Evs), len(wantS1), s1Evs)
		for i, w := range wantS1 {
			if i >= len(s1Evs) {
				break
			}
			c.Check(s1Evs[i].Stream == w.stream && s1Evs[i].Text == w.text && s1Evs[i].Sequence == uint64(i+1),
				"event %d is {%s %q seq=%d}, want {%s %q seq=%d}",
				i, s1Evs[i].Stream, s1Evs[i].Text, s1Evs[i].Sequence, w.stream, w.text, i+1)
		}
		for _, ev := range s1Evs {
			c.Check(!strings.Contains(ev.Text, "To re-run") && !strings.Contains(ev.Text, "go test -run="),
				"the engine's re-run advice is filtered: %+v", ev)
		}
		bigEvs := eventsFor(rec1.get(), big1)
		c.Check(len(bigEvs) == 2, "the overlong line became two events: %d", len(bigEvs))
		if len(bigEvs) == 2 {
			c.Check(bigEvs[0].Stream == "stdout" && bigEvs[0].Sequence == 1 &&
				bigEvs[0].Text == "(line continued) "+strings.Repeat("x", maxBuf),
				"the capped chunk keeps the continuation marker (len=%d)", len(bigEvs[0].Text))
			c.Check(bigEvs[1].Sequence == 2 && bigEvs[1].Text == strings.Repeat("x", 10),
				"the remainder flushes on close (len=%d)", len(bigEvs[1].Text))
		}

		// Scenario 2: late progress of a replaced generation is drained into
		// its own outcome without being emitted or leaking into the next one.
		m1Target := env.script("FuzzM1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{
				out("m one\n"),
				out("fuzz: elapsed: 1s, execs: 100 (100/sec), new interesting: 1 (total: 2)\n"),
			},
			OnSignal: &fuzzHelperPhase{
				Chunks: []fuzzHelperChunk{
					gateOut("m1-late", "fuzz: elapsed: 9s, execs: 999 (90/sec), new interesting: 7 (total: 8)\n"),
					gate("m1-exit"),
				},
				Exit: 0,
			},
		})
		m2Target := env.script("FuzzM2", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{
				out("m two\n"),
				out("fuzz: elapsed: 1s, execs: 5 (5/sec), new interesting: 0 (total: 1)\n"),
			},
			Exit: 0,
		})
		rec2 := &eventRecorder{}
		session2 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, rec2.sink)
		m1, err := session2.Submit("m", m1Target)
		c.Check(err == nil, "submit m1: %v", err)
		waitFor(t, "m1 delivered two lines", func() bool { return rec2.count() >= 2 })
		m2, err := session2.Submit("m", m2Target)
		c.Check(err == nil, "submit m2: %v", err)
		m1EventsAtSubmit := rec2.count()
		env.openGate("m1-late")
		env.openGate("m1-exit")
		waitFor(t, "m2 started", func() bool { return logHas(env.log, "start FuzzM2") })
		waitFor(t, "m2 delivered two lines", func() bool { return len(eventsFor(rec2.get(), m2)) >= 2 })

		result2 := session2.Wait()
		c.Check(len(result2.Attempts) == 2, "two attempts, got %d", len(result2.Attempts))
		if len(result2.Attempts) == 2 {
			o1 := result2.Attempts[0]
			c.Check(o1.Outcome.Execs == 999 && o1.Outcome.Interesting == 7,
				"m1's late progress stays with m1: execs=%d interesting=%d", o1.Outcome.Execs, o1.Outcome.Interesting)
			o2 := result2.Attempts[1]
			c.Check(o2.Outcome.Execs == 5 && o2.Outcome.Interesting == 0,
				"m2 has only its own progress: execs=%d interesting=%d", o2.Outcome.Execs, o2.Outcome.Interesting)
		}
		evs2 := rec2.get()
		m1Evs := eventsFor(evs2, m1)
		c.Check(len(m1Evs) == 2, "m1 delivered exactly its pre-replacement lines: %+v", m1Evs)
		c.Check(lastEventIndex(evs2, m1) >= 0 && lastEventIndex(evs2, m1) < m1EventsAtSubmit,
			"no m1 event arrived after the replacing Submit returned")
		for _, ev := range evs2 {
			c.Check(!strings.Contains(ev.Text, "execs: 999"), "m1's late progress was never emitted: %+v", ev)
		}
		m2Evs := eventsFor(evs2, m2)
		c.Check(len(m2Evs) == 2 && m2Evs[0].Sequence == 1 && m2Evs[1].Sequence == 2,
			"m2's events sequence from 1: %+v", m2Evs)

		// Scenario 3: a nil sink suppresses live output; the run still works.
		n1Target := env.script("FuzzN1", fuzzHelperScript{
			Chunks: []fuzzHelperChunk{out("n one\n")},
			Exit:   0,
		})
		session3 := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{Jobs: 1}, nil)
		n1, err := session3.Submit("n", n1Target)
		c.Check(err == nil, "submit n1: %v", err)
		result3 := session3.Wait()
		c.Check(len(result3.Attempts) == 1 && result3.Attempts[0].Attempt == n1 &&
			result3.Attempts[0].Outcome.EffectiveExitCode() == 0,
			"a nil-sink session runs fine: %+v", result3.Attempts)

		// Scenario 4: repeated and concurrent Wait calls return equivalent,
		// independent snapshots.
		again := session2.Wait()
		c.Check(reflect.DeepEqual(result2, again), "a repeated Wait is equivalent: %+v vs %+v", result2, again)
		again.Attempts[0].Outcome.Execs = -1
		third := session2.Wait()
		c.Check(third.Attempts[0].Outcome.Execs == 999, "snapshots are detached from caller edits: %d",
			third.Attempts[0].Outcome.Execs)
		var wg sync.WaitGroup
		snaps := make([]gotestrunner.FuzzSessionResult, 4)
		for i := range snaps {
			wg.Add(1)
			go func(i int) {
				defer wg.Done()
				snaps[i] = session2.Wait()
			}(i)
		}
		wg.Wait()
		for i := range snaps {
			c.Check(reflect.DeepEqual(snaps[i], result2), "concurrent Wait %d is equivalent", i)
		}

		// From here on the real go tool runs; the stand-in is restored away.
		restore()
		benignDir, err := filepath.Abs(filepath.Join("..", "..", "task_support", "benign"))
		if err != nil {
			t.Fatal(err)
		}
		if _, err := os.Stat(filepath.Join(benignDir, "echo_test.go")); err != nil {
			t.Fatalf("the bundled benign fixture is missing: %v", err)
		}
		echoTarget := gotestrunner.FuzzTarget{Package: ".", Dir: benignDir, Func: "FuzzEcho", Suite: "Echo"}
		echoCfg := gotestrunner.FuzzRunConfig{Jobs: 1, BuildFlags: []string{"-fuzztime=20x", "-parallel=1"}}

		// Scenario 5: the real go tool fuzzes the bundled harmless FuzzEcho
		// through the controller.
		recReal := &eventRecorder{}
		sessionReal := gotestrunner.StartFuzzSession(context.Background(), echoCfg, recReal.sink)
		echo, err := sessionReal.Submit("echo", echoTarget)
		c.Check(err == nil && echo == gotestrunner.FuzzAttempt{Key: "echo", Generation: 1},
			"echo admitted as generation 1: %+v %v", echo, err)
		resultReal := sessionReal.Wait()
		c.Check(len(resultReal.Attempts) == 1, "one attempt, got %d", len(resultReal.Attempts))
		if len(resultReal.Attempts) == 1 {
			o := resultReal.Attempts[0]
			c.Check(!o.Superseded && !o.Outcome.Skipped && !o.Outcome.Canceled, "echo ran clean: %+v", o)
			c.Check(o.Outcome.EffectiveExitCode() == 0, "echo exit 0: %+v", o.Outcome)
			c.Check(o.Outcome.Execs >= 20, "echo really fuzzed: execs=%d", o.Outcome.Execs)
		}
		realEvs := recReal.get()
		c.Check(len(realEvs) > 0, "the real run delivered events")
		for i, ev := range realEvs {
			c.Check(ev.Attempt == echo && ev.Sequence == uint64(i+1) &&
				(ev.Stream == "stdout" || ev.Stream == "stderr"),
				"real event %d belongs to echo with sequence %d: %+v", i, i+1, ev)
		}

		// Scenario 6: the original batch path is unchanged.
		batch := gotestrunner.RunFuzzTargets(context.Background(), []gotestrunner.FuzzTarget{echoTarget}, echoCfg)
		c.Check(len(batch.Outcomes) == 1 && batch.ExitCode() == 0 && batch.Outcomes[0].Execs >= 20,
			"RunFuzzTargets still runs the benign target: %+v", batch)
	})
}

// Copyright 2026 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

package channelflow_test

import (
	"errors"
	"fmt"
	"go/token"
	"go/types"
	"runtime"
	"sort"
	"strings"
	"testing"

	"github.com/google/go-flow-levee/internal/pkg/channelflow"
	"github.com/google/go-flow-levee/internal/pkg/config"
	"github.com/google/go-flow-levee/internal/pkg/earpointer"
	"github.com/google/go-flow-levee/internal/pkg/fieldpropagator"
	"github.com/google/go-flow-levee/internal/pkg/fieldtags"
	"github.com/google/go-flow-levee/internal/pkg/levee"
	"github.com/google/go-flow-levee/internal/pkg/source"
	"github.com/google/go-flow-levee/internal/pkg/suppression"
	"github.com/google/go-flow-levee/task_support/fixture"
	"github.com/google/go-flow-levee/task_support/taskcheck"
	"golang.org/x/tools/go/analysis"
	"golang.org/x/tools/go/analysis/passes/buildssa"
	"golang.org/x/tools/go/analysis/passes/inspect"
	"golang.org/x/tools/go/ssa"
)

// The expectations in these tests are organized independently from the
// production analyzer: positions and communication schedules below are
// derived by hand from the source text and the declared communication
// abstraction (message passing, FIFO order, capacity, rendezvous, close
// draining, network termination). The production Analyze and Analyzer are
// only used to produce the actual results being checked; unknown
// source-level data conditions are never solved here either.

// wantStep is an expected witness step: actor, action and source line.
type wantStep struct {
	actor  int
	action string
	line   int
}

// wantFinding is an expected finding: source/send/receive/sink lines and
// the expected shortest witness.
type wantFinding struct {
	src, send, recv, sink int
	steps                 []wantStep
}

func buildUnit(t *testing.T, src string) *fixture.Unit {
	t.Helper()
	u, err := fixture.Build(src)
	if err != nil {
		t.Fatalf("fixture.Build: %v", err)
	}
	return u
}

func isSink(f *ssa.Function) bool { return f != nil && f.Name() == "Sink" }

func analyze(t *testing.T, u *fixture.Unit, name string) ([]channelflow.Finding, error) {
	t.Helper()
	fn := u.Pkg.Func(name)
	if fn == nil {
		t.Fatalf("no such function: %s", name)
	}
	return channelflow.Analyze(fn, []ssa.Value{fn.Params[0]}, isSink)
}

func mustAnalyze(t *testing.T, u *fixture.Unit, name string) []channelflow.Finding {
	t.Helper()
	fs, err := analyze(t, u, name)
	if err != nil {
		t.Fatalf("Analyze(%s): unexpected error: %v", name, err)
	}
	return fs
}

func lineOf(u *fixture.Unit, p token.Pos) int { return u.Fset.Position(p).Line }

func checkFindings(c *taskcheck.C, u *fixture.Unit, fn string, got []channelflow.Finding, want []wantFinding) {
	c.Check(len(got) == len(want), "%s: finding count: got %d, want %d (findings: %s)", fn, len(got), len(want), formatFindings(u, got))
	for i := range want {
		if i >= len(got) {
			return
		}
		g, w := got[i], want[i]
		c.Check(lineOf(u, g.Source) == w.src && lineOf(u, g.Send) == w.send && lineOf(u, g.Receive) == w.recv && lineOf(u, g.Sink) == w.sink,
			"%s: finding %d positions: got (src L%d, send L%d, recv L%d, sink L%d), want (L%d, L%d, L%d, L%d)",
			fn, i, lineOf(u, g.Source), lineOf(u, g.Send), lineOf(u, g.Receive), lineOf(u, g.Sink), w.src, w.send, w.recv, w.sink)
		c.Check(len(g.Witness) == len(w.steps), "%s: finding %d witness length: got %d (%v), want %d", fn, i, len(g.Witness), g.Witness, len(w.steps))
		for j, ws := range w.steps {
			if j >= len(g.Witness) {
				break
			}
			gs := g.Witness[j]
			c.Check(gs.Actor == ws.actor && gs.Action == ws.action && lineOf(u, gs.Pos) == ws.line,
				"%s: finding %d witness step %d: got (actor %d, %s, L%d), want (actor %d, %s, L%d)",
				fn, i, j, gs.Actor, gs.Action, lineOf(u, gs.Pos), ws.actor, ws.action, ws.line)
		}
	}
}

func formatFindings(u *fixture.Unit, fs []channelflow.Finding) string {
	var b strings.Builder
	for _, f := range fs {
		fmt.Fprintf(&b, "[src L%d send L%d recv L%d sink L%d]", lineOf(u, f.Source), lineOf(u, f.Send), lineOf(u, f.Receive), lineOf(u, f.Sink))
		for _, s := range f.Witness {
			fmt.Fprintf(&b, " %d:%s@L%d", s.Actor, s.Action, lineOf(u, s.Pos))
		}
		b.WriteString("\n")
	}
	return b.String()
}

const messagesProg = `package fixture

type Secret string

func Sink(s string) {}

func FIFO(s Secret) {
	c := make(chan string, 2)
	c <- "public"
	c <- string(s)
	Sink(<-c)
	Sink(<-c)
}

func Consumed(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	Sink(<-c)
	Sink(<-c)
}

func Drained(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	close(c)
	Sink(<-c)
	Sink(<-c)
}

func Forwarded(s Secret) {
	a := make(chan string, 1)
	b := make(chan string, 1)
	a <- string(s)
	v := <-a
	b <- v
	w := <-b
	Sink(w)
}

func CommaOk(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	close(c)
	v, ok := <-c
	if ok {
		Sink(v)
	}
	w, ok2 := <-c
	if ok2 {
		Sink(w)
	}
}

func Concat(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	v := <-c + "!"
	Sink(v)
}

func DoubleClose(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	close(c)
	Sink(<-c)
	close(c)
	Sink(<-c)
}

func SendOnClosed(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	close(c)
	Sink(<-c)
	c <- string(s)
	Sink(<-c)
}

func Public(s Secret) {
	c := make(chan string, 1)
	c <- "public"
	Sink(<-c)
	Sink(string(s))
}
`

// TestChannelMessages checks message semantics on real SSA: FIFO order,
// message consumption (a received message leaves the channel), draining
// after close, forwarding keeping the first send and final receive,
// receive-ok determined by the communication state, concatenation, and
// schedules terminated by sends on closed channels or repeated closes.
func TestChannelMessages(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		u := buildUnit(t, messagesProg)
		cases := []struct {
			fn   string
			want []wantFinding
		}{
			{"FIFO", []wantFinding{{7, 10, 12, 12, []wantStep{
				{0, "send", 9}, {0, "send", 10}, {0, "receive", 11}, {0, "sink", 11}, {0, "receive", 12}, {0, "sink", 12},
			}}}},
			// The first receive consumes the only message; the second
			// receive blocks forever, so the secret cannot leak twice.
			{"Consumed", []wantFinding{{15, 17, 18, 18, []wantStep{
				{0, "send", 17}, {0, "receive", 18}, {0, "sink", 18},
			}}}},
			// After close the buffered message is drained first; the
			// second receive yields a source-free zero value and false.
			{"Drained", []wantFinding{{22, 24, 26, 26, []wantStep{
				{0, "send", 24}, {0, "close", 25}, {0, "receive", 26}, {0, "sink", 26},
			}}}},
			// Forwarding keeps the first send and the final receive.
			{"Forwarded", []wantFinding{{30, 33, 36, 37, []wantStep{
				{0, "send", 33}, {0, "receive", 34}, {0, "send", 35}, {0, "receive", 36}, {0, "sink", 37},
			}}}},
			// ok is true for the drained message and false after the
			// closed channel is empty, so only the first sink leaks.
			{"CommaOk", []wantFinding{{40, 42, 44, 46, []wantStep{
				{0, "send", 42}, {0, "close", 43}, {0, "receive", 44}, {0, "sink", 46},
			}}}},
			{"Concat", []wantFinding{{54, 56, 57, 58, []wantStep{
				{0, "send", 56}, {0, "receive", 57}, {0, "sink", 58},
			}}}},
			// A repeated close terminates the schedule: nothing after it
			// may be fabricated as a leak.
			{"DoubleClose", []wantFinding{{61, 63, 65, 65, []wantStep{
				{0, "send", 63}, {0, "close", 64}, {0, "receive", 65}, {0, "sink", 65},
			}}}},
			// A send on a closed channel terminates the schedule.
			{"SendOnClosed", []wantFinding{{70, 72, 74, 74, []wantStep{
				{0, "send", 72}, {0, "close", 73}, {0, "receive", 74}, {0, "sink", 74},
			}}}},
			// Safe contrast: the message carries no secret, and the
			// direct sink call is not a channel message path.
			{"Public", nil},
		}
		for _, tc := range cases {
			checkFindings(c, u, tc.fn, mustAnalyze(t, u, tc.fn), tc.want)
		}
	})
}

const schedulesProg = `package fixture

type Secret string

func Sink(s string) {}

func Handshake(s Secret) {
	c := make(chan string)
	go func(c chan string, v string) { c <- v }(c, string(s))
	Sink(<-c)
}

func Blocked(s Secret) {
	c := make(chan string)
	c <- string(s)
	Sink(<-c)
}

func SelectEmpty(s Secret) {
	c := make(chan string, 1)
	select {
	case c <- string(s):
	case v := <-c:
		Sink(v)
	}
}

func SelectBoth(s Secret) {
	c := make(chan string, 2)
	c <- string(s)
	select {
	case v := <-c:
		Sink(v)
	case c <- "x":
	}
}

func Loop(s Secret) {
	c := make(chan string, 1)
	go func(c chan string, v string) {
		for {
			c <- v
		}
	}(c, string(s))
	for {
		Sink(<-c)
	}
}

func Range(s Secret) {
	c := make(chan string, 1)
	go func(c chan string, v string) {
		c <- v
		close(c)
	}(c, string(s))
	for v := range c {
		Sink(v)
	}
}

func MainReturns(s Secret) {
	c := make(chan string)
	go func(c chan string, v string) { c <- v }(c, string(s))
}

func ChildReturns(s Secret) {
	c := make(chan string, 2)
	go func(c chan string, v string) { c <- v }(c, string(s))
	Sink(<-c)
	Sink(<-c)
}

func NilChan(s Secret) {
	var c chan string
	select {
	case c <- string(s):
	case v := <-c:
		Sink(v)
	default:
		Sink("d")
	}
}

func DefaultBlocked(s Secret) {
	c := make(chan string, 1)
	select {
	case v := <-c:
		Sink(v)
	default:
		Sink("d")
	}
	c <- string(s)
	Sink(<-c)
}

func NonBlockingPair(s Secret) {
	c := make(chan string)
	go func(c chan string, v string) {
		select {
		case c <- v:
		default:
		}
	}(c, string(s))
	select {
	case v := <-c:
		Sink(v)
	default:
	}
}

func ParkedPair(s Secret) {
	c := make(chan string)
	go func(c chan string, v string) {
		select {
		case c <- v:
		default:
		}
	}(c, string(s))
	Sink(<-c)
}
`

// TestChannelSchedules checks communication scheduling on real SSA:
// capacity-0 handshakes, blocking, mutually exclusive select cases, back
// edges (loops) explored to all reachable states, deterministic witnesses,
// and network termination rules.
func TestChannelSchedules(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		u := buildUnit(t, schedulesProg)
		cases := []struct {
			fn   string
			want []wantFinding
		}{
			// The capacity-0 handshake records send and receive
			// adjacently, ordered by actor.
			{"Handshake", []wantFinding{{7, 9, 10, 10, []wantStep{
				{0, "spawn", 9}, {0, "receive", 10}, {1, "send", 9}, {0, "sink", 10},
			}}}},
			// A send on an unbuffered channel without a partner blocks:
			// no schedule reaches the sink.
			{"Blocked", nil},
			// Only the ready case of a select may fire; the empty
			// channel receive is not ready, so the secret is never
			// received.
			{"SelectEmpty", nil},
			// Both select cases are ready; the receive branch leaks.
			{"SelectBoth", []wantFinding{{28, 30, 32, 33, []wantStep{
				{0, "send", 30}, {0, "receive", 32}, {0, "sink", 33},
			}}}},
			// Loop back edges: all reachable states are covered without
			// unrolling limits; the shortest leak schedule is kept.
			{"Loop", []wantFinding{{38, 42, 46, 46, []wantStep{
				{0, "spawn", 40}, {1, "send", 42}, {0, "receive", 46}, {0, "sink", 46},
			}}}},
			{"Range", []wantFinding{{50, 53, 56, 57, []wantStep{
				{0, "spawn", 52}, {1, "send", 53}, {0, "receive", 56}, {0, "sink", 57},
			}}}},
			// The entry function's return terminates the whole network.
			{"MainReturns", nil},
			// A child goroutine's return only ends itself; the second
			// receive then blocks forever.
			{"ChildReturns", []wantFinding{{66, 68, 69, 69, []wantStep{
				{0, "spawn", 68}, {1, "send", 68}, {0, "receive", 69}, {0, "sink", 69},
			}}}},
			// Nil channels never communicate, so the default case runs.
			{"NilChan", nil},
			// The default case runs only because no communication is
			// ready; the later send and receive still leak. The sink
			// call in the default case is part of the schedule.
			{"DefaultBlocked", []wantFinding{{84, 92, 93, 93, []wantStep{
				{0, "sink", 90}, {0, "send", 92}, {0, "receive", 93}, {0, "sink", 93},
			}}}},
			// Two non-blocking selects never rendezvous: neither side
			// is parked, so both take their default case.
			{"NonBlockingPair", nil},
			// A parked receiver rendezvous with a non-blocking select
			// send in the goroutine.
			{"ParkedPair", []wantFinding{{111, 115, 119, 119, []wantStep{
				{0, "spawn", 113}, {0, "receive", 119}, {1, "send", 115}, {0, "sink", 119},
			}}}},
		}
		for _, tc := range cases {
			checkFindings(c, u, tc.fn, mustAnalyze(t, u, tc.fn), tc.want)
		}

		// Witnesses are deterministic, and repeated analyses do not
		// share state.
		first := formatFindings(u, mustAnalyze(t, u, "Loop"))
		c.Check(first == formatFindings(u, mustAnalyze(t, u, "Loop")), "Loop: repeated analysis produced a different witness:\n%s", first)
		hs1 := formatFindings(u, mustAnalyze(t, u, "Handshake"))
		_ = mustAnalyze(t, u, "SelectBoth")
		_ = mustAnalyze(t, u, "Blocked")
		hs2 := formatFindings(u, mustAnalyze(t, u, "Handshake"))
		c.Check(hs1 == hs2, "Handshake: analysis result changed after unrelated analyses:\nfirst:\n%s\nsecond:\n%s", hs1, hs2)
	})
}

const errorsProg = `package fixture

type Secret string

func Sink(s string) {}

func helper(v string) {}

var g string

func ThreeChannels(s Secret) {
	a := make(chan string, 1)
	b := make(chan string, 1)
	c := make(chan string, 1)
	a <- string(s)
	Sink(<-a)
	Sink(<-b)
	Sink(<-c)
}

func External(s Secret, c chan string) {
	c <- string(s)
	Sink(<-c)
}

func Deferred(s Secret) {
	c := make(chan string, 1)
	defer close(c)
	c <- string(s)
	Sink(<-c)
}

func UserCall(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	helper(<-c)
}

func Capture(s Secret) {
	c := make(chan string, 1)
	v := string(s)
	go func() { c <- v }()
	Sink(<-c)
}

func TwoGoroutines(s Secret) {
	c := make(chan string, 2)
	go func(c chan string, v string) { c <- v }(c, string(s))
	go func(c chan string) { Sink(<-c) }(c)
	Sink(<-c)
}

func BadCapacity(s Secret) {
	c := make(chan string, 3)
	c <- string(s)
	Sink(<-c)
}

func Heap(s Secret) {
	c := make(chan string, 1)
	g = string(s)
	c <- g
	Sink(<-c)
}
`

// analyzerProg exercises the levee Analyzer integration. The expected
// diagnostics below are derived by hand; see analyzerOnWant (ChannelFlow
// enabled) and analyzerOffWant (disabled, old behavior).
const analyzerProg = `package fixture

type Secret string

func Sink(s string) {}

func Direct(s Secret) {
	Sink(string(s))
}

func FIFO(s Secret) {
	c := make(chan string, 2)
	c <- "public"
	c <- string(s)
	Sink(<-c)
	Sink(<-c)
}

func Drained(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	close(c)
	Sink(<-c)
	Sink(<-c)
}

func Deadlocked(s Secret) {
	c := make(chan string)
	c <- string(s)
	Sink(<-c)
}

func Handshake(s Secret) {
	c := make(chan string)
	go func(c chan string, v string) { c <- v }(c, string(s))
	Sink(<-c)
}

func Suppressed(s Secret) {
	c := make(chan string, 1)
	c <- string(s)
	// levee.DoNotReport
	Sink(<-c)
}

func Mixed(s Secret) {
	c := make(chan string, 1)
	c <- "public"
	Sink(<-c)
	Sink(string(s))
}

func Deferred(s Secret) {
	c := make(chan string, 1)
	defer close(c)
	c <- string(s)
	Sink(<-c)
}
`

// Diagnostic kinds used in the analyzer expectations.
const (
	diagPropagation = "propagation" // "a source has reached a sink"
	diagChannelFlow = "channelflow" // "channel flow analysis: a source may reach a sink ..."
	diagError       = "error"       // "channel flow analysis unavailable ..."
)

// wantDiag is an expected analyzer diagnostic: source line and kind.
type wantDiag struct {
	line int
	kind string
}

func classifyDiag(msg string) string {
	switch {
	case strings.Contains(msg, "channel flow analysis unavailable"):
		return diagError
	case strings.Contains(msg, "channel flow analysis: a source may reach a sink"):
		return diagChannelFlow
	case strings.Contains(msg, "a source has reached a sink"):
		return diagPropagation
	}
	return "unknown: " + msg
}

// runLevee drives the real levee.Analyzer and its required analyzers over
// the package built from src, returning the diagnostics it reports.
func runLevee(t *testing.T, u *fixture.Unit, configPath string) []analysis.Diagnostic {
	t.Helper()
	if err := levee.Analyzer.Flags.Set("config", configPath); err != nil {
		t.Fatalf("setting config flag: %v", err)
	}
	var (
		objFacts []analysis.ObjectFact
		diags    []analysis.Diagnostic
	)
	resultOf := map[*analysis.Analyzer]interface{}{}
	run := func(a *analysis.Analyzer) {
		pass := &analysis.Pass{
			Analyzer:   a,
			Fset:       u.Fset,
			Files:      u.Files,
			Pkg:        u.Types,
			TypesInfo:  u.Info,
			TypesSizes: types.SizesFor("gc", runtime.GOARCH),
			ResultOf:   resultOf,
			// Only the levee analyzer's own diagnostics are relevant
			// here; prerequisite analyzers report informational
			// messages (identified sources, suppressed nodes).
			Report: func(d analysis.Diagnostic) {
				if a == levee.Analyzer {
					diags = append(diags, d)
				}
			},
			ImportObjectFact: func(obj types.Object, fact analysis.Fact) bool { return false },
			ExportObjectFact: func(obj types.Object, fact analysis.Fact) {
				objFacts = append(objFacts, analysis.ObjectFact{Object: obj, Fact: fact})
			},
			AllObjectFacts:    func() []analysis.ObjectFact { return objFacts },
			ImportPackageFact: func(pkg *types.Package, fact analysis.Fact) bool { return false },
			ExportPackageFact: func(fact analysis.Fact) {},
			AllPackageFacts:   func() []analysis.PackageFact { return nil },
		}
		res, err := a.Run(pass)
		if err != nil {
			t.Fatalf("analyzer %s: %v", a.Name, err)
		}
		resultOf[a] = res
	}
	for _, a := range []*analysis.Analyzer{
		inspect.Analyzer,
		buildssa.Analyzer,
		fieldtags.Analyzer,
		fieldpropagator.Analyzer,
		source.Analyzer,
		suppression.Analyzer,
		earpointer.Analyzer,
		levee.Analyzer,
	} {
		run(a)
	}
	return diags
}

func checkDiagnostics(c *taskcheck.C, u *fixture.Unit, mode string, diags []analysis.Diagnostic, want []wantDiag) {
	var got []wantDiag
	for _, d := range diags {
		got = append(got, wantDiag{lineOf(u, d.Pos), classifyDiag(d.Message)})
	}
	sort.Slice(got, func(i, j int) bool {
		if got[i].line != got[j].line {
			return got[i].line < got[j].line
		}
		return got[i].kind < got[j].kind
	})
	c.Check(len(got) == len(want), "%s: diagnostic count: got %d %v, want %d %v", mode, len(got), got, len(want), want)
	for i := range want {
		if i >= len(got) {
			return
		}
		c.Check(got[i] == want[i], "%s: diagnostic %d: got %v, want %v", mode, i, got[i], want[i])
	}
}

// TestChannelAnalyzer checks positioned errors for reachable unsupported
// constructs, the UseEAR/ChannelFlow rejection, and the integration with
// the real levee Analyzer: with ChannelFlow enabled the new findings
// replace the coarse channel diagnostics while ordinary explicit leaks are
// kept; with ChannelFlow disabled the old behavior is unchanged.
func TestChannelAnalyzer(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		u := buildUnit(t, errorsProg)
		for _, tc := range []struct {
			fn   string
			line int
		}{
			{"ThreeChannels", 14},
			{"External", 22},
			{"Deferred", 28},
			{"UserCall", 36},
			{"Capture", 40},
			{"TwoGoroutines", 49},
			{"BadCapacity", 54},
			{"Heap", 61},
		} {
			fs, err := analyze(t, u, tc.fn)
			c.Check(err != nil, "%s: expected a positioned error, got none", tc.fn)
			var cfErr *channelflow.Error
			c.Check(errors.As(err, &cfErr), "%s: error is not a *channelflow.Error: %v", tc.fn, err)
			if cfErr != nil {
				c.Check(lineOf(u, cfErr.Pos) == tc.line, "%s: error at line %d, want line %d (%v)", tc.fn, lineOf(u, cfErr.Pos), tc.line, cfErr)
			}
			c.Check(len(fs) == 0, "%s: error must not be replaced by an empty result, got %v", tc.fn, fs)
		}

		// UseEAR and ChannelFlow cannot be combined.
		c.Check(levee.ValidateEngineConfig(&config.Config{UseEAR: true, ChannelFlow: true}) != nil,
			"UseEAR and ChannelFlow together must be rejected")
		c.Check(levee.ValidateEngineConfig(&config.Config{ChannelFlow: true}) == nil,
			"ChannelFlow alone must be accepted")
		c.Check(levee.ValidateEngineConfig(&config.Config{UseEAR: true}) == nil,
			"UseEAR alone must be accepted")
		c.Check(levee.ValidateEngineConfig(&config.Config{}) == nil,
			"the default configuration must be accepted")

		// Real Analyzer integration. With ChannelFlow enabled, the
		// message findings replace the coarse channel diagnostics while
		// ordinary explicit leaks are kept; disabled, the old behavior
		// is unchanged (including its coarse channel results).
		au := buildUnit(t, analyzerProg)
		checkDiagnostics(c, au, "ChannelFlow on", runLevee(t, au, "testdata/channelflow-on.yaml"), []wantDiag{
			{8, diagPropagation},
			{16, diagChannelFlow},
			{23, diagChannelFlow},
			{36, diagChannelFlow},
			{50, diagPropagation},
			{55, diagError},
			{57, diagPropagation},
		})
		checkDiagnostics(c, au, "ChannelFlow off", runLevee(t, au, "testdata/channelflow-off.yaml"), []wantDiag{
			{8, diagPropagation},
			{15, diagPropagation},
			{16, diagPropagation},
			{23, diagPropagation},
			{24, diagPropagation},
			{30, diagPropagation},
			{50, diagPropagation},
			{57, diagPropagation},
		})
	})
}

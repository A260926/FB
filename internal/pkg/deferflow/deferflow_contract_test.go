// Copyright 2021 Google LLC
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

package deferflow_test

import (
	"go/token"
	"reflect"
	"testing"

	"github.com/google/go-flow-levee/internal/pkg/deferflow"
	"github.com/google/go-flow-levee/task_support/fixture"
	"github.com/google/go-flow-levee/task_support/taskcheck"
	"golang.org/x/tools/go/ssa"
)

func sinkOnly(f *ssa.Function) bool { return f != nil && f.Name() == "Sink" }

// analyzeFirst builds SSA for src and analyzes the named function, treating
// its first parameter (when present) as the tainted root. The analyzed
// functions are never executed.
func analyzeFirst(t *testing.T, src, name string) ([]deferflow.Finding, error) {
	t.Helper()
	u, err := fixture.Build(src)
	if err != nil {
		t.Fatalf("build: %v", err)
	}
	fn := u.Pkg.Func(name)
	if fn == nil {
		t.Fatalf("function %s not found", name)
	}
	var roots []ssa.Value
	if len(fn.Params) > 0 {
		roots = []ssa.Value{fn.Params[0]}
	}
	findings, err := deferflow.Analyze(fn, roots, sinkOnly)
	return findings, err
}

func lineOf(u *fixture.Unit, p token.Pos) int { return u.Fset.Position(p).Line }

func buildUnit(t *testing.T, src string) *fixture.Unit {
	t.Helper()
	u, err := fixture.Build(src)
	if err != nil {
		t.Fatalf("build: %v", err)
	}
	return u
}

func analyzeUnit(u *fixture.Unit, name string) ([]deferflow.Finding, error) {
	fn := u.Pkg.Func(name)
	var roots []ssa.Value
	if len(fn.Params) > 0 {
		roots = []ssa.Value{fn.Params[0]}
	}
	return deferflow.Analyze(fn, roots, sinkOnly)
}

// TestDeferSnapshots covers by-value snapshots saved at registration time
// versus shared variables read at unwind time, including source/exit
// positioning and constant overrides.
func TestDeferSnapshots(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Line numbers are part of the assertions; keep one declaration per
		// line when editing this source.
		src := `package fixture
type Secret string
func Sink(s string) {}
func Snapshot(s Secret) {
	x := string(s)
	defer Sink(x)
	x = "public"
	_ = x
	return
}
func Capture(s Secret) {
	x := string(s)
	defer func() { Sink(x) }()
	x = "public"
	_ = x
}
func Concat(s Secret) {
	x := string(s)
	defer Sink(x + "!")
	x = "public"
}
func ImplicitReturn(s Secret) {
	x := string(s)
	defer Sink(x)
	x = "public"
	_ = x
}
func NoTaint(s Secret) {
	x := "public"
	defer Sink(x)
	_ = x
}
`
		u := buildUnit(t, src)

		snap, err := analyzeUnit(u, "Snapshot")
		c.Check(err == nil, "Snapshot analysis error: %v", err)
		c.Check(len(snap) == 1, "Snapshot: got %d findings, want 1", len(snap))
		if len(snap) == 1 {
			f := snap[0]
			c.Check(f.Source != 0 && f.Defer != 0 && f.Sink != 0 && f.Exit != 0,
				"Snapshot finding has a zero position: %+v", f)
			// source param s (line 4), defer (line 6), sink call (line 6),
			// explicit return (line 9).
			c.Check(lineOf(u, f.Source) == 4, "source line = %d, want 4", lineOf(u, f.Source))
			c.Check(lineOf(u, f.Defer) == 6, "defer line = %d, want 6", lineOf(u, f.Defer))
			c.Check(lineOf(u, f.Sink) == 6, "sink line = %d, want 6", lineOf(u, f.Sink))
			c.Check(lineOf(u, f.Exit) == 9, "exit line = %d, want 9", lineOf(u, f.Exit))
		}

		cap, err := analyzeUnit(u, "Capture")
		c.Check(err == nil, "Capture analysis error: %v", err)
		c.Check(len(cap) == 0, "Capture: got %d findings, want 0 (shared var read at unwind)", len(cap))

		concat, err := analyzeUnit(u, "Concat")
		c.Check(err == nil, "Concat analysis error: %v", err)
		c.Check(len(concat) == 1, "Concat: got %d findings, want 1", len(concat))

		// An implicit return still unwinds the stack and yields a real,
		// nonzero exit position via the block-position fallback.
		implicit, err := analyzeUnit(u, "ImplicitReturn")
		c.Check(err == nil, "ImplicitReturn analysis error: %v", err)
		c.Check(len(implicit) == 1, "ImplicitReturn: got %d findings, want 1", len(implicit))
		if len(implicit) == 1 {
			c.Check(implicit[0].Exit != token.NoPos, "ImplicitReturn exit has no position")
		}

		none, err := analyzeUnit(u, "NoTaint")
		c.Check(err == nil, "NoTaint analysis error: %v", err)
		c.Check(len(none) == 0, "NoTaint: got %d findings, want 0", len(none))
	})
}

// TestDeferOrder covers LIFO unwinding, mutually exclusive branch sequences,
// early returns and explicit panics.
func TestDeferOrder(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		src := `package fixture
type Secret string
func Sink(s string) {}
func OrderSafe(s Secret) {
	x := string(s)
	defer func() { Sink(x) }()
	defer func() { x = "public" }()
}
func OrderBad(s Secret) {
	x := string(s)
	defer func() { x = "public" }()
	defer func() { Sink(x) }()
}
func BranchMutex(s Secret, b bool) {
	x := string(s)
	if b {
		defer func() { Sink(x) }()
		defer func() { x = "public" }()
	} else {
		defer Sink("public")
	}
}
func BranchLeak(s Secret, b bool) {
	x := string(s)
	if b {
		defer Sink(x)
	} else {
		defer Sink("public")
	}
}
func EarlyReturn(s Secret, b bool) {
	x := string(s)
	if b {
		defer Sink(x)
		return
	}
	defer Sink("public")
}
func PanicExit(s Secret) {
	defer Sink(string(s))
	panic(0)
}
`
		u := buildUnit(t, src)

		safe, err := analyzeUnit(u, "OrderSafe")
		c.Check(err == nil, "OrderSafe error: %v", err)
		c.Check(len(safe) == 0, "OrderSafe: got %d findings, want 0", len(safe))

		bad, err := analyzeUnit(u, "OrderBad")
		c.Check(err == nil, "OrderBad error: %v", err)
		c.Check(len(bad) == 1, "OrderBad: got %d findings, want 1", len(bad))

		// The two branches must not be stitched together: the then-branch's
		// cleanup closure cannot affect (or be duplicated onto) the else path.
		mutex, err := analyzeUnit(u, "BranchMutex")
		c.Check(err == nil, "BranchMutex error: %v", err)
		c.Check(len(mutex) == 0, "BranchMutex: got %d findings, want 0", len(mutex))

		leak, err := analyzeUnit(u, "BranchLeak")
		c.Check(err == nil, "BranchLeak error: %v", err)
		c.Check(len(leak) == 1, "BranchLeak: got %d findings, want 1 (one tainted path only)", len(leak))

		early, err := analyzeUnit(u, "EarlyReturn")
		c.Check(err == nil, "EarlyReturn error: %v", err)
		c.Check(len(early) == 1, "EarlyReturn: got %d findings, want 1", len(early))

		panicked, err := analyzeUnit(u, "PanicExit")
		c.Check(err == nil, "PanicExit error: %v", err)
		c.Check(len(panicked) == 1, "PanicExit: got %d findings, want 1", len(panicked))
		if len(panicked) == 1 {
			// The exit position points at the explicit panic (last line).
			c.Check(lineOf(u, panicked[0].Exit) == 41,
				"panic exit line = %d, want 41", lineOf(u, panicked[0].Exit))
			c.Check(lineOf(u, panicked[0].Defer) == 40,
				"panic defer line = %d, want 40", lineOf(u, panicked[0].Defer))
		}
	})
}

// TestDeferLoops covers loop back-edges (zero or repeated registration),
// fixpoint stability, repeated-analysis determinism, cross-function isolation
// and error degradation for unsupported reachable constructs.
func TestDeferLoops(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		src := `package fixture
type Secret string
func Sink(s string) {}
func LoopSnapshots(s Secret, n int) {
	x := string(s)
	for i := 0; i < n; i++ {
		defer Sink(x)
		x = "public"
	}
}
func LoopCells(s Secret, n int) {
	x := string(s)
	for i := 0; i < n; i++ {
		defer func() { Sink(x) }()
	}
	x = "public"
}
`
		u := buildUnit(t, src)

		snapshots, err := analyzeUnit(u, "LoopSnapshots")
		c.Check(err == nil, "LoopSnapshots error: %v", err)
		// Repeated registrations produce one finding per position tuple.
		c.Check(len(snapshots) == 1, "LoopSnapshots: got %d findings, want 1", len(snapshots))

		cells, err := analyzeUnit(u, "LoopCells")
		c.Check(err == nil, "LoopCells error: %v", err)
		c.Check(len(cells) == 0, "LoopCells: got %d findings, want 0", len(cells))

		// Repeated analysis is deterministic and does not leak state between
		// functions or invocations.
		again, err := analyzeUnit(u, "LoopSnapshots")
		c.Check(err == nil, "repeat analysis error: %v", err)
		c.Check(reflect.DeepEqual(again, snapshots), "repeated analysis is not stable")

		other, err := analyzeUnit(u, "LoopCells")
		c.Check(err == nil, "cross-function analysis error: %v", err)
		c.Check(len(other) == 0, "cross-function pollution: got %d findings", len(other))

		// Error degradation: unsupported reachable constructs must surface as
		// positioned errors, never as a silent empty (safe-looking) result.
		unsupported := []struct {
			name string
			src  string
		}{
			{"Goroutine", `package fixture
type Secret string
func Sink(s string) {}
func Goroutine(s Secret) {
	go Sink(string(s))
}
`},
			{"ClosureControlFlow", `package fixture
type Secret string
func Sink(s string) {}
func ClosureControlFlow(s Secret, b bool) {
	x := string(s)
	defer func() { if b { Sink(x) } }()
	_ = x
}
`},
			{"TooManyCaptures", `package fixture
type Secret string
func Sink(s string) {}
func TooManyCaptures(s Secret) {
	a, b, d, e, f := string(s), string(s), string(s), string(s), string(s)
	defer func() { Sink(a); Sink(b); Sink(d); Sink(e); Sink(f) }()
	_ = a; _ = b; _ = d; _ = e; _ = f
}
`},
			{"DynamicDefer", `package fixture
type Secret string
func Sink(s string) {}
func DynamicDefer(s Secret, f func(string)) {
	defer f(string(s))
}
`},
			{"EmptySelect", `package fixture
type Secret string
func Sink(s string) {}
func EmptySelect(s Secret) {
	select {}
}
`},
			{"AliasPointer", `package fixture
type Secret string
func Sink(s string) {}
func take(*string) {}
func AliasPointer(s Secret) {
	x := string(s)
	take(&x)
	defer Sink(x)
}
`},
			{"NonDeferredClosure", `package fixture
type Secret string
func Sink(s string) {}
func NonDeferredClosure(s Secret) {
	x := string(s)
	fn := func() { Sink(x) }
	_ = fn
	x = "public"
}
`},
			{"FieldStore", `package fixture
type Secret string
func Sink(s string) {}
type box struct{ v string }
func FieldStore(s Secret) {
	b := &box{}
	b.v = string(s)
	defer Sink(b.v)
}
`},
			{"ChannelReceive", `package fixture
type Secret string
func Sink(s string) {}
func ChannelReceive(s Secret, ch <-chan string) {
	x := <-ch
	defer Sink(x)
	_ = s
}
`},
		}
		for _, tc := range unsupported {
			findings, err := analyzeFirst(t, tc.src, tc.name)
			c.Check(err != nil, "%s: expected an error for unsupported construct", tc.name)
			c.Check(len(findings) == 0, "%s: unsupported construct produced findings", tc.name)
			pe, ok := err.(*deferflow.PositionError)
			c.Check(ok, "%s: error is %T, want *deferflow.PositionError", tc.name, err)
			if ok {
				c.Check(pe.Pos != token.NoPos, "%s: position error lacks a position", tc.name)
			}
		}
	})
}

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

// Package deferflow implements a function-local static taint analysis that
// tracks taint captured by deferred calls.
//
// The ordinary taint analysis treats a defer statement like any other call:
// it does not account for the fact that a deferred call runs when the
// enclosing function exits, nor for the distinction between arguments that
// are evaluated when the defer is registered (by-value parameters) and
// variables that are read through a closure when the defer actually runs
// (shared, captured variables).
//
// Analyze performs a path-sensitive walk of the SSA control-flow graph that
// maintains an abstract defer stack. At every normal return and every
// explicit panic, the stack is unwound in last-in-first-out order and the
// deferred calls are simulated to determine whether a tainted string reaches
// a sink. The analysis is purely static: it reads SSA constructed from
// in-memory Go source and never executes the analyzed functions.
//
// Termination: loops may register the same defer zero or many times. The
// defer stack is therefore held as a list of segments, and a suffix made of
// two identical segments is widened into a repeated segment instead of being
// unrolled. Snapshots that differ at one registration point stay distinct.
// The abstract state space is finite, so the worklist reaches a fixpoint
// without bounding the number of loop iterations.
//
// Scope: string values and named string types within a single function,
// direct assignments/conversions/concatenation, if/for control flow, early
// returns and explicit panics. At most four string variables may be captured
// by a single deferred closure. Heap object fields, aliased pointer
// parameters, goroutines, recover, and interprocedural expansion of arbitrary
// user functions are out of scope; unsupported reachable constructs are
// reported as errors rather than silently treated as safe.
package deferflow

import (
	"fmt"
	"go/token"
	"go/types"
	"sort"
	"strings"

	"golang.org/x/tools/go/ssa"
)

// Finding describes one flow of a tainted source into a sink through a
// deferred call. All positions are token.Pos values:
//
//   - Source points at the definition where the taint originated,
//   - Defer points at the defer statement that registered the call,
//   - Sink points at the sink call that actually receives the taint,
//   - Exit points at the return or panic at which the defer stack unwinds.
type Finding struct {
	Source token.Pos
	Defer  token.Pos
	Sink   token.Pos
	Exit   token.Pos
}

// PositionError is returned when the analysis encounters a reachable
// construct that it does not support. It carries the position of the
// offending construct so callers can report it precisely.
type PositionError struct {
	Pos  token.Pos
	Fset *token.FileSet
	Msg  string
}

func (e *PositionError) Error() string {
	if e.Fset != nil && e.Pos != token.NoPos {
		return fmt.Sprintf("%s: %s", e.Fset.Position(e.Pos), e.Msg)
	}
	return e.Msg
}

// maxCapturedStrings is the maximum number of string variables a single
// deferred closure may capture.
const maxCapturedStrings = 4

// Analyze inspects fn for tainted strings that reach sinks through deferred
// calls. roots are the string values (or named-string-typed values, such as a
// Secret parameter) that carry taint at their definition site. isSink
// classifies callee functions as sinks.
//
// The analysis never executes fn or any of its callees. An error is returned
// for unsupported reachable constructs; an empty result with a nil error
// means no deferred taint flow was found.
func Analyze(fn *ssa.Function, roots []ssa.Value, isSink func(*ssa.Function) bool) ([]Finding, error) {
	if fn == nil {
		return nil, fmt.Errorf("deferflow: nil function")
	}
	if len(fn.Blocks) == 0 {
		// External or not-yet-built functions have no body: nothing to analyze.
		return nil, nil
	}
	a := &analysis{
		fn:           fn,
		fset:         fn.Prog.Fset,
		isSink:       isSink,
		tainted:      map[ssa.Value]bool{},
		cellAllocs:   map[*ssa.Alloc]bool{},
		cellMayTaint: map[*ssa.Alloc]bool{},
		models:       map[*ssa.Function]*closureModel{},
		seedCells:    map[*ssa.Alloc]token.Pos{},
		findings:     map[Finding]bool{},
		blockStates:  map[*ssa.BasicBlock][]flowState{},
	}
	a.collectCells()
	a.collectSeedCells(roots)
	if err := a.validate(); err != nil {
		return nil, err
	}
	a.computeMayTaint(roots)
	if err := a.solve(); err != nil {
		return nil, err
	}
	return a.collectFindings(), nil
}

// collectSeedCells records roots that are themselves tracked allocations, so
// a source-typed local is treated as tainted from the function entry.
func (a *analysis) collectSeedCells(roots []ssa.Value) {
	for _, r := range roots {
		if alloc, ok := r.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
			a.seedCells[alloc] = alloc.Pos()
			a.cellMayTaint[alloc] = true
		}
	}
}

// reachableBlocks returns the blocks reachable from the entry block along
// the SSA successor edges. Integer conditions are not solved: every static
// successor edge is considered reachable.
func (a *analysis) reachableBlocks() map[*ssa.BasicBlock]bool {
	seen := map[*ssa.BasicBlock]bool{}
	stack := []*ssa.BasicBlock{a.fn.Blocks[0]}
	for len(stack) > 0 {
		b := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		if seen[b] {
			continue
		}
		seen[b] = true
		stack = append(stack, b.Succs...)
	}
	return seen
}

// validate rejects reachable constructs the analysis does not model. An
// unsupported construct must surface as a positioned error rather than being
// mistaken for a safe (finding-free) result.
func (a *analysis) validate() error {
	reachable := a.reachableBlocks()

	// Closures that are deferred get validated when their frame is built; any
	// other closure capturing a tracked cell cannot be modeled.
	deferredClosures := map[*ssa.MakeClosure]bool{}
	for b := range reachable {
		for _, instr := range b.Instrs {
			if d, ok := instr.(*ssa.Defer); ok {
				if mc, ok := d.Call.Value.(*ssa.MakeClosure); ok {
					deferredClosures[mc] = true
				}
			}
		}
	}

	for b := range reachable {
		term := b.Instrs[len(b.Instrs)-1]
		switch term.(type) {
		case *ssa.Return, *ssa.Panic, *ssa.Jump, *ssa.If:
		default:
			return a.errorf(term.Pos(), "unsupported control-flow construct %T", term)
		}

		for _, instr := range b.Instrs {
			if err := a.validateInstr(instr, deferredClosures); err != nil {
				return err
			}
		}
	}
	return nil
}

// validateInstr classifies a single reachable instruction.
func (a *analysis) validateInstr(instr ssa.Instruction, deferredClosures map[*ssa.MakeClosure]bool) error {
	switch t := instr.(type) {
	case *ssa.Go:
		return a.errorf(t.Pos(), "unsupported goroutine: concurrent deferred-flow analysis is not supported")

	case *ssa.Select:
		return a.errorf(t.Pos(), "unsupported select statement: concurrent deferred-flow analysis is not supported")

	case *ssa.Send:
		if isStringType(t.X.Type()) {
			return a.errorf(t.Pos(), "unsupported channel send of a string: concurrent deferred-flow analysis is not supported")
		}

	case *ssa.UnOp:
		if t.Op == token.ARROW && isStringType(t.Type()) {
			return a.errorf(t.Pos(), "unsupported channel receive of a string: concurrent deferred-flow analysis is not supported")
		}

	case *ssa.Store:
		if isStringType(t.Val.Type()) {
			if alloc, ok := t.Addr.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				return nil // ordinary assignment to a tracked local cell
			}
			return a.errorf(t.Pos(), "unsupported string store: heap object fields and globals are not supported")
		}

	case *ssa.MapUpdate:
		if isStringType(t.Value.Type()) {
			return a.errorf(t.Pos(), "unsupported map update of a string: heap object fields are not supported")
		}

	case *ssa.Field, *ssa.FieldAddr, *ssa.Index, *ssa.IndexAddr, *ssa.Lookup:
		if v, ok := instr.(ssa.Value); ok && isStringType(v.Type()) {
			return a.errorf(instr.Pos(), "unsupported heap or collection string access %T", instr)
		}

	case *ssa.MakeClosure:
		if deferredClosures[t] {
			return nil
		}
		for _, binding := range t.Bindings {
			if alloc, ok := binding.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				return a.errorf(a.closurePos(t), "unsupported non-deferred closure capturing a string variable")
			}
		}

	case *ssa.Call, *ssa.Defer:
		// Passing the address of a tracked cell to a function aliases the
		// captured variable; alias-pointer parameters are out of scope.
		var args []ssa.Value
		switch c := instr.(type) {
		case *ssa.Call:
			args = c.Call.Args
		case *ssa.Defer:
			args = c.Call.Args
		}
		for _, arg := range args {
			if a.isCellAlias(arg) {
				return a.errorf(instr.Pos(), "unsupported aliased pointer parameter to a string variable")
			}
		}
	}
	return nil
}

// isCellAlias reports whether v denotes the address of a tracked string cell,
// either directly (an Alloc) or through an explicit address-of operation.
func (a *analysis) isCellAlias(v ssa.Value) bool {
	if alloc, ok := v.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
		return true
	}
	if u, ok := v.(*ssa.UnOp); ok && u.Op == token.AND {
		if alloc, ok := u.X.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
			return true
		}
	}
	return false
}

// analysis holds the working data for one Analyze invocation. It must not be
// reused across functions.
type analysis struct {
	fn     *ssa.Function
	fset   *token.FileSet
	isSink func(*ssa.Function) bool

	// tainted is a flow-insensitive over-approximation of the string SSA
	// values that may derive taint from a root.
	tainted map[ssa.Value]bool

	// cellAllocs is the fixed set of string-typed allocations that back
	// local variables (and closure capture cells).
	cellAllocs map[*ssa.Alloc]bool

	// cellMayTaint records cells that may hold a tainted value according to
	// the flow-insensitive may analysis.
	cellMayTaint map[*ssa.Alloc]bool

	// models caches the parsed shape of deferred function literals.
	models map[*ssa.Function]*closureModel

	// seedCells holds cells that are themselves roots (a source-typed local
	// allocation), tainted from the function entry.
	seedCells map[*ssa.Alloc]token.Pos

	findings map[Finding]bool

	// blockStates collects the distinct abstract states that reach each block.
	blockStates map[*ssa.BasicBlock][]flowState
}

// flowState is the abstract state propagated along CFG edges: the abstract
// defer stack registered so far and the taint state of the captured string
// cells.
type flowState struct {
	// segments holds the defer stack from bottom to top. A repeated segment
	// stands for one or more executions of the same frame sequence.
	segments []deferSegment
	cells    map[*ssa.Alloc]bool
	origins  map[*ssa.Alloc]token.Pos
}

func (s flowState) clone() flowState {
	segments := make([]deferSegment, len(s.segments))
	copy(segments, s.segments)
	cells := make(map[*ssa.Alloc]bool, len(s.cells))
	for k, v := range s.cells {
		cells[k] = v
	}
	origins := make(map[*ssa.Alloc]token.Pos, len(s.origins))
	for k, v := range s.origins {
		origins[k] = v
	}
	return flowState{segments: segments, cells: cells, origins: origins}
}

// equalStates reports whether two abstract states are indistinguishable,
// which is what guarantees fixpoint termination on loops.
func (a *analysis) equalStates(x, y flowState) bool {
	if len(x.segments) != len(y.segments) {
		return false
	}
	for i := range x.segments {
		if !x.segments[i].equal(y.segments[i]) {
			return false
		}
	}
	for alloc := range a.cellAllocs {
		if x.cells[alloc] != y.cells[alloc] || x.origins[alloc] != y.origins[alloc] {
			return false
		}
	}
	return true
}

func (a *analysis) errorf(pos token.Pos, format string, args ...interface{}) error {
	return &PositionError{
		Pos:  pos,
		Fset: a.fset,
		Msg:  fmt.Sprintf(format, args...),
	}
}

// collectCells finds every string-typed allocation in the function. In SSA,
// an address-taken local variable such as a closure-captured string is an
// Alloc of pointer-to-string; loads and stores go through that cell.
func (a *analysis) collectCells() {
	for _, b := range a.fn.Blocks {
		for _, instr := range b.Instrs {
			alloc, ok := instr.(*ssa.Alloc)
			if !ok {
				continue
			}
			if ptr, ok := alloc.Type().(*types.Pointer); ok && isStringType(ptr.Elem()) {
				a.cellAllocs[alloc] = true
			}
		}
	}
}

// computeMayTaint computes the set of string SSA values that may carry taint
// from any root, together with the cells that may hold a tainted value. It is
// flow-insensitive: precision about when a shared variable holds which value
// is recovered separately by the path-sensitive cell state.
func (a *analysis) computeMayTaint(roots []ssa.Value) {
	for _, r := range roots {
		if r != nil {
			a.tainted[r] = true
		}
	}
	for changed := true; changed; {
		changed = false
		for _, b := range a.fn.Blocks {
			for _, instr := range b.Instrs {
				if st, ok := instr.(*ssa.Store); ok {
					if alloc, ok := st.Addr.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
						if a.tainted[st.Val] && !a.cellMayTaint[alloc] {
							a.cellMayTaint[alloc] = true
							changed = true
						}
					}
					continue
				}
				v, ok := instr.(ssa.Value)
				if !ok || !isStringType(v.Type()) || a.tainted[v] {
					continue
				}
				if a.derivesTaint(v) {
					a.tainted[v] = true
					changed = true
				}
			}
		}
	}
}

// derivesTaint reports whether v's string value may be tainted given the
// taint set accumulated so far.
func (a *analysis) derivesTaint(v ssa.Value) bool {
	switch t := v.(type) {
	case *ssa.ChangeType:
		return a.tainted[t.X]
	case *ssa.Convert:
		return a.tainted[t.X]
	case *ssa.MakeInterface:
		return a.tainted[t.X]

	case *ssa.BinOp:
		// The only binary operation on strings is concatenation (token.ADD).
		return a.tainted[t.X] || a.tainted[t.Y]

	case *ssa.Phi:
		for _, edge := range t.Edges {
			if a.tainted[edge] {
				return true
			}
		}
		return false

	case *ssa.UnOp:
		// A load from a tracked cell observes taint only if some store may
		// have placed a tainted value into that cell.
		if t.Op == token.MUL {
			if alloc, ok := t.X.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				return a.cellMayTaint[alloc]
			}
			return a.tainted[t.X]
		}
		return false

	case *ssa.Call:
		// String-returning calls are treated conservatively: the result is
		// tainted when any string argument is tainted. Defer expansion of
		// arbitrary user functions remains out of scope.
		for _, arg := range t.Call.Args {
			if isStringType(arg.Type()) && a.tainted[arg] {
				return true
			}
		}
		return false
	}
	return false
}

// solve runs the worklist fixpoint over the CFG and abstract defer stacks.
func (a *analysis) solve() error {
	type workItem struct {
		block *ssa.BasicBlock
		state flowState
	}
	initial := flowState{cells: map[*ssa.Alloc]bool{}, origins: map[*ssa.Alloc]token.Pos{}}
	for alloc, pos := range a.seedCells {
		initial.cells[alloc] = true
		initial.origins[alloc] = pos
	}
	queue := []workItem{{block: a.fn.Blocks[0], state: initial}}

	for len(queue) > 0 {
		item := queue[0]
		queue = queue[1:]

		state, err := a.analyzeBlock(item.block, item.state)
		if err != nil {
			return err
		}
		if state == nil {
			// The block ended at an exit: its defer stack was unwound.
			continue
		}
		for _, succ := range item.block.Succs {
			if !a.merge(succ, *state) {
				continue
			}
			queue = append(queue, workItem{block: succ, state: state.clone()})
		}
	}
	return nil
}

// merge records state at the entry of b. It reports whether the state is new
// for that block, in which case the block must be (re)analyzed.
func (a *analysis) merge(b *ssa.BasicBlock, state flowState) bool {
	for _, existing := range a.blockStates[b] {
		if a.equalStates(existing, state) {
			return false
		}
	}
	a.blockStates[b] = append(a.blockStates[b], state.clone())
	return true
}

// analyzeBlock processes one block under the incoming abstract state. It
// returns the outgoing state, or nil when the block terminates at a return or
// panic (the defer stack has already been unwound).
func (a *analysis) analyzeBlock(b *ssa.BasicBlock, in flowState) (*flowState, error) {
	state := in.clone()
	for _, instr := range b.Instrs {
		switch t := instr.(type) {
		case *ssa.Defer:
			if err := a.registerDefer(t, &state); err != nil {
				return nil, err
			}

		case *ssa.Store:
			if alloc, ok := t.Addr.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				tainted, origin := a.evalOuter(t.Val, state)
				state.cells[alloc] = tainted
				state.origins[alloc] = origin
			}

		case *ssa.Go:
			// Goroutines are out of scope. Their interaction with captured
			// cells cannot be analyzed, so silence would be unsound.
			return nil, a.errorf(t.Pos(), "unsupported goroutine: concurrent deferred-flow analysis is not supported")

		case *ssa.Select:
			// Channel selects (including a blocking select{}) involve
			// concurrency the analysis does not model.
			return nil, a.errorf(t.Pos(), "unsupported select statement: concurrent deferred-flow analysis is not supported")

		case *ssa.RunDefers, *ssa.Jump, *ssa.If, *ssa.Return, *ssa.Panic:
			// RunDefers and terminators carry no state effect of their own;
			// exits are handled at block termination.
		}
	}

	switch term := b.Instrs[len(b.Instrs)-1].(type) {
	case *ssa.Return:
		a.unwind(state, a.exitPos(b, term))
		return nil, nil
	case *ssa.Panic:
		a.unwind(state, a.exitPos(b, term))
		return nil, nil
	case *ssa.Jump, *ssa.If:
		return &state, nil
	default:
		return nil, a.errorf(b.Instrs[len(b.Instrs)-1].Pos(),
			"unsupported control-flow construct %T", term)
	}
}

// exitPos returns the position of an exit. An explicit return or panic has
// its own position; a synthetic terminator (implicit return) falls back to
// the block's last instruction with a real position, then to the function.
func (a *analysis) exitPos(b *ssa.BasicBlock, term ssa.Instruction) token.Pos {
	if term.Pos() != token.NoPos {
		return term.Pos()
	}
	for i := len(b.Instrs) - 1; i >= 0; i-- {
		if p := b.Instrs[i].Pos(); p != token.NoPos {
			return p
		}
	}
	return a.fn.Pos()
}

// closurePos returns a usable source position for a closure. MakeClosure has
// no position of its own, so the underlying function literal's position is
// used instead.
func (a *analysis) closurePos(mc *ssa.MakeClosure) token.Pos {
	if mc.Pos() != token.NoPos {
		return mc.Pos()
	}
	if fn, ok := mc.Fn.(*ssa.Function); ok && fn.Pos() != token.NoPos {
		return fn.Pos()
	}
	return a.fn.Pos()
}

// registerDefer parses one defer instruction and pushes it onto the abstract
// stack, widening repeated segments so loop back-edges cannot grow the stack
// without bound.
func (a *analysis) registerDefer(d *ssa.Defer, state *flowState) error {
	entry, err := a.buildEntry(d, state)
	if err != nil {
		return err
	}
	state.segments = pushFrame(state.segments, entry)
	return nil
}

// pushFrame appends a frame and keeps the abstract stack finite. Two
// widenings are applied:
//
//   - an adjacent pair of segments with identical frames becomes one repeated
//     segment (the period-1 case), and
//   - if the new frame matches an earlier segment, the whole span between the
//     two occurrences is widened into one repeated segment covering every
//     frame configuration seen in that span.
//
// Frames are drawn from a finite universe (registration point times finite
// snapshot configuration), so repeated occurrences always trigger widening
// and loop back-edges cannot grow the stack without bound. Distinct snapshots
// at the same registration point remain distinct frames and are never mixed.
func pushFrame(segments []deferSegment, frame deferEntry) []deferSegment {
	grown := append(segments, deferSegment{frames: []deferEntry{frame}})

	// Period-1 collapse, including absorption into an already repeated segment.
	for n := len(grown); n >= 2; n-- {
		if grown[n-2].sameFrames(grown[n-1]) {
			merged := deferSegment{frames: grown[n-2].frames, repeated: true}
			return append(append([]deferSegment{}, grown[:n-2]...), merged)
		}
	}

	// Absorption: if a preceding repeated segment already contains this
	// frame, the new singleton adds no information and is dropped.
	for j := len(grown) - 2; j >= 0; j-- {
		if grown[j].repeated && grown[j].contains(frame) {
			return append([]deferSegment{}, grown[:len(grown)-1]...)
		}
	}

	// General widening: locate an earlier singleton segment with the same
	// frame content and collapse the whole span between the occurrences.
	top := grown[len(grown)-1]
	for j := len(grown) - 2; j >= 0; j-- {
		if !grown[j].sameFrames(top) {
			continue
		}
		span := append([]deferSegment{}, grown[j:]...)
		return append(append([]deferSegment{}, grown[:j]...), widenSpan(span))
	}
	return grown
}

// widenSpan turns the frames occurring in one span into a single repeated
// segment. The frame set is deduplicated and ordered canonically.
func widenSpan(span []deferSegment) deferSegment {
	var frames []deferEntry
	for _, seg := range span {
		for _, f := range seg.frames {
			duplicate := false
			for _, existing := range frames {
				if existing.equal(f) {
					duplicate = true
					break
				}
			}
			if !duplicate {
				frames = append(frames, f)
			}
		}
	}
	sort.Slice(frames, func(i, j int) bool {
		if frames[i].deferPos != frames[j].deferPos {
			return frames[i].deferPos < frames[j].deferPos
		}
		return frames[i].sinkPos < frames[j].sinkPos
	})
	return deferSegment{frames: frames, repeated: true}
}

// unwind simulates the deferred calls of one exit path in LIFO order and
// records every tainted string that reaches a sink.
func (a *analysis) unwind(in flowState, exit token.Pos) {
	cells := make(map[*ssa.Alloc]bool, len(in.cells))
	for k, v := range in.cells {
		cells[k] = v
	}
	origins := make(map[*ssa.Alloc]token.Pos, len(in.origins))
	for k, v := range in.origins {
		origins[k] = v
	}

	for i := len(in.segments) - 1; i >= 0; i-- {
		seg := in.segments[i]
		if !seg.repeated {
			a.runSegmentOnce(seg, cells, origins, exit)
			continue
		}
		// A repeated segment runs one or more times. Its effects on the
		// finite cell state must reach a fixpoint; the seen set also breaks
		// any state cycle, since findings over a cycle repeat themselves.
		seen := map[string]bool{}
		for {
			snap := snapshotCells(a.cellAllocs, cells, origins)
			if seen[snap] {
				break
			}
			seen[snap] = true
			a.runSegmentOnce(seg, cells, origins, exit)
		}
	}
}

// snapshotCells renders the cell state as a comparable string for fixpoint
// detection. Allocations are visited in a deterministic order because map
// iteration order is randomized.
func snapshotCells(allocs map[*ssa.Alloc]bool, cells map[*ssa.Alloc]bool, origins map[*ssa.Alloc]token.Pos) string {
	ordered := make([]*ssa.Alloc, 0, len(allocs))
	for alloc := range allocs {
		ordered = append(ordered, alloc)
	}
	sort.Slice(ordered, func(i, j int) bool { return ordered[i].Pos() < ordered[j].Pos() })

	var b strings.Builder
	for _, alloc := range ordered {
		if cells[alloc] {
			b.WriteByte('1')
		} else {
			b.WriteByte('0')
		}
		fmt.Fprintf(&b, ":%d;", origins[alloc])
	}
	return b.String()
}

// runSegmentOnce runs the frames of one segment in LIFO order.
func (a *analysis) runSegmentOnce(seg deferSegment, cells map[*ssa.Alloc]bool, origins map[*ssa.Alloc]token.Pos, exit token.Pos) {
	for j := len(seg.frames) - 1; j >= 0; j-- {
		entry := seg.frames[j]
		switch entry.kind {
		case entryNoop:
			continue
		case entryDirectSink:
			for k := range entry.args {
				if entry.argTaint[k] {
					a.emit(entry.argOrigin[k], entry.deferPos, entry.sinkPos, exit)
				}
			}
		case entryClosure:
			a.runClosure(entry, cells, origins, exit)
		}
	}
}

// emit records a finding, deduplicating identical position tuples.
func (a *analysis) emit(source, deferPos, sink, exit token.Pos) {
	if source == token.NoPos {
		// Fall back to the first tainted definition so the finding remains
		// attributable even if origin tracking loses a precise position.
		source = a.fallbackOrigin()
	}
	a.findings[Finding{Source: source, Defer: deferPos, Sink: sink, Exit: exit}] = true
}

func (a *analysis) fallbackOrigin() token.Pos {
	for _, b := range a.fn.Blocks {
		for _, instr := range b.Instrs {
			if v, ok := instr.(ssa.Value); ok && a.tainted[v] && v.Pos() != token.NoPos {
				return v.Pos()
			}
		}
	}
	return a.fn.Pos()
}

// collectFindings returns the deduplicated findings in a stable order.
func (a *analysis) collectFindings() []Finding {
	out := make([]Finding, 0, len(a.findings))
	for f := range a.findings {
		out = append(out, f)
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Source != out[j].Source {
			return out[i].Source < out[j].Source
		}
		if out[i].Defer != out[j].Defer {
			return out[i].Defer < out[j].Defer
		}
		if out[i].Sink != out[j].Sink {
			return out[i].Sink < out[j].Sink
		}
		return out[i].Exit < out[j].Exit
	})
	return out
}

// evalOuter resolves the taint (and its origin position) of a string SSA
// value in the outer function under the current abstract state.
func (a *analysis) evalOuter(v ssa.Value, state flowState) (bool, token.Pos) {
	if v == nil {
		return false, token.NoPos
	}
	switch t := v.(type) {
	case *ssa.Const:
		return false, token.NoPos

	case *ssa.Parameter:
		if a.tainted[t] {
			return true, t.Pos()
		}
		return false, token.NoPos

	case *ssa.UnOp:
		if t.Op == token.MUL {
			if alloc, ok := t.X.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				return state.cells[alloc], state.origins[alloc]
			}
		}
		return a.tainted[t], a.outerOrigin(t)

	case *ssa.ChangeType:
		return a.evalOuter(t.X, state)
	case *ssa.Convert:
		return a.evalOuter(t.X, state)
	case *ssa.MakeInterface:
		return a.evalOuter(t.X, state)

	case *ssa.BinOp:
		if tainted, origin := a.evalOuter(t.X, state); tainted {
			return true, origin
		}
		return a.evalOuter(t.Y, state)

	case *ssa.Phi:
		// The phi merges incoming values; consider every edge so that a
		// tainted predecessor is observed on paths where it is taken.
		for _, edge := range t.Edges {
			if tainted, origin := a.evalOuter(edge, state); tainted {
				return true, origin
			}
		}
		return false, token.NoPos
	}
	if a.tainted[v] {
		return true, a.outerOrigin(v)
	}
	return false, token.NoPos
}

// outerOrigin locates the definition responsible for taint on an outer SSA
// value, following structural taint edges back to their source.
func (a *analysis) outerOrigin(v ssa.Value) token.Pos {
	if v == nil {
		return token.NoPos
	}
	switch t := v.(type) {
	case *ssa.ChangeType:
		if a.tainted[t.X] {
			return a.outerOrigin(t.X)
		}
	case *ssa.Convert:
		if a.tainted[t.X] {
			return a.outerOrigin(t.X)
		}
	case *ssa.MakeInterface:
		if a.tainted[t.X] {
			return a.outerOrigin(t.X)
		}
	case *ssa.BinOp:
		if a.tainted[t.X] {
			return a.outerOrigin(t.X)
		}
		if a.tainted[t.Y] {
			return a.outerOrigin(t.Y)
		}
	case *ssa.Phi:
		for _, edge := range t.Edges {
			if a.tainted[edge] {
				return a.outerOrigin(edge)
			}
		}
	case *ssa.UnOp:
		if t.Op == token.MUL {
			if alloc, ok := t.X.(*ssa.Alloc); ok && a.cellAllocs[alloc] {
				return alloc.Pos()
			}
		}
	}
	if a.tainted[v] {
		return v.Pos()
	}
	return token.NoPos
}

// isStringType reports whether t's underlying type is the string basic type,
// including named types such as `type Secret string`.
func isStringType(t types.Type) bool {
	b, ok := t.Underlying().(*types.Basic)
	return ok && (b.Info()&types.IsString) != 0
}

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

package deferflow

import (
	"go/token"
	"go/types"

	"golang.org/x/tools/go/ssa"
)

type entryKind int

const (
	// entryNoop is a deferred call the analysis cannot expand but which must
	// still occupy a stack slot so LIFO ordering is preserved.
	entryNoop entryKind = iota
	// entryDirectSink is a deferred call whose static callee is a configured
	// sink; its arguments were evaluated at registration time.
	entryDirectSink
	// entryClosure is a deferred function literal whose body is simulated at
	// unwind time.
	entryClosure
)

// deferEntry is one frame of the abstract defer stack. Every piece of
// registration-time information (snapshot taint, saved origins) is captured
// in the frame, so a frame registered at the same source point but under a
// different state compares unequal and never gets mixed with another one.
type deferEntry struct {
	kind     entryKind
	deferPos token.Pos

	// entryDirectSink
	sinkFn  *ssa.Function
	sinkPos token.Pos
	// args is retained only for frame comparison; taint and origin below are
	// the registration-time snapshots actually used at unwind time.
	args      []ssa.Value
	argTaint  []bool
	argOrigin []token.Pos

	// entryClosure
	model *closureModel
	// By-value parameter taint, evaluated when the defer was registered.
	paramTaint  []bool
	paramOrigin []token.Pos
}

// equal reports whether two frames describe the same registration with the
// same saved snapshots. The closure identity, positions and the taint of
// saved parameters are part of the snapshot, so repeated registrations at the
// same source point with different snapshots remain distinct.
func (e deferEntry) equal(o deferEntry) bool {
	if e.kind != o.kind || e.deferPos != o.deferPos || e.sinkPos != o.sinkPos || e.sinkFn != o.sinkFn {
		return false
	}
	switch e.kind {
	case entryDirectSink:
		if len(e.args) != len(o.args) || len(e.argTaint) != len(o.argTaint) {
			return false
		}
		for i := range e.args {
			if e.args[i] != o.args[i] {
				return false
			}
		}
		for i := range e.argTaint {
			if e.argTaint[i] != o.argTaint[i] || e.argOrigin[i] != o.argOrigin[i] {
				return false
			}
		}
	case entryClosure:
		if e.model != o.model || len(e.paramTaint) != len(o.paramTaint) {
			return false
		}
		for i := range e.paramTaint {
			if e.paramTaint[i] != o.paramTaint[i] || e.paramOrigin[i] != o.paramOrigin[i] {
				return false
			}
		}
	}
	return true
}

// deferSegment is one run of consecutive frames. When repeated is true the
// segment abstracts one or more executions of the same frame sequence, which
// is what keeps loop back-edges from growing the stack indefinitely.
type deferSegment struct {
	frames   []deferEntry
	repeated bool
}

func (s deferSegment) equal(o deferSegment) bool {
	if s.repeated != o.repeated || len(s.frames) != len(o.frames) {
		return false
	}
	for i := range s.frames {
		if !s.frames[i].equal(o.frames[i]) {
			return false
		}
	}
	return true
}

// sameFrames compares frame contents while ignoring the repetition marker.
func (s deferSegment) sameFrames(o deferSegment) bool {
	if len(s.frames) != len(o.frames) {
		return false
	}
	for i := range s.frames {
		if !s.frames[i].equal(o.frames[i]) {
			return false
		}
	}
	return true
}

// contains reports whether the segment holds a frame equal to f.
func (s deferSegment) contains(f deferEntry) bool {
	for _, existing := range s.frames {
		if existing.equal(f) {
			return true
		}
	}
	return false
}

// closureStep is one source-ordered operation inside a supported function
// literal: either a string assignment to a captured cell or a sink call.
type closureStep struct {
	pos token.Pos

	// assignment
	isStore bool
	alloc   *ssa.Alloc
	val     ssa.Value

	// sink call
	isSinkCall bool
	sinkFn     *ssa.Function
	args       []ssa.Value
}

// closureModel is the parsed, validated shape of a deferred function literal.
type closureModel struct {
	fn    *ssa.Function
	steps []closureStep
	// cellForFreeVar maps each string free variable to the outer allocation
	// it references.
	cellForFreeVar map[*ssa.FreeVar]*ssa.Alloc
}

// buildEntry parses one defer instruction and constructs its stack frame,
// evaluating every by-value snapshot against the current abstract state.
func (a *analysis) buildEntry(d *ssa.Defer, state *flowState) (deferEntry, error) {
	callee := d.Call.StaticCallee()
	if callee == nil {
		return deferEntry{}, a.errorf(d.Pos(), "unsupported dynamic deferred call target")
	}

	if mc, ok := d.Call.Value.(*ssa.MakeClosure); ok {
		model, err := a.parseClosure(d, mc)
		if err != nil {
			return deferEntry{}, err
		}
		entry := deferEntry{
			kind:     entryClosure,
			deferPos: d.Pos(),
			model:    model,
		}
		// By-value closure parameters are saved at registration time. Later
		// assignments, including public constant overrides, can never clear
		// these saved snapshots.
		for i, param := range model.fn.Params {
			arg := d.Call.Args[i]
			if isStringType(param.Type()) {
				tainted, origin := a.evalOuter(arg, *state)
				entry.paramTaint = append(entry.paramTaint, tainted)
				entry.paramOrigin = append(entry.paramOrigin, origin)
			}
		}
		return entry, nil
	}

	if a.isSink(callee) {
		entry := deferEntry{
			kind:     entryDirectSink,
			deferPos: d.Pos(),
			sinkFn:   callee,
			sinkPos:  d.Call.Pos(),
		}
		for _, arg := range d.Call.Args {
			if isStringType(arg.Type()) {
				tainted, origin := a.evalOuter(arg, *state)
				entry.args = append(entry.args, arg)
				entry.argTaint = append(entry.argTaint, tainted)
				entry.argOrigin = append(entry.argOrigin, origin)
			}
		}
		return entry, nil
	}

	// A deferred static call to a named function that is not a configured
	// sink cannot be expanded interprocedurally. If it receives a string
	// argument, an unmodeled taint flow is possible, so degrade to a
	// positioned error. A call with no string arguments cannot move string
	// taint within the analysis scope; it still occupies a stack slot so the
	// LIFO ordering of surrounding frames is modeled faithfully.
	for _, arg := range d.Call.Args {
		if isStringType(arg.Type()) {
			return deferEntry{}, a.errorf(d.Pos(),
				"unsupported deferred call to %s: interprocedural expansion of user functions is not supported",
				callee.Name())
		}
	}
	return deferEntry{kind: entryNoop, deferPos: d.Pos()}, nil
}

// parseClosure validates a deferred function literal and extracts the
// sequence of assignments and sink calls it performs. A literal whose shape
// is unsupported produces a PositionError rather than being approximated.
func (a *analysis) parseClosure(d *ssa.Defer, mc *ssa.MakeClosure) (*closureModel, error) {
	fn, ok := mc.Fn.(*ssa.Function)
	if !ok {
		return nil, a.errorf(d.Pos(), "unsupported deferred closure target %T", mc.Fn)
	}
	if m := a.models[fn]; m != nil {
		return m, nil
	}

	m := &closureModel{fn: fn, cellForFreeVar: map[*ssa.FreeVar]*ssa.Alloc{}}

	stringCaptures := 0
	for i, fv := range fn.FreeVars {
		if i >= len(mc.Bindings) {
			return nil, a.errorf(d.Pos(), "malformed closure binding for %s", fn.Name())
		}
		ptr, ok := fv.Type().(*types.Pointer)
		if !ok || !isStringType(ptr.Elem()) {
			continue
		}
		alloc, ok := mc.Bindings[i].(*ssa.Alloc)
		if !ok || !a.cellAllocs[alloc] {
			return nil, a.errorf(d.Pos(),
				"unsupported captured string variable: expected a local allocation")
		}
		stringCaptures++
		if stringCaptures > maxCapturedStrings {
			return nil, a.errorf(d.Pos(),
				"deferred closure captures more than %d string variables", maxCapturedStrings)
		}
		m.cellForFreeVar[fv] = alloc
	}

	steps, err := a.parseClosureBlocks(fn, m)
	if err != nil {
		return nil, err
	}
	m.steps = steps
	a.models[fn] = m
	return m, nil
}

// parseClosureBlocks walks the literal's blocks, requiring a straight-line
// body whose instructions are limited to the supported operations.
func (a *analysis) parseClosureBlocks(fn *ssa.Function, m *closureModel) ([]closureStep, error) {
	if len(fn.Blocks) != 1 {
		return nil, a.errorf(fn.Pos(),
			"unsupported deferred function literal: control flow inside closures is not supported")
	}
	var steps []closureStep
	for _, instr := range fn.Blocks[0].Instrs {
		switch t := instr.(type) {
		case *ssa.Store:
			alloc, ok := t.Addr.(*ssa.FreeVar)
			if !ok {
				return nil, a.errorf(t.Pos(),
					"unsupported store in deferred function literal: only captured string variables may be assigned")
			}
			cell, tracked := m.cellForFreeVar[alloc]
			if !tracked || !isStringType(t.Val.Type()) {
				return nil, a.errorf(t.Pos(),
					"unsupported store in deferred function literal: only string assignments are supported")
			}
			if !m.supportedClosureValue(t.Val) {
				return nil, a.errorf(t.Pos(),
					"unsupported string value in deferred function literal")
			}
			steps = append(steps, closureStep{pos: t.Pos(), isStore: true, alloc: cell, val: t.Val})

		case *ssa.Call:
			callee := t.Call.StaticCallee()
			if callee == nil || !a.isSink(callee) {
				return nil, a.errorf(t.Pos(),
					"unsupported call in deferred function literal: only configured sink calls are supported")
			}
			var args []ssa.Value
			for _, arg := range t.Call.Args {
				if isStringType(arg.Type()) {
					if !m.supportedClosureValue(arg) {
						return nil, a.errorf(t.Pos(),
							"unsupported sink argument in deferred function literal")
					}
					args = append(args, arg)
				}
			}
			steps = append(steps, closureStep{pos: t.Call.Pos(), isSinkCall: true, sinkFn: callee, args: args})

		case *ssa.Return, *ssa.Jump:
			// Structural instructions carry no taint effect.

		default:
			// Intermediate string values (loads of captured cells,
			// conversions and concatenations) are resolved at unwind time.
			if v, ok := instr.(ssa.Value); ok && isStringType(v.Type()) && m.supportedClosureValue(v) {
				continue
			}
			return nil, a.errorf(instr.Pos(),
				"unsupported instruction %T in deferred function literal", instr)
		}
	}
	return steps, nil
}

// supportedClosureValue reports whether a string value used inside a literal
// can be resolved against the literal's parameters, captured cells and
// constants at unwind time.
func (m *closureModel) supportedClosureValue(v ssa.Value) bool {
	switch t := v.(type) {
	case *ssa.Parameter:
		return true
	case *ssa.Const:
		return true
	case *ssa.UnOp:
		if t.Op != token.MUL {
			return false
		}
		fv, ok := t.X.(*ssa.FreeVar)
		if !ok {
			return false
		}
		_, ok = m.cellForFreeVar[fv]
		return ok
	case *ssa.ChangeType:
		return m.supportedClosureValue(t.X)
	case *ssa.Convert:
		return m.supportedClosureValue(t.X)
	case *ssa.BinOp:
		return m.supportedClosureValue(t.X) && m.supportedClosureValue(t.Y)
	}
	return false
}

// runClosure simulates one deferred literal at unwind time, applying its
// steps in source order against the shared cell state and the parameter
// snapshots saved when the defer was registered.
func (a *analysis) runClosure(entry deferEntry, cells map[*ssa.Alloc]bool, origins map[*ssa.Alloc]token.Pos, exit token.Pos) {
	m := entry.model
	for _, step := range m.steps {
		switch {
		case step.isStore:
			tainted, origin := a.evalClosureValue(step.val, m, entry, cells, origins)
			cells[step.alloc] = tainted
			if tainted {
				origins[step.alloc] = origin
			} else {
				// A public constant override clears the captured variable's
				// taint; saved by-value arguments are untouched.
				origins[step.alloc] = token.NoPos
			}

		case step.isSinkCall:
			for _, arg := range step.args {
				tainted, origin := a.evalClosureValue(arg, m, entry, cells, origins)
				if tainted {
					if origin == token.NoPos {
						origin = a.fallbackOrigin()
					}
					a.emit(origin, entry.deferPos, step.pos, exit)
				}
			}
		}
	}
}

// evalClosureValue resolves the taint (and its origin position) of a string
// value used inside a literal.
func (a *analysis) evalClosureValue(v ssa.Value, m *closureModel, entry deferEntry,
	cells map[*ssa.Alloc]bool, origins map[*ssa.Alloc]token.Pos) (bool, token.Pos) {

	switch t := v.(type) {
	case *ssa.Parameter:
		// Literal parameters map positionally to the registration-time
		// snapshots; later outer assignments cannot change them.
		for i, p := range m.fn.Params {
			if p == t && i < len(entry.paramTaint) {
				return entry.paramTaint[i], entry.paramOrigin[i]
			}
		}
		return false, token.NoPos

	case *ssa.Const:
		return false, token.NoPos

	case *ssa.UnOp:
		if t.Op == token.MUL {
			if fv, ok := t.X.(*ssa.FreeVar); ok {
				if alloc, ok := m.cellForFreeVar[fv]; ok {
					return cells[alloc], origins[alloc]
				}
			}
		}
		return false, token.NoPos

	case *ssa.ChangeType:
		return a.evalClosureValue(t.X, m, entry, cells, origins)
	case *ssa.Convert:
		return a.evalClosureValue(t.X, m, entry, cells, origins)

	case *ssa.BinOp:
		if tainted, origin := a.evalClosureValue(t.X, m, entry, cells, origins); tainted {
			return true, origin
		}
		return a.evalClosureValue(t.Y, m, entry, cells, origins)
	}
	return false, token.NoPos
}

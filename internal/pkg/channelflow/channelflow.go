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

// Package channelflow analyzes how secret strings can travel through the
// closed channel communication network created by a single Go function.
//
// The analysis statically interprets the SSA form of an entry function and,
// if present, one directly spawned function-literal goroutine. The entry
// function may create at most two string channels with capacity 0, 1 or 2.
// Channels and strings are passed to the goroutine by value as parameters;
// no shared mutable cells are captured. Supported constructs are string
// copies, conversions, concatenation, phi nodes, if statements, loops, sends,
// receives, select, close and return. Ordinary unknown boolean conditions are
// explored as non-deterministic branches, while receive-ok values and select
// branch indices are determined by the communication state. No string content
// solving is performed.
//
// Abstraction boundary: feasibility and shortest witnesses refer to
// communication schedules in this declared abstraction. There is no promise
// that a concrete input exists satisfying all source-level data predicates,
// and the resulting findings only describe potential message leak paths in
// the abstraction; they are not confirmed real leaks or concrete exploits.
// Reachable unsupported constructs (external channels, arbitrary user calls,
// shared heap, defer, recover, dynamic goroutine starts, more channels or
// goroutines than the network allows) produce a positioned error rather than
// a silent "no leak" result.
package channelflow

import (
	"container/heap"
	"fmt"
	"go/constant"
	"go/token"
	"go/types"
	"sort"
	"strings"

	"golang.org/x/tools/go/ssa"
)

// Action values recorded in Finding.Witness steps.
const (
	ActionSpawn   = "spawn"
	ActionSend    = "send"
	ActionReceive = "receive"
	ActionClose   = "close"
	ActionSink    = "sink"
	ActionReturn  = "return"
)

// Actor identifiers used in Step.Actor.
const (
	// ActorEntry is the entry function of the analyzed network.
	ActorEntry = 0
	// ActorGoroutine is the directly spawned function-literal goroutine.
	ActorGoroutine = 1
)

// Step is one recorded communication action of a witness schedule.
// Only spawn, send, receive, close, sink and return actions are recorded;
// the length of a witness is the number of such actions.
type Step struct {
	// Actor is 0 for the entry function and 1 for the child goroutine.
	Actor int
	// Pos is the source position of the communication action.
	Pos token.Pos
	// Action is one of spawn, send, receive, close, sink or return.
	Action string
}

// Finding describes one potential message leak path: a secret string root
// was sent on a channel (Send, the first send of a possibly forwarded
// message), received (Receive, the final receive) and reached a sink call.
//
// A Finding only states that such a communication schedule is feasible in
// the declared abstraction; it is not a confirmed concrete leak or a
// specific exploit. Source, Send, Receive and Sink are positions in the real
// input source. Witness is a shortest communication schedule realizing the
// finding in the abstraction; among shortest schedules the lexicographically
// smallest one by (Actor, Pos, Action) is chosen.
type Finding struct {
	Source  token.Pos
	Send    token.Pos
	Receive token.Pos
	Sink    token.Pos
	Witness []Step
}

// Error is a positioned analysis error. It is returned when a reachable
// unsupported construct is encountered; an empty result is never substituted
// for an analysis failure.
type Error struct {
	Pos token.Pos
	Msg string
}

func (e *Error) Error() string { return "channelflow: " + e.Msg }

// Analyze explores the closed communication network of fn and reports the
// source roots whose messages can reach a sink through channel message
// passing. roots are the secret string values at function entry (typically
// the string parameters identified as sources); isSink identifies sink
// functions from the analysis configuration.
//
// Only message paths that really pass through a channel are reported:
// findings always carry the position of the first Send and the final Receive
// of the message. For each Source/Send/Receive/Sink combination a single
// shortest witness schedule is kept. Results are sorted by the four
// positions. Analyze keeps no state between calls.
//
// See the package documentation for the abstraction boundary: findings are
// potential message leak paths in the declared abstraction, not confirmed
// concrete leaks.
func Analyze(fn *ssa.Function, roots []ssa.Value, isSink func(*ssa.Function) bool) ([]Finding, error) {
	if fn == nil {
		return nil, fmt.Errorf("channelflow: nil function")
	}
	if len(fn.Blocks) == 0 {
		return nil, &Error{Pos: fn.Pos(), Msg: "function has no body"}
	}
	if len(fn.FreeVars) > 0 {
		return nil, &Error{Pos: fn.Pos(), Msg: "entry functions capturing shared mutable cells are not supported"}
	}
	x := &explorer{
		fn:       fn,
		isSink:   isSink,
		rootOf:   map[ssa.Value]int{},
		infos:    map[*ssa.Function]*fnInfo{},
		findings: map[fkey]Finding{},
		visited:  map[string][]Step{},
	}
	for _, r := range roots {
		if r == nil {
			continue
		}
		if !isStringKind(r.Type()) {
			return nil, &Error{Pos: r.Pos(), Msg: fmt.Sprintf("roots must be strings, got %s", r.Type())}
		}
		if _, dup := x.rootOf[r]; !dup {
			x.rootOf[r] = len(x.roots)
			x.roots = append(x.roots, r)
		}
	}
	if err := x.run(); err != nil {
		return nil, err
	}
	out := make([]Finding, 0, len(x.findings))
	for _, f := range x.findings {
		out = append(out, f)
	}
	sort.Slice(out, func(i, j int) bool {
		a, b := out[i], out[j]
		if a.Source != b.Source {
			return a.Source < b.Source
		}
		if a.Send != b.Send {
			return a.Send < b.Send
		}
		if a.Receive != b.Receive {
			return a.Receive < b.Receive
		}
		return a.Sink < b.Sink
	})
	return out, nil
}

// record is the provenance of a string value: the root it derives from, the
// first send that placed it into the channel network (NoPos if it never
// entered one) and the final receive that took it out.
type record struct {
	root int
	send token.Pos
	recv token.Pos
}

// Channel identities.
const (
	chanUnknown  = -3 // not identified as a channel
	chanExternal = -2 // a channel from outside the network (e.g. a parameter)
	chanNil      = -1 // the nil channel, never ready for communication
)

// aval is the abstract value of an SSA register.
type aval struct {
	recs  []record // provenance of string values, sorted
	ch    int      // channel identity for channel values
	hasI  bool     // whether iv holds a communication-determined or constant int
	iv    int64
	hasB  bool // whether bv holds a communication-determined or constant bool
	bv    bool
	tuple []aval // components of tuple results (comma-ok receive, select)
}

func (a aval) isZero() bool {
	return a.ch == chanUnknown && !a.hasI && !a.hasB && len(a.recs) == 0 && a.tuple == nil
}

type actorState struct {
	block, pc, prev int
	env             map[ssa.Value]aval
	stuck           bool // parked in an infinite local loop
	term            bool // returned
}

type chanState struct {
	cap    int
	queue  [][]record // FIFO messages; each send saves the provenance at send time
	closed bool
}

type netState struct {
	actors  [2]actorState
	spawned bool
	gofn    *ssa.Function
	chans   []chanState
	term    bool // the entry function returned: the whole network terminates
}

func (st *netState) clone() *netState {
	c := *st
	c.chans = append([]chanState(nil), st.chans...)
	return &c
}

type fnInfo struct {
	valIdx map[ssa.Value]int
	blkIdx map[*ssa.BasicBlock]int
}

type fkey struct {
	source, send, recv, sink token.Pos
}

type explorer struct {
	fn     *ssa.Function
	isSink func(*ssa.Function) bool
	roots  []ssa.Value
	rootOf map[ssa.Value]int
	infos  map[*ssa.Function]*fnInfo

	findings map[fkey]Finding
	visited  map[string][]Step
}

func (x *explorer) errf(pos token.Pos, format string, args ...interface{}) *Error {
	if pos == token.NoPos {
		pos = x.fn.Pos()
	}
	return &Error{Pos: pos, Msg: fmt.Sprintf(format, args...)}
}

func isStringKind(t types.Type) bool {
	b, ok := t.Underlying().(*types.Basic)
	return ok && b.Info()&types.IsString != 0
}

func chanOfString(t types.Type) (*types.Chan, bool) {
	ch, ok := t.Underlying().(*types.Chan)
	if !ok || !isStringKind(ch.Elem()) {
		return nil, false
	}
	return ch, true
}

func (x *explorer) info(fn *ssa.Function) *fnInfo {
	if inf, ok := x.infos[fn]; ok {
		return inf
	}
	inf := &fnInfo{valIdx: map[ssa.Value]int{}, blkIdx: map[*ssa.BasicBlock]int{}}
	for _, p := range fn.Params {
		inf.valIdx[p] = len(inf.valIdx)
	}
	for _, fv := range fn.FreeVars {
		inf.valIdx[fv] = len(inf.valIdx)
	}
	for i, b := range fn.Blocks {
		inf.blkIdx[b] = i
		for _, instr := range b.Instrs {
			if v, ok := instr.(ssa.Value); ok {
				inf.valIdx[v] = len(inf.valIdx)
			}
		}
	}
	x.infos[fn] = inf
	return inf
}

func (x *explorer) fnOf(st *netState, id int) *ssa.Function {
	if id == ActorEntry {
		return x.fn
	}
	return st.gofn
}

func actorActive(st *netState, id int) bool {
	if id == ActorGoroutine && !st.spawned {
		return false
	}
	a := st.actors[id]
	return !a.term && !a.stuck
}

// run explores all reachable communication states with a uniform-cost search
// ordered by (witness length, witness lexicographic order). The state space
// is finite: channel buffers are bounded, provenance records range over the
// finite roots/sends/receives of the function, and determined ints and bools
// range over select outcomes and constants. Loops are therefore covered
// completely, without unrolling limits, schedule limits or timeouts.
func (x *explorer) run() *Error {
	init := &netState{}
	init.actors[ActorEntry] = actorState{block: 0, pc: 0, prev: -1, env: map[ssa.Value]aval{}}
	for _, p := range x.fn.Params {
		if _, ok := x.rootOf[p]; ok {
			x.setEnv(init.actors[ActorEntry].env, p, aval{})
		} else if _, isChan := p.Type().Underlying().(*types.Chan); isChan {
			init.actors[ActorEntry].env[p] = aval{ch: chanExternal}
		}
	}
	inits, err := x.normalize(init)
	if err != nil {
		return err
	}
	var pq priorityQueue
	heap.Init(&pq)
	for _, st := range inits {
		heap.Push(&pq, &pqItem{st: st})
	}
	for pq.Len() > 0 {
		it := heap.Pop(&pq).(*pqItem)
		key := x.stateKey(it.st)
		if best, ok := x.visited[key]; ok && witnessLEQ(best, it.w) {
			continue
		}
		x.visited[key] = it.w
		trs, err := x.transitions(it.st)
		if err != nil {
			return err
		}
		for _, tr := range trs {
			w2 := concatSteps(it.w, tr.steps)
			for _, f := range tr.findings {
				f.Witness = w2
				k := fkey{source: f.Source, send: f.Send, recv: f.Receive, sink: f.Sink}
				if cur, ok := x.findings[k]; !ok || witnessLess(w2, cur.Witness) {
					x.findings[k] = f
				}
			}
			norms, err := x.normalize(tr.next)
			if err != nil {
				return err
			}
			for _, ns := range norms {
				k2 := x.stateKey(ns)
				if best, ok := x.visited[k2]; ok && witnessLEQ(best, w2) {
					continue
				}
				heap.Push(&pq, &pqItem{st: ns, w: w2})
			}
		}
	}
	return nil
}

// normalize advances every actor through local (non-communication)
// instructions until it reaches a communication action, terminates, or is
// parked in an infinite local loop. Non-deterministic branches fork the
// result set.
func (x *explorer) normalize(st *netState) ([]*netState, *Error) {
	if st.term {
		return []*netState{st}, nil
	}
	states := []*netState{st}
	for id := 0; id < 2; id++ {
		if id == ActorGoroutine && !st.spawned {
			continue
		}
		var next []*netState
		for _, s := range states {
			a := s.actors[id]
			if a.term || a.stuck {
				next = append(next, s)
				continue
			}
			cfgs, err := x.advance(s, id)
			if err != nil {
				return nil, err
			}
			if len(cfgs) == 0 {
				s2 := s.clone()
				s2.actors[id].stuck = true
				next = append(next, s2)
				continue
			}
			for _, c := range cfgs {
				s2 := s.clone()
				s2.actors[id] = c
				next = append(next, s2)
			}
		}
		states = next
	}
	return states, nil
}

// advance runs one actor's local instructions. The returned configurations
// are parked at visible (communication) instructions. Local cycles make the
// actor stuck and simply contribute no configuration.
func (x *explorer) advance(st *netState, id int) ([]actorState, *Error) {
	fn := x.fnOf(st, id)
	seen := map[string]bool{}
	var out []actorState
	queue := []actorState{st.actors[id]}
	for len(queue) > 0 {
		cur := queue[len(queue)-1]
		queue = queue[:len(queue)-1]
		key := x.actorKey(fn, cur)
		if seen[key] {
			continue
		}
		seen[key] = true
		instr := fn.Blocks[cur.block].Instrs[cur.pc]
		if isVisible(instr) {
			out = append(out, cur)
			continue
		}
		nexts, err := x.stepLocal(fn, cur)
		if err != nil {
			return nil, err
		}
		queue = append(queue, nexts...)
	}
	return out, nil
}

// isVisible reports whether an instruction is a communication action at
// which actors may interleave.
func isVisible(instr ssa.Instruction) bool {
	switch i := instr.(type) {
	case *ssa.Send, *ssa.Select, *ssa.Go, *ssa.Return, *ssa.Panic, *ssa.Call, *ssa.MakeChan:
		return true
	case *ssa.UnOp:
		return i.Op == token.ARROW
	}
	return false
}

// stepLocal executes one local instruction.
func (x *explorer) stepLocal(fn *ssa.Function, a actorState) ([]actorState, *Error) {
	info := x.info(fn)
	b := fn.Blocks[a.block]
	instr := b.Instrs[a.pc]
	next := func(env map[ssa.Value]aval) actorState {
		return actorState{block: a.block, pc: a.pc + 1, prev: a.prev, env: env}
	}
	gotoBlock := func(succ *ssa.BasicBlock) actorState {
		return actorState{block: info.blkIdx[succ], pc: 0, prev: a.block, env: a.env}
	}
	switch i := instr.(type) {
	case *ssa.Phi:
		pi := -1
		for j, p := range b.Preds {
			if p == fn.Blocks[a.prev] {
				pi = j
				break
			}
		}
		if pi < 0 {
			return nil, x.errf(i.Pos(), "phi node without matching predecessor")
		}
		v, err := x.resolve(a.env, i.Edges[pi])
		if err != nil {
			return nil, err
		}
		env := cloneEnv(a.env)
		x.setEnv(env, i, v)
		return []actorState{next(env)}, nil
	case *ssa.BinOp:
		xv, err := x.resolve(a.env, i.X)
		if err != nil {
			return nil, err
		}
		yv, err := x.resolve(a.env, i.Y)
		if err != nil {
			return nil, err
		}
		env := cloneEnv(a.env)
		x.setEnv(env, i, evalBinOp(i.Op, i.Type(), xv, yv))
		return []actorState{next(env)}, nil
	case *ssa.UnOp:
		if i.Op == token.MUL {
			return nil, x.errf(i.Pos(), "pointer dereference over the shared heap is not supported")
		}
		var v aval
		if i.Op == token.NOT {
			o, err := x.resolve(a.env, i.X)
			if err != nil {
				return nil, err
			}
			if o.hasB {
				v = aval{hasB: true, bv: !o.bv}
			}
		}
		env := cloneEnv(a.env)
		x.setEnv(env, i, v)
		return []actorState{next(env)}, nil
	case *ssa.Convert:
		return x.stepCopy(fn, a, i, i.X)
	case *ssa.ChangeType:
		return x.stepCopy(fn, a, i, i.X)
	case *ssa.ChangeInterface:
		return x.stepCopy(fn, a, i, i.X)
	case *ssa.MakeInterface:
		return x.stepCopy(fn, a, i, i.X)
	case *ssa.Extract:
		tup, ok := a.env[i.Tuple]
		if !ok || tup.tuple == nil || i.Index >= len(tup.tuple) {
			return nil, x.errf(i.Pos(), "unsupported tuple extraction")
		}
		env := cloneEnv(a.env)
		x.setEnv(env, i, tup.tuple[i.Index])
		return []actorState{next(env)}, nil
	case *ssa.Jump:
		return []actorState{gotoBlock(b.Succs[0])}, nil
	case *ssa.If:
		cond, err := x.resolve(a.env, i.Cond)
		if err != nil {
			return nil, err
		}
		if cond.hasB {
			if cond.bv {
				return []actorState{gotoBlock(b.Succs[0])}, nil
			}
			return []actorState{gotoBlock(b.Succs[1])}, nil
		}
		// Ordinary unknown boolean conditions explore both branches.
		return []actorState{gotoBlock(b.Succs[0]), gotoBlock(b.Succs[1])}, nil
	case *ssa.RunDefers, *ssa.DebugRef:
		return []actorState{next(a.env)}, nil
	}
	return nil, x.errf(instr.Pos(), "unsupported instruction %T", instr)
}

func (x *explorer) stepCopy(fn *ssa.Function, a actorState, dst, src ssa.Value) ([]actorState, *Error) {
	v, err := x.resolve(a.env, src)
	if err != nil {
		return nil, err
	}
	env := cloneEnv(a.env)
	x.setEnv(env, dst, v)
	return []actorState{{block: a.block, pc: a.pc + 1, prev: a.prev, env: env}}, nil
}

// resolve evaluates an SSA value operand in an actor's environment.
func (x *explorer) resolve(env map[ssa.Value]aval, v ssa.Value) (aval, *Error) {
	switch c := v.(type) {
	case *ssa.Const:
		if c.Value == nil {
			if _, ok := v.Type().Underlying().(*types.Chan); ok {
				return aval{ch: chanNil}, nil
			}
			return aval{}, nil
		}
		switch c.Value.Kind() {
		case constant.Int:
			if i, ok := constant.Int64Val(c.Value); ok {
				return aval{hasI: true, iv: i}, nil
			}
		case constant.Bool:
			return aval{hasB: true, bv: constant.BoolVal(c.Value)}, nil
		}
		return aval{}, nil
	case *ssa.Global:
		return aval{}, x.errf(v.Pos(), "shared heap access via global %q is not supported", v.Name())
	case *ssa.Function, *ssa.Builtin:
		return aval{}, x.errf(v.Pos(), "function values are not supported")
	}
	return env[v], nil
}

func (x *explorer) resolveChan(env map[ssa.Value]aval, v ssa.Value, pos token.Pos) (int, *Error) {
	a, err := x.resolve(env, v)
	if err != nil {
		return 0, err
	}
	switch a.ch {
	case chanNil:
		return chanNil, nil
	case chanExternal:
		return 0, x.errf(pos, "external channels are not supported")
	case chanUnknown:
		return 0, x.errf(pos, "unsupported channel value")
	}
	return a.ch, nil
}

// evalBinOp evaluates string concatenation and comparisons over
// communication-determined values. String contents and general integer
// relations are never solved.
func evalBinOp(op token.Token, t types.Type, x, y aval) aval {
	if op == token.ADD && isStringKind(t) {
		return aval{recs: unionRecs(x.recs, y.recs)}
	}
	switch op {
	case token.EQL, token.NEQ, token.LSS, token.LEQ, token.GTR, token.GEQ:
		if x.hasI && y.hasI {
			return aval{hasB: true, bv: compareInts(op, x.iv, y.iv)}
		}
		if (op == token.EQL || op == token.NEQ) && x.hasB && y.hasB {
			eq := x.bv == y.bv
			return aval{hasB: true, bv: eq == (op == token.EQL)}
		}
		if (op == token.EQL || op == token.NEQ) && x.ch != chanUnknown && y.ch != chanUnknown {
			eq := x.ch == y.ch
			return aval{hasB: true, bv: eq == (op == token.EQL)}
		}
	}
	return aval{}
}

func compareInts(op token.Token, x, y int64) bool {
	switch op {
	case token.EQL:
		return x == y
	case token.NEQ:
		return x != y
	case token.LSS:
		return x < y
	case token.LEQ:
		return x <= y
	case token.GTR:
		return x > y
	case token.GEQ:
		return x >= y
	}
	return false
}

func (x *explorer) setEnv(env map[ssa.Value]aval, v ssa.Value, a aval) {
	if r, ok := x.rootOf[v]; ok {
		a.recs = unionRecs(a.recs, []record{{root: r}})
	}
	if a.isZero() {
		delete(env, v)
	} else {
		env[v] = a
	}
}

func cloneEnv(env map[ssa.Value]aval) map[ssa.Value]aval {
	out := make(map[ssa.Value]aval, len(env)+1)
	for k, v := range env {
		out[k] = v
	}
	return out
}

// --- visible actions -------------------------------------------------------

type prepKind int

const (
	pSend prepKind = iota
	pRecv
	pSelect
	pClose
	pGo
	pSink
	pReturn
	pPanic
	pMakeChan
)

type selCase struct {
	send bool
	ch   int
	pos  token.Pos
}

type prepared struct {
	kind     prepKind
	instr    ssa.Instruction
	ch       int
	cases    []selCase
	blocking bool
}

func (x *explorer) prepare(st *netState, id int) (*prepared, *Error) {
	fn := x.fnOf(st, id)
	a := st.actors[id]
	instr := fn.Blocks[a.block].Instrs[a.pc]
	switch i := instr.(type) {
	case *ssa.Send:
		ch, err := x.resolveChan(a.env, i.Chan, i.Pos())
		if err != nil {
			return nil, err
		}
		return &prepared{kind: pSend, instr: i, ch: ch}, nil
	case *ssa.UnOp:
		ch, err := x.resolveChan(a.env, i.X, i.Pos())
		if err != nil {
			return nil, err
		}
		return &prepared{kind: pRecv, instr: i, ch: ch}, nil
	case *ssa.Select:
		p := &prepared{kind: pSelect, instr: i, blocking: i.Blocking}
		for _, s := range i.States {
			ch, err := x.resolveChan(a.env, s.Chan, s.Pos)
			if err != nil {
				return nil, err
			}
			p.cases = append(p.cases, selCase{send: s.Dir == types.SendOnly, ch: ch, pos: s.Pos})
		}
		return p, nil
	case *ssa.Call:
		if b, ok := i.Call.Value.(*ssa.Builtin); ok {
			if b.Name() != "close" {
				return nil, x.errf(i.Pos(), "unsupported builtin %q", b.Name())
			}
			ch, err := x.resolveChan(a.env, i.Call.Args[0], i.Pos())
			if err != nil {
				return nil, err
			}
			return &prepared{kind: pClose, instr: i, ch: ch}, nil
		}
		callee := i.Call.StaticCallee()
		if callee == nil {
			return nil, x.errf(i.Pos(), "dynamic calls are not supported")
		}
		if x.isSink != nil && x.isSink(callee) {
			return &prepared{kind: pSink, instr: i}, nil
		}
		return nil, x.errf(i.Pos(), "calls to %q are not expanded by the channel flow analysis", callee.Name())
	case *ssa.Go:
		return &prepared{kind: pGo, instr: i}, nil
	case *ssa.Return:
		return &prepared{kind: pReturn, instr: i}, nil
	case *ssa.Panic:
		return &prepared{kind: pPanic, instr: i}, nil
	case *ssa.MakeChan:
		return &prepared{kind: pMakeChan, instr: i}, nil
	}
	return nil, x.errf(instr.Pos(), "unsupported instruction %T", instr)
}

// offer is a pending unbuffered communication that may rendezvous with the
// other actor. parked is false for non-blocking selects, which never wait
// for a partner and therefore cannot rendezvous with each other.
type offer struct {
	send    bool
	ch      int
	selCase int // select case index, or -1 for a plain send/receive
	parked  bool
}

func offersOf(st *netState, p *prepared) []offer {
	switch p.kind {
	case pSend:
		if p.ch == chanNil {
			return nil
		}
		cs := st.chans[p.ch]
		if cs.closed || cs.cap != 0 {
			return nil
		}
		return []offer{{send: true, ch: p.ch, selCase: -1, parked: true}}
	case pRecv:
		if p.ch == chanNil {
			return nil
		}
		cs := st.chans[p.ch]
		if cs.closed || cs.cap != 0 || len(cs.queue) > 0 {
			return nil
		}
		return []offer{{send: false, ch: p.ch, selCase: -1, parked: true}}
	case pSelect:
		var offs []offer
		for i, c := range p.cases {
			if c.ch == chanNil {
				continue
			}
			cs := st.chans[c.ch]
			if c.send {
				if cs.closed || cs.cap != 0 {
					continue
				}
				offs = append(offs, offer{send: true, ch: c.ch, selCase: i, parked: p.blocking})
			} else {
				if cs.closed || cs.cap != 0 || len(cs.queue) > 0 {
					continue
				}
				offs = append(offs, offer{send: false, ch: c.ch, selCase: i, parked: p.blocking})
			}
		}
		return offs
	}
	return nil
}

type transition struct {
	next     *netState
	steps    []Step
	findings []Finding
}

func (x *explorer) transitions(st *netState) ([]transition, *Error) {
	if st.term {
		return nil, nil
	}
	var preps [2]*prepared
	for id := 0; id < 2; id++ {
		if !actorActive(st, id) {
			continue
		}
		p, err := x.prepare(st, id)
		if err != nil {
			return nil, err
		}
		preps[id] = p
	}
	var offers [2][]offer
	for id, p := range preps {
		if p == nil {
			continue
		}
		offers[id] = offersOf(st, p)
	}
	var trs []transition
	// Capacity-0 handshakes require both sides to be ready simultaneously.
	for _, o0 := range offers[ActorEntry] {
		for _, o1 := range offers[ActorGoroutine] {
			if o0.send == o1.send || o0.ch != o1.ch {
				continue
			}
			if !o0.parked && !o1.parked {
				continue
			}
			tr, err := x.fireRendezvous(st, preps, o0, o1)
			if err != nil {
				return nil, err
			}
			trs = append(trs, tr)
		}
	}
	for id := 0; id < 2; id++ {
		p := preps[id]
		if p == nil {
			continue
		}
		solo, err := x.solo(st, id, p, offers[id], offers[1-id])
		if err != nil {
			return nil, err
		}
		trs = append(trs, solo...)
	}
	return trs, nil
}

func (x *explorer) solo(st *netState, id int, p *prepared, myOffers, peerOffers []offer) ([]transition, *Error) {
	switch p.kind {
	case pMakeChan:
		tr, err := x.fireMakeChan(st, id, p.instr.(*ssa.MakeChan))
		if err != nil {
			return nil, err
		}
		return []transition{tr}, nil
	case pClose:
		if p.ch == chanNil {
			return nil, nil // close of a nil channel panics: the schedule ends
		}
		if st.chans[p.ch].closed {
			return nil, nil // repeated close panics: the schedule ends
		}
		return []transition{x.fireClose(st, id, p.ch, p.instr.Pos())}, nil
	case pGo:
		tr, err := x.fireGo(st, id, p.instr.(*ssa.Go))
		if err != nil {
			return nil, err
		}
		return []transition{tr}, nil
	case pSink:
		tr, err := x.fireSink(st, id, p.instr.(*ssa.Call))
		if err != nil {
			return nil, err
		}
		return []transition{tr}, nil
	case pReturn:
		return []transition{x.fireReturn(st, id, p.instr.(*ssa.Return))}, nil
	case pPanic:
		return nil, nil // an unrecovered panic crashes the schedule
	case pSend:
		if p.ch == chanNil {
			return nil, nil // nil channels never communicate
		}
		cs := st.chans[p.ch]
		if cs.closed || cs.cap == 0 || len(cs.queue) >= cs.cap {
			return nil, nil // send on a closed channel panics: the schedule ends
		}
		send := p.instr.(*ssa.Send)
		tr, err := x.fireSend(st, id, p.ch, send.X, send.Pos())
		if err != nil {
			return nil, err
		}
		return []transition{tr}, nil
	case pRecv:
		if p.ch == chanNil {
			return nil, nil
		}
		cs := st.chans[p.ch]
		if len(cs.queue) == 0 && !cs.closed {
			return nil, nil
		}
		tr := x.fireRecv(st, id, p.instr.(*ssa.UnOp), p.ch, p.instr.Pos())
		return []transition{tr}, nil
	case pSelect:
		sel := p.instr.(*ssa.Select)
		var trs []transition
		anyReady := false
		for idx, c := range p.cases {
			if c.ch == chanNil {
				continue
			}
			cs := st.chans[c.ch]
			var ready bool
			if c.send {
				ready = cs.closed || (cs.cap > 0 && len(cs.queue) < cs.cap)
			} else {
				ready = len(cs.queue) > 0 || cs.closed
			}
			if !ready {
				continue
			}
			anyReady = true
			if c.send && cs.closed {
				continue // send on a closed channel panics: the schedule ends
			}
			tr, err := x.fireSelectCase(st, id, p, idx)
			if err != nil {
				return nil, err
			}
			trs = append(trs, tr)
		}
		// A default case runs only when no communication is ready.
		if !anyReady && !offersMatched(myOffers, peerOffers) && !p.blocking {
			trs = append(trs, x.fireSelectDefault(st, id, sel))
		}
		return trs, nil
	}
	return nil, x.errf(p.instr.Pos(), "unsupported action")
}

func offersMatched(mine, peer []offer) bool {
	for _, o := range mine {
		for _, po := range peer {
			if o.ch == po.ch && o.send != po.send && (o.parked || po.parked) {
				return true
			}
		}
	}
	return false
}

func (x *explorer) fireMakeChan(st *netState, id int, mc *ssa.MakeChan) (transition, *Error) {
	if id != ActorEntry {
		return transition{}, x.errf(mc.Pos(), "goroutines may not create channels")
	}
	if _, ok := chanOfString(mc.Type()); !ok {
		return transition{}, x.errf(mc.Pos(), "only string channels are supported, got %s", mc.Type())
	}
	sz, err := x.resolve(st.actors[id].env, mc.Size)
	if err != nil {
		return transition{}, err
	}
	if !sz.hasI || sz.iv < 0 || sz.iv > 2 {
		return transition{}, x.errf(mc.Pos(), "channel capacity must be a constant 0, 1 or 2")
	}
	if len(st.chans) >= 2 {
		return transition{}, x.errf(mc.Pos(), "the entry function may create at most two channels")
	}
	ns := st.clone()
	ns.chans = append(ns.chans, chanState{cap: int(sz.iv)})
	env := cloneEnv(st.actors[id].env)
	x.setEnv(env, mc, aval{ch: len(ns.chans) - 1})
	ns.actors[id].env = env
	ns.actors[id].pc++
	return transition{next: ns}, nil
}

// fireSend enqueues a message on a buffered channel. The message saves the
// provenance the value has at send time.
func (x *explorer) fireSend(st *netState, id, chIdx int, val ssa.Value, pos token.Pos) (transition, *Error) {
	av, err := x.resolve(st.actors[id].env, val)
	if err != nil {
		return transition{}, err
	}
	msg := fillSend(av.recs, pos)
	ns := st.clone()
	cs := &ns.chans[chIdx]
	q := make([][]record, len(cs.queue), len(cs.queue)+1)
	copy(q, cs.queue)
	cs.queue = append(q, msg)
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{{Actor: id, Pos: pos, Action: ActionSend}}}, nil
}

// fireRecv consumes one message, or yields a source-free zero value with
// ok=false once a closed channel is drained.
func (x *explorer) fireRecv(st *netState, id int, recv *ssa.UnOp, chIdx int, pos token.Pos) transition {
	ns := st.clone()
	cs := &ns.chans[chIdx]
	var msg []record
	ok := false
	if len(cs.queue) > 0 {
		msg = cs.queue[0]
		q := make([][]record, len(cs.queue)-1)
		copy(q, cs.queue[1:])
		cs.queue = q
		ok = true
	}
	val := aval{recs: withRecv(msg, pos)}
	env := cloneEnv(st.actors[id].env)
	if recv.CommaOk {
		x.setEnv(env, recv, aval{tuple: []aval{val, {hasB: true, bv: ok}}})
	} else {
		x.setEnv(env, recv, val)
	}
	ns.actors[id].env = env
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{{Actor: id, Pos: pos, Action: ActionReceive}}}
}

func (x *explorer) fireClose(st *netState, id, chIdx int, pos token.Pos) transition {
	ns := st.clone()
	ns.chans[chIdx].closed = true
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{{Actor: id, Pos: pos, Action: ActionClose}}}
}

func (x *explorer) fireGo(st *netState, id int, g *ssa.Go) (transition, *Error) {
	if st.spawned {
		return transition{}, x.errf(g.Pos(), "starting more than one goroutine is not supported")
	}
	if _, isClosure := g.Call.Value.(*ssa.MakeClosure); isClosure {
		return transition{}, x.errf(g.Pos(), "goroutines capturing shared mutable cells are not supported")
	}
	gofn, ok := g.Call.Value.(*ssa.Function)
	if !ok || gofn.Parent() == nil {
		return transition{}, x.errf(g.Pos(), "only direct function literal goroutines are supported")
	}
	if len(gofn.FreeVars) > 0 {
		return transition{}, x.errf(g.Pos(), "goroutines capturing shared mutable cells are not supported")
	}
	for _, p := range gofn.Params {
		t := p.Type()
		if isStringKind(t) {
			continue
		}
		if _, ok := chanOfString(t); ok {
			continue
		}
		return transition{}, x.errf(g.Pos(), "goroutine parameters must be strings or string channels, got %s", t)
	}
	env1 := map[ssa.Value]aval{}
	for i, p := range gofn.Params {
		av, err := x.resolve(st.actors[id].env, g.Call.Args[i])
		if err != nil {
			return transition{}, err
		}
		x.setEnv(env1, p, av)
	}
	ns := st.clone()
	ns.spawned = true
	ns.gofn = gofn
	ns.actors[ActorGoroutine] = actorState{block: 0, pc: 0, prev: -1, env: env1}
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{{Actor: id, Pos: g.Pos(), Action: ActionSpawn}}}, nil
}

// fireSink records a sink action and a finding for every argument whose
// provenance really passed through a channel message.
func (x *explorer) fireSink(st *netState, id int, call *ssa.Call) (transition, *Error) {
	var finds []Finding
	for _, arg := range call.Call.Args {
		if !isStringKind(arg.Type()) {
			continue
		}
		av, err := x.resolve(st.actors[id].env, arg)
		if err != nil {
			return transition{}, err
		}
		for _, r := range av.recs {
			if r.send == token.NoPos {
				continue // never passed through a channel message
			}
			finds = append(finds, Finding{
				Source:  x.roots[r.root].Pos(),
				Send:    r.send,
				Receive: r.recv,
				Sink:    call.Pos(),
			})
		}
	}
	ns := st.clone()
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{{Actor: id, Pos: call.Pos(), Action: ActionSink}}, findings: finds}, nil
}

// fireReturn ends one actor. When the entry function returns, the whole
// network terminates; a child goroutine return only ends the goroutine.
func (x *explorer) fireReturn(st *netState, id int, ret *ssa.Return) transition {
	ns := st.clone()
	ns.actors[id].term = true
	if id == ActorEntry {
		ns.term = true
	}
	return transition{next: ns, steps: []Step{{Actor: id, Pos: ret.Pos(), Action: ActionReturn}}}
}

func (x *explorer) fireSelectCase(st *netState, id int, p *prepared, idx int) (transition, *Error) {
	c := p.cases[idx]
	sel := p.instr.(*ssa.Select)
	ns := st.clone()
	env := cloneEnv(st.actors[id].env)
	var step Step
	if c.send {
		av, err := x.resolve(st.actors[id].env, sel.States[idx].Send)
		if err != nil {
			return transition{}, err
		}
		msg := fillSend(av.recs, c.pos)
		cs := &ns.chans[c.ch]
		q := make([][]record, len(cs.queue), len(cs.queue)+1)
		copy(q, cs.queue)
		cs.queue = append(q, msg)
		x.setEnv(env, sel, selectTuple(idx, false, numRecv(sel), -1, aval{}))
		step = Step{Actor: id, Pos: c.pos, Action: ActionSend}
	} else {
		cs := &ns.chans[c.ch]
		var msg []record
		ok := false
		if len(cs.queue) > 0 {
			msg = cs.queue[0]
			q := make([][]record, len(cs.queue)-1)
			copy(q, cs.queue[1:])
			cs.queue = q
			ok = true
		}
		val := aval{recs: withRecv(msg, c.pos)}
		x.setEnv(env, sel, selectTuple(idx, ok, numRecv(sel), recvIndexOf(sel, idx), val))
		step = Step{Actor: id, Pos: c.pos, Action: ActionReceive}
	}
	ns.actors[id].env = env
	ns.actors[id].pc++
	return transition{next: ns, steps: []Step{step}}, nil
}

func (x *explorer) fireSelectDefault(st *netState, id int, sel *ssa.Select) transition {
	ns := st.clone()
	env := cloneEnv(st.actors[id].env)
	x.setEnv(env, sel, selectTuple(-1, false, numRecv(sel), -1, aval{}))
	ns.actors[id].env = env
	ns.actors[id].pc++
	return transition{next: ns}
}

// fireRendezvous performs a capacity-0 handshake between two actors. The
// send and receive steps are adjacent in the witness, ordered by actor.
func (x *explorer) fireRendezvous(st *netState, preps [2]*prepared, o0, o1 offer) (transition, *Error) {
	so, ro := o0, o1
	sa, ra := ActorEntry, ActorGoroutine
	if !o0.send {
		so, ro = o1, o0
		sa, ra = ActorGoroutine, ActorEntry
	}
	sp, rp := preps[sa], preps[ra]
	var sendVal ssa.Value
	var sendPos token.Pos
	if so.selCase < 0 {
		send := sp.instr.(*ssa.Send)
		sendVal, sendPos = send.X, send.Pos()
	} else {
		sel := sp.instr.(*ssa.Select)
		sendVal, sendPos = sel.States[so.selCase].Send, sel.States[so.selCase].Pos
	}
	av, err := x.resolve(st.actors[sa].env, sendVal)
	if err != nil {
		return transition{}, err
	}
	msg := fillSend(av.recs, sendPos)
	var recvPos token.Pos
	if ro.selCase < 0 {
		recvPos = rp.instr.Pos()
	} else {
		recvPos = rp.instr.(*ssa.Select).States[ro.selCase].Pos
	}
	ns := st.clone()
	if so.selCase < 0 {
		ns.actors[sa].pc++
	} else {
		env := cloneEnv(st.actors[sa].env)
		sel := sp.instr.(*ssa.Select)
		x.setEnv(env, sel, selectTuple(so.selCase, false, numRecv(sel), -1, aval{}))
		ns.actors[sa].env = env
		ns.actors[sa].pc++
	}
	val := aval{recs: withRecv(msg, recvPos)}
	if ro.selCase < 0 {
		env := cloneEnv(st.actors[ra].env)
		recv := rp.instr.(*ssa.UnOp)
		if recv.CommaOk {
			x.setEnv(env, recv, aval{tuple: []aval{val, {hasB: true, bv: true}}})
		} else {
			x.setEnv(env, recv, val)
		}
		ns.actors[ra].env = env
		ns.actors[ra].pc++
	} else {
		env := cloneEnv(st.actors[ra].env)
		sel := rp.instr.(*ssa.Select)
		x.setEnv(env, sel, selectTuple(ro.selCase, true, numRecv(sel), recvIndexOf(sel, ro.selCase), val))
		ns.actors[ra].env = env
		ns.actors[ra].pc++
	}
	sendStep := Step{Actor: sa, Pos: sendPos, Action: ActionSend}
	recvStep := Step{Actor: ra, Pos: recvPos, Action: ActionReceive}
	steps := []Step{sendStep, recvStep}
	if sa > ra {
		steps = []Step{recvStep, sendStep}
	}
	return transition{next: ns, steps: steps}, nil
}

func numRecv(sel *ssa.Select) int {
	n := 0
	for _, s := range sel.States {
		if s.Dir == types.RecvOnly {
			n++
		}
	}
	return n
}

func recvIndexOf(sel *ssa.Select, stateIdx int) int {
	n := 0
	for i, s := range sel.States {
		if s.Dir != types.RecvOnly {
			continue
		}
		if i == stateIdx {
			return n
		}
		n++
	}
	return -1
}

// selectTuple builds the (index, recvOk, r_0, ...) result of a select. The
// branch index and receive-ok are determined by the communication outcome.
func selectTuple(chosen int, recvOk bool, nRecv int, chosenRecv int, val aval) aval {
	t := make([]aval, 2+nRecv)
	t[0] = aval{hasI: true, iv: int64(chosen)}
	t[1] = aval{hasB: true, bv: recvOk}
	if chosenRecv >= 0 {
		t[2+chosenRecv] = val
	}
	return aval{tuple: t}
}

// --- provenance records ----------------------------------------------------

// fillSend marks records that enter the channel network for the first time
// with this send position. Forwarded messages keep their original send.
func fillSend(recs []record, pos token.Pos) []record {
	if len(recs) == 0 {
		return nil
	}
	out := make([]record, len(recs))
	for i, r := range recs {
		if r.send == token.NoPos {
			r.send = pos
			r.recv = token.NoPos
		}
		out[i] = r
	}
	return out
}

// withRecv marks records consumed by a receive with this receive position,
// so a forwarded message reports its final receive.
func withRecv(recs []record, pos token.Pos) []record {
	if len(recs) == 0 {
		return nil
	}
	out := make([]record, len(recs))
	for i, r := range recs {
		r.recv = pos
		out[i] = r
	}
	return out
}

func unionRecs(a, b []record) []record {
	if len(a) == 0 {
		return b
	}
	if len(b) == 0 {
		return a
	}
	seen := map[record]bool{}
	var out []record
	for _, rs := range [][]record{a, b} {
		for _, r := range rs {
			if !seen[r] {
				seen[r] = true
				out = append(out, r)
			}
		}
	}
	sort.Slice(out, func(i, j int) bool { return lessRec(out[i], out[j]) })
	return out
}

func lessRec(a, b record) bool {
	if a.root != b.root {
		return a.root < b.root
	}
	if a.send != b.send {
		return a.send < b.send
	}
	return a.recv < b.recv
}

// --- state keys ------------------------------------------------------------

func (x *explorer) stateKey(st *netState) string {
	var b strings.Builder
	fmt.Fprintf(&b, "term=%t spawned=%t|", st.term, st.spawned)
	b.WriteString(x.actorKey(x.fn, st.actors[ActorEntry]))
	if st.spawned {
		b.WriteString(x.actorKey(st.gofn, st.actors[ActorGoroutine]))
	}
	for _, c := range st.chans {
		fmt.Fprintf(&b, "|C%d:%t[", c.cap, c.closed)
		for _, msg := range c.queue {
			b.WriteString(recsKey(msg))
			b.WriteString(",")
		}
		b.WriteString("]")
	}
	return b.String()
}

func (x *explorer) actorKey(fn *ssa.Function, a actorState) string {
	info := x.info(fn)
	var b strings.Builder
	fmt.Fprintf(&b, "A%d:%d:%d:%t:%t{", a.block, a.pc, a.prev, a.stuck, a.term)
	type kv struct {
		i int
		v ssa.Value
	}
	kvs := make([]kv, 0, len(a.env))
	for v := range a.env {
		kvs = append(kvs, kv{info.valIdx[v], v})
	}
	sort.Slice(kvs, func(i, j int) bool { return kvs[i].i < kvs[j].i })
	for _, p := range kvs {
		fmt.Fprintf(&b, "%d=%s;", p.i, avalKey(a.env[p.v]))
	}
	b.WriteString("}")
	return b.String()
}

func avalKey(a aval) string {
	var b strings.Builder
	b.WriteString(recsKey(a.recs))
	fmt.Fprintf(&b, ":c%d", a.ch)
	if a.hasI {
		fmt.Fprintf(&b, ":i%d", a.iv)
	}
	if a.hasB {
		fmt.Fprintf(&b, ":b%t", a.bv)
	}
	if a.tuple != nil {
		b.WriteString(":(")
		for _, t := range a.tuple {
			b.WriteString(avalKey(t))
			b.WriteString(",")
		}
		b.WriteString(")")
	}
	return b.String()
}

func recsKey(recs []record) string {
	var b strings.Builder
	for _, r := range recs {
		fmt.Fprintf(&b, "<%d,%d,%d>", r.root, r.send, r.recv)
	}
	return b.String()
}

// --- witnesses -------------------------------------------------------------

func concatSteps(a, b []Step) []Step {
	out := make([]Step, 0, len(a)+len(b))
	out = append(out, a...)
	out = append(out, b...)
	return out
}

func stepCmp(a, b Step) int {
	if a.Actor != b.Actor {
		return a.Actor - b.Actor
	}
	if a.Pos != b.Pos {
		if a.Pos < b.Pos {
			return -1
		}
		return 1
	}
	return strings.Compare(a.Action, b.Action)
}

// witnessLexCmp compares equal-length witnesses step by step using
// (Actor, Pos, Action); shorter witnesses order after longer ones.
func witnessLexCmp(a, b []Step) int {
	for i := 0; i < len(a) && i < len(b); i++ {
		if c := stepCmp(a[i], b[i]); c != 0 {
			return c
		}
	}
	return len(a) - len(b)
}

// witnessLess orders witnesses by length first, then lexicographically.
func witnessLess(a, b []Step) bool {
	if len(a) != len(b) {
		return len(a) < len(b)
	}
	return witnessLexCmp(a, b) < 0
}

func witnessLEQ(a, b []Step) bool {
	if len(a) != len(b) {
		return len(a) < len(b)
	}
	return witnessLexCmp(a, b) <= 0
}

type pqItem struct {
	st *netState
	w  []Step
}

type priorityQueue []*pqItem

func (q priorityQueue) Len() int            { return len(q) }
func (q priorityQueue) Less(i, j int) bool  { return witnessLess(q[i].w, q[j].w) }
func (q priorityQueue) Swap(i, j int)       { q[i], q[j] = q[j], q[i] }
func (q *priorityQueue) Push(x interface{}) { *q = append(*q, x.(*pqItem)) }
func (q *priorityQueue) Pop() interface{} {
	old := *q
	n := len(old)
	it := old[n-1]
	old[n-1] = nil
	*q = old[:n-1]
	return it
}

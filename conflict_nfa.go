// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package mux

import (
	"bytes"
	"encoding/binary"
	"regexp/syntax"
	"sort"
	"unicode"
)

// Witnesses are restricted to printable ASCII bytes from U+0021 through
// U+007E, with '?' (U+003F) and '#' (U+0023) excluded.
const (
	witnessMinByte = 0x21
	witnessMaxByte = 0x7E
)

// WitnessAlphabet is the ordered set of bytes a witness path may use.
var witnessAlphabet = buildWitnessAlphabet()

func buildWitnessAlphabet() []byte {
	alpha := make([]byte, 0, witnessMaxByte-witnessMinByte+1-2)
	for c := byte(witnessMinByte); ; c++ {
		if c != '?' && c != '#' {
			alpha = append(alpha, c)
		}
		if c == witnessMaxByte {
			break
		}
	}
	return alpha
}

// validatePatternSource rejects patterns that rely on features the
// analyzer must not approximate away: raw non-ASCII literals and Unicode
// property classes. Everything expressible inside the ASCII witness
// alphabet (including negated classes such as "[^/]+") is handled by the
// NFA builder.
func validatePatternSource(src string) error {
	for i := 0; i < len(src); i++ {
		if src[i] >= 0x80 {
			return ErrAnalysisUnsupported
		}
		if src[i] == '\\' && i+1 < len(src) && (src[i+1] == 'p' || src[i+1] == 'P') {
			return ErrAnalysisUnsupported
		}
	}
	return nil
}

// nfaEdge is a non-epsilon transition that accepts any byte in [lo, hi].
type nfaEdge struct {
	lo, hi byte
	to     int
}

// nfa is a Thompson NFA over the witness alphabet. Ordinary epsilon
// transitions are precomputed into closure. Two position-sensitive kinds
// are kept separate: start edges may only be crossed at string position 0
// (they model "^") and end edges may only be crossed when no more bytes
// follow (they model "$"; the witness alphabet contains no newlines, so
// line anchors behave identically over it).
type nfa struct {
	trans        [][]nfaEdge
	eps          [][]int
	startEps     [][]int
	endEps       [][]int
	closure      [][]int
	startClosure [][]int
	endClosure   [][]int
	start        int
	accept       int
}

type nfaBuilder struct {
	trans    [][]nfaEdge
	eps      [][]int
	startEps [][]int
	endEps   [][]int
}

type nfaFrag struct {
	start, accept int
}

func (b *nfaBuilder) state() int {
	b.trans = append(b.trans, nil)
	b.eps = append(b.eps, nil)
	b.startEps = append(b.startEps, nil)
	b.endEps = append(b.endEps, nil)
	return len(b.trans) - 1
}

func (b *nfaBuilder) addEdge(from int, lo, hi byte, to int) {
	b.trans[from] = append(b.trans[from], nfaEdge{lo: lo, hi: hi, to: to})
}

func (b *nfaBuilder) addEps(from, to int) {
	b.eps[from] = append(b.eps[from], to)
}

func (b *nfaBuilder) addStartEps(from, to int) {
	b.startEps[from] = append(b.startEps[from], to)
}

func (b *nfaBuilder) addEndEps(from, to int) {
	b.endEps[from] = append(b.endEps[from], to)
}

// closureOver collects states reachable from start using ordinary eps
// edges plus, when useStart/useEnd are true, the corresponding
// position-sensitive edges.
func (b *nfaBuilder) closureOver(start int, useStart, useEnd bool) []int {
	seen := map[int]bool{start: true}
	stack := []int{start}
	for len(stack) > 0 {
		s := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		for _, next := range b.eps[s] {
			if !seen[next] {
				seen[next] = true
				stack = append(stack, next)
			}
		}
		if useStart {
			for _, next := range b.startEps[s] {
				if !seen[next] {
					seen[next] = true
					stack = append(stack, next)
				}
			}
		}
		if useEnd {
			for _, next := range b.endEps[s] {
				if !seen[next] {
					seen[next] = true
					stack = append(stack, next)
				}
			}
		}
	}
	out := make([]int, 0, len(seen))
	for s := range seen {
		out = append(out, s)
	}
	sort.Ints(out)
	return out
}

// epsilonClosure returns the sorted set of states reachable from start using
// ordinary epsilon transitions only.
func (b *nfaBuilder) epsilonClosure(start int) []int {
	return b.closureOver(start, false, false)
}

func (b *nfaBuilder) finalize(start, accept int) *nfa {
	n := &nfa{
		trans:        b.trans,
		eps:          b.eps,
		startEps:     b.startEps,
		endEps:       b.endEps,
		start:        start,
		accept:       accept,
		closure:      make([][]int, len(b.trans)),
		startClosure: make([][]int, len(b.trans)),
		endClosure:   make([][]int, len(b.trans)),
	}
	for s := range b.trans {
		n.closure[s] = b.closureOver(s, false, false)
		n.startClosure[s] = b.closureOver(s, true, false)
		n.endClosure[s] = b.closureOver(s, false, true)
	}
	return n
}

// emptyFrag builds a fragment that accepts the empty string.
func (b *nfaBuilder) emptyFrag() nfaFrag {
	s, a := b.state(), b.state()
	b.addEps(s, a)
	return nfaFrag{s, a}
}

// deadFrag builds a fragment that accepts no witness-alphabet string.
func (b *nfaBuilder) deadFrag() nfaFrag {
	s, a := b.state(), b.state()
	return nfaFrag{s, a}
}

// byteSetFrag builds a fragment accepting any of the given ASCII bytes from
// a single start state. With no allowed bytes the fragment is dead.
func (b *nfaBuilder) byteSetFrag(runes []rune) (nfaFrag, error) {
	s, a := b.state(), b.state()
	f := nfaFrag{start: s, accept: a}
	allowed := map[byte]bool{}
	for _, r := range runes {
		if r < 0 || r > witnessMaxByte {
			continue // outside the witness alphabet: never exercisable
		}
		if r < witnessMinByte {
			continue
		}
		c := byte(r)
		if c == '?' || c == '#' {
			continue
		}
		allowed[c] = true
	}
	for c := range allowed {
		b.addEdge(s, c, c, a)
	}
	return f, nil
}

// literalFrag builds a fragment for a single ASCII rune. A rune outside the
// witness alphabet has no transition and therefore can never appear in a
// witness.
func (b *nfaBuilder) literalFrag(r rune) (nfaFrag, error) {
	if r < witnessMinByte || r > witnessMaxByte {
		return b.deadFrag(), nil
	}
	c := byte(r)
	if c == '?' || c == '#' {
		return b.deadFrag(), nil
	}
	return b.byteSetFrag([]rune{r})
}

// classFrag builds a fragment for a syntax char class given as sorted
// inclusive rune pairs. Ranges are intersected with the witness alphabet,
// so classes that also mention control or non-ASCII runes (e.g. "[^/]+")
// keep exactly the bytes a witness can actually use.
func (b *nfaBuilder) classFrag(runes []rune) (nfaFrag, error) {
	s, a := b.state(), b.state()
	f := nfaFrag{start: s, accept: a}
	for i := 0; i+1 < len(runes); i += 2 {
		lo, hi := runes[i], runes[i+1]
		if hi < witnessMinByte || lo > witnessMaxByte {
			continue
		}
		if lo < witnessMinByte {
			lo = witnessMinByte
		}
		if hi > witnessMaxByte {
			hi = witnessMaxByte
		}
		for r := lo; r <= hi; r++ {
			c := byte(r)
			if c == '?' || c == '#' {
				continue
			}
			b.addEdge(s, c, c, a)
		}
	}
	return f, nil
}

func (b *nfaBuilder) concatFrag(fs []nfaFrag) nfaFrag {
	if len(fs) == 0 {
		return b.emptyFrag()
	}
	for i := 0; i+1 < len(fs); i++ {
		b.addEps(fs[i].accept, fs[i+1].start)
	}
	return nfaFrag{start: fs[0].start, accept: fs[len(fs)-1].accept}
}

func (b *nfaBuilder) altFrag(fs []nfaFrag) nfaFrag {
	s, a := b.state(), b.state()
	for _, f := range fs {
		b.addEps(s, f.start)
		b.addEps(f.accept, a)
	}
	return nfaFrag{start: s, accept: a}
}

func (b *nfaBuilder) questFrag(f nfaFrag) nfaFrag {
	s, a := b.state(), b.state()
	b.addEps(s, f.start)
	b.addEps(s, a)
	b.addEps(f.accept, a)
	return nfaFrag{start: s, accept: a}
}

func (b *nfaBuilder) starFrag(f nfaFrag) nfaFrag {
	s, a := b.state(), b.state()
	b.addEps(s, f.start)
	b.addEps(s, a)
	b.addEps(f.accept, f.start)
	b.addEps(f.accept, a)
	return nfaFrag{start: s, accept: a}
}

func (b *nfaBuilder) plusFrag(f nfaFrag) nfaFrag {
	a := b.state()
	b.addEps(f.accept, f.start)
	b.addEps(f.accept, a)
	return nfaFrag{start: f.start, accept: a}
}

// anchorFrag builds a fragment that only crosses at the start (end==false,
// modeling "^") or the end (end==true, modeling "$") of the whole string.
func (b *nfaBuilder) anchorFrag(end bool) nfaFrag {
	s, a := b.state(), b.state()
	if end {
		b.addEndEps(s, a)
	} else {
		b.addStartEps(s, a)
	}
	return nfaFrag{s, a}
}

// foldRunes returns the simple-case-fold closure of an ASCII rune,
// restricting itself to ASCII members: non-ASCII fold targets can never be
// part of a witness anyway.
func foldRunes(r rune) []rune {
	out := []rune{r}
	seen := map[rune]bool{r: true}
	for x := unicode.SimpleFold(r); x != r && !seen[x]; x = unicode.SimpleFold(x) {
		seen[x] = true
		if x < 0x80 {
			out = append(out, x)
		}
	}
	return out
}

// build converts a parsed regexp into a Thompson fragment. It supports the
// regexp/syntax subset promised by AnalyzeConflicts: concatenation,
// alternation, character classes, repetition and anchors.
func (b *nfaBuilder) build(re *syntax.Regexp) (nfaFrag, error) {
	switch re.Op {
	case syntax.OpNoMatch:
		// A fragment with no path from start to accept.
		return b.deadFrag(), nil
	case syntax.OpEmptyMatch:
		return b.emptyFrag(), nil
	case syntax.OpLiteral:
		folded := re.Flags&syntax.FoldCase != 0
		fs := make([]nfaFrag, 0, len(re.Rune))
		for _, r := range re.Rune {
			if r >= 0x80 {
				return nfaFrag{}, ErrAnalysisUnsupported
			}
			var f nfaFrag
			var err error
			if folded {
				f, err = b.byteSetFrag(foldRunes(r))
			} else {
				f, err = b.literalFrag(r)
			}
			if err != nil {
				return nfaFrag{}, err
			}
			fs = append(fs, f)
		}
		if len(fs) == 1 {
			return fs[0], nil
		}
		return b.concatFrag(fs), nil
	case syntax.OpCharClass:
		return b.classFrag(re.Rune)
	case syntax.OpAnyCharNotNL, syntax.OpAnyChar:
		// Newline is outside the witness alphabet anyway.
		return b.classFrag([]rune{witnessMinByte, witnessMaxByte})
	case syntax.OpBeginLine, syntax.OpBeginText:
		// The witness alphabet contains no newline, so line and text
		// anchors coincide; they only cross at string position zero.
		return b.anchorFrag(false), nil
	case syntax.OpEndLine, syntax.OpEndText:
		// These only cross when no further bytes follow.
		return b.anchorFrag(true), nil
	case syntax.OpWordBoundary, syntax.OpNoWordBoundary:
		return nfaFrag{}, ErrAnalysisUnsupported
	case syntax.OpCapture:
		return b.build(re.Sub[0])
	case syntax.OpStar:
		f, err := b.build(re.Sub[0])
		if err != nil {
			return nfaFrag{}, err
		}
		return b.starFrag(f), nil
	case syntax.OpQuest:
		f, err := b.build(re.Sub[0])
		if err != nil {
			return nfaFrag{}, err
		}
		return b.questFrag(f), nil
	case syntax.OpPlus:
		f, err := b.build(re.Sub[0])
		if err != nil {
			return nfaFrag{}, err
		}
		return b.plusFrag(f), nil
	case syntax.OpRepeat:
		sub := re.Sub[0]
		parts := make([]nfaFrag, 0, re.Max+1)
		for i := 0; i < re.Min; i++ {
			f, err := b.build(sub)
			if err != nil {
				return nfaFrag{}, err
			}
			parts = append(parts, f)
		}
		switch {
		case re.Max == -1:
			f, err := b.build(sub)
			if err != nil {
				return nfaFrag{}, err
			}
			parts = append(parts, b.starFrag(f))
		default:
			for i := re.Min; i < re.Max; i++ {
				f, err := b.build(sub)
				if err != nil {
					return nfaFrag{}, err
				}
				parts = append(parts, b.questFrag(f))
			}
		}
		return b.concatFrag(parts), nil
	case syntax.OpConcat:
		fs := make([]nfaFrag, 0, len(re.Sub))
		for _, sub := range re.Sub {
			f, err := b.build(sub)
			if err != nil {
				return nfaFrag{}, err
			}
			fs = append(fs, f)
		}
		return b.concatFrag(fs), nil
	case syntax.OpAlternate:
		fs := make([]nfaFrag, 0, len(re.Sub))
		for _, sub := range re.Sub {
			f, err := b.build(sub)
			if err != nil {
				return nfaFrag{}, err
			}
			fs = append(fs, f)
		}
		return b.altFrag(fs), nil
	default:
		return nfaFrag{}, ErrAnalysisUnsupported
	}
}

// buildPathNFA compiles a path routeRegexp into a witness-alphabet NFA.
// Exact (Path) matchers anchor both ends; prefix (PathPrefix) matchers allow
// an arbitrary alphabet suffix after the pattern.
func buildPathNFA(rr *routeRegexp) (*nfa, error) {
	src := rr.regexp.String()
	if err := validatePatternSource(src); err != nil {
		return nil, err
	}
	re, err := syntax.Parse(src, syntax.Perl)
	if err != nil {
		return nil, err
	}
	b := &nfaBuilder{}
	f, err := b.build(re)
	if err != nil {
		return nil, err
	}
	start, accept := f.start, f.accept
	if rr.regexpType == regexpTypePrefix {
		// ^pattern followed by any suffix, including the empty one.
		ns, na := b.state(), b.state()
		b.addEps(ns, start)
		b.addEps(accept, na)
		for _, c := range witnessAlphabet {
			b.addEdge(na, c, c, na)
		}
		start, accept = ns, na
	}
	return b.finalize(start, accept), nil
}

// unconstrainedNFA accepts every non-empty witness-alphabet path. Mux path
// matching always sees a path beginning with "/", so the shortest accepted
// string is "/" itself. It models a leaf route that has no path matcher.
func unconstrainedNFA() *nfa {
	b := &nfaBuilder{}
	s, q, a := b.state(), b.state(), b.state()
	b.addEdge(s, '/', '/', q)
	for _, c := range witnessAlphabet {
		b.addEdge(q, c, c, q)
	}
	b.addEps(q, a)
	return b.finalize(s, a)
}

// prodNode records one visited product-automaton state and how it was reached.
type prodNode struct {
	sets   [][]int // epsilon-closure set in each component NFA
	depth  int
	parent string
	byte   byte
}

func encodeSets(sets [][]int) string {
	var buf bytes.Buffer
	var tmp [4]byte
	for _, set := range sets {
		binary.BigEndian.PutUint32(tmp[:], uint32(len(set)))
		buf.Write(tmp[:])
		for _, id := range set {
			binary.BigEndian.PutUint32(tmp[:], uint32(id))
			buf.Write(tmp[:])
		}
	}
	return buf.String()
}

func setContains(set []int, v int) bool {
	i := sort.SearchInts(set, v)
	return i < len(set) && set[i] == v
}

// transitionSet returns the closure set reached from set on byte c in n, or
// nil if no transition exists. Start anchors cannot be crossed after bytes
// have been consumed, so the plain closure is used here.
func transitionSet(n *nfa, set []int, c byte) []int {
	var dest []int
	for _, s := range set {
		for _, e := range n.trans[s] {
			if c >= e.lo && c <= e.hi {
				dest = append(dest, n.closure[e.to]...)
			}
		}
	}
	if len(dest) == 0 {
		return nil
	}
	sort.Ints(dest)
	return dedupSorted(dest)
}

func dedupSorted(in []int) []int {
	out := in[:1]
	for _, v := range in[1:] {
		if v != out[len(out)-1] {
			out = append(out, v)
		}
	}
	return out
}

// shortestIntersection explores the product automaton of the given NFAs and
// returns the shortest (then byte-lexicographically smallest) string accepted
// by every component.
//
// An empty witness with decided=true means the product automaton was fully
// explored and accepts nothing. decided=false is returned only when a budget
// ran out before disjointness could be established.
func shortestIntersection(nfas []*nfa, maxStates, maxWitnessBytes int) (witness string, decided bool, err error) {
	// The initial configuration may cross start anchors ("^"); later
	// configurations never can.
	startSets := make([][]int, len(nfas))
	for i, n := range nfas {
		startSets[i] = n.startClosure[n.start]
	}
	startKey := encodeSets(startSets)
	visited := map[string]*prodNode{
		startKey: {sets: startSets, depth: 0},
	}
	queue := []string{startKey}
	frontierLimited := false

	for len(queue) > 0 {
		key := queue[0]
		queue = queue[1:]
		node := visited[key]

		// Acceptance may cross end anchors ("$"), which require that no
		// more bytes follow.
		accepted := true
		for i, n := range nfas {
			reachesAccept := false
			for _, s := range node.sets[i] {
				if setContains(n.endClosure[s], n.accept) {
					reachesAccept = true
					break
				}
			}
			if !reachesAccept {
				accepted = false
				break
			}
		}
		// A real request's URL.Path is never empty (it starts with "/"),
		// so the zero-length start configuration is not a valid witness.
		if accepted && node.depth >= 1 {
			return reconstructWitness(visited, key), true, nil
		}
		if node.depth >= maxWitnessBytes {
			frontierLimited = true
			continue
		}

		for _, c := range witnessAlphabet {
			nextSets := make([][]int, len(nfas))
			ok := true
			for i, n := range nfas {
				next := transitionSet(n, node.sets[i], c)
				if next == nil {
					ok = false
					break
				}
				nextSets[i] = next
			}
			if !ok {
				continue
			}
			nextKey := encodeSets(nextSets)
			if _, seen := visited[nextKey]; seen {
				continue
			}
			if len(visited) >= maxStates {
				return "", false, ErrAnalysisBudget
			}
			visited[nextKey] = &prodNode{
				sets:   nextSets,
				depth:  node.depth + 1,
				parent: key,
				byte:   c,
			}
			queue = append(queue, nextKey)
		}
	}

	if frontierLimited {
		return "", false, ErrAnalysisBudget
	}
	return "", true, nil
}

func reconstructWitness(visited map[string]*prodNode, key string) string {
	var rev []byte
	for {
		node := visited[key]
		if node.parent == "" {
			break
		}
		rev = append(rev, node.byte)
		key = node.parent
	}
	for i, j := 0, len(rev)-1; i < j; i, j = i+1, j-1 {
		rev[i], rev[j] = rev[j], rev[i]
	}
	return string(rev)
}

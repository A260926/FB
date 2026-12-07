// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package mux

import (
	"errors"
	"fmt"
)

var (
	// ErrAnalysisUnsupported is returned by Router.AnalyzeConflicts when a
	// route uses a matching condition the analyzer cannot model without
	// executing user code or leaving the witness alphabet: host, header,
	// query or scheme matchers, MatcherFunc callbacks, non-ASCII literals,
	// Unicode character classes and similar constructs. The condition is
	// never silently ignored.
	ErrAnalysisUnsupported = errors.New("mux: conflict analysis does not support this route condition")

	// ErrAnalysisBudget is returned by Router.AnalyzeConflicts when the
	// automaton state or witness length budget is exhausted before a pair
	// of routes could either be shown to accept a common request or be
	// proven disjoint.
	ErrAnalysisBudget = errors.New("mux: conflict analysis exceeded its automaton budget")
)

// RouteConflict describes two leaf routes that can both accept the same
// request. RouteA and RouteB are ordered by registration traversal, so
// RouteA is always registered before RouteB. Method is the byte-smallest
// HTTP method accepted by both routes and Path is the shortest (then
// byte-lexicographically smallest) decoded URL path accepted by both.
type RouteConflict struct {
	RouteA *Route
	RouteB *Route
	Method string
	Path   string
}

// analyzedLeaf is one handler-carrying route together with the full set of
// path constraints inherited from its ancestor subrouter mounts.
type analyzedLeaf struct {
	route   *Route
	methods map[string]bool // nil means no Methods matcher: GET is assumed
	nfas    []*nfa
}

// analysisCollector carries the mutable state of one analysis walk.
type analysisCollector struct {
	leaves   []analyzedLeaf
	nfaCache map[string]*nfa
}

// AnalyzeConflicts statically finds pairs of registered routes that can
// accept the same request. It only inspects route definitions: handlers are
// never executed and no request is ever dispatched.
//
// The supported conditions are Path, PathPrefix, Methods and Subrouter
// inheritance/composition (including parameter patterns expressible with
// regexp/syntax: concatenation, alternation, character classes, repetition
// and anchors). Witness paths are drawn from printable ASCII bytes
// (U+0021..U+007E, excluding '?' and '#'). Unsupported conditions make the
// whole call fail with ErrAnalysisUnsupported instead of being ignored.
//
// Witnesses are computed by intersecting finite automata: the result is the
// shortest accepted path, ties broken by byte lexicographic order. maxStates
// bounds the number of product-automaton states visited per pair and
// maxWitnessBytes bounds the returned path length; both must be positive.
// If a budget runs out before disjointness can be proven, ErrAnalysisBudget
// is returned together with a nil result. The router is never modified.
func (r *Router) AnalyzeConflicts(maxStates, maxWitnessBytes int) ([]RouteConflict, error) {
	if maxStates <= 0 || maxWitnessBytes <= 0 {
		return nil, fmt.Errorf("mux: AnalyzeConflicts budgets must be positive, got maxStates=%d maxWitnessBytes=%d",
			maxStates, maxWitnessBytes)
	}

	c := &analysisCollector{nfaCache: make(map[string]*nfa)}
	if err := c.visitRouter(r, analysisChain{}); err != nil {
		return nil, err
	}

	conflicts := make([]RouteConflict, 0)
	for i := 0; i < len(c.leaves); i++ {
		for j := i + 1; j < len(c.leaves); j++ {
			a, b := c.leaves[i], c.leaves[j]
			method := commonMethod(a.methods, b.methods)
			if method == "" {
				continue // method sets are disjoint: no request can hit both
			}
			nfas := make([]*nfa, 0, len(a.nfas)+len(b.nfas)+1)
			nfas = append(nfas, a.nfas...)
			nfas = append(nfas, b.nfas...)
			if len(nfas) == 0 {
				// Neither route constrains the path; every real URL path is
				// accepted, and "/" is the shortest printable one.
				nfas = append(nfas, unconstrainedNFA())
			}
			witness, decided, err := shortestIntersection(nfas, maxStates, maxWitnessBytes)
			if err != nil {
				return nil, err
			}
			if !decided {
				return nil, ErrAnalysisBudget
			}
			if witness == "" {
				continue // proven disjoint within the witness alphabet
			}
			conflicts = append(conflicts, RouteConflict{
				RouteA: a.route,
				RouteB: b.route,
				Method: method,
				Path:   witness,
			})
		}
	}
	return conflicts, nil
}

// analysisChain is the accumulated matcher state carried down the router
// tree. A nil methods map means "no Methods matcher seen yet".
type analysisChain struct {
	nfas    []*nfa
	methods map[string]bool
}

// visitRouter walks a router depth-first in registration order, mirroring
// Router.Walk's traversal.
func (c *analysisCollector) visitRouter(router *Router, chain analysisChain) error {
	for _, rt := range router.routes {
		if rt.err != nil {
			return rt.err
		}
		if rt.buildOnly {
			// Build-only routes never match and therefore hide their
			// entire subtree from request matching.
			continue
		}
		if rt.useEncodedPath {
			return fmt.Errorf("mux: UseEncodedPath route %q: %w", rt.name, ErrAnalysisUnsupported)
		}

		// Copy the inherited NFA slice so sibling routes cannot clobber
		// each other's appends through a shared backing array.
		next := analysisChain{nfas: append([]*nfa(nil), chain.nfas...), methods: chain.methods}

		childRouters := make([]*Router, 0, 1)
		seenChildren := map[*Router]bool{}
		addChild := func(h *Router) {
			if h != nil && !seenChildren[h] {
				seenChildren[h] = true
				childRouters = append(childRouters, h)
			}
		}
		// A *Router used directly as the route handler dispatches into it.
		if h, ok := rt.handler.(*Router); ok {
			addChild(h)
		}

		for _, m := range rt.matchers {
			switch mm := m.(type) {
			case methodMatcher:
				local := make(map[string]bool, len(mm))
				for _, name := range mm {
					local[name] = true
				}
				next.methods = intersectMethods(next.methods, local)
			case *routeRegexp:
				switch mm.regexpType {
				case regexpTypePath, regexpTypePrefix:
					nfa, err := c.pathNFA(mm)
					if err != nil {
						return err
					}
					next.nfas = append(next.nfas, nfa)
				default:
					return fmt.Errorf("mux: host/query matcher on route %q: %w", rt.name, ErrAnalysisUnsupported)
				}
			case *Router:
				addChild(mm)
			case MatcherFunc:
				return fmt.Errorf("mux: MatcherFunc on route %q: %w", rt.name, ErrAnalysisUnsupported)
			case headerMatcher, headerRegexMatcher, schemeMatcher:
				return fmt.Errorf("mux: header/scheme matcher on route %q: %w", rt.name, ErrAnalysisUnsupported)
			default:
				return fmt.Errorf("mux: unknown matcher %T on route %q: %w", m, rt.name, ErrAnalysisUnsupported)
			}
		}

		switch len(childRouters) {
		case 0:
			if rt.handler != nil {
				c.leaves = append(c.leaves, analyzedLeaf{
					route:   rt,
					methods: next.methods,
					nfas:    next.nfas,
				})
			}
			// A bare mount with no handler and no subrouter matches nothing.
		case 1:
			// A route carrying a subrouter is a pure mount: its own handler
			// (if any) is not independently reachable, so it is not emitted
			// as a leaf; the constraints it accumulated are inherited.
			if err := c.visitRouter(childRouters[0], next); err != nil {
				return err
			}
		default:
			return fmt.Errorf("mux: route %q mounts multiple subrouters: %w", rt.name, ErrAnalysisUnsupported)
		}
	}
	return nil
}

// pathNFA builds (or reuses) the NFA for one path/prefix route regexp.
func (c *analysisCollector) pathNFA(rr *routeRegexp) (*nfa, error) {
	key := fmt.Sprintf("%d:%s", rr.regexpType, rr.regexp.String())
	if nfa, ok := c.nfaCache[key]; ok {
		return nfa, nil
	}
	nfa, err := buildPathNFA(rr)
	if err != nil {
		if errors.Is(err, ErrAnalysisUnsupported) {
			return nil, fmt.Errorf("mux: path pattern %q: %w", rr.template, err)
		}
		return nil, fmt.Errorf("mux: cannot analyze path pattern %q: %w", rr.template, err)
	}
	c.nfaCache[key] = nfa
	return nfa, nil
}

// intersectMethods combines an inherited method set (nil = no Methods
// matcher has been seen yet, so GET is selectable) with a route-local
// Methods matcher.
func intersectMethods(inherited, local map[string]bool) map[string]bool {
	if inherited == nil {
		out := make(map[string]bool, len(local))
		for m := range local {
			out[m] = true
		}
		return out
	}
	out := make(map[string]bool)
	for m := range inherited {
		if local[m] {
			out[m] = true
		}
	}
	return out
}

// commonMethod returns the byte-smallest HTTP method accepted by both
// method sets. A nil set means the route has no Methods matcher, in which
// case GET is the selectable method; an empty intersection means "no common
// method".
func commonMethod(a, b map[string]bool) string {
	setA, setB := a, b
	if setA == nil {
		setA = map[string]bool{"GET": true}
	}
	if setB == nil {
		setB = map[string]bool{"GET": true}
	}
	common := make(map[string]bool)
	for m := range setA {
		if setB[m] {
			common[m] = true
		}
	}
	if len(common) == 0 {
		return ""
	}
	return smallestMethod(common)
}

func smallestMethod(set map[string]bool) string {
	best := ""
	for m := range set {
		if best == "" || m < best {
			best = m
		}
	}
	return best
}

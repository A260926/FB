package stick

import (
	"bytes"
	"fmt"

	"github.com/tyler-sommer/stick/parse"
)

// recursiveLoop is the loop value bound in every iteration of a recursive
// for loop ({% for ... recursive %}).
//
// It carries the retained-sequence metadata for its own iteration and the
// recursion identity needed by `loop(children)`: calling it renders the same
// ForNode body over a child collection and returns the rendered fragment. A
// frame may be saved with `{% set branch = loop %}` and invoked later (for
// example from inside an inner ordinary for); the alias keeps referring to
// the exact iteration that created it, so a child level's depth and parent
// follow that owning iteration.
type recursiveLoop struct {
	state   *state
	forNode *parse.ForNode

	// depth is the 1-based level of this frame's sequence in the recursion
	// chain rooted at the template's recursive loop. depth0 is depth-1.
	depth int
	// parent is the loop value of the recursive iteration that initiated a
	// sub-call producing this frame's level. At the root it is the enclosing
	// outer loop's value (or nil).
	parent Value

	// Metadata describing this frame's position inside its retained sibling
	// sequence (never the raw candidate sequence).
	index     int
	index0    int
	revindex  int
	revindex0 int
	length    int
	first     bool
	last      bool
}

// loopCaller is implemented by loop values that can be invoked as a named
// function-style expression (`loop(children)` or an aliased `branch(...)`).
type loopCaller interface {
	CallLoop(args ...Value) (Value, error)
}

// CallLoop renders the recursive loop body over exactly one collection
// argument and returns the rendered fragment as a safe HTML value.
//
// The child rendering reads the call-site variable bindings through the
// scope chain, but a write barrier plus per-iteration scopes confine its
// loop variables, loop value and set assignments to the call. The caller's
// output writer and scope stack are restored before returning.
func (l *recursiveLoop) CallLoop(args ...Value) (Value, error) {
	if len(args) != 1 {
		return nil, fmt.Errorf("recursive loop call expects exactly one collection argument, got %d", len(args))
	}

	s := l.state
	prevOut := s.out
	buf := &bytes.Buffer{}
	s.out = buf

	s.scope.pushBarrier()
	defer s.scope.popBarrier()
	defer func() { s.out = prevOut }()

	if err := s.walkRecursiveFor(l.forNode, args[0], l.depth+1, l); err != nil {
		return nil, err
	}
	// The fragment is the product of walking the shared loop body, whose
	// PrintNodes the auto-escape visitor already rewrote with the content
	// escaper; every interpolated user value was escaped while rendering.
	// Mark the assembled fragment safe-for-HTML so the enclosing print's
	// escape pass treats it as already-escaped markup instead of escaping
	// it a second time. Static template text (tags, markup) is author
	// content and needs no escaping.
	return NewSafeValue(buf.String(), "html"), nil
}

// attr resolves a loop attribute by the names used in templates (lowercase
// Twig names and the capitalized spellings the map-backed loop exposed).
// The boolean result is false when the attribute is not provided, matching
// the map-backed loop's missing-key behavior.
func (l *recursiveLoop) attr(name string) (Value, bool) {
	switch name {
	case "index", "Index":
		return l.index, true
	case "index0", "Index0":
		return l.index0, true
	case "revindex", "Revindex":
		return l.revindex, true
	case "revindex0", "Revindex0":
		return l.revindex0, true
	case "length", "Length":
		return l.length, true
	case "first", "First":
		return l.first, true
	case "last", "Last":
		return l.last, true
	case "depth", "Depth":
		return l.depth, true
	case "depth0", "Depth0":
		return l.depth - 1, true
	case "parent", "Parent":
		if l.parent == nil {
			return nil, false
		}
		return l.parent, true
	default:
		return nil, false
	}
}

// recursiveCandidate is one element that survived the per-level filter.
type recursiveCandidate struct {
	key Value // Original Iterate key (raw position for slices/arrays).
	val Value // Candidate value.
}

// walkRecursiveFor executes one level of a recursive for loop.
//
// collection is the level's input (the node expression at the root, or the
// single argument of a loop call). depth is 1 for the template's own
// recursive loop and increments on every sub-call; parent is the loop value
// the new level's frames expose as `loop.parent`.
//
// When node.Filter is set, the condition is evaluated exactly once per raw
// candidate in Iterate order. Each evaluation gets a fresh scope binding the
// candidate key/value and reading the surrounding (call-site) variables, but
// no new layer `loop` is bound yet. Candidates failing the condition are
// discarded; the body and all loop.* metadata then operate solely on the
// retained sequence. If nothing is retained (or the input is nil/empty), the
// loop's else body is walked exactly once.
//
// No AST node or application object is mutated: filtering and frames are
// per-execution runtime state, so repeated sub-calls and concurrent
// Executes of one Env stay independent.
func (s *state) walkRecursiveFor(node *parse.ForNode, collection Value, depth int, parent Value) error {
	candidates := make([]recursiveCandidate, 0)
	_, err := Iterate(collection, func(k Value, v Value, _ Loop) (bool, error) {
		if node.Filter != nil {
			// Filter scope: candidate bindings are visible to the
			// condition, while the new layer's loop is deliberately not
			// bound. `loop` in the condition resolves to the call-site
			// loop (the initiating frame or enclosing outer loop).
			s.scope.push()
			defer s.scope.pop()
			if node.Key != "" {
				s.scope.setLocal(node.Key, k)
			}
			s.scope.setLocal(node.Val, v)
			cond, err := s.evalExpr(node.Filter)
			if err != nil {
				return true, err
			}
			if !CoerceBool(cond) {
				return false, nil
			}
		}
		candidates = append(candidates, recursiveCandidate{key: k, val: v})
		return false, nil
	})
	if err != nil {
		return err
	}

	n := len(candidates)
	if n == 0 {
		return s.walk(node.Else)
	}

	for i, cand := range candidates {
		s.scope.push()
		if node.Key != "" {
			s.scope.setLocal(node.Key, cand.key)
		}
		s.scope.setLocal(node.Val, cand.val)

		frame := &recursiveLoop{
			state:     s,
			forNode:   node,
			depth:     depth,
			parent:    parent,
			index:     i + 1,
			index0:    i,
			revindex:  n - i,
			revindex0: n - i - 1,
			length:    n,
			first:     i == 0,
			last:      i == n-1,
		}
		s.scope.setLocal("loop", frame)

		if err := s.walk(node.Body); err != nil {
			s.scope.pop()
			return err
		}
		s.scope.pop()
	}
	return nil
}

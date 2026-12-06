// Copyright 2013 Julien Schmidt. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be found
// in the LICENSE file.

package httprouter

import (
	"strings"
	"unicode"
	"unicode/utf8"
)

func min(a, b int) int {
	if a <= b {
		return a
	}
	return b
}

func longestCommonPrefix(a, b string) int {
	i := 0
	max := min(len(a), len(b))
	for i < max && a[i] == b[i] {
		i++
	}
	return i
}

// Search for a wildcard segment and check the name for invalid characters.
// Returns -1 as index, if no wildcard was found.
func findWildcard(path string) (wilcard string, i int, valid bool) {
	// Find start
	for start, c := range []byte(path) {
		// A wildcard starts with ':' (param) or '*' (catch-all)
		if c != ':' && c != '*' {
			continue
		}

		// Find end and check for invalid characters
		valid = true
		for end, c := range []byte(path[start+1:]) {
			switch c {
			case '/':
				return path[start : start+1+end], start, valid
			case ':', '*':
				valid = false
			}
		}
		return path[start:], start, valid
	}
	return "", -1, false
}

func countParams(path string) uint16 {
	var n uint16
	for i := range []byte(path) {
		switch path[i] {
		case ':', '*':
			n++
		}
	}
	return n
}

type nodeType uint8

const (
	static nodeType = iota // default
	root
	param
	catchAll
)

// ParamConstraint decides whether a single (non-empty, slash-free) path
// segment is accepted by a constrained parameter. It is supplied at route
// registration time and evaluated at lookup time, so the matching policy can
// be expressed with ordinary Go code instead of a regex embedded in the path.
type ParamConstraint func(segment string) bool

type node struct {
	path      string
	indices   string
	wildChild bool
	nType     nodeType
	priority  uint32
	children  []*node
	handle    Handle

	// constraint holds an optional predicate for a parameter node.
	// A nil predicate matches every non-empty segment.
	constraint ParamConstraint

	// group marks the synthetic parent introduced for the coexistence mode
	// (addRouteConstrained). A group owns a static branch in children/indices
	// plus one or more parameter branches. It never has a handle itself.
	group bool
}

// Increments priority of the given child and reorders if necessary
func (n *node) incrementChildPrio(pos int) int {
	cs := n.children
	cs[pos].priority++
	prio := cs[pos].priority

	// Adjust position (move to front)
	newPos := pos
	for ; newPos > 0 && cs[newPos-1].priority < prio; newPos-- {
		// Swap node positions
		cs[newPos-1], cs[newPos] = cs[newPos], cs[newPos-1]
	}

	// Build new index char string
	if newPos != pos {
		n.indices = n.indices[:newPos] + // Unchanged prefix, might be empty
			n.indices[pos:pos+1] + // The index char we move
			n.indices[newPos:pos] + n.indices[pos+1:] // Rest without char at 'pos'
	}

	return newPos
}

// addRoute adds a node with the given handle to the path.
// Not concurrency-safe!
func (n *node) addRoute(path string, handle Handle) {
	fullPath := path
	n.priority++

	// Empty tree
	if n.path == "" && n.indices == "" {
		n.insertChild(path, fullPath, handle)
		n.nType = root
		return
	}

walk:
	for {
		// Find the longest common prefix.
		// This also implies that the common prefix contains no ':' or '*'
		// since the existing key can't contain those chars.
		i := longestCommonPrefix(path, n.path)

		// Split edge
		if i < len(n.path) {
			child := node{
				path:       n.path[i:],
				wildChild:  n.wildChild,
				nType:      static,
				indices:    n.indices,
				children:   n.children,
				handle:     n.handle,
				priority:   n.priority - 1,
				constraint: n.constraint,
				group:      n.group,
			}

			n.children = []*node{&child}
			// []byte for proper unicode char conversion, see #65
			n.indices = string([]byte{n.path[i]})
			n.path = path[:i]
			n.handle = nil
			n.wildChild = false
		}

		// Make new node a child of this node
		if i < len(path) {
			path = path[i:]

			if n.wildChild {
				n = n.children[0]
				n.priority++

				// Check if the wildcard matches
				if len(path) >= len(n.path) && n.path == path[:len(n.path)] &&
					// Adding a child to a catchAll is not possible
					n.nType != catchAll &&
					// Check for longer wildcard, e.g. :name and :names
					(len(n.path) >= len(path) || path[len(n.path)] == '/') {
					continue walk
				} else {
					// Wildcard conflict
					pathSeg := path
					if n.nType != catchAll {
						pathSeg = strings.SplitN(pathSeg, "/", 2)[0]
					}
					prefix := fullPath[:strings.Index(fullPath, pathSeg)] + n.path
					panic("'" + pathSeg +
						"' in new path '" + fullPath +
						"' conflicts with existing wildcard '" + n.path +
						"' in existing prefix '" + prefix +
						"'")
				}
			}

			idxc := path[0]

			// '/' after param
			if n.nType == param && idxc == '/' && len(n.children) == 1 {
				n = n.children[0]
				n.priority++
				continue walk
			}

			// Check if a child with the next path byte exists
			for i, c := range []byte(n.indices) {
				if c == idxc {
					i = n.incrementChildPrio(i)
					n = n.children[i]
					continue walk
				}
			}

			// Otherwise insert it
			if idxc != ':' && idxc != '*' {
				// []byte for proper unicode char conversion, see #65
				n.indices += string([]byte{idxc})
				child := &node{}
				n.children = append(n.children, child)
				n.incrementChildPrio(len(n.indices) - 1)
				n = child
			}
			n.insertChild(path, fullPath, handle)
			return
		}

		// Otherwise add handle to current node
		if n.handle != nil {
			panic("a handle is already registered for path '" + fullPath + "'")
		}
		n.handle = handle
		return
	}
}

// addRouteConstrained adds a route in the coexistence mode. Unlike addRoute,
// a parameter segment may share a level with fixed branches and with other,
// differently constrained parameters:
//
//   - fixed branches are always tried first;
//   - then the constrained parameter branches in their registration order;
//   - finally the unconstrained parameter (a nil constraint).
//
// constraints maps each wildcard name of path to a predicate (use nil for an
// unconstrained parameter). The legacy conflict rules are left untouched; this
// is the only entry point that enables coexistence.
// Not concurrency-safe!
func (n *node) addRouteConstrained(path string, handle Handle, constraints map[string]ParamConstraint) {
	n.addRouteConstrainedWalk(path, handle, constraints)
	// Recompute priorities postorder: group ordering is fixed explicitly, so
	// priorities only need to stay a consistent handle count per subtree.
	n.recalcPriorities()
}

// recalcPriorities sets each node's priority to the number of handles in its
// subtree and returns that count.
func (n *node) recalcPriorities() uint32 {
	var prio uint32
	for i := range n.children {
		prio += n.children[i].recalcPriorities()
	}
	if n.handle != nil {
		prio++
	}
	n.priority = prio
	return prio
}

func (n *node) addRouteConstrainedWalk(path string, handle Handle, constraints map[string]ParamConstraint) {
	fullPath := path

	// Empty tree: build directly from the root so it keeps the leading-slash
	// prefix (e.g. root.path = "/files/..."), just like addRoute. Routing the
	// first route through a fresh "/" index child would create an empty root
	// that breaks the case-insensitive walker's rune handling.
	if n.path == "" && n.indices == "" && !n.group && len(n.children) == 0 {
		n.nType = root
		for {
			next, rest, done := n.insertOneWildcard(path, fullPath, handle, constraints)
			if done {
				return
			}
			n, path = next, rest
		}
	}

walk:
	for {
		i := longestCommonPrefix(path, n.path)

		// A catch-all registered at a segment that already owns a group must
		// join that group instead of splitting the edge: its leading '/' would
		// otherwise be consumed before the group is reached.
		if i < len(path) && path[i] == '/' && i+1 < len(path) && path[i+1] == '*' &&
			len(n.children) == 1 && n.children[0].group {
			n = n.children[0]
			path = path[i:]
			continue walk
		}

		// Split edge
		if i < len(n.path) {
			child := node{
				path:       n.path[i:],
				wildChild:  n.wildChild,
				nType:      static,
				indices:    n.indices,
				children:   n.children,
				handle:     n.handle,
				priority:   n.priority - 1,
				constraint: n.constraint,
				group:      n.group,
			}

			n.children = []*node{&child}
			// []byte for proper unicode char conversion, see #65
			n.indices = string([]byte{n.path[i]})
			n.path = path[:i]
			n.handle = nil
			n.wildChild = false
			n.constraint = nil
			n.group = false
		}

		if i < len(path) {
			path = path[i:]
			idxc := path[0]

			// Descend into the synthetic group node that owns both the static
			// branch and the parameter branches of this segment.
			if len(n.children) == 1 && n.children[0].group {
				n = n.children[0]
				continue walk
			}

			// Inside a group: follow a static branch, or open a parameter
			// branch through insertOneWildcard.
			if n.group {
				// A wildcard segment is handled directly. A catch-all keeps
				// its leading slash ("/*name"), so a bare '/' is not a fixed
				// segment here.
				if idxc == ':' || idxc == '*' ||
					(idxc == '/' && len(path) > 1 && path[1] == '*') {
					next, rest, done := n.insertOneWildcard(path, fullPath, handle, constraints)
					if done {
						return
					}
					n, path = next, rest
					continue walk
				}

				// Reuse an existing static branch ...
				found := false
				for idx, c := range []byte(n.indices) {
					if c == idxc {
						n = n.children[idx]
						found = true
						break
					}
				}
				if found {
					continue walk
				}
				// ... otherwise create one and insert the remainder into it
				// directly (an empty intermediate node would break the
				// case-insensitive walker's rune handling).
				child := n.staticGroupChild(idxc)
				next, rest, done := child.insertOneWildcard(path, fullPath, handle, constraints)
				if done {
					return
				}
				n, path = next, rest
				continue walk
			}

			if n.wildChild {
				// A legacy (single) wildcard child exists. Coexistence is only
				// available through the constrained interface, so a fixed
				// sibling still conflicts the way it always did.
				if idxc != ':' && idxc != '*' {
					n.wildcardConflictPanic(path, fullPath)
				}

				n = n.children[0]

				if len(path) >= len(n.path) && n.path == path[:len(n.path)] &&
					n.nType != catchAll &&
					(len(n.path) >= len(path) || path[len(n.path)] == '/') {
					continue walk
				}

				// Wildcard conflict
				pathSeg := path
				if n.nType != catchAll {
					pathSeg = strings.SplitN(pathSeg, "/", 2)[0]
				}
				prefix := fullPath[:strings.Index(fullPath, pathSeg)] + n.path
				panic("'" + pathSeg +
					"' in new path '" + fullPath +
					"' conflicts with existing wildcard '" + n.path +
					"' in existing prefix '" + prefix +
					"'")
			}

			// '/' after param
			if n.nType == param && idxc == '/' && len(n.children) == 1 {
				n = n.children[0]
				continue walk
			}

			// Check if a child with the next path byte exists
			for idx, c := range []byte(n.indices) {
				if c == idxc {
					n = n.children[idx]
					continue walk
				}
			}

			// Otherwise create a fresh node and insert the remainder.
			if idxc != ':' && idxc != '*' {
				n.indices += string([]byte{idxc})
				child := &node{}
				n.children = append(n.children, child)
				n = child
			}
			next, rest, done := n.insertOneWildcard(path, fullPath, handle, constraints)
			if done {
				return
			}
			n, path = next, rest
			continue
		}

		// Otherwise add handle to current node
		if n.handle != nil {
			panic("a handle is already registered for path '" + fullPath + "'")
		}
		n.handle = handle
		return
	}
}

// staticGroupChild follows an existing static branch of a group, or creates a
// new one ahead of all parameter branches (fixed branches win first).
func (n *node) staticGroupChild(idxc byte) *node {
	for i, c := range []byte(n.indices) {
		if c == idxc {
			return n.children[i]
		}
	}

	// Count the static branches; they always precede parameter branches.
	pos := len(n.indices)
	child := &node{}
	n.children = append(n.children, nil)
	copy(n.children[pos+1:], n.children[pos:])
	n.children[pos] = child
	n.indices += string([]byte{idxc})
	return child
}

// wildcardConflictPanic reproduces the legacy panic for a fixed segment that
// would collide with a single wildcard child registered via the old interface.
func (n *node) wildcardConflictPanic(path, fullPath string) {
	wild := n.children[0]
	pathSeg := strings.SplitN(path, "/", 2)[0]
	prefix := fullPath[:strings.Index(fullPath, pathSeg)] + wild.path
	panic("'" + pathSeg +
		"' in new path '" + fullPath +
		"' conflicts with existing wildcard '" + wild.path +
		"' in existing prefix '" + prefix +
		"'")
}

// insertOneWildcard handles the first (leftmost) wildcard in path below the
// current node, introducing a group where a parameter coexists with fixed
// branches or other parameters. It returns the node and remaining path the
// outer walk should continue with, or done=true once the handle is placed.
func (n *node) insertOneWildcard(path, fullPath string, handle Handle, constraints map[string]ParamConstraint) (next *node, rest string, done bool) {
	wildcard, i, valid := findWildcard(path)
	if i < 0 { // No wildcard found: a plain static tail.
		if n.handle != nil {
			panic("a handle is already registered for path '" + fullPath + "'")
		}
		n.path = path
		n.handle = handle
		return nil, "", true
	}

	if !valid {
		panic("only one wildcard per path segment is allowed, has: '" +
			wildcard + "' in path '" + fullPath + "'")
	}
	if len(wildcard) < 2 {
		panic("wildcards must be named with a non-empty name in path '" + fullPath + "'")
	}

	if wildcard[0] == ':' { // named parameter
		name := wildcard[1:]

		if i > 0 {
			// Insert prefix before the current wildcard
			n.path = path[:i]
			path = path[i:]
		}

		group := n.parameterGroup()

		// Reuse an existing branch for the same parameter name; otherwise
		// register a new branch in constraint/registration order.
		param := group.lookupParam(name)
		if param == nil {
			param = group.appendParam(wildcard, constraints[name])
		} else if (param.constraint == nil) != (constraints[name] == nil) {
			panic("parameter ':" + name + "' in path '" + fullPath +
				"' is already registered with a different constraint")
		}

		if len(wildcard) < len(path) {
			// The remainder starts with '/'.
			rest = path[len(wildcard):]

			if len(param.children) == 0 {
				// First suffix below this parameter: build it directly into a
				// single child (e.g. param -> "/history"), mirroring the legacy
				// shape. An extra empty index node here would break the
				// case-insensitive walker's rune handling.
				child := &node{}
				param.children = []*node{child}
				subPath := rest
				for {
					next, subRest, done := child.insertOneWildcard(subPath, fullPath, handle, constraints)
					if done {
						return nil, "", true
					}
					child, subPath = next, subRest
				}
			}

			// A suffix already exists; let the outer walk split the shared edge
			// (e.g. "/x" and "/y" diverge into a common "/" parent).
			return param.children[0], rest, false
		}

		if param.handle != nil {
			panic("a handle is already registered for path '" + fullPath + "'")
		}
		param.handle = handle
		return nil, "", true
	}

	// catch-all
	if i+len(wildcard) != len(path) {
		panic("catch-all routes are only allowed at the end of the path in path '" + fullPath + "'")
	}

	var group *node
	var leafPath string

	if n.group {
		// Called on the segment's group. The path is either "/*rest" or,
		// after an edge split consumed the slash, "*rest"; in both cases the
		// leaf must carry the leading slash.
		if i > 0 && path[i-1] != '/' {
			panic("no / before catch-all in path '" + fullPath + "'")
		}
		group = n
		leafPath = "/" + wildcard
	} else {
		if len(n.path) > 0 && n.path[len(n.path)-1] == '/' {
			panic("catch-all conflicts with existing handle for the path segment root in path '" + fullPath + "'")
		}

		// Currently fixed width 1 for '/'
		i--
		if path[i] != '/' {
			panic("no / before catch-all in path '" + fullPath + "'")
		}

		n.path = path[:i]
		group = n.parameterGroup()
		leafPath = path[i:]
	}

	if group.hasCatchAll() {
		panic("a handle is already registered for path '" + fullPath + "'")
	}

	// First node: catchAll node with empty path
	catchNode := &node{
		wildChild: true,
		nType:     catchAll,
	}
	group.appendCatchAll(catchNode)

	// Second node: node holding the variable
	catchNode.children = []*node{{
		path:   leafPath,
		nType:  catchAll,
		handle: handle,
	}}
	return nil, "", true
}

// parameterGroup returns the group node owning the parameter branches of the
// current segment, creating it (and relocating any pre-existing single
// wildcard child) if necessary.
func (n *node) parameterGroup() *node {
	if n.group {
		return n
	}

	group := &node{group: true, priority: n.priority}

	if n.wildChild {
		// Relocate the single legacy wildcard child into the new group, keeping
		// it as the sole (unconstrained, last) parameter branch.
		wild := n.children[0]
		group.children = []*node{wild}
		n.wildChild = false
	} else {
		// Fixed branches, if any, stay first and keep their index bytes.
		group.indices = n.indices
		group.children = n.children
		n.indices = ""
	}

	n.children = []*node{group}
	return group
}

// lookupParam finds a parameter branch registered under name.
func (g *node) lookupParam(name string) *node {
	for _, child := range g.children {
		if child.nType == param && child.path == ":"+name {
			return child
		}
	}
	return nil
}

// appendParam registers a new parameter branch behind the static branches.
// Constrained parameters keep their registration order and stay ahead of the
// unconstrained one, which itself stays ahead of any catch-all branch.
func (g *node) appendParam(path string, c ParamConstraint) *node {
	child := &node{
		nType:      param,
		path:       path,
		constraint: c,
		priority:   1,
	}

	// Static branches are tracked in indices; only wildcard siblings follow.
	pos := len(g.indices)
	if c != nil {
		for pos < len(g.children) &&
			g.children[pos].nType == param && g.children[pos].constraint != nil {
			pos++
		}
	} else {
		for pos < len(g.children) && g.children[pos].nType == param {
			pos++
		}
	}
	g.children = append(g.children, nil)
	copy(g.children[pos+1:], g.children[pos:])
	g.children[pos] = child
	return child
}

// appendCatchAll attaches a catch-all branch, keeping it behind any parameter
// branches of the same segment.
func (g *node) appendCatchAll(child *node) {
	pos := len(g.children)
	g.children = append(g.children, nil)
	copy(g.children[pos+1:], g.children[pos:])
	g.children[pos] = child
}

func (n *node) insertChild(path, fullPath string, handle Handle) {
	for {
		// Find prefix until first wildcard
		wildcard, i, valid := findWildcard(path)
		if i < 0 { // No wilcard found
			break
		}

		// The wildcard name must not contain ':' and '*'
		if !valid {
			panic("only one wildcard per path segment is allowed, has: '" +
				wildcard + "' in path '" + fullPath + "'")
		}

		// Check if the wildcard has a name
		if len(wildcard) < 2 {
			panic("wildcards must be named with a non-empty name in path '" + fullPath + "'")
		}

		// Check if this node has existing children which would be
		// unreachable if we insert the wildcard here
		if len(n.children) > 0 {
			panic("wildcard segment '" + wildcard +
				"' conflicts with existing children in path '" + fullPath + "'")
		}

		// param
		if wildcard[0] == ':' {
			if i > 0 {
				// Insert prefix before the current wildcard
				n.path = path[:i]
				path = path[i:]
			}

			n.wildChild = true
			child := &node{
				nType: param,
				path:  wildcard,
			}
			n.children = []*node{child}
			n = child
			n.priority++

			// If the path doesn't end with the wildcard, then there
			// will be another non-wildcard subpath starting with '/'
			if len(wildcard) < len(path) {
				path = path[len(wildcard):]
				child := &node{
					priority: 1,
				}
				n.children = []*node{child}
				n = child
				continue
			}

			// Otherwise we're done. Insert the handle in the new leaf
			n.handle = handle
			return
		}

		// catchAll
		if i+len(wildcard) != len(path) {
			panic("catch-all routes are only allowed at the end of the path in path '" + fullPath + "'")
		}

		if len(n.path) > 0 && n.path[len(n.path)-1] == '/' {
			panic("catch-all conflicts with existing handle for the path segment root in path '" + fullPath + "'")
		}

		// Currently fixed width 1 for '/'
		i--
		if path[i] != '/' {
			panic("no / before catch-all in path '" + fullPath + "'")
		}

		n.path = path[:i]

		// First node: catchAll node with empty path
		child := &node{
			wildChild: true,
			nType:     catchAll,
		}
		n.children = []*node{child}
		n.indices = string('/')
		n = child
		n.priority++

		// Second node: node holding the variable
		child = &node{
			path:     path[i:],
			nType:    catchAll,
			handle:   handle,
			priority: 1,
		}
		n.children = []*node{child}

		return
	}

	// If no wildcard was found, simply insert the path and handle
	n.path = path
	n.handle = handle
}

// search carries the mutable state of a single getValue lookup across the
// recursive, backtracking matcher.
type search struct {
	newParams func() *Params
	ps        *Params
}

// addParam appends a parameter and returns the previous slice length, which can
// later be passed to rollback when the candidate branch fails.
func (s *search) addParam(key, value string) int {
	if s.newParams == nil {
		return 0
	}
	if s.ps == nil {
		s.ps = s.newParams()
	}
	saved := len(*s.ps)
	*s.ps = (*s.ps)[:saved+1]
	(*s.ps)[saved] = Param{Key: key, Value: value}
	return saved
}

func (s *search) rollback(saved int) {
	if s.ps != nil {
		*s.ps = (*s.ps)[:saved]
	}
}

// snapshot returns the current parameter count for a later rollback.
func (s *search) snapshot() int {
	if s.ps == nil {
		return 0
	}
	return len(*s.ps)
}

// Returns the handle registered with the given path (key). The values of
// wildcards are saved to a map.
// If no handle can be found, a TSR (trailing slash redirect) recommendation is
// made if a handle exists with an extra (without the) trailing slash for the
// given path.
//
// Matching is backtracking: when a fixed branch or a constrained parameter
// branch cannot complete the path, the matcher returns to the same segment and
// tries the next candidate, discarding any parameters collected by the failed
// branch. Exactly one handle is ever returned.
func (n *node) getValue(path string, params func() *Params) (handle Handle, ps *Params, tsr bool) {
	s := &search{newParams: params}
	handle, tsr = n.match(path, s)
	return handle, s.ps, tsr
}

// match walks the (sub)tree rooted at n for the remaining path.
func (n *node) match(path string, s *search) (handle Handle, tsr bool) {
	// Group nodes carry no path themselves; they branch over one segment.
	if n.group {
		return n.matchGroup(path, s)
	}

	prefix := n.path

	if len(path) > len(prefix) {
		if path[:len(prefix)] != prefix {
			return nil, tsrOnMismatch(path, prefix, n)
		}
		path = path[len(prefix):]

		// Coexistence mode: the segment's candidates live in a group child.
		if len(n.children) == 1 && n.children[0].group {
			return n.children[0].matchGroup(path, s)
		}

		if !n.wildChild {
			idxc := path[0]
			for i, c := range []byte(n.indices) {
				if c == idxc {
					return n.children[i].match(path, s)
				}
			}

			// Nothing found. Recommend dropping a trailing slash if a leaf
			// exists for the path without it.
			return nil, path == "/" && n.handle != nil
		}

		// Legacy single wildcard child.
		return n.matchWildcard(n.children[0], path, s)
	}

	if path == prefix {
		// We reached the node that may hold the handle.
		if n.handle != nil {
			return n.handle, false
		}

		// A group owns the next segment; with the path exhausted only a
		// catch-all can be reached by appending a slash.
		if len(n.children) == 1 && n.children[0].group {
			return nil, n.children[0].hasCatchAll()
		}

		if path == "/" && n.wildChild && n.nType != root {
			return nil, true
		}
		if path == "/" && n.nType == static {
			return nil, true
		}

		// Look for a handle at this path plus a trailing slash.
		for i, c := range []byte(n.indices) {
			if c == '/' {
				child := n.children[i]
				return nil, (len(child.path) == 1 && child.handle != nil) ||
					(child.nType == catchAll && child.children[0].handle != nil)
			}
		}
		return nil, false
	}

	return nil, tsrOnMismatch(path, prefix, n)
}

// tsrOnMismatch reproduces the legacy trailing-slash recommendation when the
// remaining path is a prefix of the current node's path (or does not match it).
func tsrOnMismatch(path, prefix string, n *node) bool {
	return path == "/" ||
		(len(prefix) == len(path)+1 && prefix[len(path)] == '/' &&
			path == prefix[:len(prefix)-1] && n.handle != nil)
}

// matchGroup evaluates the candidates of one path segment in priority order:
// the fixed branch first, then constrained parameter branches in registration
// order, then the unconstrained parameter, and finally a catch-all.
func (g *node) matchGroup(path string, s *search) (handle Handle, tsr bool) {
	// 1. Fixed branch. A failed fixed branch must leave no parameters behind
	// before the parameter candidates are tried.
	if idxc := path[0]; idxc != 0 {
		for i, c := range []byte(g.indices) {
			if c == idxc {
				saved := s.snapshot()
				h, t := g.children[i].match(path, s)
				if h != nil {
					return h, false
				}
				s.rollback(saved)
				if t {
					tsr = true
				}
				break
			}
		}
	}

	// 2. Wildcard branches. Static branches occupy indices[:len(g.indices)].
	for _, child := range g.children[len(g.indices):] {
		saved := s.snapshot()
		switch child.nType {
		case param:
			h, t := g.matchParamBranch(child, path, s)
			if h != nil {
				return h, false
			}
			if t {
				tsr = true
			}
		case catchAll:
			if h := g.matchCatchAllBranch(child, path, s); h != nil {
				return h, false
			}
		}
		// Discard parameters collected by the failed candidate so the next
		// branch (and the caller) starts from a clean list.
		s.rollback(saved)
	}
	return nil, tsr
}

// matchParamBranch tries a single parameter branch against the next segment.
// The caller (matchGroup) is responsible for rolling back any parameters if
// the branch does not produce a handle.
func (g *node) matchParamBranch(pn *node, path string, s *search) (handle Handle, tsr bool) {
	end := 0
	for end < len(path) && path[end] != '/' {
		end++
	}

	// Parameters match a single, non-empty segment.
	if end == 0 {
		return nil, false
	}
	segment := path[:end]
	if pn.constraint != nil && !pn.constraint(segment) {
		return nil, false
	}

	s.addParam(pn.path[1:], segment)

	if end < len(path) {
		// The path continues beyond this segment.
		if len(pn.children) > 0 {
			h, t := pn.children[0].match(path[end:], s)
			if h != nil {
				return h, false
			}
			return nil, t || len(path) == end+1
		}
		return nil, len(path) == end+1
	}

	// The segment ends the path.
	if pn.handle != nil {
		return pn.handle, false
	}
	if len(pn.children) == 1 {
		child := pn.children[0]
		return nil, (child.path == "/" && child.handle != nil) ||
			(child.path == "" && child.indices == "/")
	}
	return nil, false
}

// matchCatchAllBranch evaluates a catch-all branch. cn is the empty catchAll
// intermediate node; its child holds the "/*name" leaf and the handle.
func (g *node) matchCatchAllBranch(cn *node, path string, s *search) Handle {
	leaf := cn.children[0]
	// A group has already consumed the separating '/', so the catch-all value
	// (which conventionally includes it) is restored here.
	value := path
	if len(value) == 0 || value[0] != '/' {
		value = "/" + value
	}
	s.addParam(leaf.path[2:], value)
	if leaf.handle != nil {
		return leaf.handle
	}
	return nil
}

// matchWildcard handles a legacy single wildcard child (routes registered via
// the original addRoute interface, which never creates groups). There are no
// sibling candidates, so collected parameters are retained exactly as the
// original matcher did, even when the path only yields a TSR recommendation.
func (n *node) matchWildcard(wn *node, path string, s *search) (handle Handle, tsr bool) {
	switch wn.nType {
	case param:
		end := 0
		for end < len(path) && path[end] != '/' {
			end++
		}

		s.addParam(wn.path[1:], path[:end])

		if end < len(path) {
			if len(wn.children) > 0 {
				h, t := wn.children[0].match(path[end:], s)
				if h != nil {
					return h, false
				}
				return nil, t || len(path) == end+1
			}
			return nil, len(path) == end+1
		}

		if wn.handle != nil {
			return wn.handle, false
		}
		if len(wn.children) == 1 {
			child := wn.children[0]
			return nil, (child.path == "/" && child.handle != nil) ||
				(child.path == "" && child.indices == "/")
		}
		return nil, false

	case catchAll:
		// Reached via a wildChild intermediate: wn is the "/*name" leaf,
		// which carries both the parameter name and the handle.
		s.addParam(wn.path[2:], path)
		if wn.handle != nil {
			return wn.handle, false
		}
		return nil, false

	default:
		panic("invalid node type")
	}
}

// hasCatchAll reports whether the group contains a catch-all branch with a
// handle, used for trailing-slash recommendations on the segment's prefix.
func (g *node) hasCatchAll() bool {
	for _, child := range g.children[len(g.indices):] {
		if child.nType == catchAll && child.children[0].handle != nil {
			return true
		}
	}
	return false
}

// Makes a case-insensitive lookup of the given path and tries to find a handler.
// It can optionally also fix trailing slashes.
// It returns the case-corrected path and a bool indicating whether the lookup
// was successful.
func (n *node) findCaseInsensitivePath(path string, fixTrailingSlash bool) (fixedPath string, found bool) {
	const stackBufSize = 128

	// Use a static sized buffer on the stack in the common case.
	// If the path is too long, allocate a buffer on the heap instead.
	buf := make([]byte, 0, stackBufSize)
	if l := len(path) + 1; l > stackBufSize {
		buf = make([]byte, 0, l)
	}

	ciPath := n.findCaseInsensitivePathRec(
		path,
		buf,       // Preallocate enough memory for new path
		[4]byte{}, // Empty rune buffer
		fixTrailingSlash,
	)

	return string(ciPath), ciPath != nil
}

// Shift bytes in array by n bytes left
func shiftNRuneBytes(rb [4]byte, n int) [4]byte {
	switch n {
	case 0:
		return rb
	case 1:
		return [4]byte{rb[1], rb[2], rb[3], 0}
	case 2:
		return [4]byte{rb[2], rb[3]}
	case 3:
		return [4]byte{rb[3]}
	default:
		return [4]byte{}
	}
}

// Recursive case-insensitive lookup function used by n.findCaseInsensitivePath
func (n *node) findCaseInsensitivePathRec(path string, ciPath []byte, rb [4]byte, fixTrailingSlash bool) []byte {
	// A coexistence group owns no path prefix; it branches over one segment.
	if n.group {
		return n.findCaseInsensitiveGroup(path, ciPath, fixTrailingSlash)
	}

	npLen := len(n.path)

walk: // Outer loop for walking the tree
	for len(path) >= npLen && (npLen == 0 || strings.EqualFold(path[1:npLen], n.path[1:])) {
		// Add common prefix to result
		oldPath := path
		path = path[npLen:]
		ciPath = append(ciPath, n.path...)

		if len(path) > 0 {
			// Coexistence mode: dispatch to the group owning this segment.
			if len(n.children) == 1 && n.children[0].group {
				return n.children[0].findCaseInsensitiveGroup(path, ciPath, fixTrailingSlash)
			}

			// If this node does not have a wildcard (param or catchAll) child,
			// we can just look up the next child node and continue to walk down
			// the tree
			if !n.wildChild {
				// Skip rune bytes already processed
				rb = shiftNRuneBytes(rb, npLen)

				if rb[0] != 0 {
					// Old rune not finished
					idxc := rb[0]
					for i, c := range []byte(n.indices) {
						if c == idxc {
							// continue with child node
							n = n.children[i]
							npLen = len(n.path)
							continue walk
						}
					}
				} else {
					// Process a new rune
					var rv rune

					// Find rune start.
					// Runes are up to 4 byte long,
					// -4 would definitely be another rune.
					var off int
					for max := min(npLen, 3); off < max; off++ {
						if i := npLen - off; utf8.RuneStart(oldPath[i]) {
							// read rune from cached path
							rv, _ = utf8.DecodeRuneInString(oldPath[i:])
							break
						}
					}

					// Calculate lowercase bytes of current rune
					lo := unicode.ToLower(rv)
					utf8.EncodeRune(rb[:], lo)

					// Skip already processed bytes
					rb = shiftNRuneBytes(rb, off)

					idxc := rb[0]
					for i, c := range []byte(n.indices) {
						// Lowercase matches
						if c == idxc {
							// must use a recursive approach since both the
							// uppercase byte and the lowercase byte might exist
							// as an index
							if out := n.children[i].findCaseInsensitivePathRec(
								path, ciPath, rb, fixTrailingSlash,
							); out != nil {
								return out
							}
							break
						}
					}

					// If we found no match, the same for the uppercase rune,
					// if it differs
					if up := unicode.ToUpper(rv); up != lo {
						utf8.EncodeRune(rb[:], up)
						rb = shiftNRuneBytes(rb, off)

						idxc := rb[0]
						for i, c := range []byte(n.indices) {
							// Uppercase matches
							if c == idxc {
								// Continue with child node
								n = n.children[i]
								npLen = len(n.path)
								continue walk
							}
						}
					}
				}

				// Nothing found. We can recommend to redirect to the same URL
				// without a trailing slash if a leaf exists for that path
				if fixTrailingSlash && path == "/" && n.handle != nil {
					return ciPath
				}
				return nil
			}

			n = n.children[0]
			switch n.nType {
			case param:
				// Find param end (either '/' or path end)
				end := 0
				for end < len(path) && path[end] != '/' {
					end++
				}

				// Add param value to case insensitive path
				ciPath = append(ciPath, path[:end]...)

				// We need to go deeper!
				if end < len(path) {
					if len(n.children) > 0 {
						// Continue with child node
						n = n.children[0]
						npLen = len(n.path)
						path = path[end:]
						continue
					}

					// ... but we can't
					if fixTrailingSlash && len(path) == end+1 {
						return ciPath
					}
					return nil
				}

				if n.handle != nil {
					return ciPath
				} else if fixTrailingSlash && len(n.children) == 1 {
					// No handle found. Check if a handle for this path + a
					// trailing slash exists
					n = n.children[0]
					if n.path == "/" && n.handle != nil {
						return append(ciPath, '/')
					}
				}
				return nil

			case catchAll:
				return append(ciPath, path...)

			default:
				panic("invalid node type")
			}
		} else {
			// We should have reached the node containing the handle.
			// Check if this node has a handle registered.
			if n.handle != nil {
				return ciPath
			}

			// No handle found.
			// Try to fix the path by adding a trailing slash
			if fixTrailingSlash {
				for i, c := range []byte(n.indices) {
					if c == '/' {
						n = n.children[i]
						if (len(n.path) == 1 && n.handle != nil) ||
							(n.nType == catchAll && n.children[0].handle != nil) {
							return append(ciPath, '/')
						}
						return nil
					}
				}
			}
			return nil
		}
	}

	// Nothing found.
	// Try to fix the path by adding / removing a trailing slash
	if fixTrailingSlash {
		if path == "/" {
			return ciPath
		}
		if len(path)+1 == npLen && n.path[len(path)] == '/' &&
			strings.EqualFold(path[1:], n.path[1:len(path)]) && n.handle != nil {
			return append(ciPath, n.path...)
		}
	}
	return nil
}

// findCaseInsensitiveGroup mirrors matchGroup for path correction: the fixed
// branch (case-insensitive) is tried first, then the parameter branches in the
// same order getValue uses. It returns the corrected path or nil on failure.
func (g *node) findCaseInsensitiveGroup(path string, ciPath []byte, fixTrailingSlash bool) []byte {
	// 1. Fixed branch, matched case-insensitively.
	if idxc := path[0]; idxc != 0 {
		lo := unicode.ToLower(rune(idxc))
		up := unicode.ToUpper(lo)
		for i, c := range []byte(g.indices) {
			if c == idxc || c == byte(lo) || (lo != up && c == byte(up)) {
				if out := g.children[i].findCaseInsensitivePathRec(
					path, ciPath, [4]byte{}, fixTrailingSlash,
				); out != nil {
					return out
				}
				break
			}
		}
	}

	// 2. Wildcard branches in matching order.
	for _, child := range g.children[len(g.indices):] {
		switch child.nType {
		case param:
			end := 0
			for end < len(path) && path[end] != '/' {
				end++
			}
			if end == 0 {
				continue
			}
			segment := path[:end]
			if child.constraint != nil && !child.constraint(segment) {
				continue
			}

			ciPath2 := append(ciPath, segment...)
			if end < len(path) {
				if len(child.children) > 0 {
					if out := child.children[0].findCaseInsensitivePathRec(
						path[end:], ciPath2, [4]byte{}, fixTrailingSlash,
					); out != nil {
						return out
					}
				}
				continue
			}

			if child.handle != nil {
				return ciPath2
			}
			if fixTrailingSlash && len(child.children) == 1 &&
				child.children[0].path == "/" && child.children[0].handle != nil {
				return append(ciPath2, '/')
			}

		case catchAll:
			// A catch-all always completes the remaining path.
			return append(ciPath, path...)
		}
	}
	return nil
}

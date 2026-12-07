// Copyright 2024 Gin Authors. All rights reserved.
// Use of this source code is governed by a MIT style
// license that can be found in the LICENSE file.

package gin

import (
	"errors"
	"fmt"
	"maps"
	"net/http"
	"strings"
)

// defaultMaxDispatchDepth is the maximum number of nested Context.Dispatch
// calls that may be active at the same time in one dispatch chain. The zero
// value of Engine.MaxDispatchDepth selects this limit.
const defaultMaxDispatchDepth = 8

var (
	// ErrDispatchDepthExceeded is returned (wrapped) when nested Context.Dispatch
	// calls go deeper than Engine.MaxDispatchDepth.
	ErrDispatchDepthExceeded = errors.New("gin: dispatch depth exceeded")
	// ErrDispatchLoop is returned (wrapped) when a route is dispatched again
	// while it is still active on the current dispatch chain, e.g. A dispatches
	// B and B dispatches A.
	ErrDispatchLoop = errors.New("gin: dispatch loop detected")
)

// dispatchState is shared by every Context in a single dispatch chain. The
// root context creates it lazily on the first Dispatch call and nested branches
// reuse the same pointer.
type dispatchState struct {
	// depth is the number of Dispatch calls currently active on the chain.
	depth int
	// visited holds the route identities active on the chain. Entries are
	// removed when the corresponding Dispatch call returns, so dispatching the
	// same child twice sequentially is allowed; only recursion is a loop.
	visited map[string]struct{}
}

// DispatchResult reports the outcome of a Context.Dispatch call.
//
// Errors holds only the errors recorded by the sub-chain. Dispatch never
// merges them into the parent context: call MergeErrors when the caller decides
// they should be visible to the outer middleware.
type DispatchResult struct {
	// Method and Path are the dispatch target. Path is exactly what the caller
	// passed to Dispatch, including any query string.
	Method string
	Path   string

	// FullPath is the matched route template, or empty for the 404/405 paths.
	FullPath string
	// Params are the sub-route's own path parameters, detached from the parent.
	Params Params

	// Status is the status of the shared response writer when Dispatch returned.
	Status int
	// Written reports whether the shared response writer had committed a
	// response. Once true, the sub-response cannot be retracted.
	Written bool
	// Aborted reports whether the sub-chain ended aborted. This is the
	// sub-chain's own Abort flag and does not affect the parent chain.
	Aborted bool

	// Errors are the errors recorded by the sub-chain only.
	Errors errorMsgs
}

// MergeErrors appends the sub-chain errors to c.Errors. Dispatch intentionally
// leaves this decision to the caller.
func (r *DispatchResult) MergeErrors(c *Context) {
	if r == nil || c == nil || len(r.Errors) == 0 {
		return
	}
	c.Errors = append(c.Errors, r.Errors...)
}

// Dispatch runs another local route inside the current HTTP request and then
// returns, so the parent handler can continue with the rest of its chain.
//
// Unlike Engine.HandleContext, Dispatch does not rewrite the parent Context.
// The sub-route runs on its own branch Context that owns its Params, FullPath,
// handler index, Abort state and Errors; the parent's values are untouched,
// including when the sub-chain panics and the panic unwinds through the parent.
// The HTTP request and its Request.Context cancellation/deadline are shared, as
// is the response writer by default: once the sub-route commits a response the
// parent observes c.Writer.Written() == true and cannot undo it.
//
// Keys are a shallow snapshot taken when the branch starts. Values already in
// the parent are visible to the child, but Set and Delete inside the branch do
// not affect the parent map. The values themselves are not deep-copied.
//
// Nesting is allowed up to Engine.MaxDispatchDepth. A route that is already
// active on the current chain cannot be dispatched again; recursion and depth
// overflows are reported through the returned error.
//
// method may be empty to reuse the current request's method. path must start
// with "/" and may carry a query string.
func (c *Context) Dispatch(method, path string) (*DispatchResult, error) {
	if c == nil || c.engine == nil {
		return nil, errors.New("gin: Dispatch requires a context bound to an engine")
	}
	if c.Request == nil || c.Request.URL == nil {
		return nil, errors.New("gin: Dispatch requires a context bound to a request")
	}

	if method == "" {
		method = c.Request.Method
	}
	targetPath, rawQuery := splitPathAndQuery(path)
	if targetPath == "" || targetPath[0] != '/' {
		return nil, fmt.Errorf("gin: dispatch path must start with '/', got %q", path)
	}

	state := c.dispatchState
	if state == nil {
		state = &dispatchState{visited: make(map[string]struct{})}
		state.visited[c.dispatchIdentity()] = struct{}{}
		c.dispatchState = state
	}

	if maxDepth := c.engine.maxDispatchDepth(); state.depth >= maxDepth {
		return nil, fmt.Errorf("%w: %d", ErrDispatchDepthExceeded, maxDepth)
	}

	subRequest := *c.Request
	subURL := *c.Request.URL
	subURL.Path = targetPath
	subURL.RawPath = ""
	subURL.RawQuery = rawQuery
	subURL.Fragment = ""
	subRequest.URL = &subURL
	subRequest.Method = method
	// Copying the request keeps Request.Context() as-is, so cancellation and
	// deadlines are shared. Body, headers and TLS state are shared too.

	branch := c.newDispatchBranch(&subRequest, state)

	rPath, unescape := c.engine.requestPathAndUnescape(branch.Request)
	var value nodeValue
	if root := c.engine.trees.get(method); root != nil {
		value = root.getValue(rPath, branch.params, branch.skippedNodes, unescape)
		if value.params != nil {
			branch.Params = *value.params
		}
		if value.handlers != nil {
			branch.handlers = value.handlers
			branch.fullPath = value.fullPath
		}
	}

	// The loop identity is the actual resolved path, not the route template:
	// dispatching the same template with a different parameter value is a
	// different URL and is allowed. Runaway recursion is still bounded by the
	// depth limit.
	identity := method + "\x00" + rPath
	if _, exists := state.visited[identity]; exists {
		return nil, fmt.Errorf("%w: %s %s", ErrDispatchLoop, method, rPath)
	}
	state.visited[identity] = struct{}{}
	state.depth++
	defer func() {
		state.depth--
		delete(state.visited, identity)
	}()

	if value.handlers == nil {
		c.dispatchMiss(branch, method, rPath, unescape)
		return branch.dispatchResult(method, path), nil
	}

	branch.index = -1
	branch.Next()
	// Unlike a top-level request, Dispatch does not force WriteHeaderNow here:
	// the parent still owns the request and may write after the sub-chain. If
	// the sub-route already wrote, the shared writer stays committed and the
	// parent sees Written() == true.
	return branch.dispatchResult(method, path), nil
}

// dispatchMiss serves 405 or 404 on the branch exactly like a top-level
// request would, using the engine's NoMethod/NoRoute chains.
func (c *Context) dispatchMiss(branch *Context, method, rPath string, unescape bool) {
	if c.engine.HandleMethodNotAllowed && len(c.engine.trees) > 0 {
		if allowed := c.engine.allowedMethods(method, rPath, unescape, branch.skippedNodes); len(allowed) > 0 {
			branch.handlers = c.engine.allNoMethod
			branch.Writer.Header().Set("Allow", strings.Join(allowed, ", "))
			serveError(branch, http.StatusMethodNotAllowed, default405Body)
			return
		}
	}
	branch.handlers = c.engine.allNoRoute
	serveError(branch, http.StatusNotFound, default404Body)
}

// newDispatchBranch builds a Context for the sub-route. It deliberately does
// not copy the parent Context by value: that would copy its mutex and share its
// pooled Params scratch space. The branch never reuses the parent's index,
// handlers or Params.
func (c *Context) newDispatchBranch(req *http.Request, state *dispatchState) *Context {
	params := make(Params, 0, c.engine.maxParams)
	skippedNodes := make([]skippedNode, 0, c.engine.maxSections)

	branch := &Context{
		engine:        c.engine,
		Request:       req,
		Writer:        c.Writer,
		index:         -1,
		params:        &params,
		skippedNodes:  &skippedNodes,
		dispatchState: state,
		sameSite:      c.sameSite,
	}

	c.mu.RLock()
	branch.Keys = maps.Clone(c.Keys)
	c.mu.RUnlock()

	if c.Accepted != nil {
		branch.Accepted = make([]string, len(c.Accepted))
		copy(branch.Accepted, c.Accepted)
	}

	return branch
}

// dispatchIdentity identifies the URL a context is currently running, so the
// chain's visited set can be seeded with the root route. The path is resolved
// with the engine's path options, matching Dispatch's own identity.
func (c *Context) dispatchIdentity() string {
	method := ""
	path := ""
	if c.Request != nil {
		method = c.Request.Method
		if c.Request.URL != nil {
			path, _ = c.engine.requestPathAndUnescape(c.Request)
		}
	}
	if path == "" {
		path = c.fullPath
	}
	return method + "\x00" + path
}

func (c *Context) dispatchResult(method, path string) *DispatchResult {
	params := make(Params, len(c.Params))
	copy(params, c.Params)

	errs := make(errorMsgs, len(c.Errors))
	copy(errs, c.Errors)

	return &DispatchResult{
		Method:   method,
		Path:     path,
		FullPath: c.fullPath,
		Params:   params,
		Status:   c.Writer.Status(),
		Written:  c.Writer.Written(),
		Aborted:  c.IsAborted(),
		Errors:   errs,
	}
}

// splitPathAndQuery splits a dispatch target into its path and raw query.
func splitPathAndQuery(target string) (path, rawQuery string) {
	path, rawQuery, _ = strings.Cut(target, "?")
	return path, rawQuery
}

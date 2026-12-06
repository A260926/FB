package chi

import (
	"fmt"
	"net/http"
)

// Mount is the identity of a single attachment of a handler (usually a
// chi Router) to a parent router at a routing pattern.
//
// Every call to [Mux.MountWithOptions] creates an independent Mount value,
// even when the exact same sub-router is attached more than once (for
// example at /console/{tenant} and /embed/{tenant}). The route definitions
// and middleware stack of the mounted router stay defined exactly once on
// the shared router; a Mount only carries the per-entry configuration that
// differs between attachment points.
//
// During a request the Mount instances actually traversed are recorded on
// the request-scoped [Context] as a mount chain. Error handling resolves
// against that chain, so the console mount can never inherit the embed
// mount's error pages (or vice versa) just because one was registered first.
type Mount struct {
	// pattern is the normalized mount pattern (always ending in "/").
	pattern string

	// parent is the router on which this Mount was registered.
	parent *Mux

	// target is the handler attached along the pattern.
	target http.Handler

	// notFound and methodNotAllowed are the entry-specific error handlers
	// configured through MountOption. They are nil when no explicit handler
	// was provided for this mount entry.
	notFound         http.HandlerFunc
	methodNotAllowed http.HandlerFunc
}

// MountOption configures a single [MountWithOptions] registration.
type MountOption func(*Mount)

// MountOptionsRouter is implemented by routers that support attaching a
// sub-router at a pattern with per-mount error handlers via
// [Mux.MountWithOptions]. *Mux implements it. It is a separate capability
// interface so the existing [Router] interface keeps its stability.
type MountOptionsRouter interface {
	MountWithOptions(pattern string, handler http.Handler, opts ...MountOption) *Mount
}

// WithMountNotFound sets the http.HandlerFunc used when a request entering
// this mount cannot be matched anywhere along the routing chain actually
// traversed through this Mount (including routers nested inside the mounted
// sub-router).
//
// Resolution order for an unresolved request is: the failing router's own
// NotFound handler, then the nearest explicit mount handler along the
// request's mount chain (innermost mount first, outward), then the owning
// parent routers' handlers following chi's traditional inheritance, and
// finally the default 404 responder.
func WithMountNotFound(handler http.HandlerFunc) MountOption {
	return func(m *Mount) {
		m.notFound = handler
	}
}

// WithMountMethodNotAllowed sets the http.HandlerFunc used when a path is
// matched but the request method is not supported along the routing chain
// traversed through this Mount.
//
// The same resolution order as [WithMountNotFound] applies. When no custom
// 405 handler is resolved, chi's default responder writes the Allow header
// with the methods registered for the matched path.
func WithMountMethodNotAllowed(handler http.HandlerFunc) MountOption {
	return func(m *Mount) {
		m.methodNotAllowed = handler
	}
}

// MountWithOptions attaches another http.Handler or chi Router as a
// subrouter along `pattern` and returns the distinct [Mount] instance for
// this entry. It behaves like [Mux.Mount] for routing purposes (it registers
// the same stub and wildcard routes), but the error handlers supplied via
// MountOption are attached to the Mount instance and propagated per request
// through the mount chain instead of being baked into the shared sub-router.
//
// This makes it safe to mount the same sub-router object at several entry
// points with different NotFound and MethodNotAllowed handlers:
//
//	portal := buildPortal() // routes + middleware defined once
//	app.MountWithOptions("/console/{tenant}", portal,
//	    chi.WithMountNotFound(console404),
//	    chi.WithMountMethodNotAllowed(console405))
//	app.MountWithOptions("/embed/{tenant}", portal,
//	    chi.WithMountNotFound(embed404),
//	    chi.WithMountMethodNotAllowed(embed405))
//
// The legacy [Mux.Mount] call remains unchanged and keeps its historical
// single-mount handler inheritance.
func (mx *Mux) MountWithOptions(pattern string, handler http.Handler, opts ...MountOption) *Mount {
	if handler == nil {
		panic(fmt.Sprintf("chi: attempting to MountWithOptions() a nil handler on '%s'", pattern))
	}

	// Provide runtime safety for ensuring a pattern isn't mounted on an existing
	// routing pattern.
	if mx.tree.findPattern(pattern+"*") || mx.tree.findPattern(pattern+"/*") {
		panic(fmt.Sprintf("chi: attempting to MountWithOptions() a handler on an existing path, '%s'", pattern))
	}

	// Provide runtime safety for ensuring a router isn't mounted onto itself,
	// which includes an inline mux derived from it via With()/Group() since
	// that shares the same underlying tree. See issue #843.
	if subr, ok := handler.(*Mux); ok && subr.tree == mx.tree {
		panic(fmt.Sprintf("chi: attempting to MountWithOptions() a router onto itself on '%s'", pattern))
	}

	mount := &Mount{
		pattern: pattern,
		parent:  mx,
		target:  handler,
	}
	for _, opt := range opts {
		opt(mount)
	}

	// Deliberately do NOT copy mx's error handlers into handler when it is a
	// *Mux: that would mutate the shared sub-router and leak one entry's
	// error pages into every other mount of the same router. Fallback to the
	// parent router's handlers is resolved dynamically per request via the
	// mount chain.
	mx.registerMount(pattern, handler, mount)
	return mount
}

// pushMount records that the request is entering the given mount instance.
// The stack is request-scoped and paired with popMount by the mount handler.
func (x *Context) pushMount(mount *Mount) {
	x.mountChain = append(x.mountChain, mount)
}

// popMount removes the innermost mount instance. It also clears the stale
// pointer in the backing array so a pooled Context never retains the
// previous request's mount identity through its slice storage.
func (x *Context) popMount() {
	n := len(x.mountChain)
	if n == 0 {
		return
	}
	x.mountChain[n-1] = nil
	x.mountChain = x.mountChain[:n-1]
}

// mountNotFound resolves a 404 handler by walking the mount chain recorded
// for the current request from the innermost traversed mount outward.
//
// At each mount link the entry-specific option handler wins; otherwise the
// handler configured on the parent router that owns the mount is consulted,
// preserving chi's traditional parent-to-subrouter inheritance without
// mutating a shared sub-router. It returns nil when no chain-level handler
// applies, letting the caller fall back to the built-in default.
func (x *Context) mountNotFound() http.HandlerFunc {
	for i := len(x.mountChain) - 1; i >= 0; i-- {
		mount := x.mountChain[i]
		if mount == nil {
			continue
		}
		if mount.notFound != nil {
			return mount.notFound
		}
		if mount.parent != nil && mount.parent.notFoundHandler != nil {
			return mount.parent.notFoundHandler
		}
	}
	return nil
}

// mountMethodNotAllowed is the 405 counterpart of mountNotFound.
func (x *Context) mountMethodNotAllowed() http.HandlerFunc {
	for i := len(x.mountChain) - 1; i >= 0; i-- {
		mount := x.mountChain[i]
		if mount == nil {
			continue
		}
		if mount.methodNotAllowed != nil {
			return mount.methodNotAllowed
		}
		if mount.parent != nil && mount.parent.methodNotAllowedHandler != nil {
			return mount.parent.methodNotAllowedHandler
		}
	}
	return nil
}

// resolveNotFound returns the error handler for a request that did not match
// any route on mx. The router's own configured handler has priority; then
// the mount chain actually traversed by this request is consulted; finally
// the standard library default 404 is used.
func (mx *Mux) resolveNotFound(rctx *Context) http.HandlerFunc {
	if mx.notFoundHandler != nil {
		return mx.notFoundHandler
	}
	if h := rctx.mountNotFound(); h != nil {
		return h
	}
	return http.NotFound
}

// resolveMethodNotAllowed returns the error handler for a path that matched
// but whose method is not supported on mx. The router's own configured
// handler has priority; then the per-request mount chain is consulted; the
// caller falls back to the default Allow-header 405 responder otherwise.
func (mx *Mux) resolveMethodNotAllowed(rctx *Context) http.HandlerFunc {
	if mx.methodNotAllowedHandler != nil {
		return mx.methodNotAllowedHandler
	}
	if h := rctx.mountMethodNotAllowed(); h != nil {
		return h
	}
	return nil
}

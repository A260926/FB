package goji

import (
	"context"
	"net/http"
	"sort"
	"strings"

	"goji.io/internal"
)

// probeMethods is the fixed set of HTTP methods that every address is probed
// against, in addition to the custom methods declared by Pattern.HTTPMethods
// anywhere in the registered Mux tree.
var probeMethods = []string{
	http.MethodGet,
	http.MethodHead,
	http.MethodPost,
	http.MethodPut,
	http.MethodPatch,
	http.MethodDelete,
	http.MethodConnect,
	http.MethodTrace,
	http.MethodOptions,
}

// methodDiscovery is the read-only result of probing one request address.
type methodDiscovery struct {
	// reachable is the set of methods for which the complete chain of
	// patterns and nested Muxes reaches a concrete business http.Handler.
	reachable map[string]struct{}

	// allow is the sorted, de-duplicated value used for the Allow header and
	// returned by AllowedMethods: every reachable method, plus the automatic
	// OPTIONS offered whenever at least one method is reachable.
	allow []string
}

/*
AllowedMethods reports the HTTP methods supported by the address named by r,
taking the entire tree of registered routes and nested SubMuxes into account.

The probe is strictly read-only: it invokes Pattern.Match on disposable
requests but never runs a registered handler, any Mux middleware chain, or
reads the request body. The passed request, its URL, context, and parameters
are never modified.

For each candidate method (the nine standard HTTP methods plus every custom
method declared via HTTPMethods in the registration tree), routes are
considered in original registration order and the first Pattern whose Match
succeeds is used. When that route's handler is a directly registered *Mux,
matching continues inside that Mux using the remaining path carried by the
Match result; if nothing inside the SubMux matches, the candidate fails and
Goji does not fall back to sibling routes of the parent. Any other
http.Handler is treated as a business endpoint and is not invoked.

Method restrictions at every nesting level must hold simultaneously: a
method forbidden by a parent mount is never reported, even if a child route
would accept it. Results are de-duplicated and sorted lexicographically.
When at least one method is reachable, OPTIONS is added to the result so
that callers (and automatic mode) can answer preflight requests even when no
explicit OPTIONS route was registered. An address with no reachable endpoint
returns an empty (non-nil) slice.
*/
func (m *Mux) AllowedMethods(r *http.Request) []string {
	return m.discoverMethods(r).allow
}

/*
SetAutomaticMethods enables or disables automatic OPTIONS and 405 responses
at this Mux. It is intended to be called once while configuring the
application entry point (the root Mux returned by NewMux). It defaults to
false, in which case Goji's routing and dispatch behavior is unchanged.

When enabled and the request's own method is genuinely reachable, the request
is routed and dispatched exactly as usual, including an explicitly
registered OPTIONS handler and every layer of middleware. When the address
supports other methods but not the request method, Goji writes an empty 405
response with an Allow header equal to AllowedMethods. An OPTIONS request
without an explicit OPTIONS handler receives an empty 204 with the same
Allow header. An address with no reachable endpoint remains a 404.
*/
func (m *Mux) SetAutomaticMethods(enabled bool) {
	m.automaticMethods = enabled
}

// discoverMethods runs the full per-candidate probe for the address in r.
func (m *Mux) discoverMethods(r *http.Request) methodDiscovery {
	candidates := m.candidateMethods()
	base := probeBaseRequest(r)

	reachable := make(map[string]struct{})
	for _, method := range candidates {
		if m.probeReachable(method, base) {
			reachable[method] = struct{}{}
		}
	}

	allow := make([]string, 0, len(reachable)+1)
	for method := range reachable {
		allow = append(allow, method)
	}
	if len(reachable) > 0 {
		allow = append(allow, http.MethodOptions)
	}
	sort.Strings(allow)
	allow = compactSorted(allow)

	return methodDiscovery{reachable: reachable, allow: allow}
}

// respondAutomaticMethods implements the automatic error/preflight responses
// for Mux.ServeHTTP. It returns true when the automatic layer has produced
// the response; false when the incoming method is genuinely reachable and the
// ordinary routing, middleware, and dispatch pipeline must run.
func (m *Mux) respondAutomaticMethods(w http.ResponseWriter, r *http.Request) bool {
	discovery := m.discoverMethods(r)

	if _, ok := discovery.reachable[r.Method]; ok {
		// The actual request method matches a real endpoint (including an
		// explicit OPTIONS handler): run the normal pipeline unchanged.
		return false
	}

	if len(discovery.reachable) == 0 {
		// No endpoint is reachable along the complete chain.
		http.NotFound(w, r)
		return true
	}

	w.Header().Set("Allow", strings.Join(discovery.allow, ", "))
	if r.Method == http.MethodOptions {
		// No explicit OPTIONS route is reachable: answer the preflight with
		// an empty 204 carrying the same Allow set AllowedMethods reports.
		w.WriteHeader(http.StatusNoContent)
		return true
	}

	// The path exists but the request method is not among its reachable
	// methods: an empty 405 with the complete Allow set.
	w.WriteHeader(http.StatusMethodNotAllowed)
	return true
}

// probeBaseRequest derives a disposable request for the top-level probe. The
// routing path starts at the full escaped path, mirroring the root Mux's
// ServeHTTP setup. The returned request shares the original URL and headers
// (which are never mutated by the probe); only the context is replaced and
// per-candidate method copies are made by probeAt.
func probeBaseRequest(r *http.Request) *http.Request {
	ctx := r.Context()
	if ctx == nil {
		ctx = context.Background()
	}
	path := ""
	if r.URL != nil {
		path = r.URL.EscapedPath()
	}
	ctx = context.WithValue(ctx, internal.Path, path)
	return r.WithContext(ctx)
}

// probeReachable reports whether method reaches a business endpoint through
// m. The visited set only guards against pathological Mux cycles.
func (m *Mux) probeReachable(method string, r *http.Request) bool {
	return m.probeAt(method, r, make(map[*Mux]struct{}))
}

// probeAt walks m's routes in registration order for one candidate method.
// r's context carries the path remaining at this Mux level (the full escaped
// path at the top, or the Match-derived remaining path after descending into
// a SubMux).
func (m *Mux) probeAt(method string, r *http.Request, visited map[*Mux]struct{}) bool {
	if _, ok := visited[m]; ok {
		return false
	}
	visited[m] = struct{}{}

	pr := r
	if r.Method != method {
		// Shallow copy: changing Method must not touch the caller's request.
		cp := *r
		cp.Method = method
		pr = &cp
	}

	for _, rt := range m.router.routesInOrder() {
		mr := rt.Pattern.Match(pr)
		if mr == nil {
			continue
		}

		// First matching route for this candidate wins, exactly as in real
		// routing. A directly registered *Mux is entered with the Match
		// result (which carries the remaining path and bindings); failure
		// inside it is final for this candidate, so sibling routes of the
		// parent are never tried.
		if sub, ok := rt.Handler.(*Mux); ok {
			return sub.probeAt(method, mr, visited)
		}

		// Any other handler is a business endpoint; it is never invoked or
		// otherwise inspected to guess a response code.
		return true
	}
	return false
}

// candidateMethods returns the sorted set of methods to probe: the standard
// list plus every custom method declared by an HTTPMethods pattern in the
// whole registration tree rooted at m.
func (m *Mux) candidateMethods() []string {
	seen := make(map[string]struct{}, len(probeMethods)+8)
	for _, method := range probeMethods {
		seen[method] = struct{}{}
	}
	m.collectCustomMethods(seen, make(map[*Mux]struct{}))

	out := make([]string, 0, len(seen))
	for method := range seen {
		out = append(out, method)
	}
	sort.Strings(out)
	return out
}

// collectCustomMethods adds HTTPMethods-declared methods from every route and
// recursively from every directly registered *Mux.
func (m *Mux) collectCustomMethods(seen map[string]struct{}, visited map[*Mux]struct{}) {
	if _, ok := visited[m]; ok {
		return
	}
	visited[m] = struct{}{}

	for _, rt := range m.router.routesInOrder() {
		if hm, ok := rt.Pattern.(httpMethods); ok {
			for method := range hm.HTTPMethods() {
				if method != "" {
					seen[method] = struct{}{}
				}
			}
		}
		if sub, ok := rt.Handler.(*Mux); ok {
			sub.collectCustomMethods(seen, visited)
		}
	}
}

// compactSorted removes adjacent duplicates from a sorted slice in place,
// returning the compacted slice (which may share the backing array).
func compactSorted(s []string) []string {
	if len(s) <= 1 {
		return s
	}
	out := s[:1]
	for _, v := range s[1:] {
		if v != out[len(out)-1] {
			out = append(out, v)
		}
	}
	return out
}

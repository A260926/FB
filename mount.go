/********************************
*** Multiplexer for Go        ***
*** Bone is under MIT license ***
*** Code by CodingFerret      ***
*** github.com/go-zoo         ***
*********************************/

package bone

import (
	"net/http"
	"net/url"
	"strings"
)

// mountAtt flags a Route as a method-neutral delegation boundary created by
// SubRouteWithRedirects. Unlike SUB routes, mount routes are never registered
// in the per-method Routes maps: they are evaluated only after every parent
// level route (including parent 405 handling) failed to match.
const mountAtt = 32

// mountRoute is one SubRouteWithRedirects registration. prefix is the full
// static prefix at the owning mux level; an empty prefix is the root mount
// ("/"), which strips and prepends nothing.
type mountRoute struct {
	prefix string
	route  *Route
}

// validMountPath enforces the canonical static mount path contract:
// it must start with "/", contain no parameters, percent-encoding, query,
// fragment, empty or dot segments, and (except for "/") not end with "/".
func validMountPath(path string) bool {
	if path == "" || path[0] != '/' {
		return false
	}
	if strings.ContainsAny(path, "%?#:*") {
		return false
	}
	if path == "/" {
		return true
	}
	if path[len(path)-1] == '/' {
		return false
	}
	for _, seg := range strings.Split(path, "/")[1:] {
		if seg == "" || seg == "." || seg == ".." {
			return false
		}
	}
	return true
}

// SubRouteWithRedirects registers router as a complete sub-application mounted
// at path. The mount is a method-neutral delegation boundary: every HTTP
// method reaches the child, which decides on its own 404/405 answers. Root
// relative Location headers emitted with a final 201 or 3xx status are
// prefixed with the real mount chain. The shared child application never
// stores the parent path; all rewriting is scoped to the in-flight request.
//
// Invalid mount paths return nil without registering anything. "/" mounts the
// child at the root without stripping or prepending a prefix.
func (m *Mux) SubRouteWithRedirects(path string, router Router) *Route {
	if !validMountPath(path) {
		return nil
	}
	strip := path
	if strip == "/" {
		strip = ""
	}
	full := m.prefix + strip
	r := NewRoute(m, full, router)
	r.Atts |= mountAtt
	mr := &mountRoute{prefix: full, route: r}
	r.mount = mr
	m.mounts = append(m.mounts, mr)
	return r
}

// matches reports whether path falls inside the mount boundary. The match is
// anchored on complete path segments, so "/embed" never matches "/embed-old".
// An empty prefix (root mount) matches every path.
func (mr *mountRoute) matches(path string) bool {
	if mr.prefix == "" {
		return true
	}
	return path == mr.prefix || strings.HasPrefix(path, mr.prefix+"/")
}

// matchMount selects the longest matching mount boundary, independent of
// registration order. Ties cannot occur between distinct static prefixes.
func (m *Mux) matchMount(path string) *mountRoute {
	var best *mountRoute
	for _, mr := range m.mounts {
		if mr.matches(path) && (best == nil || len(mr.prefix) > len(best.prefix)) {
			best = mr
		}
	}
	return best
}

// serveMount dispatches to the selected mount. Once a mount is chosen the
// child response is terminal: its 404/405 (or any other status) is returned
// directly and no other mount or parent handler is tried.
func (m *Mux) serveMount(rw http.ResponseWriter, req *http.Request) bool {
	mr := m.matchMount(req.URL.Path)
	if mr == nil {
		return false
	}
	mr.route.serveMount(rw, req)
	return true
}

// serveMount rewrites a clone of the request for the child and wraps the
// response writer so this layer can scope root relative redirects. The
// caller's request and URL objects are never modified.
func (r *Route) serveMount(rw http.ResponseWriter, req *http.Request) {
	childReq := req.Clone(req.Context())
	childReq.URL = stripMountPrefix(req.URL, r.mount.prefix)
	r.Handler.ServeHTTP(newMountResponseWriter(rw, r.mount), childReq)
}

// stripMountPrefix returns a copy of u with the mount prefix removed from
// Path and RawPath. Host, RequestURI (kept on the cloned request by Clone),
// RawQuery and fragment stay untouched.
func stripMountPrefix(u *url.URL, prefix string) *url.URL {
	child := *u
	if prefix != "" {
		child.Path = u.Path[len(prefix):]
		child.RawPath = ""
		if raw := u.EscapedPath(); strings.HasPrefix(raw, prefix) {
			stripped := raw[len(prefix):]
			if decoded, err := url.PathUnescape(stripped); err == nil && decoded == child.Path && stripped != child.Path {
				child.RawPath = stripped
			}
		}
	}
	return &child
}

// isRootRelative reports whether loc starts with a single slash. Scheme
// relative locations ("//host/path") and every other form stay untouched.
func isRootRelative(loc string) bool {
	return len(loc) >= 1 && loc[0] == '/' && (len(loc) == 1 || loc[1] != '/')
}

// mountWriter is the per-request response wrapper for one mount layer. It
// never buffers the body and forwards Write results verbatim.
type mountWriter struct {
	http.ResponseWriter
	m         *mountRoute
	committed bool
}

// Unwrap exposes the underlying writer to http.NewResponseController.
func (w *mountWriter) Unwrap() http.ResponseWriter { return w.ResponseWriter }

func (w *mountWriter) WriteHeader(code int) {
	if w.committed {
		return
	}
	// Informational responses (103 early hints, ...) pass through unchanged
	// and do not commit the response. 101 upgrades are out of scope and are
	// forwarded the same way.
	if code >= 100 && code < 200 {
		w.ResponseWriter.WriteHeader(code)
		return
	}
	w.committed = true
	if code == http.StatusCreated || (code >= 300 && code < 400) {
		if loc := w.Header().Get("Location"); isRootRelative(loc) {
			// Pure string prefixing: encoded segments, query and fragment are
			// preserved byte for byte, nothing is decoded and reassembled.
			w.Header().Set("Location", w.m.prefix+loc)
		}
	}
	w.ResponseWriter.WriteHeader(code)
}

func (w *mountWriter) Write(b []byte) (int, error) {
	if !w.committed {
		w.WriteHeader(http.StatusOK)
	}
	return w.ResponseWriter.Write(b)
}

// mountFlusher is used only when the underlying writer itself supports
// flushing, so capability detection on the wrapper stays truthful.
type mountFlusher struct {
	*mountWriter
}

func (f *mountFlusher) Flush() {
	if !f.committed {
		f.WriteHeader(http.StatusOK)
	}
	f.ResponseWriter.(http.Flusher).Flush()
}

func newMountResponseWriter(rw http.ResponseWriter, mr *mountRoute) http.ResponseWriter {
	mw := &mountWriter{ResponseWriter: rw, m: mr}
	if _, ok := rw.(http.Flusher); ok {
		return &mountFlusher{mountWriter: mw}
	}
	return mw
}

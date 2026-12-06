package goji_test

import (
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"goji.io"
	"goji.io/middleware"
	"goji.io/pat"
	"goji.io/pattern"
)

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------

// assertStrings fails t unless got and want contain exactly the same strings
// in the same order. AllowedMethods is specified to return a sorted slice.
func assertStrings(t *testing.T, label string, got, want []string) {
	t.Helper()
	if len(got) != len(want) {
		t.Fatalf("%s: got %v (len %d), want %v (len %d)", label, got, len(got), want, len(want))
	}
	for i := range want {
		if got[i] != want[i] {
			t.Fatalf("%s: got %v, want %v (element %d is %q, want %q)", label, got, want, i, got[i], want[i])
		}
	}
}

func assertStatus(t *testing.T, rec *httptest.ResponseRecorder, want int) {
	t.Helper()
	if rec.Code != want {
		t.Fatalf("status = %d (%s), want %d; body=%q Allow=%q",
			rec.Code, http.StatusText(rec.Code), want, rec.Body.String(), rec.Header().Get("Allow"))
	}
}

func allowedFor(t *testing.T, m *goji.Mux, method, target string) []string {
	t.Helper()
	return m.AllowedMethods(httptest.NewRequest(method, target, nil))
}

func serveRequest(h http.Handler, method, target string, body io.Reader, headers http.Header) *httptest.ResponseRecorder {
	req := httptest.NewRequest(method, target, body)
	if headers != nil {
		req.Header = headers.Clone()
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

// readCountingReader records how many times the probe (or anything else)
// reads the request body. Method discovery must never read it.
type readCountingReader struct {
	r     io.Reader
	reads int
	n     int
}

func (c *readCountingReader) Read(p []byte) (int, error) {
	c.reads++
	n, err := c.r.Read(p)
	c.n += n
	return n, err
}

// labeledHandler is an http.Handler with a stable name so middleware scope
// assertions can identify which handler the router selected.
type labeledHandler struct {
	label string
	fn    func(http.ResponseWriter, *http.Request)
}

func (h *labeledHandler) ServeHTTP(w http.ResponseWriter, r *http.Request) { h.fn(w, r) }

func handlerLabel(h http.Handler) string {
	if lh, ok := h.(*labeledHandler); ok {
		return lh.label
	}
	if _, ok := h.(*goji.Mux); ok {
		return "*goji.Mux"
	}
	return fmt.Sprintf("%T", h)
}

func eventMiddleware(events *[]string, name string) func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			*events = append(*events, name+">")
			next.ServeHTTP(w, r)
			*events = append(*events, "<"+name)
		})
	}
}

// recordingPattern is a read-only custom Pattern that optionally declares
// HTTPMethods and tracks the methods passed to Match. It obeys the Pattern
// contract: it never mutates the request and only reads the routing path
// from the context.
type recordingPattern struct {
	methods map[string]struct{}
	path    string
	calls   []string
}

func (p *recordingPattern) Match(r *http.Request) *http.Request {
	p.calls = append(p.calls, r.Method)
	if p.methods != nil {
		if _, ok := p.methods[r.Method]; !ok {
			return nil
		}
	}
	if pattern.Path(r.Context()) != p.path {
		return nil
	}
	return r
}

func (p *recordingPattern) HTTPMethods() map[string]struct{} { return p.methods }

// docApp is the task's flagship tenant/docs hierarchy:
//
//	root  /tenants/:tenant/*  -> tenant SubMux
//	tenant /docs/*            -> docs SubMux
//	docs  GET /:id
//	docs  POST /:id/publish
//
// with an optional explicit OPTIONS /:id route.
type docApp struct {
	root            *goji.Mux
	tenant          *goji.Mux
	docs            *goji.Mux
	gets            int
	publishes       int
	options         int
	lastTenant      string
	lastID          string
	publishID       string
	explicitOptions bool
}

func newDocApp(withExplicitOptions bool) *docApp {
	a := &docApp{explicitOptions: withExplicitOptions}
	a.root = goji.NewMux()
	a.tenant = goji.SubMux()
	a.docs = goji.SubMux()

	a.root.Handle(pat.New("/tenants/:tenant/*"), a.tenant)
	a.tenant.Handle(pat.New("/docs/*"), a.docs)

	a.docs.HandleFunc(pat.Get("/:id"), func(w http.ResponseWriter, r *http.Request) {
		a.gets++
		a.lastTenant = pat.Param(r, "tenant")
		a.lastID = pat.Param(r, "id")
		w.WriteHeader(http.StatusOK)
		fmt.Fprintf(w, "%s:%s", a.lastTenant, a.lastID)
	})
	a.docs.HandleFunc(pat.Post("/:id/publish"), func(w http.ResponseWriter, r *http.Request) {
		a.publishes++
		a.publishID = pat.Param(r, "id")
		w.WriteHeader(http.StatusAccepted)
		_, _ = io.WriteString(w, "published")
	})
	if withExplicitOptions {
		a.docs.HandleFunc(pat.Options("/:id"), func(w http.ResponseWriter, r *http.Request) {
			a.options++
			w.WriteHeader(http.StatusOK)
			_, _ = io.WriteString(w, "explicit-options")
		})
	}
	return a
}

// ---------------------------------------------------------------------------
// TestMethodDiscovery
// ---------------------------------------------------------------------------

func TestMethodDiscovery(t *testing.T) {
	t.Run("flagship layered example", func(t *testing.T) {
		a := newDocApp(false)

		// /tenants/:tenant/* -> /docs/* -> GET /:id
		assertStrings(t, "document address",
			a.root.AllowedMethods(httptest.NewRequest(http.MethodGet, "/tenants/acme/docs/17", nil)),
			[]string{"GET", "HEAD", "OPTIONS"})

		// -> POST /:id/publish
		assertStrings(t, "publish address",
			a.root.AllowedMethods(httptest.NewRequest(http.MethodPost, "/tenants/acme/docs/17/publish", nil)),
			[]string{"OPTIONS", "POST"})

		// A request whose own method differs from the probed set still reports
		// the path's full method set.
		assertStrings(t, "document address via OPTIONS request",
			a.root.AllowedMethods(httptest.NewRequest(http.MethodOptions, "/tenants/acme/docs/17", nil)),
			[]string{"GET", "HEAD", "OPTIONS"})

		// Nonexistent tails yield the empty set (and no synthetic OPTIONS).
		assertStrings(t, "docs root tail",
			allowedFor(t, a.root, http.MethodGet, "/tenants/acme/docs/"), []string{})
		assertStrings(t, "unknown branch",
			allowedFor(t, a.root, http.MethodGet, "/tenants/acme/unknown/17"), []string{})

		// Discovery is matching only: no business handler may run.
		if a.gets != 0 || a.publishes != 0 {
			t.Fatalf("probe executed handlers: gets=%d publishes=%d", a.gets, a.publishes)
		}
	})

	t.Run("unrestricted pattern is tested against every candidate", func(t *testing.T) {
		m := goji.NewMux()
		hits := 0
		// pat.New declares no HTTPMethods restriction, so Match decides per
		// candidate method.
		m.HandleFunc(pat.New("/any"), func(w http.ResponseWriter, r *http.Request) { hits++ })

		assertStrings(t, "all standard methods",
			allowedFor(t, m, http.MethodGet, "/any"),
			[]string{"CONNECT", "DELETE", "GET", "HEAD", "OPTIONS", "PATCH", "POST", "PUT", "TRACE"})
		if hits != 0 {
			t.Fatalf("probe ran unrestricted handler %d times", hits)
		}
	})

	t.Run("encoded segments", func(t *testing.T) {
		a := newDocApp(false)
		got := a.root.AllowedMethods(httptest.NewRequest(http.MethodGet, "/tenants/a%20b/docs/%31%37", nil))
		assertStrings(t, "encoded document", got, []string{"GET", "HEAD", "OPTIONS"})

		// Encoded path that does not match the nested structure is empty.
		assertStrings(t, "encoded wrong segment",
			allowedFor(t, a.root, http.MethodGet, "/tenants/a%20b/other/%31%37"), []string{})
	})

	t.Run("explicit OPTIONS endpoint", func(t *testing.T) {
		m := goji.NewMux()
		hits := 0
		m.HandleFunc(pat.Options("/health"), func(w http.ResponseWriter, r *http.Request) {
			hits++
			w.WriteHeader(http.StatusOK)
			_, _ = io.WriteString(w, "ok")
		})

		assertStrings(t, "explicit options address",
			allowedFor(t, m, http.MethodOptions, "/health"), []string{"OPTIONS"})
		assertStrings(t, "same address via GET request",
			allowedFor(t, m, http.MethodGet, "/health"), []string{"OPTIONS"})
		if hits != 0 {
			t.Fatalf("AllowedMethods invoked explicit OPTIONS handler %d times", hits)
		}
	})

	t.Run("custom methods declared in the tree are candidates", func(t *testing.T) {
		m := goji.NewMux()
		webdavHits, adminHits := 0, 0
		m.HandleFunc(pat.NewWithMethods("/webdav/:id", "PROPFIND", "MKCOL"),
			func(w http.ResponseWriter, r *http.Request) { webdavHits++ })
		m.HandleFunc(pat.NewWithMethods("/admin", "PURGE"),
			func(w http.ResponseWriter, r *http.Request) { adminHits++ })

		assertStrings(t, "webdav custom methods",
			allowedFor(t, m, "GET", "/webdav/7"),
			[]string{"MKCOL", "OPTIONS", "PROPFIND"})
		assertStrings(t, "admin custom method",
			allowedFor(t, m, "PURGE", "/admin"),
			[]string{"OPTIONS", "PURGE"})

		// A custom method declared on one branch must not appear for another.
		webdav := allowedFor(t, m, "GET", "/webdav/7")
		for _, meth := range webdav {
			if meth == "PURGE" {
				t.Fatalf("PURGE from unrelated branch leaked into %v", webdav)
			}
		}
		if webdavHits != 0 || adminHits != 0 {
			t.Fatalf("probe ran handlers: webdav=%d admin=%d", webdavHits, adminHits)
		}
	})

	t.Run("custom read-only Pattern uses Match", func(t *testing.T) {
		p := &recordingPattern{methods: map[string]struct{}{"X-FROB": {}}, path: "/custom/thing"}
		m := goji.NewMux()
		hits := 0
		m.Handle(p, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { hits++ }))

		req := httptest.NewRequest(http.MethodGet, "/custom/thing", nil)
		got := m.AllowedMethods(req)
		assertStrings(t, "custom pattern discovery", got, []string{"OPTIONS", "X-FROB"})

		// Candidates are the nine standards plus X-FROB, sorted before probing.
		wantCalls := []string{"CONNECT", "DELETE", "GET", "HEAD", "OPTIONS", "PATCH", "POST", "PUT", "TRACE", "X-FROB"}
		assertStrings(t, "Match call methods", p.calls, wantCalls)
		if hits != 0 {
			t.Fatalf("probe ran custom pattern handler %d times", hits)
		}
		// The caller's request must be untouched.
		if req.Method != http.MethodGet || req.URL.Path != "/custom/thing" {
			t.Fatalf("original request mutated: method=%q path=%q", req.Method, req.URL.Path)
		}
	})

	t.Run("shared SubMux mounted at two entries", func(t *testing.T) {
		shared := goji.SubMux()
		shared.HandleFunc(pat.Get("/:id"), func(w http.ResponseWriter, r *http.Request) {})
		root := goji.NewMux()
		root.Handle(pat.New("/v1/*"), shared)
		root.Handle(pat.New("/v2/*"), shared)

		assertStrings(t, "shared via v1",
			allowedFor(t, root, http.MethodGet, "/v1/42"), []string{"GET", "HEAD", "OPTIONS"})
		assertStrings(t, "shared via v2",
			allowedFor(t, root, http.MethodGet, "/v2/77"), []string{"GET", "HEAD", "OPTIONS"})
	})

	t.Run("parent and child method restrictions must both hold", func(t *testing.T) {
		// A parent mount restricted to GET/HEAD with only a POST child: the
		// complete chain supports no method.
		gate := goji.SubMux()
		gate.HandleFunc(pat.Post("/x"), func(w http.ResponseWriter, r *http.Request) {})
		restrictedRoot := goji.NewMux()
		restrictedRoot.Handle(pat.Get("/gate/*"), gate)

		assertStrings(t, "GET against GET-parent/POST-child",
			allowedFor(t, restrictedRoot, http.MethodGet, "/gate/x"), []string{})
		assertStrings(t, "HEAD against GET-parent/POST-child",
			allowedFor(t, restrictedRoot, http.MethodHead, "/gate/x"), []string{})
		assertStrings(t, "POST against GET-parent/POST-child",
			allowedFor(t, restrictedRoot, http.MethodPost, "/gate/x"), []string{})

		// The same GET-restricted parent with a GET child intersects fine.
		open := goji.SubMux()
		open.HandleFunc(pat.Get("/x"), func(w http.ResponseWriter, r *http.Request) {})
		okRoot := goji.NewMux()
		okRoot.Handle(pat.Get("/gate/*"), open)
		assertStrings(t, "GET-parent/GET-child",
			allowedFor(t, okRoot, http.MethodGet, "/gate/x"), []string{"GET", "HEAD", "OPTIONS"})
	})

	t.Run("overlapping prefixes keep the first match", func(t *testing.T) {
		first := goji.SubMux()
		firstHits := 0
		first.HandleFunc(pat.Get("/hit"), func(w http.ResponseWriter, r *http.Request) { firstHits++ })
		second := goji.SubMux()
		secondHits := 0
		second.HandleFunc(pat.Get("/hit"), func(w http.ResponseWriter, r *http.Request) { secondHits++ })

		root := goji.NewMux()
		root.Handle(pat.New("/overlap/*"), first)
		root.Handle(pat.New("/overlap/extra/*"), second)

		assertStrings(t, "first overlapping prefix",
			allowedFor(t, root, http.MethodGet, "/overlap/hit"), []string{"GET", "HEAD", "OPTIONS"})
		// The earlier prefix catches /overlap/extra/hit and its SubMux fails;
		// the later prefix must not be tried as a sibling.
		assertStrings(t, "shadowed longer prefix",
			allowedFor(t, root, http.MethodGet, "/overlap/extra/hit"), []string{})
		if firstHits != 0 || secondHits != 0 {
			t.Fatalf("probe ran endpoints: first=%d second=%d", firstHits, secondHits)
		}
	})

	t.Run("mux without routes", func(t *testing.T) {
		m := goji.NewMux()
		got := m.AllowedMethods(httptest.NewRequest(http.MethodGet, "/anything", nil))
		assertStrings(t, "empty mux", got, []string{})
		if got == nil {
			t.Fatal("AllowedMethods on an empty address returned nil; want non-nil empty slice")
		}
	})
}

// ---------------------------------------------------------------------------
// TestAutomaticMethodResponses
// ---------------------------------------------------------------------------

func TestAutomaticMethodResponses(t *testing.T) {
	t.Run("default off preserves historical 404 behavior", func(t *testing.T) {
		a := newDocApp(false) // SetAutomaticMethods never called; zero value is off

		rec := serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusNotFound)
		if rec.Header().Get("Allow") != "" {
			t.Fatalf("default-off OPTIONS set Allow=%q", rec.Header().Get("Allow"))
		}

		rec = serveRequest(a.root, http.MethodPost, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusNotFound)
		if rec.Header().Get("Allow") != "" {
			t.Fatalf("default-off POST set Allow=%q", rec.Header().Get("Allow"))
		}
		if a.gets != 0 || a.publishes != 0 {
			t.Fatalf("unexpected handler hits: gets=%d publishes=%d", a.gets, a.publishes)
		}
	})

	t.Run("auto OPTIONS is empty 204 with shared Allow", func(t *testing.T) {
		a := newDocApp(false)
		a.root.SetAutomaticMethods(true)

		rec := serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusNoContent)
		if rec.Body.Len() != 0 {
			t.Fatalf("auto OPTIONS body must be empty, got %q", rec.Body.String())
		}
		if want := "GET, HEAD, OPTIONS"; rec.Header().Get("Allow") != want {
			t.Fatalf("Allow = %q, want %q", rec.Header().Get("Allow"), want)
		}

		rec = serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17/publish", nil, nil)
		assertStatus(t, rec, http.StatusNoContent)
		if rec.Body.Len() != 0 {
			t.Fatalf("auto OPTIONS publish body must be empty, got %q", rec.Body.String())
		}
		if want := "OPTIONS, POST"; rec.Header().Get("Allow") != want {
			t.Fatalf("Allow = %q, want %q", rec.Header().Get("Allow"), want)
		}
		if a.options != 0 {
			t.Fatalf("no explicit OPTIONS route exists, but options counter=%d", a.options)
		}
	})

	t.Run("unsupported method is empty 405 with Allow", func(t *testing.T) {
		a := newDocApp(false)
		a.root.SetAutomaticMethods(true)

		rec := serveRequest(a.root, http.MethodPost, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusMethodNotAllowed)
		if rec.Body.Len() != 0 {
			t.Fatalf("405 body must be empty, got %q", rec.Body.String())
		}
		if want := "GET, HEAD, OPTIONS"; rec.Header().Get("Allow") != want {
			t.Fatalf("Allow = %q, want %q", rec.Header().Get("Allow"), want)
		}

		// A method declared nowhere in the tree is still a 405 for an
		// existing address.
		rec = serveRequest(a.root, "PURGE", "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusMethodNotAllowed)
		if rec.Body.Len() != 0 {
			t.Fatalf("PURGE 405 body must be empty, got %q", rec.Body.String())
		}
		if want := "GET, HEAD, OPTIONS"; rec.Header().Get("Allow") != want {
			t.Fatalf("Allow = %q, want %q", rec.Header().Get("Allow"), want)
		}
		if a.gets != 0 || a.publishes != 0 {
			t.Fatalf("error response ran business handlers: gets=%d publishes=%d", a.gets, a.publishes)
		}
	})

	t.Run("unknown address stays 404 without Allow", func(t *testing.T) {
		a := newDocApp(false)
		a.root.SetAutomaticMethods(true)

		for _, method := range []string{http.MethodGet, http.MethodPost, http.MethodOptions} {
			rec := serveRequest(a.root, method, "/tenants/acme/unknown/17", nil, nil)
			assertStatus(t, rec, http.StatusNotFound)
			if rec.Header().Get("Allow") != "" {
				t.Fatalf("%s unknown address set Allow=%q", method, rec.Header().Get("Allow"))
			}
		}
	})

	t.Run("reachable methods are dispatched normally", func(t *testing.T) {
		a := newDocApp(false)
		a.root.SetAutomaticMethods(true)

		rec := serveRequest(a.root, http.MethodGet, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusOK)
		if rec.Body.String() != "acme:17" {
			t.Fatalf("GET body = %q", rec.Body.String())
		}
		if a.gets != 1 || a.lastTenant != "acme" || a.lastID != "17" {
			t.Fatalf("GET counters/bindings wrong: gets=%d tenant=%q id=%q", a.gets, a.lastTenant, a.lastID)
		}

		// pat.Get includes HEAD; the real HEAD request follows the same route.
		rec = serveRequest(a.root, http.MethodHead, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusOK)
		if a.gets != 2 {
			t.Fatalf("HEAD did not reach the GET route (gets=%d)", a.gets)
		}

		rec = serveRequest(a.root, http.MethodPost, "/tenants/acme/docs/17/publish", nil, nil)
		assertStatus(t, rec, http.StatusAccepted)
		if rec.Body.String() != "published" || a.publishes != 1 || a.publishID != "17" {
			t.Fatalf("publish dispatch wrong: body=%q hits=%d id=%q", rec.Body.String(), a.publishes, a.publishID)
		}
	})

	t.Run("reachable explicit OPTIONS handler runs as usual", func(t *testing.T) {
		a := newDocApp(true)
		a.root.SetAutomaticMethods(true)

		rec := serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusOK)
		if rec.Body.String() != "explicit-options" {
			t.Fatalf("explicit OPTIONS body = %q, want %q", rec.Body.String(), "explicit-options")
		}
		if a.options != 1 {
			t.Fatalf("explicit OPTIONS handler hits=%d, want 1", a.options)
		}
		if a.gets != 0 {
			t.Fatalf("GET handler must not execute for OPTIONS (gets=%d)", a.gets)
		}
		// The explicit handler owns the response; the automatic 204 path must
		// not have written an Allow header for it.
		if rec.Header().Get("Allow") != "" {
			t.Fatalf("explicit OPTIONS response unexpectedly carried Allow=%q", rec.Header().Get("Allow"))
		}
	})

	t.Run("parent method restriction propagates to automatic errors", func(t *testing.T) {
		gate := goji.SubMux()
		gateHits := 0
		gate.HandleFunc(pat.Post("/x"), func(w http.ResponseWriter, r *http.Request) { gateHits++ })
		root := goji.NewMux()
		root.Handle(pat.Get("/gate/*"), gate)
		root.SetAutomaticMethods(true)

		// The full chain has no reachable method (parent only allows
		// GET/HEAD, child only POST), so every method is a plain 404; the
		// child's POST must not resurrect an Allow set the parent forbids.
		for _, method := range []string{http.MethodGet, http.MethodHead, http.MethodPost, http.MethodOptions} {
			rec := serveRequest(root, method, "/gate/x", nil, nil)
			assertStatus(t, rec, http.StatusNotFound)
			if allow := rec.Header().Get("Allow"); allow != "" {
				t.Fatalf("%s /gate/x produced Allow=%q despite parent restriction", method, allow)
			}
		}
		if gateHits != 0 {
			t.Fatalf("gate handler ran %d times during error probes", gateHits)
		}
	})

	t.Run("toggling automatic mode off restores old behavior", func(t *testing.T) {
		a := newDocApp(false)
		a.root.SetAutomaticMethods(true)
		rec := serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusNoContent)

		a.root.SetAutomaticMethods(false)
		rec = serveRequest(a.root, http.MethodOptions, "/tenants/acme/docs/17", nil, nil)
		assertStatus(t, rec, http.StatusNotFound)
		if rec.Header().Get("Allow") != "" {
			t.Fatalf("Allow still present after disabling automatic mode: %q", rec.Header().Get("Allow"))
		}
	})
}

// ---------------------------------------------------------------------------
// TestMethodMiddlewareScope
// ---------------------------------------------------------------------------

// scopeApp wires the flagship hierarchy with per-layer event logs and
// visibility snapshots, plus a docs middleware that demonstrates
// middleware.SetHandler replacement. Automatic methods are enabled so the
// guarantee that matched requests keep the full middleware pipeline is
// exercised in automatic mode as well.
type scopeApp struct {
	root   *goji.Mux
	tenant *goji.Mux
	docs   *goji.Mux

	events   []string
	patterns []string
	handlers []string

	gets     int
	replaces int

	lastTenant string
	lastID     string
}

func newScopeApp() *scopeApp {
	a := &scopeApp{}
	a.root = goji.NewMux()
	a.tenant = goji.SubMux()
	a.docs = goji.SubMux()
	a.root.SetAutomaticMethods(true)

	a.root.Use(a.layerMiddleware("root"))
	a.tenant.Use(a.layerMiddleware("tenant"))
	a.docs.Use(a.docsMiddleware())

	a.root.Handle(pat.New("/tenants/:tenant/*"), a.tenant)
	a.tenant.Handle(pat.New("/docs/*"), a.docs)

	docGet := &labeledHandler{
		label: "doc-get",
		fn: func(w http.ResponseWriter, r *http.Request) {
			a.gets++
			a.lastTenant = pat.Param(r, "tenant")
			a.lastID = pat.Param(r, "id")
			w.WriteHeader(http.StatusOK)
			fmt.Fprintf(w, "doc:%s:%s", a.lastTenant, a.lastID)
		},
	}
	a.docs.Handle(pat.Get("/:id"), docGet)
	return a
}

func (a *scopeApp) snapshot(layer string, r *http.Request) {
	p := middleware.Pattern(r.Context())
	patternStr := "<nil>"
	if p != nil {
		if sp, ok := p.(interface{ String() string }); ok {
			patternStr = sp.String()
		} else {
			patternStr = fmt.Sprintf("%T", p)
		}
	}
	h := middleware.Handler(r.Context())
	handlerStr := "<nil>"
	if h != nil {
		handlerStr = handlerLabel(h)
	}
	a.patterns = append(a.patterns, layer+" pattern="+patternStr)
	a.handlers = append(a.handlers, layer+" handler="+handlerStr)
}

func (a *scopeApp) layerMiddleware(name string) func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			a.snapshot(name, r)
			a.events = append(a.events, name+">")
			next.ServeHTTP(w, r)
			a.events = append(a.events, "<"+name)
		})
	}
}

func (a *scopeApp) docsMiddleware() func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			// Snapshot the routing visibility BEFORE any SetHandler swap.
			a.snapshot("docs", r)
			a.events = append(a.events, "docs>")

			if r.Header.Get("X-Replace") == "1" {
				replacement := &labeledHandler{
					label: "replacement",
					fn: func(w http.ResponseWriter, r *http.Request) {
						a.replaces++
						w.WriteHeader(http.StatusOK)
						_, _ = io.WriteString(w, "REPLACED")
					},
				}
				r = r.WithContext(middleware.SetHandler(r.Context(), replacement))
			}

			next.ServeHTTP(w, r)
			a.events = append(a.events, "<docs")
		})
	}
}

var expectedScopeEvents = []string{"root>", "tenant>", "docs>", "<docs", "<tenant", "<root"}

var expectedScopePatterns = []string{
	"root pattern=/tenants/:tenant/*",
	"tenant pattern=/docs/*",
	"docs pattern=/:id",
}

var expectedScopeHandlers = []string{
	"root handler=*goji.Mux",
	"tenant handler=*goji.Mux",
	"docs handler=doc-get",
}

func TestMethodMiddlewareScope(t *testing.T) {
	a := newScopeApp()

	// Phase 1: a normal request BEFORE any probe, establishing order, bindings
	// and middleware.Pattern / middleware.Handler visibility.
	rec := serveRequest(a.root, http.MethodGet, "/tenants/acme/docs/17", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "doc:acme:17" {
		t.Fatalf("phase1 body = %q", rec.Body.String())
	}
	if a.gets != 1 || a.lastTenant != "acme" || a.lastID != "17" {
		t.Fatalf("phase1 bindings wrong: gets=%d tenant=%q id=%q", a.gets, a.lastTenant, a.lastID)
	}
	assertStrings(t, "phase1 middleware order", a.events, expectedScopeEvents)
	assertStrings(t, "phase1 pattern visibility", a.patterns, expectedScopePatterns)
	assertStrings(t, "phase1 handler visibility", a.handlers, expectedScopeHandlers)

	// Phase 2: probing must not run middleware, handlers, or read the body.
	body := &readCountingReader{r: strings.NewReader("do-not-read-me")}
	preEvents := len(a.events)
	prePatterns := len(a.patterns)
	preHandlers := len(a.handlers)
	preGets := a.gets

	probeReq := httptest.NewRequest(http.MethodOptions, "/tenants/acme/docs/17", body)
	assertStrings(t, "probe during scope test", a.root.AllowedMethods(probeReq),
		[]string{"GET", "HEAD", "OPTIONS"})
	_ = a.root.AllowedMethods(httptest.NewRequest(http.MethodGet, "/tenants/acme/docs/17/publish", nil))
	_ = a.root.AllowedMethods(httptest.NewRequest(http.MethodGet, "/tenants/acme/missing/17", nil))

	if body.reads != 0 {
		t.Fatalf("probe read request body %d time(s)", body.reads)
	}
	if len(a.events) != preEvents || len(a.patterns) != prePatterns || len(a.handlers) != preHandlers {
		t.Fatalf("probe ran middleware: events %d->%d patterns %d->%d handlers %d->%d",
			preEvents, len(a.events), prePatterns, len(a.patterns), preHandlers, len(a.handlers))
	}
	if a.gets != preGets {
		t.Fatalf("probe ran business handler: gets %d->%d", preGets, a.gets)
	}

	// Phase 3: the same normal request AFTER probing must be identical in
	// parameters and middleware execution order.
	a.events, a.patterns, a.handlers = nil, nil, nil
	rec = serveRequest(a.root, http.MethodGet, "/tenants/acme/docs/17", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "doc:acme:17" {
		t.Fatalf("phase3 body = %q", rec.Body.String())
	}
	if a.gets != 2 || a.lastTenant != "acme" || a.lastID != "17" {
		t.Fatalf("phase3 bindings wrong: gets=%d tenant=%q id=%q", a.gets, a.lastTenant, a.lastID)
	}
	assertStrings(t, "phase3 middleware order", a.events, expectedScopeEvents)
	assertStrings(t, "phase3 pattern visibility", a.patterns, expectedScopePatterns)
	assertStrings(t, "phase3 handler visibility", a.handlers, expectedScopeHandlers)

	// Phase 4: an encoded segment after probing is decoded into the params
	// and the layered order is unchanged.
	a.events, a.patterns, a.handlers = nil, nil, nil
	rec = serveRequest(a.root, http.MethodGet, "/tenants/a%20b/docs/%31%37", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "doc:a b:17" {
		t.Fatalf("phase4 encoded body = %q, want %q", rec.Body.String(), "doc:a b:17")
	}
	if a.lastTenant != "a b" || a.lastID != "17" {
		t.Fatalf("phase4 decoded bindings wrong: tenant=%q id=%q", a.lastTenant, a.lastID)
	}
	assertStrings(t, "phase4 middleware order", a.events, expectedScopeEvents)

	// Phase 5: middleware.SetHandler replacement replaces the dispatched
	// handler for this request only; the routing-visible handler snapshot
	// still records the matched route's handler.
	a.events, a.patterns, a.handlers = nil, nil, nil
	headers := http.Header{}
	headers.Set("X-Replace", "1")
	rec = serveRequest(a.root, http.MethodGet, "/tenants/acme/docs/17", nil, headers)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "REPLACED" {
		t.Fatalf("phase5 replaced body = %q, want REPLACED", rec.Body.String())
	}
	if a.replaces != 1 || a.gets != 3 {
		t.Fatalf("phase5 counters wrong: replaces=%d gets=%d", a.replaces, a.gets)
	}
	assertStrings(t, "phase5 middleware order", a.events, expectedScopeEvents)
	sawRoutedDocHandler := false
	for _, h := range a.handlers {
		if h == "docs handler=doc-get" {
			sawRoutedDocHandler = true
		}
	}
	if !sawRoutedDocHandler {
		t.Fatalf("docs middleware did not observe the routed handler before SetHandler: %v", a.handlers)
	}

	// Phase 6: the replacement was request-scoped; a plain request routes to
	// the original handler again.
	rec = serveRequest(a.root, http.MethodGet, "/tenants/acme/docs/17", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "doc:acme:17" {
		t.Fatalf("phase6 body = %q", rec.Body.String())
	}
	if a.gets != 4 || a.replaces != 1 {
		t.Fatalf("phase6 counters wrong: gets=%d replaces=%d", a.gets, a.replaces)
	}

	// The same SubMux mounted at two entries must derive parameters and the
	// remaining path from the entry of each request, including requests made
	// between probes.
	t.Run("shared sub mux two entries", runSharedSubMuxScope)
}

func runSharedSubMuxScope(t *testing.T) {
	// The same SubMux instance is mounted at two entries with different
	// tenant prefixes. Parameters and the remaining path must come from the
	// entry used by each request, including probes made between requests.
	shared := goji.SubMux()
	sharedEvents := []string{}
	shared.Use(eventMiddleware(&sharedEvents, "shared"))

	sharedIDs := []string{}
	sharedTenants := []string{}
	shared.HandleFunc(pat.Get("/:id"), func(w http.ResponseWriter, r *http.Request) {
		sharedIDs = append(sharedIDs, pat.Param(r, "id"))
		sharedTenants = append(sharedTenants, pat.Param(r, "tenant"))
		w.WriteHeader(http.StatusOK)
		fmt.Fprintf(w, "shared:%s", pat.Param(r, "id"))
	})

	root := goji.NewMux()
	root.SetAutomaticMethods(true)
	tenA := goji.SubMux()
	tenB := goji.SubMux()
	eventsA := []string{}
	eventsB := []string{}
	tenA.Use(eventMiddleware(&eventsA, "tenA"))
	tenB.Use(eventMiddleware(&eventsB, "tenB"))

	root.Handle(pat.New("/a/:tenant/*"), tenA)
	root.Handle(pat.New("/b/:tenant/*"), tenB)
	tenA.Handle(pat.New("/docs/*"), shared)
	tenB.Handle(pat.New("/docs/*"), shared)

	// Probe both entries before any real request.
	assertStrings(t, "shared entry A probe",
		allowedFor(t, root, http.MethodGet, "/a/acme/docs/42"), []string{"GET", "HEAD", "OPTIONS"})
	assertStrings(t, "shared entry B probe",
		allowedFor(t, root, http.MethodGet, "/b/globex/docs/77"), []string{"GET", "HEAD", "OPTIONS"})

	rec := serveRequest(root, http.MethodGet, "/a/acme/docs/42", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "shared:42" {
		t.Fatalf("entry A body = %q", rec.Body.String())
	}

	rec = serveRequest(root, http.MethodGet, "/b/globex/docs/77", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "shared:77" {
		t.Fatalf("entry B body = %q", rec.Body.String())
	}

	// A probe between real requests must not leak context into the next one.
	_ = allowedFor(t, root, http.MethodGet, "/a/acme/docs/99")

	rec = serveRequest(root, http.MethodGet, "/a/acme/docs/99", nil, nil)
	assertStatus(t, rec, http.StatusOK)
	if rec.Body.String() != "shared:99" {
		t.Fatalf("entry A second body = %q", rec.Body.String())
	}

	assertStrings(t, "shared ids per entry", sharedIDs, []string{"42", "77", "99"})
	assertStrings(t, "tenant params per entry", sharedTenants, []string{"acme", "globex", "acme"})
	assertStrings(t, "entry A middleware order (two requests)", eventsA,
		[]string{"tenA>", "<tenA", "tenA>", "<tenA"})
	assertStrings(t, "entry B middleware order (one request)", eventsB,
		[]string{"tenB>", "<tenB"})
	assertStrings(t, "shared middleware order (three requests)", sharedEvents,
		[]string{"shared>", "<shared", "shared>", "<shared", "shared>", "<shared"})
}

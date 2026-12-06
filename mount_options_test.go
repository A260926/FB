package chi

import (
	"context"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
)

// mountTraceKey carries a per-request execution-order trace through the
// request context. It is placed on the request before ServeHTTP so that the
// shared middleware and the per-mount error handlers can all record the
// order in which they run.
type mountTraceKey struct{}

type mountTrace struct {
	mu    sync.Mutex
	steps []string
}

func (t *mountTrace) add(step string) {
	if t == nil {
		return
	}
	t.mu.Lock()
	t.steps = append(t.steps, step)
	t.mu.Unlock()
}

func (t *mountTrace) snapshot() []string {
	t.mu.Lock()
	defer t.mu.Unlock()
	return append([]string(nil), t.steps...)
}

func mountTraceFrom(r *http.Request) *mountTrace {
	tr, _ := r.Context().Value(mountTraceKey{}).(*mountTrace)
	return tr
}

// traceMiddleware records pre/post execution around the next handler.
func traceMiddleware(step string) func(http.Handler) http.Handler {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			mountTraceFrom(r).add(step + ":pre")
			next.ServeHTTP(w, r)
			mountTraceFrom(r).add(step + ":post")
		})
	}
}

// serveMountRequest runs a request through h using httptest.NewRecorder.
// It never binds a port, which keeps the tests usable in restricted
// sandboxes; httptest.NewRecorder is the standard in-process coverage tool.
func serveMountRequest(t *testing.T, h http.Handler, method, target string) (*httptest.ResponseRecorder, *mountTrace) {
	t.Helper()
	tr := &mountTrace{}
	req := httptest.NewRequest(method, target, nil)
	req = req.WithContext(context.WithValue(req.Context(), mountTraceKey{}, tr))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec, tr
}

// mountFixture is the requested topology: one shared sub-router `portal`
// (routes + middleware defined exactly once) mounted at two entry points
// with different outer path parameters and entry-specific error handlers,
// and a second shared nesting layer `widget` mounted through the legacy
// Mount call inside portal.
type mountFixture struct {
	app     *Mux
	portal  *Mux
	widget  *Mux
	console *Mount
	embed   *Mount
}

func newMountFixture(t *testing.T) *mountFixture {
	t.Helper()

	widget := NewRouter()
	widget.Get("/item/{id}", func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("widget:item")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Route-Pattern", rctx.RoutePattern())
		w.Header().Set("X-Request-Pattern", r.Pattern)
		fmt.Fprintf(w, "item id=%s tenant=%s pattern=%s",
			URLParam(r, "id"), URLParam(r, "tenant"), rctx.RoutePattern())
	})
	widget.Get("/only-get", func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("widget:only-get")
		fmt.Fprint(w, "widget only-get")
	})

	portal := NewRouter()
	// Internal middleware is defined once on the shared router and must run
	// for every entry, including requests that end in the mount error pages.
	portal.Use(traceMiddleware("portal"))
	portal.Get("/home", func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("portal:home")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Route-Pattern", rctx.RoutePattern())
		w.Header().Set("X-Request-Pattern", r.Pattern)
		fmt.Fprintf(w, "home tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	})
	// Two-layer shared nesting via the original Mount API: its frame joins
	// the same per-request mount chain and must not hijack error resolution.
	portal.Mount("/widget", widget)

	app := NewRouter()
	app.Use(traceMiddleware("root"))

	consoleNotFound := func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("console:404")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Entry", "console")
		w.Header().Set("X-Err-Pattern", rctx.RoutePattern())
		w.WriteHeader(http.StatusNotFound)
		fmt.Fprintf(w, "console 404 tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	}
	consoleMethodNotAllowed := func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("console:405")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Entry", "console")
		w.Header().Set("X-Err-Pattern", rctx.RoutePattern())
		w.WriteHeader(http.StatusMethodNotAllowed)
		fmt.Fprintf(w, "console 405 tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	}
	embedNotFound := func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("embed:404")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Entry", "embed")
		w.Header().Set("X-Err-Pattern", rctx.RoutePattern())
		w.WriteHeader(http.StatusNotFound)
		fmt.Fprintf(w, "embed 404 tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	}
	embedMethodNotAllowed := func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("embed:405")
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Entry", "embed")
		w.Header().Set("X-Err-Pattern", rctx.RoutePattern())
		w.WriteHeader(http.StatusMethodNotAllowed)
		fmt.Fprintf(w, "embed 405 tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	}

	consoleMount := app.MountWithOptions("/console/{tenant}", portal,
		WithMountNotFound(consoleNotFound),
		WithMountMethodNotAllowed(consoleMethodNotAllowed),
	)
	embedMount := app.MountWithOptions("/embed/{tenant}", portal,
		WithMountNotFound(embedNotFound),
		WithMountMethodNotAllowed(embedMethodNotAllowed),
	)

	// The shared router must never have been mutated with entry handlers.
	if portal.notFoundHandler != nil || portal.methodNotAllowedHandler != nil {
		t.Fatalf("MountWithOptions mutated the shared sub-router: nf=%v mna=%v",
			portal.notFoundHandler != nil, portal.methodNotAllowedHandler != nil)
	}
	if consoleMount == embedMount {
		t.Fatal("the two mounts must be distinct Mount instances")
	}

	return &mountFixture{
		app:     app,
		portal:  portal,
		widget:  widget,
		console: consoleMount,
		embed:   embedMount,
	}
}

func TestMountOptionsDualEntrySuccess(t *testing.T) {
	fx := newMountFixture(t)

	cases := []struct {
		name        string
		method      string
		path        string
		status      int
		wantBody    string
		wantPattern string
		wantTrace   []string
	}{
		{
			name:        "console home hit",
			method:      http.MethodGet,
			path:        "/console/acme/home",
			status:      http.StatusOK,
			wantBody:    "home tenant=acme pattern=/console/{tenant}/home",
			wantPattern: "/console/{tenant}/home",
			wantTrace:   []string{"root:pre", "portal:pre", "portal:home", "portal:post", "root:post"},
		},
		{
			name:        "embed home hit with different outer param",
			method:      http.MethodGet,
			path:        "/embed/zenith/home",
			status:      http.StatusOK,
			wantBody:    "home tenant=zenith pattern=/embed/{tenant}/home",
			wantPattern: "/embed/{tenant}/home",
			wantTrace:   []string{"root:pre", "portal:pre", "portal:home", "portal:post", "root:post"},
		},
		{
			name:        "console nested widget hit",
			method:      http.MethodGet,
			path:        "/console/acme/widget/item/42",
			status:      http.StatusOK,
			wantBody:    "item id=42 tenant=acme pattern=/console/{tenant}/widget/item/{id}",
			wantPattern: "/console/{tenant}/widget/item/{id}",
			wantTrace:   []string{"root:pre", "portal:pre", "widget:item", "portal:post", "root:post"},
		},
		{
			name:        "embed nested widget hit with different outer param",
			method:      http.MethodGet,
			path:        "/embed/zenith/widget/item/7",
			status:      http.StatusOK,
			wantBody:    "item id=7 tenant=zenith pattern=/embed/{tenant}/widget/item/{id}",
			wantPattern: "/embed/{tenant}/widget/item/{id}",
			wantTrace:   []string{"root:pre", "portal:pre", "widget:item", "portal:post", "root:post"},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			rec, tr := serveMountRequest(t, fx.app, tc.method, tc.path)
			if rec.Code != tc.status {
				t.Fatalf("status = %d, want %d; body=%q", rec.Code, tc.status, rec.Body.String())
			}
			if got := rec.Body.String(); got != tc.wantBody {
				t.Fatalf("body = %q, want %q", got, tc.wantBody)
			}
			if got := rec.Header().Get("X-Route-Pattern"); got != tc.wantPattern {
				t.Fatalf("X-Route-Pattern = %q, want %q", got, tc.wantPattern)
			}
			if got := rec.Header().Get("X-Request-Pattern"); got != tc.wantPattern {
				t.Fatalf("r.Pattern = %q, want %q", got, tc.wantPattern)
			}
			if got := tr.snapshot(); !equalStrings(got, tc.wantTrace) {
				t.Fatalf("execution order = %v, want %v", got, tc.wantTrace)
			}
		})
	}
}

func TestMountOptionsDualEntryNotFound(t *testing.T) {
	fx := newMountFixture(t)

	cases := []struct {
		name        string
		path        string
		entry       string
		tenant      string
		wantPattern string
		wantMarker  string
		wantTrace   []string
	}{
		{
			name:        "console portal-level 404",
			path:        "/console/acme/missing",
			entry:       "console",
			tenant:      "acme",
			wantPattern: "/console/{tenant}/*",
			wantMarker:  "console:404",
			wantTrace:   []string{"root:pre", "portal:pre", "console:404", "portal:post", "root:post"},
		},
		{
			name:        "embed portal-level 404 must not use console page",
			path:        "/embed/zenith/missing",
			entry:       "embed",
			tenant:      "zenith",
			wantPattern: "/embed/{tenant}/*",
			wantMarker:  "embed:404",
			wantTrace:   []string{"root:pre", "portal:pre", "embed:404", "portal:post", "root:post"},
		},
		{
			name:        "console nested widget 404 walks chain through legacy mount",
			path:        "/console/acme/widget/does-not-exist",
			entry:       "console",
			tenant:      "acme",
			wantPattern: "/console/{tenant}/widget/*",
			wantMarker:  "console:404",
			wantTrace:   []string{"root:pre", "portal:pre", "console:404", "portal:post", "root:post"},
		},
		{
			name:        "embed nested widget 404 walks chain through legacy mount",
			path:        "/embed/zenith/widget/does-not-exist",
			entry:       "embed",
			tenant:      "zenith",
			wantPattern: "/embed/{tenant}/widget/*",
			wantMarker:  "embed:404",
			wantTrace:   []string{"root:pre", "portal:pre", "embed:404", "portal:post", "root:post"},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			rec, tr := serveMountRequest(t, fx.app, http.MethodGet, tc.path)
			if rec.Code != http.StatusNotFound {
				t.Fatalf("status = %d, want 404; body=%q", rec.Code, rec.Body.String())
			}
			if got := rec.Header().Get("X-Entry"); got != tc.entry {
				t.Fatalf("X-Entry = %q, want %q", got, tc.entry)
			}
			if got := rec.Header().Get("X-Err-Pattern"); got != tc.wantPattern {
				t.Fatalf("error RoutePattern = %q, want %q", got, tc.wantPattern)
			}
			wantBody := fmt.Sprintf("%s 404 tenant=%s pattern=%s", tc.entry, tc.tenant, tc.wantPattern)
			if got := rec.Body.String(); got != wantBody {
				t.Fatalf("body = %q, want %q", got, wantBody)
			}
			if got := tr.snapshot(); !equalStrings(got, tc.wantTrace) {
				t.Fatalf("execution order = %v, want %v", got, tc.wantTrace)
			}
		})
	}

	// Alternate the two entries repeatedly to prove registration order never
	// leaks one entry's error page into the other.
	for i := range 20 {
		consoleRec, _ := serveMountRequest(t, fx.app, http.MethodGet, "/console/acme/flip")
		if consoleRec.Code != 404 || !strings.Contains(consoleRec.Body.String(), "console 404 tenant=acme") {
			t.Fatalf("iter %d console cross-talk: code=%d body=%q", i, consoleRec.Code, consoleRec.Body.String())
		}
		embedRec, _ := serveMountRequest(t, fx.app, http.MethodGet, "/embed/zenith/flip")
		if embedRec.Code != 404 || !strings.Contains(embedRec.Body.String(), "embed 404 tenant=zenith") {
			t.Fatalf("iter %d embed cross-talk: code=%d body=%q", i, embedRec.Code, embedRec.Body.String())
		}
	}
}

func TestMountOptionsDualEntryMethodNotAllowed(t *testing.T) {
	fx := newMountFixture(t)

	cases := []struct {
		name        string
		path        string
		entry       string
		tenant      string
		wantPattern string
		wantTrace   []string
	}{
		{
			name:        "console portal route 405",
			path:        "/console/acme/home",
			entry:       "console",
			tenant:      "acme",
			wantPattern: "/console/{tenant}/*",
			wantTrace:   []string{"root:pre", "portal:pre", "console:405", "portal:post", "root:post"},
		},
		{
			name:        "embed portal route 405",
			path:        "/embed/zenith/home",
			entry:       "embed",
			tenant:      "zenith",
			wantPattern: "/embed/{tenant}/*",
			wantTrace:   []string{"root:pre", "portal:pre", "embed:405", "portal:post", "root:post"},
		},
		{
			name:        "console nested widget 405",
			path:        "/console/acme/widget/only-get",
			entry:       "console",
			tenant:      "acme",
			wantPattern: "/console/{tenant}/widget/*",
			wantTrace:   []string{"root:pre", "portal:pre", "console:405", "portal:post", "root:post"},
		},
		{
			name:        "embed nested widget 405",
			path:        "/embed/zenith/widget/only-get",
			entry:       "embed",
			tenant:      "zenith",
			wantPattern: "/embed/{tenant}/widget/*",
			wantTrace:   []string{"root:pre", "portal:pre", "embed:405", "portal:post", "root:post"},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			rec, tr := serveMountRequest(t, fx.app, http.MethodPost, tc.path)
			if rec.Code != http.StatusMethodNotAllowed {
				t.Fatalf("status = %d, want 405; body=%q", rec.Code, rec.Body.String())
			}
			if got := rec.Header().Get("X-Entry"); got != tc.entry {
				t.Fatalf("X-Entry = %q, want %q", got, tc.entry)
			}
			if got := rec.Header().Get("X-Err-Pattern"); got != tc.wantPattern {
				t.Fatalf("error RoutePattern = %q, want %q", got, tc.wantPattern)
			}
			wantBody := fmt.Sprintf("%s 405 tenant=%s pattern=%s", tc.entry, tc.tenant, tc.wantPattern)
			if got := rec.Body.String(); got != wantBody {
				t.Fatalf("body = %q, want %q", got, wantBody)
			}
			if got := tr.snapshot(); !equalStrings(got, tc.wantTrace) {
				t.Fatalf("execution order = %v, want %v", got, tc.wantTrace)
			}
		})
	}
}

// TestMountOptionsOwnHandlerPriority verifies that an error handler defined
// on the shared child router itself wins over every per-mount entry handler,
// for both entries, while the mount handlers remain configured but unused.
func TestMountOptionsOwnHandlerPriority(t *testing.T) {
	portal := NewRouter()
	portal.Get("/home", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprint(w, "home")
	})
	portal.NotFound(func(w http.ResponseWriter, r *http.Request) {
		rctx := RouteContext(r.Context())
		w.Header().Set("X-Winner", "portal-nf")
		w.WriteHeader(404)
		fmt.Fprintf(w, "portal own 404 tenant=%s pattern=%s", URLParam(r, "tenant"), rctx.RoutePattern())
	})
	portal.MethodNotAllowed(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("X-Winner", "portal-mna")
		w.WriteHeader(405)
		fmt.Fprintf(w, "portal own 405 tenant=%s", URLParam(r, "tenant"))
	})

	app := NewRouter()
	var consoleMountCalls, embedMountCalls int
	var mu sync.Mutex
	count := func(p *int) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			mu.Lock()
			*p++
			mu.Unlock()
			w.WriteHeader(599)
			fmt.Fprint(w, "mount handler should not win")
		}
	}
	app.MountWithOptions("/console/{tenant}", portal,
		WithMountNotFound(count(&consoleMountCalls)),
		WithMountMethodNotAllowed(count(&consoleMountCalls)))
	app.MountWithOptions("/embed/{tenant}", portal,
		WithMountNotFound(count(&embedMountCalls)),
		WithMountMethodNotAllowed(count(&embedMountCalls)))

	for _, path := range []string{"/console/acme/nope", "/embed/zenith/nope"} {
		rec, _ := serveMountRequest(t, app, http.MethodGet, path)
		if rec.Code != 404 || rec.Header().Get("X-Winner") != "portal-nf" {
			t.Fatalf("%s: code=%d winner=%q body=%q", path, rec.Code, rec.Header().Get("X-Winner"), rec.Body.String())
		}
		if !strings.Contains(rec.Body.String(), "portal own 404") {
			t.Fatalf("%s: unexpected body %q", path, rec.Body.String())
		}
	}
	for _, path := range []string{"/console/acme/home", "/embed/zenith/home"} {
		rec, _ := serveMountRequest(t, app, http.MethodDelete, path)
		if rec.Code != 405 || rec.Header().Get("X-Winner") != "portal-mna" {
			t.Fatalf("%s: code=%d winner=%q body=%q", path, rec.Code, rec.Header().Get("X-Winner"), rec.Body.String())
		}
	}
	mu.Lock()
	defer mu.Unlock()
	if consoleMountCalls != 0 || embedMountCalls != 0 {
		t.Fatalf("mount handlers must not run when the child owns handlers: console=%d embed=%d",
			consoleMountCalls, embedMountCalls)
	}
}

// TestMountOptionsParentRouterFallback verifies the outward part of the
// chain: a mount without its own error handler falls back to the parent
// app router's configured handler, while a mount with an explicit option
// keeps its more specific entry handler.
func TestMountOptionsParentRouterFallback(t *testing.T) {
	portal := NewRouter()
	portal.Get("/home", func(w http.ResponseWriter, r *http.Request) { w.Write([]byte("home")) })

	app := NewRouter()
	app.NotFound(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(404)
		fmt.Fprintf(w, "app default 404 path=%s", RouteContext(r.Context()).RoutePattern())
	})
	app.MethodNotAllowed(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(405)
		fmt.Fprint(w, "app default 405")
	})

	app.MountWithOptions("/plain/{tenant}", portal) // no mount options at all
	app.MountWithOptions("/branded/{tenant}", portal,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			w.WriteHeader(404)
			fmt.Fprint(w, "branded mount 404")
		}))

	rec, _ := serveMountRequest(t, app, http.MethodGet, "/plain/acme/missing")
	if rec.Code != 404 || rec.Body.String() != "app default 404 path=/plain/{tenant}/*" {
		t.Fatalf("plain mount should fall back to app NotFound: code=%d body=%q", rec.Code, rec.Body.String())
	}

	rec, _ = serveMountRequest(t, app, http.MethodGet, "/branded/zenith/missing")
	if rec.Code != 404 || rec.Body.String() != "branded mount 404" {
		t.Fatalf("explicit mount handler should win over app handler: code=%d body=%q", rec.Code, rec.Body.String())
	}

	rec, _ = serveMountRequest(t, app, http.MethodDelete, "/plain/acme/home")
	if rec.Code != 405 || rec.Body.String() != "app default 405" {
		t.Fatalf("plain mount 405 should fall back to app MethodNotAllowed: code=%d body=%q", rec.Code, rec.Body.String())
	}
}

// TestMountOptionsDefault405 checks the final default responder (Allow
// header) is still reached through the chain when nothing custom is set.
func TestMountOptionsDefault405(t *testing.T) {
	portal := NewRouter()
	portal.Get("/only-get", func(w http.ResponseWriter, r *http.Request) { w.Write([]byte("ok")) })

	app := NewRouter()
	// Only a NotFound option: 405 has no custom handler anywhere in chain.
	app.MountWithOptions("/console/{tenant}", portal,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			w.WriteHeader(404)
			w.Write([]byte("console 404"))
		}))

	rec, _ := serveMountRequest(t, app, http.MethodPost, "/console/acme/only-get")
	if rec.Code != http.StatusMethodNotAllowed {
		t.Fatalf("status = %d, want 405; body=%q", rec.Code, rec.Body.String())
	}
	allow := rec.Header().Values("Allow")
	if len(allow) != 1 || allow[0] != "GET" {
		t.Fatalf("Allow header = %v, want [GET]", allow)
	}
}

// TestMountOptionsEmptySubrouterChain covers a mounted router that has no
// routes of its own (Mux.handler == nil): the mount entry's NotFound handler
// must still be resolved through the chain instead of the bare default.
func TestMountOptionsEmptySubrouterChain(t *testing.T) {
	empty := NewRouter() // no routes registered -> handler stays nil
	app := NewRouter()
	app.MountWithOptions("/console/{tenant}", empty,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			w.Header().Set("X-Entry", "console")
			w.WriteHeader(http.StatusNotFound)
			fmt.Fprintf(w, "empty console 404 tenant=%s", URLParam(r, "tenant"))
		}))

	rec, _ := serveMountRequest(t, app, http.MethodGet, "/console/acme/anything")
	if rec.Code != http.StatusNotFound {
		t.Fatalf("status = %d, want 404; body=%q", rec.Code, rec.Body.String())
	}
	if rec.Header().Get("X-Entry") != "console" {
		t.Fatalf("X-Entry = %q, want console", rec.Header().Get("X-Entry"))
	}
	if got, want := rec.Body.String(), "empty console 404 tenant=acme"; got != want {
		t.Fatalf("body = %q, want %q", got, want)
	}
}

// TestMountOptionsDuplicateParamName ensures repeated parameter names at
// outer and inner levels keep chi's existing last-wins rule for both
// chi.URLParam and http.Request.PathValue, and that RoutePattern stays exact.
func TestMountOptionsDuplicateParamName(t *testing.T) {
	shared := NewRouter()
	shared.Get("/tenant/{tenant}", func(w http.ResponseWriter, r *http.Request) {
		rctx := RouteContext(r.Context())
		fmt.Fprintf(w, "urlParam=%s pathValue=%s pattern=%s",
			URLParam(r, "tenant"), r.PathValue("tenant"), rctx.RoutePattern())
	})

	app := NewRouter()
	app.MountWithOptions("/console/{tenant}", shared,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			fmt.Fprintf(w, "404 tenant=%s", URLParam(r, "tenant"))
		}))
	app.MountWithOptions("/embed/{tenant}", shared,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			fmt.Fprintf(w, "404 tenant=%s", URLParam(r, "tenant"))
		}))

	rec, _ := serveMountRequest(t, app, http.MethodGet, "/console/outer-acme/tenant/inner-beta")
	if rec.Code != 200 {
		t.Fatalf("status=%d body=%q", rec.Code, rec.Body.String())
	}
	want := "urlParam=inner-beta pathValue=inner-beta pattern=/console/{tenant}/tenant/{tenant}"
	if got := rec.Body.String(); got != want {
		t.Fatalf("body=%q want %q", got, want)
	}

	rec, _ = serveMountRequest(t, app, http.MethodGet, "/embed/outer-zenith/tenant/inner-gamma")
	if rec.Code != 200 {
		t.Fatalf("status=%d body=%q", rec.Code, rec.Body.String())
	}
	want = "urlParam=inner-gamma pathValue=inner-gamma pattern=/embed/{tenant}/tenant/{tenant}"
	if got := rec.Body.String(); got != want {
		t.Fatalf("body=%q want %q", got, want)
	}
}

// TestMountOptionsChainIdentityAndPoolReset verifies the concrete mount
// instances are the ones on the request chain at failure time and that a
// Context subsequently borrowed from the pool carries no mount identity.
func TestMountOptionsChainIdentityAndPoolReset(t *testing.T) {
	var seenChain []*Mount
	var seenRctx *Context
	var mu sync.Mutex

	inner := NewRouter()
	inner.Get("/item/{id}", func(w http.ResponseWriter, r *http.Request) { w.Write([]byte("item")) })

	shared := NewRouter()
	innerMount := shared.MountWithOptions("/inner", inner) // inner layer, explicit instance

	app := NewRouter()
	outerMount := app.MountWithOptions("/console/{tenant}", shared,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			rctx := RouteContext(r.Context())
			mu.Lock()
			seenRctx = rctx
			seenChain = append([]*Mount(nil), rctx.mountChain...)
			mu.Unlock()
			w.WriteHeader(404)
			w.Write([]byte("outer 404"))
		}))

	rec, _ := serveMountRequest(t, app, http.MethodGet, "/console/t1/inner/missing")
	if rec.Code != 404 || rec.Body.String() != "outer 404" {
		t.Fatalf("unexpected response code=%d body=%q", rec.Code, rec.Body.String())
	}

	mu.Lock()
	chain := seenChain
	rctx := seenRctx
	mu.Unlock()

	if len(chain) != 2 {
		t.Fatalf("chain length = %d, want 2: %#v", len(chain), chain)
	}
	if chain[0] != outerMount || chain[1] != innerMount {
		t.Fatalf("chain order/identity wrong: chain[0]=%p outer=%p; chain[1]=%p inner=%p",
			chain[0], outerMount, chain[1], innerMount)
	}

	// The mount closures pop their frames before the request returns, so the
	// exact Context that is about to be pooled already has an empty chain.
	if len(rctx.mountChain) != 0 {
		t.Fatalf("request context chain not drained after ServeHTTP: %d frames", len(rctx.mountChain))
	}

	// Simulate the next borrower from the root mux's pool.
	borrowed := app.pool.Get().(*Context)
	if len(borrowed.mountChain) != 0 {
		t.Fatalf("pooled context carries previous mount identity: %d frames", len(borrowed.mountChain))
	}
	borrowed.Reset() // same reset ServeHTTP performs on checkout
	if len(borrowed.mountChain) != 0 {
		t.Fatalf("Reset did not clear mount chain: %d frames", len(borrowed.mountChain))
	}
	app.pool.Put(borrowed)

	// A second request through a separate entry app sharing the same nested
	// router must build its own chain [embed mount, shared inner mount] and
	// must not contain the first app's outer mount identity.
	embedApp := NewRouter()
	var embedMount *Mount
	embedMount = embedApp.MountWithOptions("/embed/{tenant}", shared,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			rc := RouteContext(r.Context())
			if len(rc.mountChain) != 2 ||
				rc.mountChain[0] != embedMount ||
				rc.mountChain[1] != innerMount ||
				rc.mountChain[0] == outerMount {
				t.Errorf("embed request chain wrong: %#v", rc.mountChain)
			}
			w.WriteHeader(404)
			w.Write([]byte("embed 404"))
		}))
	rec, _ = serveMountRequest(t, embedApp, http.MethodGet, "/embed/t2/inner/missing")
	if rec.Code != 404 || rec.Body.String() != "embed 404" {
		t.Fatalf("embed cross-app request failed: code=%d body=%q", rec.Code, rec.Body.String())
	}
}

// TestMountOptionsConcurrentEntries hammers both entries of the shared
// topology concurrently, mixing hits, 404s and 405s. The routing Contexts
// come from sync.Pool and are reused across goroutines, so this also races
// the per-request mount chain.
func TestMountOptionsConcurrentEntries(t *testing.T) {
	fx := newMountFixture(t)

	const goroutines = 32
	const iterations = 50
	var wg sync.WaitGroup
	var errMu sync.Mutex
	var failures []string

	check := func(name, method, path, wantEntry, wantBody string, wantCode int) {
		t.Helper()
		rec, _ := serveMountRequest(t, fx.app, method, path)
		if rec.Code != wantCode {
			errMu.Lock()
			failures = append(failures, fmt.Sprintf("%s: code=%d want %d body=%q", name, rec.Code, wantCode, rec.Body.String()))
			errMu.Unlock()
			return
		}
		if !strings.Contains(rec.Body.String(), wantBody) {
			errMu.Lock()
			failures = append(failures, fmt.Sprintf("%s: body=%q does not contain %q", name, rec.Body.String(), wantBody))
			errMu.Unlock()
		}
		if rec.Header().Get("X-Entry") != wantEntry && wantCode != 200 {
			errMu.Lock()
			failures = append(failures, fmt.Sprintf("%s: entry header=%q want %q", name, rec.Header().Get("X-Entry"), wantEntry))
			errMu.Unlock()
		}
	}

	for g := range goroutines {
		wg.Add(1)
		go func(g int) {
			defer wg.Done()
			for i := range iterations {
				consoleTenant := fmt.Sprintf("c-%d-%d", g, i%4)
				embedTenant := fmt.Sprintf("e-%d-%d", g, i%4)
				switch i % 6 {
				case 0:
					check("console-home", http.MethodGet, "/console/"+consoleTenant+"/home", "console",
						"tenant="+consoleTenant, 200)
				case 1:
					check("embed-home", http.MethodGet, "/embed/"+embedTenant+"/home", "embed",
						"tenant="+embedTenant, 200)
				case 2:
					check("console-widget", http.MethodGet, "/console/"+consoleTenant+"/widget/item/"+fmt.Sprint(i), "console",
						"tenant="+consoleTenant, 200)
				case 3:
					check("embed-widget", http.MethodGet, "/embed/"+embedTenant+"/widget/item/"+fmt.Sprint(i), "embed",
						"tenant="+embedTenant, 200)
				case 4:
					check("console-404", http.MethodGet, "/console/"+consoleTenant+"/nope", "console",
						"console 404 tenant="+consoleTenant, 404)
					check("embed-404", http.MethodGet, "/embed/"+embedTenant+"/widget/nope", "embed",
						"embed 404 tenant="+embedTenant, 404)
				default:
					check("console-405", http.MethodPost, "/console/"+consoleTenant+"/widget/only-get", "console",
						"console 405 tenant="+consoleTenant, 405)
					check("embed-405", http.MethodPost, "/embed/"+embedTenant+"/home", "embed",
						"embed 405 tenant="+embedTenant, 405)
				}
			}
		}(g)
	}
	wg.Wait()

	if len(failures) > 0 {
		t.Fatalf("concurrent failures (%d):\n  - %s", len(failures), strings.Join(failures, "\n  - "))
	}
}

// TestMountOptionsTwoIndependentEntryApps mounts the same shared router on
// two separate root muxes (two application entry points with their own
// pools) and drives both concurrently.
func TestMountOptionsTwoIndependentEntryApps(t *testing.T) {
	portal := NewRouter()
	portal.Get("/hello", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "hello tenant=%s pattern=%s", URLParam(r, "tenant"), RouteContext(r.Context()).RoutePattern())
	})
	portal.Get("/secret", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "secret tenant=%s", URLParam(r, "tenant"))
	})

	consoleApp := NewRouter()
	consoleApp.MountWithOptions("/console/{tenant}", portal,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			w.WriteHeader(404)
			fmt.Fprintf(w, "console-app 404 tenant=%s", URLParam(r, "tenant"))
		}))
	embedApp := NewRouter()
	embedApp.MountWithOptions("/embed/{tenant}", portal,
		WithMountNotFound(func(w http.ResponseWriter, r *http.Request) {
			w.WriteHeader(404)
			fmt.Fprintf(w, "embed-app 404 tenant=%s", URLParam(r, "tenant"))
		}))

	var wg sync.WaitGroup
	var mu sync.Mutex
	var failures []string
	record := func(msg string) {
		mu.Lock()
		failures = append(failures, msg)
		mu.Unlock()
	}

	for range 16 {
		wg.Add(2)
		go func() {
			defer wg.Done()
			for i := range 100 {
				rec, _ := serveMountRequest(t, consoleApp, http.MethodGet, fmt.Sprintf("/console/c%d/hello", i%7))
				if rec.Code != 200 || !strings.Contains(rec.Body.String(), fmt.Sprintf("tenant=c%d", i%7)) {
					record(fmt.Sprintf("console hit iter %d: code=%d body=%q", i, rec.Code, rec.Body.String()))
				}
				rec, _ = serveMountRequest(t, consoleApp, http.MethodGet, fmt.Sprintf("/console/c%d/missing", i%7))
				if rec.Code != 404 || !strings.Contains(rec.Body.String(), "console-app 404 tenant=c") {
					record(fmt.Sprintf("console 404 iter %d: code=%d body=%q", i, rec.Code, rec.Body.String()))
				}
			}
		}()
		go func() {
			defer wg.Done()
			for i := range 100 {
				rec, _ := serveMountRequest(t, embedApp, http.MethodGet, fmt.Sprintf("/embed/e%d/hello", i%5))
				if rec.Code != 200 || !strings.Contains(rec.Body.String(), fmt.Sprintf("tenant=e%d", i%5)) {
					record(fmt.Sprintf("embed hit iter %d: code=%d body=%q", i, rec.Code, rec.Body.String()))
				}
				rec, _ = serveMountRequest(t, embedApp, http.MethodGet, fmt.Sprintf("/embed/e%d/missing", i%5))
				if rec.Code != 404 || !strings.Contains(rec.Body.String(), "embed-app 404 tenant=e") {
					record(fmt.Sprintf("embed 404 iter %d: code=%d body=%q", i, rec.Code, rec.Body.String()))
				}
			}
		}()
	}
	wg.Wait()
	if len(failures) > 0 {
		t.Fatalf("two-entry-app failures (%d):\n  - %s", len(failures), strings.Join(failures, "\n  - "))
	}
}

// TestLegacyMountStillWorksWithChain refactors the Mount closure onto the
// shared registration path while keeping the historical inheritance and
// single-mount behavior. It is recorder-based so it runs without a port.
func TestLegacyMountStillWorksWithChain(t *testing.T) {
	root := NewRouter()
	root.Use(traceMiddleware("root"))
	root.NotFound(func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("root:404")
		w.WriteHeader(404)
		w.Write([]byte("root 404"))
	})

	sub := NewRouter()
	sub.Use(traceMiddleware("sub"))
	sub.Get("/sub", func(w http.ResponseWriter, r *http.Request) {
		mountTraceFrom(r).add("sub:sub")
		w.Write([]byte("sub"))
	})
	sub.Get("/{id}", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "id=%s", URLParam(r, "id"))
	})

	root.Mount("/admin2", sub)

	rec, tr := serveMountRequest(t, root, http.MethodGet, "/admin2/sub")
	if rec.Code != 200 || rec.Body.String() != "sub" {
		t.Fatalf("legacy mount hit: code=%d body=%q", rec.Code, rec.Body.String())
	}
	if got := tr.snapshot(); !equalStrings(got, []string{"root:pre", "sub:pre", "sub:sub", "sub:post", "root:post"}) {
		t.Fatalf("legacy order = %v", got)
	}

	// The parent's NotFound was inherited into the shared sub-router exactly
	// as before MountWithOptions existed. Use a path with two segments so it
	// cannot match the sub-router's single-segment /{id} route above.
	rec, tr = serveMountRequest(t, root, http.MethodGet, "/admin2/nope/deep")
	if rec.Code != 404 || rec.Body.String() != "root 404" {
		t.Fatalf("legacy mount 404 inheritance: code=%d body=%q", rec.Code, rec.Body.String())
	}
	if got := tr.snapshot(); !equalStrings(got, []string{"root:pre", "sub:pre", "root:404", "sub:post", "root:post"}) {
		t.Fatalf("legacy 404 order = %v", got)
	}

	// Outer parameter plus inner parameter keep the existing stacking rule.
	rec, _ = serveMountRequest(t, root, http.MethodGet, "/admin2/42")
	if rec.Code != 200 || rec.Body.String() != "id=42" {
		t.Fatalf("legacy param route: code=%d body=%q", rec.Code, rec.Body.String())
	}
}

func equalStrings(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

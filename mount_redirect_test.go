package bone_test

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"testing"

	"github.com/go-zoo/bone"
	"github.com/go-zoo/bone/portal"
	"github.com/go-zoo/bone/task_support/taskcheck"
)

// commitRecorder keeps every WriteHeader call (including 1xx) instead of
// suppressing the ones after the first commit.
type commitSnapshot struct {
	code     int
	location string
}

type commitRecorder struct {
	header  http.Header
	commits []commitSnapshot
	body    bytes.Buffer
	flushes int
	final   bool
}

func (w *commitRecorder) Header() http.Header {
	if w.header == nil {
		w.header = make(http.Header)
	}
	return w.header
}

func (w *commitRecorder) WriteHeader(code int) {
	if w.final {
		return
	}
	w.commits = append(w.commits, commitSnapshot{code: code, location: w.header.Get("Location")})
	if code >= 200 || code == http.StatusSwitchingProtocols {
		w.final = true
	}
}

func (w *commitRecorder) Write(b []byte) (int, error) {
	if !w.final {
		w.WriteHeader(http.StatusOK)
	}
	return w.body.Write(b)
}

func (w *commitRecorder) Flush() {
	if !w.final {
		w.WriteHeader(http.StatusOK)
	}
	w.flushes++
}

// bareRecorder implements only ResponseWriter, deliberately without Flush,
// so the mount wrapper's capability detection can be verified.
type bareRecorder struct {
	header http.Header
	status int
	body   bytes.Buffer
}

func (w *bareRecorder) Header() http.Header {
	if w.header == nil {
		w.header = make(http.Header)
	}
	return w.header
}

func (w *bareRecorder) WriteHeader(code int) { w.status = code }

func (w *bareRecorder) Write(b []byte) (int, error) {
	if w.status == 0 {
		w.status = http.StatusOK
	}
	return w.body.Write(b)
}

// errWriter lets a child observe the exact Write result forwarded by the
// mount wrapper.
type errWriter struct {
	header http.Header
	n      int
	err    error
}

func (w *errWriter) Header() http.Header {
	if w.header == nil {
		w.header = make(http.Header)
	}
	return w.header
}

func (w *errWriter) WriteHeader(int) {}

func (w *errWriter) Write(b []byte) (int, error) { return w.n, w.err }

// inProcessTransport drives the mux through a real http.Client without
// opening a network socket (the sandbox forbids local port binding).
type inProcessTransport struct {
	handler http.Handler
}

func (t inProcessTransport) RoundTrip(req *http.Request) (*http.Response, error) {
	rec := httptest.NewRecorder()
	t.handler.ServeHTTP(rec, req)
	resp := rec.Result()
	resp.Request = req
	return resp, nil
}

func serve(m *bone.Mux, method, target string) *httptest.ResponseRecorder {
	w := httptest.NewRecorder()
	m.ServeHTTP(w, httptest.NewRequest(method, target, nil))
	return w
}

// TestMountLocation covers Location rewriting across the real mount chain:
// nested and shared mounts, verbatim encoded segments/query/fragment,
// locations that must never be touched, the 201/3xx rule and a real client
// following the login jump through two mount layers.
func TestMountLocation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		root := portal.HostWithRedirects()

		// Nested mount: /tenant -> /console, each layer adds its own prefix.
		w := serve(root, "GET", "/tenant/console/start")
		c.Check(w.Code == http.StatusFound, "nested start status = %d, want 302", w.Code)
		c.Check(w.Header().Get("Location") == "/tenant/console/login?return=%2Fdocs#top",
			"nested Location = %q", w.Header().Get("Location"))

		// The same shared child mounted at /embed must not remember /tenant/console.
		w = serve(root, "GET", "/embed/start")
		c.Check(w.Code == http.StatusFound, "embed start status = %d, want 302", w.Code)
		c.Check(w.Header().Get("Location") == "/embed/login?return=%2Fdocs#top",
			"shared mount Location = %q", w.Header().Get("Location"))

		// Encoded path segment, query and fragment are preserved byte for byte.
		w = serve(root, "GET", "/tenant/console/encoded")
		c.Check(w.Code == http.StatusTemporaryRedirect, "encoded status = %d, want 307", w.Code)
		c.Check(w.Header().Get("Location") == "/tenant/console/files/a%2Fb?q=%2B#frag",
			"encoded Location = %q", w.Header().Get("Location"))

		// Absolute URLs stay untouched even though the host is the same.
		w = serve(root, "GET", "/embed/external")
		c.Check(w.Header().Get("Location") == "https://identity.example/login?x=1",
			"absolute Location = %q", w.Header().Get("Location"))

		// Every non root relative form must survive verbatim.
		untouched := []string{
			"//cdn.example/assets/x",
			"login",
			"../login",
			"?next=1",
			"#step",
		}
		child := bone.New()
		for i, loc := range untouched {
			loc := loc
			child.GetFunc(fmt.Sprintf("/r%d", i), http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
				rw.Header().Set("Location", loc)
				rw.WriteHeader(http.StatusFound)
			}))
		}
		child.GetFunc("/created", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.Header().Set("Location", "/new")
			rw.WriteHeader(http.StatusCreated)
		}))
		child.GetFunc("/ok", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.Header().Set("Location", "/keep")
			rw.WriteHeader(http.StatusOK)
		}))
		mounted := bone.New()
		mounted.SubRouteWithRedirects("/m", child)
		for i, loc := range untouched {
			got := serve(mounted, "GET", fmt.Sprintf("/m/r%d", i)).Header().Get("Location")
			c.Check(got == loc, "Location %q rewritten to %q", loc, got)
		}
		w = serve(mounted, "GET", "/m/created")
		c.Check(w.Code == http.StatusCreated && w.Header().Get("Location") == "/m/new",
			"201 Location = %q", w.Header().Get("Location"))
		w = serve(mounted, "GET", "/m/ok")
		c.Check(w.Code == http.StatusOK && w.Header().Get("Location") == "/keep",
			"200 Location must stay unscoped, got %q", w.Header().Get("Location"))

		// "/" is a root mount: nothing is stripped and nothing is prepended.
		rootChild := bone.New()
		rootChild.GetFunc("/login", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.Header().Set("Location", "/login")
			rw.WriteHeader(http.StatusFound)
		}))
		rootMux := bone.New()
		rootRoute := rootMux.SubRouteWithRedirects("/", rootChild)
		c.Check(rootRoute != nil, "root mount returned nil")
		w = serve(rootMux, "GET", "/login")
		c.Check(w.Header().Get("Location") == "/login", "root mount Location = %q", w.Header().Get("Location"))
		c.Check(rootRoute.Match(httptest.NewRequest("GET", "/anything/at/all", nil)),
			"root mount Route.Match should match every path")

		// Invalid mount paths return nil without leaving a registration.
		badPaths := []string{
			"", "tenant", "/tenant/", "//", "/a//b", "/a/./b", "/a/../b",
			"/a%2Fb", "/a?x=1", "/a#frag", "/:id", "/a/*",
		}
		probeMux := bone.New()
		hit := false
		probe := http.HandlerFunc(func(http.ResponseWriter, *http.Request) { hit = true })
		for _, bad := range badPaths {
			c.Check(probeMux.SubRouteWithRedirects(bad, probe) == nil,
				"invalid mount path %q did not return nil", bad)
		}
		w = httptest.NewRecorder()
		probeMux.ServeHTTP(w, httptest.NewRequest("GET", "/a/b", nil))
		c.Check(w.Code == http.StatusNotFound && !hit,
			"rejected mount path left a registration (status=%d hit=%v)", w.Code, hit)

		// A real http.Client follows the redirect across both mount layers.
		hops := 0
		client := &http.Client{
			Transport: inProcessTransport{handler: root},
			CheckRedirect: func(req *http.Request, via []*http.Request) error {
				hops++
				return nil
			},
		}
		resp, err := client.Get("http://example.com/tenant/console/start")
		c.Check(err == nil, "client follow error: %v", err)
		if err == nil {
			body, _ := io.ReadAll(resp.Body)
			resp.Body.Close()
			c.Check(resp.StatusCode == http.StatusOK, "final status = %d", resp.StatusCode)
			c.Check(string(body) == "login portal", "final body = %q", string(body))
			c.Check(hops == 1, "redirect hops = %d, want 1", hops)
			c.Check(resp.Request.URL.Path == "/tenant/console/login",
				"landed on %q", resp.Request.URL.Path)
			c.Check(resp.Request.URL.RawQuery == "return=%2Fdocs",
				"redirect query = %q", resp.Request.URL.RawQuery)
		}
	})
}

// TestMountCommit covers response lifecycle handling: informational responses
// pass through, only the final 201/3xx commit rewrites Location, implicit
// commits via Write/Flush cannot become redirects, Flusher capability is
// truthful, Unwrap reaches the underlying writer and Write results are
// forwarded untouched.
func TestMountCommit(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		child := bone.New()
		child.GetFunc("/info", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.Header().Set("Location", "/hint")
			rw.WriteHeader(http.StatusEarlyHints) // 103: pass through, no rewrite
			rw.Header().Set("Location", "/login")
			rw.WriteHeader(http.StatusFound) // final commit: rewrite
			rw.WriteHeader(http.StatusFound) // already committed: ignored
		}))
		child.GetFunc("/stream", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			flusher, ok := rw.(http.Flusher)
			c.Check(ok, "flushing writer did not expose http.Flusher")
			flusher.Flush() // implicit 200 commit
			rw.Header().Set("Location", "/late")
			rw.WriteHeader(http.StatusFound) // must not turn into a redirect
		}))
		child.GetFunc("/bare", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			_, hasFlush := rw.(http.Flusher)
			c.Check(!hasFlush, "bare writer falsely exposed http.Flusher")
			uw, ok := rw.(interface{ Unwrap() http.ResponseWriter })
			c.Check(ok, "mount writer missing Unwrap")
			if ok {
				c.Check(uw.Unwrap() != nil, "Unwrap returned nil writer")
			}
			rw.WriteHeader(http.StatusNoContent)
		}))
		test := bone.New()
		test.SubRouteWithRedirects("/tools", child)

		iw := &commitRecorder{}
		test.ServeHTTP(iw, httptest.NewRequest("GET", "/tools/info", nil))
		c.Check(len(iw.commits) == 2, "commits = %v, want [103 302]", iw.commits)
		if len(iw.commits) == 2 {
			c.Check(iw.commits[0].code == http.StatusEarlyHints, "first commit = %d", iw.commits[0].code)
			c.Check(iw.commits[0].location == "/hint", "103 Location = %q", iw.commits[0].location)
			c.Check(iw.commits[1].code == http.StatusFound, "final commit = %d", iw.commits[1].code)
			c.Check(iw.commits[1].location == "/tools/login",
				"final Location = %q", iw.commits[1].location)
		}

		sw := &commitRecorder{}
		test.ServeHTTP(sw, httptest.NewRequest("GET", "/tools/stream", nil))
		c.Check(sw.flushes == 1, "flush count = %d", sw.flushes)
		c.Check(len(sw.commits) == 1 && sw.commits[0].code == http.StatusOK,
			"post-flush commits = %v", sw.commits)

		bw := &bareRecorder{}
		test.ServeHTTP(bw, httptest.NewRequest("GET", "/tools/bare", nil))
		c.Check(bw.status == http.StatusNoContent, "bare writer status = %d", bw.status)

		// http.ResponseController must reach the underlying writer via Unwrap.
		rec := &commitRecorder{}
		ctrlMux := bone.New()
		ctrlMux.SubRouteWithRedirects("/c", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			err := http.NewResponseController(rw).Flush()
			c.Check(err == nil, "ResponseController.Flush error: %v", err)
		}))
		ctrlMux.ServeHTTP(rec, httptest.NewRequest("GET", "/c/x", nil))
		c.Check(rec.flushes == 1, "recorder flush count = %d", rec.flushes)

		// Body bytes stream through unbuffered, Write n and error are preserved.
		sentinel := errors.New("boom")
		ew := &errWriter{n: 3, err: sentinel}
		var gotN int
		var gotErr error
		writeMux := bone.New()
		writeMux.SubRouteWithRedirects("/w", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			gotN, gotErr = rw.Write([]byte("hello"))
		}))
		writeMux.ServeHTTP(ew, httptest.NewRequest("GET", "/w/x", nil))
		c.Check(gotN == 3 && gotErr == sentinel, "Write forwarded (%d, %v)", gotN, gotErr)

		plain := httptest.NewRecorder()
		writeMux.ServeHTTP(plain, httptest.NewRequest("GET", "/w/x", nil))
		c.Check(plain.Code == http.StatusOK && plain.Body.String() == "hello",
			"implicit Write commit = %d body = %q", plain.Code, plain.Body.String())
	})
}

// TestMountIsolation covers request/URL immutability, child scoping on shared
// mounts, longest-prefix selection independent of order, parent route
// priority, extension methods, terminal child 404/405, Route.Match semantics
// and the unchanged legacy SubRoute contract.
func TestMountIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		type ctxKey string
		type observed struct {
			path, rawPath, query, fragment, host, requestURI, ctxValue string
		}
		var saw observed
		child := bone.New()
		child.GetFunc("/files/:name", http.HandlerFunc(func(_ http.ResponseWriter, r *http.Request) {
			ctxValue, _ := r.Context().Value(ctxKey("k")).(string)
			saw = observed{
				path:       r.URL.Path,
				rawPath:    r.URL.RawPath,
				query:      r.URL.RawQuery,
				fragment:   r.URL.Fragment,
				host:       r.Host,
				requestURI: r.RequestURI,
				ctxValue:   ctxValue,
			}
		}))
		inner := bone.New()
		inner.SubRouteWithRedirects("/console", child)
		top := bone.New()
		top.SubRouteWithRedirects("/tenant", inner)
		top.SubRouteWithRedirects("/embed", child)

		ctx := context.WithValue(context.Background(), ctxKey("k"), "keep-me")
		req := httptest.NewRequest("GET", "http://host.test/tenant/console/files/a%2Fb?z=1", nil).WithContext(ctx)
		beforePath, beforeRaw, beforeQuery, beforeURI, beforeURL :=
			req.URL.Path, req.URL.RawPath, req.URL.RawQuery, req.RequestURI, req.URL.String()
		w := httptest.NewRecorder()
		top.ServeHTTP(w, req)
		c.Check(w.Code == http.StatusOK, "scoped request status = %d", w.Code)
		c.Check(saw.path == "/files/a/b", "child Path = %q", saw.path)
		c.Check(saw.rawPath == "/files/a%2Fb", "child RawPath = %q", saw.rawPath)
		c.Check(saw.query == "z=1", "child query = %q", saw.query)
		c.Check(saw.host == "host.test", "child Host = %q", saw.host)
		c.Check(saw.requestURI == beforeURI, "child RequestURI = %q", saw.requestURI)
		c.Check(saw.ctxValue == "keep-me", "child context = %q", saw.ctxValue)
		// Outer request and URL objects must be untouched.
		c.Check(req.URL.Path == beforePath && req.URL.RawPath == beforeRaw &&
			req.URL.RawQuery == beforeQuery && req.RequestURI == beforeURI &&
			req.URL.String() == beforeURL, "outer request/URL was mutated: %+v", req.URL)

		// Fragments are part of URL.Fragment and must survive the mount hop.
		fragReq, err := http.NewRequest("GET", "http://host.test/tenant/console/files/a%2Fb?z=1#f", nil)
		c.Check(err == nil, "build fragment request: %v", err)
		top.ServeHTTP(httptest.NewRecorder(), fragReq)
		c.Check(saw.fragment == "f" && saw.query == "z=1" && saw.rawPath == "/files/a%2Fb",
			"child fragment/query = %q / %q", saw.fragment, saw.query)

		// Same shared child at a second mount sees the same stripped path.
		top.ServeHTTP(httptest.NewRecorder(), httptest.NewRequest("GET", "/embed/files/a%2Fb?z=1", nil))
		c.Check(saw.path == "/files/a/b" && saw.rawPath == "/files/a%2Fb" && saw.query == "z=1",
			"shared child scoping = %+v", saw)

		// Longest full segment prefix wins, regardless of registration order.
		specific := http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) { fmt.Fprint(rw, "specific") })
		generic := http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) { fmt.Fprint(rw, "generic") })
		for _, reverse := range []bool{false, true} {
			m := bone.New()
			if reverse {
				m.SubRouteWithRedirects("/docs/admin", specific)
				m.SubRouteWithRedirects("/docs", generic)
			} else {
				m.SubRouteWithRedirects("/docs", generic)
				m.SubRouteWithRedirects("/docs/admin", specific)
			}
			got := serve(m, "GET", "/docs/admin/start").Body.String()
			c.Check(got == "specific", "longest prefix (reverse=%v) = %q", reverse, got)
			got = serve(m, "GET", "/docs/start").Body.String()
			c.Check(got == "generic", "shorter mount (reverse=%v) = %q", reverse, got)
		}

		// Segment boundary: /embed must not swallow /embed-old.
		root := portal.HostWithRedirects()
		w = serve(root, "GET", "/embed-old")
		c.Check(w.Code == http.StatusNotFound, "/embed-old status = %d", w.Code)
		c.Check(!bytes.Contains(w.Body.Bytes(), []byte("login portal")), "/embed-old reached the child")
		w = serve(root, "GET", "/tenant-old/start")
		c.Check(w.Body.String() == "sibling", "sibling parent route = %q", w.Body.String())

		// Explicit parent route wins over a mount prefix.
		parentFirst := bone.New()
		specificMux := bone.New()
		specificMux.GetFunc("/start", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			fmt.Fprint(rw, "child")
		}))
		parentFirst.SubRouteWithRedirects("/docs/admin", specificMux)
		parentFirst.GetFunc("/docs/admin/start", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			fmt.Fprint(rw, "parent")
		}))
		c.Check(serve(parentFirst, "GET", "/docs/admin/start").Body.String() == "parent",
			"parent route lost to mount")

		// Extension methods are method-neutral: PROPFIND reaches the child.
		dav := bone.New()
		dav.Register("PROPFIND", "/caps", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.WriteHeader(http.StatusMultiStatus)
		}))
		web := bone.New()
		web.SubRouteWithRedirects("/dav", dav)
		c.Check(serve(web, "PROPFIND", "/dav/caps").Code == http.StatusMultiStatus,
			"PROPFIND did not reach mounted child")

		// Child 404 and 405 are terminal: no other mount, no parent fallback.
		child404 := bone.New()
		child404.NotFoundFunc(http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.WriteHeader(http.StatusNotFound)
			fmt.Fprint(rw, "child-404")
		}))
		otherHit := false
		other := http.HandlerFunc(func(http.ResponseWriter, *http.Request) { otherHit = true })
		terminal := bone.New()
		terminal.NotFoundFunc(http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			rw.WriteHeader(http.StatusNotFound)
			fmt.Fprint(rw, "parent-404")
		}))
		terminal.SubRouteWithRedirects("/a", child404)
		terminal.SubRouteWithRedirects("/a/b", other)
		w = serve(terminal, "GET", "/a/missing")
		c.Check(w.Code == http.StatusNotFound && w.Body.String() == "child-404" && !otherHit,
			"child 404 not terminal: %d %q", w.Code, w.Body.String())

		methodChild := bone.New()
		methodChild.GetFunc("/x", http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			fmt.Fprint(rw, "get")
		}))
		methodMux := bone.New()
		methodMux.NotFoundFunc(http.HandlerFunc(func(rw http.ResponseWriter, _ *http.Request) {
			fmt.Fprint(rw, "parent-404")
		}))
		methodMux.SubRouteWithRedirects("/a", methodChild)
		w = serve(methodMux, "POST", "/a/x")
		c.Check(w.Code == http.StatusMethodNotAllowed && w.Body.String() != "parent-404",
			"child 405 not terminal: %d %q", w.Code, w.Body.String())

		// Route.Match only describes the delegation boundary and never runs it.
		ran := false
		probeMux := bone.New()
		probeMux.GetFunc("/start", http.HandlerFunc(func(http.ResponseWriter, *http.Request) { ran = true }))
		boundaryMux := bone.New()
		boundaryRoute := boundaryMux.SubRouteWithRedirects("/docs/admin", probeMux)
		c.Check(boundaryRoute.Match(httptest.NewRequest("BREW", "/docs/admin/start", nil)),
			"boundary Match should accept extension method inside prefix")
		c.Check(!boundaryRoute.Match(httptest.NewRequest("GET", "/docs/start", nil)),
			"boundary Match accepted a path outside the prefix")
		c.Check(!ran, "Route.Match executed the child handler")

		// Legacy SubRoute keeps its old, unscoped behavior.
		legacy := portal.Host(portal.Legacy)
		legacyReq := httptest.NewRequest("GET", "/tenant/console/start", nil)
		lw := httptest.NewRecorder()
		legacy.ServeHTTP(lw, legacyReq)
		c.Check(lw.Code == http.StatusFound &&
			lw.Header().Get("Location") == "/login?return=%2Fdocs#top",
			"legacy Location = %q", lw.Header().Get("Location"))
		c.Check(legacyReq.URL.Path == "/start", "legacy request mutation contract changed: %q", legacyReq.URL.Path)
	})
}

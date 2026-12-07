package gorouter_test

import (
	"fmt"
	"net/http"
	"net/http/httptest"
	"sync"
	"testing"

	"github.com/vardius/gorouter/v5"
)

func TestEscapedPathMatching(t *testing.T) {
	t.Parallel()

	t.Run("escaped slash stays in its segment", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/files/{name}", echo("name"))
		r.GET("/files/{left}/{right}", echo("left", "right"))

		tests := []struct {
			target, body string
		}{
			{"/files/a%2Fb", "/files/{name} name=a/b"},
			{"/files/a%2fb", "/files/{name} name=a/b"}, // lowercase escape
			{"/files/a/b", "/files/{left}/{right} left=a right=b"},
			{"/files/a%252Fb", "/files/{name} name=a%2Fb"}, // decoded once, not twice
			{"/files/a+b", "/files/{name} name=a+b"},       // a plus is a plus in a path
			{"/files/100%25", "/files/{name} name=100%"},   // encoded percent
			{"/files/%E4%B8%AD%E6%96%87", "/files/{name} name=中文"},
			{"/files/a%2Fb/", "/files/{name} name=a/b"}, // a trailing slash is ignored
		}
		for _, tt := range tests {
			if w := serve(r, "GET", tt.target); w.Code != 200 || w.Body.String() != tt.body {
				t.Errorf("GET %s = %d %q, want 200 %q", tt.target, w.Code, w.Body.String(), tt.body)
			}
		}
		if w := serve(r, "GET", "/files/a/b/c"); w.Code != 404 {
			t.Errorf("GET /files/a/b/c = %d, want 404", w.Code)
		}
	})

	t.Run("static segments match decoded", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/files/new", text("new"))
		r.GET("/docs/中文", text("chinese"))

		tests := []struct {
			target, body string
		}{
			{"/%66iles/new", "new"},     // %66 is f
			{"/files/%6E%65%77", "new"}, // the whole literal escaped
			{"/docs/%E4%B8%AD%E6%96%87", "chinese"},
		}
		for _, tt := range tests {
			if w := serve(r, "GET", tt.target); w.Code != 200 || w.Body.String() != tt.body {
				t.Errorf("GET %s = %d %q, want 200 %q", tt.target, w.Code, w.Body.String(), tt.body)
			}
		}
	})

	t.Run("regexp checks the decoded segment, then falls back", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/files/{id:[0-9]+}", echo("id"))
		r.GET("/files/{name}", echo("name"))

		tests := []struct {
			target, body string
		}{
			{"/files/%31%32", "/files/{id:[0-9]+} id=12"}, // %31%32 decodes to 12
			// The regexp can't match the decoded a/b, so the wildcard takes the segment.
			{"/files/a%2Fb", "/files/{name} name=a/b"},
		}
		for _, tt := range tests {
			if w := serve(r, "GET", tt.target); w.Code != 200 || w.Body.String() != tt.body {
				t.Errorf("GET %s = %d %q, want 200 %q", tt.target, w.Code, w.Body.String(), tt.body)
			}
		}
	})

	t.Run("static branch failing deeper falls back to the param", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/a/b/c", text("static"))
		r.GET("/a/{x}/d", echo("x"))

		tests := []struct {
			target, body string
		}{
			{"/a/%62/c", "static"},           // %62 is b: the static branch holds
			{"/a/%62/d", "/a/{x}/d x=b"},     // b then d: static fails deeper, param wins
			{"/a/b%2Fc/d", "/a/{x}/d x=b/c"}, // the decoded slash never reaches the static b
		}
		for _, tt := range tests {
			if w := serve(r, "GET", tt.target); w.Code != 200 || w.Body.String() != tt.body {
				t.Errorf("GET %s = %d %q, want 200 %q", tt.target, w.Code, w.Body.String(), tt.body)
			}
		}
	})

	t.Run("405 and OPTIONS use the same segment boundaries", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/files/{name}", echo("name"))
		r.POST("/files/{left}/{right}", echo("left", "right"))

		tests := []struct {
			method, target string
			code           int
			body, allow    string
		}{
			{"GET", "/files/a%2Fb", 200, "/files/{name} name=a/b", ""},
			// One escaped segment: only GET has a route for it.
			{"POST", "/files/a%2Fb", 405, "Method Not Allowed\n", "GET, OPTIONS"},
			{"OPTIONS", "/files/a%2Fb", 200, "", "GET, OPTIONS"},
			// Two plain segments: only POST has a route for them.
			{"PUT", "/files/a/b", 405, "Method Not Allowed\n", "POST, OPTIONS"},
			{"OPTIONS", "/files/a/b", 200, "", "POST, OPTIONS"},
		}
		for _, tt := range tests {
			w := serve(r, tt.method, tt.target)
			if w.Code != tt.code || w.Body.String() != tt.body || w.Header().Get("Allow") != tt.allow {
				t.Errorf("%s %s = %d %q Allow %q, want %d %q Allow %q",
					tt.method, tt.target, w.Code, w.Body.String(), w.Header().Get("Allow"), tt.code, tt.body, tt.allow)
			}
		}

		// OPTIONS * asks about the server, as without the option.
		req := httptest.NewRequest("OPTIONS", "/", nil)
		req.URL.Path = "*"
		w := httptest.NewRecorder()
		r.ServeHTTP(w, req)
		if w.Code != 200 || w.Header().Get("Allow") != "GET, POST, OPTIONS" || w.Body.Len() != 0 {
			t.Errorf("OPTIONS * = %d Allow %q body %q", w.Code, w.Header().Get("Allow"), w.Body.String())
		}
	})

	t.Run("RawPath is not trusted blindly", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.GET("/files/{name}", echo("name"))
		r.GET("/files/{left}/{right}", echo("left", "right"))

		// RawPath no longer encodes Path, so EscapedPath falls back to escaping Path:
		// the decoded / separates the segments after all.
		req := httptest.NewRequest("GET", "/files/a%2Fb", nil)
		req.URL.RawPath = "/files/x%2Fy"
		if w := serveRequest(r, req); w.Body.String() != "/files/{left}/{right} left=a right=b" {
			t.Errorf("stale RawPath = %q, want the nested route from Path", w.Body.String())
		}

		// No RawPath at all: EscapedPath escapes Path, and the decoded / separates the segments.
		req = httptest.NewRequest("GET", "/files/a%2Fb", nil)
		req.URL.RawPath = ""
		req.URL.Path = "/files/a/b"
		if w := serveRequest(r, req); w.Body.String() != "/files/{left}/{right} left=a right=b" {
			t.Errorf("empty RawPath = %q, want the nested route from Path", w.Body.String())
		}

		// The same fallback escapes a Path that needs it: the space arrives as %20.
		req = httptest.NewRequest("GET", "/files/a%20b", nil)
		req.URL.RawPath = ""
		if w := serveRequest(r, req); w.Body.String() != "/files/{name} name=a b" {
			t.Errorf("escaped Path = %q, want name a b", w.Body.String())
		}
	})

	t.Run("the default router is unchanged", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New()
		r.GET("/files/{name}", echo("name"))
		r.GET("/files/{left}/{right}", echo("left", "right"))

		if w := serve(r, "GET", "/files/a%2Fb"); w.Body.String() != "/files/{left}/{right} left=a right=b" {
			t.Errorf("GET /files/a%%2Fb without the option = %q, want the nested route", w.Body.String())
		}
	})

	t.Run("both modes serve concurrently", func(t *testing.T) {
		t.Parallel()

		plain := gorouter.New()
		plain.GET("/files/{name}", echo("name"))
		plain.GET("/files/{left}/{right}", echo("left", "right"))

		escaped := gorouter.New(gorouter.WithEscapedPath())
		escaped.GET("/files/{name}", echo("name"))
		escaped.GET("/files/{left}/{right}", echo("left", "right"))

		var wg sync.WaitGroup
		for g := range 8 {
			wg.Go(func() {
				for i := range 200 {
					target, wantPlain, wantEscaped := "/files/a%2Fb", "/files/{left}/{right} left=a right=b", "/files/{name} name=a/b"
					if (g+i)%2 == 0 {
						target, wantPlain, wantEscaped = "/files/a%252Fb", "/files/{name} name=a%2Fb", "/files/{name} name=a%2Fb"
					}
					if got := serve(plain, "GET", target).Body.String(); got != wantPlain {
						t.Errorf("plain GET %s = %q, want %q", target, got, wantPlain)
						return
					}
					if got := serve(escaped, "GET", target).Body.String(); got != wantEscaped {
						t.Errorf("escaped GET %s = %q, want %q", target, got, wantEscaped)
						return
					}
				}
			})
		}
		wg.Wait()
	})
}

// serveRequest serves an already-built request, for cases that tweak the URL by hand.
func serveRequest(h http.Handler, req *http.Request) *httptest.ResponseRecorder {
	w := httptest.NewRecorder()
	h.ServeHTTP(w, req)
	return w
}

func TestEscapedPathMount(t *testing.T) {
	t.Parallel()

	t.Run("nested mounts consume escaped segments", func(t *testing.T) {
		t.Parallel()

		inner := gorouter.New(gorouter.WithEscapedPath())
		inner.GET("/", text("root"))
		inner.GET("/{name}", func(w http.ResponseWriter, q *http.Request) {
			fmt.Fprintf(w, "tenant=%s name=%s path=%s rawpath=%s escaped=%s query=%s",
				q.PathValue("tenant"), q.PathValue("name"), q.URL.Path, q.URL.RawPath, q.URL.EscapedPath(), q.URL.RawQuery)
		})
		middle := gorouter.New(gorouter.WithEscapedPath())
		middle.Mount("/files", inner)
		outer := gorouter.New(gorouter.WithEscapedPath())
		outer.Mount("/org/{tenant}", middle)

		req := httptest.NewRequest("GET", "/org/a%2Fb/files/x%252Fy?q=keep", nil)
		w := serveRequest(outer, req)
		want := "tenant=a/b name=x%2Fy path=/x%2Fy rawpath=/x%252Fy escaped=/x%252Fy query=q=keep"
		if w.Code != 200 || w.Body.String() != want {
			t.Errorf("GET /org/a%%2Fb/files/x%%252Fy = %d %q, want 200 %q", w.Code, w.Body.String(), want)
		}

		// The caller's request is untouched, and the mount's param survived the trip down.
		if req.URL.Path != "/org/a/b/files/x%2Fy" || req.URL.RawPath != "/org/a%2Fb/files/x%252Fy" || req.URL.RawQuery != "q=keep" {
			t.Errorf("caller's URL after the mount = Path %q RawPath %q query %q, want it unchanged",
				req.URL.Path, req.URL.RawPath, req.URL.RawQuery)
		}
		if got := req.PathValue("tenant"); got != "a/b" {
			t.Errorf("tenant after the mount = %q, want a/b", got)
		}

		// A trailing slash below the mount lands on the inner root.
		if w := serve(outer, "GET", "/org/a%2Fb/files/"); w.Body.String() != "root" {
			t.Errorf("GET /org/a%%2Fb/files/ = %q, want the inner root", w.Body.String())
		}
	})

	t.Run("a same-named mount param is put back", func(t *testing.T) {
		t.Parallel()

		leaf := gorouter.New(gorouter.WithEscapedPath())
		leaf.GET("/{tenant}", echo("tenant"))
		top := gorouter.New(gorouter.WithEscapedPath())
		top.Mount("/org/{tenant}", leaf)

		req := httptest.NewRequest("GET", "/org/a%2Fb/c%2Fd", nil)
		if w := serveRequest(top, req); w.Body.String() != "/{tenant} tenant=c/d" {
			t.Errorf("GET /org/a%%2Fb/c%%2Fd = %q, want the leaf's tenant", w.Body.String())
		}
		if got := req.PathValue("tenant"); got != "a/b" {
			t.Errorf("tenant after the mount = %q, want the mount's a/b restored", got)
		}
	})

	t.Run("a plain handler gets a consistent URL", func(t *testing.T) {
		t.Parallel()

		r := gorouter.New(gorouter.WithEscapedPath())
		r.Mount("/files", http.HandlerFunc(func(w http.ResponseWriter, q *http.Request) {
			fmt.Fprintf(w, "path=%s rawpath=%s escaped=%s", q.URL.Path, q.URL.RawPath, q.URL.EscapedPath())
		}))

		tests := []struct {
			target, body string
		}{
			{"/files/a%2Fb/c", "path=/a/b/c rawpath=/a%2Fb/c escaped=/a%2Fb/c"},
			{"/files/x/y", "path=/x/y rawpath= escaped=/x/y"},
		}
		for _, tt := range tests {
			if w := serve(r, "GET", tt.target); w.Body.String() != tt.body {
				t.Errorf("GET %s = %q, want %q", tt.target, w.Body.String(), tt.body)
			}
		}
	})

	t.Run("each router keeps its own mode", func(t *testing.T) {
		t.Parallel()

		// A plain outer router strips decoded segments; the escaped inner still gets
		// a consistent RawPath and matches on it.
		inner := gorouter.New(gorouter.WithEscapedPath())
		inner.GET("/files/{name}", echo("name"))
		outer := gorouter.New()
		outer.Mount("/org/{tenant}", inner)

		if w := serve(outer, "GET", "/org/acme/files/a%2Fb"); w.Body.String() != "/files/{name} name=a/b" {
			t.Errorf("plain outer, escaped inner = %q, want name a/b", w.Body.String())
		}

		// An escaped outer router hands a decoded Path to the plain inner one,
		// where the freed slash separates segments again.
		inner2 := gorouter.New()
		inner2.GET("/files/{left}/{right}", echo("left", "right"))
		outer2 := gorouter.New(gorouter.WithEscapedPath())
		outer2.Mount("/org/{tenant}", inner2)

		if w := serve(outer2, "GET", "/org/a%2Fb/files/x%2Fy"); w.Body.String() != "/files/{left}/{right} left=x right=y" {
			t.Errorf("escaped outer, plain inner = %q, want left=x right=y", w.Body.String())
		}
	})
}

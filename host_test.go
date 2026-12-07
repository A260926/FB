package routing_test

import (
	"net/http/httptest"
	"strings"
	"testing"

	routing "github.com/go-ozzo/ozzo-routing/v2"
)

// newMultiSiteRouter builds a router shared by an admin site, tenant sites and a default site.
func newMultiSiteRouter() *routing.Router {
	r := routing.New()

	admin := r.HostGroup("admin.example.test")
	admin.Get("/health", func(c *routing.Context) error {
		return c.Write("admin-health:" + c.Param("tenant") + ":" + c.Param("id"))
	})

	tenant := r.HostGroup("<tenant>.example.test")
	tenant.Get("/docs/<id>", func(c *routing.Context) error {
		return c.Write("tenant=" + c.Param("tenant") + " id=" + c.Param("id"))
	}).Name("tenantDoc")
	tenant.Post("/docs/<id>", func(c *routing.Context) error {
		return c.Write("tenant-post=" + c.Param("tenant") + " id=" + c.Param("id"))
	})

	r.Get("/docs/<id>", func(c *routing.Context) error {
		return c.Write("default id=" + c.Param("id") + " tenant=" + c.Param("tenant"))
	})
	r.Get("/health", func(c *routing.Context) error { return c.Write("default-health") })

	return r
}

func serve(r *routing.Router, method, target, host string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(method, target, nil)
	if host != "" {
		req.Host = host
	}
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	return w
}

func mustPanic(t *testing.T, name string, fn func()) {
	t.Helper()
	defer func() {
		if recovered := recover(); recovered == nil {
			t.Fatalf("%s: expected panic, got none", name)
		} else if _, ok := recovered.(error); ok {
			t.Fatalf("%s: registration failures must panic like the existing code, got error %v", name, recovered)
		}
	}()
	fn()
}

func TestHostGroupPriorityAndNoFallback(t *testing.T) {
	r := newMultiSiteRouter()

	cases := []struct {
		name       string
		method     string
		target     string
		host       string
		wantCode   int
		wantBody   string
		wantAllow  string
		wantTenant string
	}{
		// exact host wins, including port, case and trailing dot normalization
		{"exact host", "GET", "/health", "admin.example.test", 200, "admin-health::", "", ""},
		{"exact host with port", "GET", "/health", "admin.example.test:8443", 200, "admin-health::", "", ""},
		{"exact host uppercase and trailing dot", "GET", "/health", "ADMIN.EXAMPLE.TEST.", 200, "admin-health::", "", ""},

		// parameterized host captures the leftmost label together with path params
		{"tenant blue", "GET", "/docs/7", "blue.example.test", 200, "tenant=blue id=7", "", "blue"},
		{"tenant green", "GET", "/docs/9", "green.example.test", 200, "tenant=green id=9", "", "green"},
		{"tenant with port", "GET", "/docs/7", "blue.example.test:80", 200, "tenant=blue id=7", "", "blue"},
		{"tenant uppercase", "GET", "/docs/7", "BLUE.Example.TEST", 200, "tenant=blue id=7", "", "blue"},

		// the exact admin scope has no /docs route: no fallback to tenant or default scopes
		{"admin never falls back (GET)", "GET", "/docs/7", "admin.example.test", 404, "Not Found", "", ""},
		{"admin never falls back (POST)", "POST", "/docs/7", "admin.example.test", 404, "Not Found", "", ""},

		// hosts without a matching scope use the default group
		{"default bare domain", "GET", "/docs/7", "example.test", 200, "default id=7 tenant=", "", ""},
		{"default unknown domain", "GET", "/docs/7", "www.other.net", 200, "default id=7 tenant=", "", ""},

		// the host parameter must be one non-empty label without dots
		{"empty label falls to default", "GET", "/docs/7", ".example.test", 200, "default id=7 tenant=", "", ""},
		{"dotted label falls to default", "GET", "/docs/7", "a.b.example.test", 200, "default id=7 tenant=", "", ""},
		{"double dot label falls to default", "GET", "/docs/7", "blue..example.test", 200, "default id=7 tenant=", "", ""},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			w := serve(r, tc.method, tc.target, tc.host)
			if w.Code != tc.wantCode {
				t.Fatalf("code = %d, want %d (body %q)", w.Code, tc.wantCode, w.Body.String())
			}
			if strings.TrimSpace(w.Body.String()) != tc.wantBody {
				t.Fatalf("body = %q, want %q", w.Body.String(), tc.wantBody)
			}
			if w.Header().Get("Allow") != tc.wantAllow {
				t.Fatalf("Allow = %q, want %q", w.Header().Get("Allow"), tc.wantAllow)
			}
		})
	}
}

func TestHostGroupMethodNotAllowedAndOptions(t *testing.T) {
	r := newMultiSiteRouter()

	// 405 and Allow are computed solely within the selected host scope
	w := serve(r, "POST", "/health", "admin.example.test")
	if w.Code != 405 || w.Header().Get("Allow") != "GET, OPTIONS" {
		t.Fatalf("admin POST /health: code=%d Allow=%q", w.Code, w.Header().Get("Allow"))
	}

	w = serve(r, "DELETE", "/docs/7", "blue.example.test")
	if w.Code != 405 || w.Header().Get("Allow") != "GET, OPTIONS, POST" {
		t.Fatalf("tenant DELETE /docs/7: code=%d Allow=%q", w.Code, w.Header().Get("Allow"))
	}

	// the default scope only knows GET for /docs, despite the tenant scope having POST
	w = serve(r, "POST", "/docs/7", "example.test")
	if w.Code != 405 || w.Header().Get("Allow") != "GET, OPTIONS" {
		t.Fatalf("default POST /docs/7: code=%d Allow=%q", w.Code, w.Header().Get("Allow"))
	}

	// automatic OPTIONS is scoped as well
	w = serve(r, "OPTIONS", "/health", "admin.example.test")
	if w.Code != 200 || w.Header().Get("Allow") != "GET, OPTIONS" {
		t.Fatalf("admin OPTIONS /health: code=%d Allow=%q", w.Code, w.Header().Get("Allow"))
	}
	w = serve(r, "OPTIONS", "/docs/7", "blue.example.test")
	if w.Code != 200 || w.Header().Get("Allow") != "GET, OPTIONS, POST" {
		t.Fatalf("tenant OPTIONS /docs/7: code=%d Allow=%q", w.Code, w.Header().Get("Allow"))
	}

	// an explicit OPTIONS route still takes precedence over the automatic one
	explicit := routing.New()
	g := explicit.HostGroup("<tenant>.example.test")
	g.Get("/docs/<id>", func(c *routing.Context) error { return c.Write("get") })
	g.Options("/docs/<id>", func(c *routing.Context) error { return c.Write("explicit-options") })
	w = serve(explicit, "OPTIONS", "/docs/7", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "explicit-options" || w.Header().Get("Allow") != "" {
		t.Fatalf("explicit OPTIONS: code=%d body=%q Allow=%q", w.Code, w.Body.String(), w.Header().Get("Allow"))
	}
}

func TestHostGroupInheritsPrefixAndMiddleware(t *testing.T) {
	r := routing.New()
	var trace []string
	mw := func(name string) routing.Handler {
		return func(c *routing.Context) error {
			trace = append(trace, name)
			return c.Next()
		}
	}
	r.Use(mw("root"))

	api := r.Group("/api")
	admin := api.HostGroup("admin.example.test")
	admin.Use(mw("admin"))
	tenant := r.HostGroup("<tenant>.example.test")
	tenant.Use(mw("tenant"))

	// middleware added after the host groups are created must not reach them
	r.Use(mw("late"))

	sub := admin.Group("/v1")
	sub.Get("/ping", func(c *routing.Context) error { return c.Write("pong") })
	api.Get("/open", func(c *routing.Context) error { return c.Write("open") })
	r.Get("/late", func(c *routing.Context) error { return c.Write("late") })
	tenant.Get("/docs/<id>", func(c *routing.Context) error { return c.Write(c.Param("tenant")) })

	trace = nil
	w := serve(r, "GET", "/api/v1/ping", "admin.example.test")
	if w.Code != 200 || w.Body.String() != "pong" || strings.Join(trace, ",") != "root,admin" {
		t.Fatalf("admin subgroup: code=%d body=%q trace=%v", w.Code, w.Body.String(), trace)
	}

	// the host condition is inherited by subgroups
	w = serve(r, "GET", "/api/v1/ping", "blue.example.test")
	if w.Code != 404 {
		t.Fatalf("tenant host must not see admin subgroup, code=%d", w.Code)
	}

	// the subgroup snapshot was taken before "late" was registered
	trace = nil
	w = serve(r, "GET", "/api/open", "example.test")
	if w.Code != 200 || w.Body.String() != "open" || strings.Join(trace, ",") != "root" {
		t.Fatalf("default sibling: code=%d body=%q trace=%v", w.Code, w.Body.String(), trace)
	}

	// routes registered directly on the router after Use keep the extended chain
	trace = nil
	w = serve(r, "GET", "/late", "example.test")
	if w.Code != 200 || w.Body.String() != "late" || strings.Join(trace, ",") != "root,late" {
		t.Fatalf("router-level route: code=%d body=%q trace=%v", w.Code, w.Body.String(), trace)
	}

	// the tenant host group was also isolated from the later Use call
	trace = nil
	w = serve(r, "GET", "/docs/7", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "blue" || strings.Join(trace, ",") != "root,tenant" {
		t.Fatalf("tenant: code=%d body=%q trace=%v", w.Code, w.Body.String(), trace)
	}
}

func TestHostGroupTrailingSlashAndEscapedPath(t *testing.T) {
	r := routing.New()
	r.IgnoreTrailingSlash = true
	tenant := r.HostGroup("<tenant>.example.test")
	tenant.Get("/docs/<id>", func(c *routing.Context) error {
		return c.Write(c.Param("tenant") + "/" + c.Param("id"))
	})
	admin := r.HostGroup("admin.example.test")
	admin.Get("/health", func(c *routing.Context) error { return c.Write("ok") })

	w := serve(r, "GET", "/docs/7/", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "blue/7" {
		t.Fatalf("trailing slash tenant: code=%d body=%q", w.Code, w.Body.String())
	}
	w = serve(r, "GET", "/health/", "admin.example.test")
	if w.Code != 200 || w.Body.String() != "ok" {
		t.Fatalf("trailing slash admin: code=%d body=%q", w.Code, w.Body.String())
	}

	escaped := routing.New()
	escaped.UseEscapedPath = true
	eg := escaped.HostGroup("<tenant>.example.test")
	eg.Get("/files/<name>", func(c *routing.Context) error { return c.Write(c.Param("name")) })
	w = serve(escaped, "GET", "/files/a%2Fb", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "a/b" {
		t.Fatalf("escaped path: code=%d body=%q", w.Code, w.Body.String())
	}
	w = serve(escaped, "GET", "/files/hello%20world", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "hello world" {
		t.Fatalf("escaped space: code=%d body=%q", w.Code, w.Body.String())
	}
}

func TestHostGroupRejectsBadRegistrationsAndKeepsOldRoutes(t *testing.T) {
	badPatterns := []string{
		"",
		"admin.example..test",
		"ad min.example.test",
		"admin.example.test/",
		"admin.example.test:8080",
		"<>.example.test",
		"<a/b>.example.test",
		"<tenant>",
		"foo.<tenant>.example.test",
		"-bad.example.test",
		"ex_ample.example.test",
		"admin.Example.Test<script>",
	}
	for _, pattern := range badPatterns {
		r := routing.New()
		r.Get("/ping", func(c *routing.Context) error { return c.Write("pong") })
		mustPanic(t, "pattern "+pattern, func() { r.HostGroup(pattern) })
		// routes registered before the failed registration stay available
		w := serve(r, "GET", "/ping", "anything.example.test")
		if w.Code != 200 || w.Body.String() != "pong" {
			t.Fatalf("pattern %q: old route broken, code=%d body=%q", pattern, w.Code, w.Body.String())
		}
	}

	// duplicate exact host
	r := routing.New()
	r.HostGroup("admin.example.test").Get("/health", func(c *routing.Context) error { return c.Write("ok") })
	mustPanic(t, "duplicate exact host", func() { r.HostGroup("admin.example.test") })
	if w := serve(r, "GET", "/health", "admin.example.test"); w.Code != 200 {
		t.Fatalf("duplicate exact host broke existing route: code=%d", w.Code)
	}

	// parameterized patterns differing only by parameter name cover the same hosts
	r = routing.New()
	first := r.HostGroup("<tenant>.example.test")
	first.Get("/docs/<id>", func(c *routing.Context) error { return c.Write(c.Param("tenant")) })
	mustPanic(t, "same suffix different param name", func() { r.HostGroup("<org>.example.test") })
	if w := serve(r, "GET", "/docs/7", "blue.example.test"); w.Code != 200 || w.Body.String() != "blue" {
		t.Fatalf("conflicting host group broke existing route: code=%d body=%q", w.Code, w.Body.String())
	}

	// host parameter name colliding with a path parameter is rejected at route registration
	r = routing.New()
	g := r.HostGroup("<tenant>.example.test")
	g.Get("/docs/<id>", func(c *routing.Context) error { return c.Write("ok") })
	mustPanic(t, "host/path parameter name clash", func() {
		g.Get("/docs/<tenant>", func(c *routing.Context) error { return nil })
	})
	if w := serve(r, "GET", "/docs/7", "blue.example.test"); w.Code != 200 || w.Body.String() != "ok" {
		t.Fatalf("parameter clash broke existing route: code=%d body=%q", w.Code, w.Body.String())
	}

	// duplicate exact host (case-insensitive) and a parameterized suffix differing by case
	r = routing.New()
	r.HostGroup("admin.example.test").Get("/health", func(c *routing.Context) error { return c.Write("ok") })
	mustPanic(t, "duplicate exact host different case", func() { r.HostGroup("ADMIN.Example.TEST") })
	r.HostGroup("<tenant>.example.test").Get("/docs", func(c *routing.Context) error { return c.Write("ok") })
	mustPanic(t, "parameterized suffix different case", func() { r.HostGroup("<org>.EXAMPLE.TEST") })
	if w := serve(r, "GET", "/health", "admin.example.test"); w.Code != 200 || w.Body.String() != "ok" {
		t.Fatalf("case-insensitive duplicate broke existing route: code=%d body=%q", w.Code, w.Body.String())
	}

	// host groups cannot be nested
	mustPanic(t, "nested host group", func() {
		g.HostGroup("admin.example.test")
	})
}

func TestHostGroupWildcardAndLateRegistration(t *testing.T) {
	r := routing.New()
	tenant := r.HostGroup("<tenant>.example.test")
	tenant.Get("/files/*", func(c *routing.Context) error {
		return c.Write(c.Param("tenant"))
	})
	w := serve(r, "GET", "/files/a/b/c", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "blue" {
		t.Fatalf("wildcard in host group: code=%d body=%q", w.Code, w.Body.String())
	}
	// the wildcard route must not leak into the default group
	w = serve(r, "GET", "/files/a/b/c", "www.other.net")
	if w.Code != 404 {
		t.Fatalf("host-scoped wildcard leaked into default group: code=%d", w.Code)
	}

	// registering a route with more parameters after serving started must not
	// corrupt pooled contexts with undersized value arrays
	r.Get("/deep/<a>/<b>/<c>", func(c *routing.Context) error {
		return c.Write(c.Param("a") + c.Param("b") + c.Param("c"))
	})
	w = serve(r, "GET", "/deep/1/2/3", "www.other.net")
	if w.Code != 200 || w.Body.String() != "123" {
		t.Fatalf("late registration: code=%d body=%q", w.Code, w.Body.String())
	}
	w = serve(r, "GET", "/files/a/b", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "blue" {
		t.Fatalf("pooled context after resize: code=%d body=%q", w.Code, w.Body.String())
	}
}

func TestHostGroupPooledContextDropsPreviousParams(t *testing.T) {
	r := newMultiSiteRouter()
	sequence := []struct {
		host, target, want string
	}{
		{"blue.example.test", "/docs/7", "tenant=blue id=7"},
		{"admin.example.test", "/health", "admin-health::"},
		{"example.test", "/docs/3", "default id=3 tenant="},
		{"green.example.test", "/docs/9", "tenant=green id=9"},
		{"admin.example.test", "/health", "admin-health::"},
		{"blue.example.test", "/docs/1", "tenant=blue id=1"},
	}
	// repeat so pooled contexts are reused across hosts and parameter counts
	for i := 0; i < 5; i++ {
		for _, tc := range sequence {
			w := serve(r, "GET", tc.target, tc.host)
			if w.Code != 200 || w.Body.String() != tc.want {
				t.Fatalf("iteration %d %s%s: code=%d body=%q want %q", i, tc.host, tc.target, w.Code, w.Body.String(), tc.want)
			}
		}
	}
}

func TestHostGroupIgnoresForwardedHost(t *testing.T) {
	r := newMultiSiteRouter()
	req := httptest.NewRequest("GET", "/health", nil)
	req.Host = "admin.example.test"
	req.Header.Set("X-Forwarded-Host", "evil.example.test")
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != 200 || w.Body.String() != "admin-health::" {
		t.Fatalf("X-Forwarded-Host influenced dispatch: code=%d body=%q", w.Code, w.Body.String())
	}

	// the tenant scope does not have /health; trusting X-Forwarded-Host would have hit admin
	req = httptest.NewRequest("GET", "/health", nil)
	req.Host = "blue.example.test"
	req.Header.Set("X-Forwarded-Host", "admin.example.test")
	w = httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != 404 {
		t.Fatalf("dispatch must use Request.Host only, got code=%d", w.Code)
	}

	// a host outside every scoped suffix falls through to the default group regardless of XFH
	req = httptest.NewRequest("GET", "/health", nil)
	req.Host = "evil.other.net"
	req.Header.Set("X-Forwarded-Host", "admin.example.test")
	w = httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != 200 || w.Body.String() != "default-health" {
		t.Fatalf("default fallback: code=%d body=%q", w.Code, w.Body.String())
	}
}

func TestHostGroupKeepsFindAndURLBehavior(t *testing.T) {
	r := newMultiSiteRouter()

	// Find only queries the default group and never returns host parameters
	handlers, params := r.Find("GET", "/docs/7")
	if handlers == nil {
		t.Fatal("Find returned nil handlers")
	}
	if params["id"] != "7" {
		t.Fatalf("Find params[id] = %q, want 7", params["id"])
	}
	if _, ok := params["tenant"]; ok {
		t.Fatalf("Find must not expose host parameters: %v", params)
	}

	// Route.URL still generates a path only
	if got := r.Route("tenantDoc").URL("id", "8"); got != "/docs/8" {
		t.Fatalf("Route.URL = %q, want /docs/8", got)
	}

	// every registration is still listed: admin GET, tenant GET/POST, default GET x2
	if len(r.Routes()) != 5 {
		t.Fatalf("Routes() = %d entries, want 5", len(r.Routes()))
	}
}

func TestHostGroupOnPrefixedGroup(t *testing.T) {
	r := routing.New()
	api := r.Group("/api")
	admin := api.HostGroup("admin.example.test")
	admin.Get("/ping", func(c *routing.Context) error { return c.Write("admin") })
	api.Get("/ping", func(c *routing.Context) error { return c.Write("default") })

	w := serve(r, "GET", "/api/ping", "admin.example.test")
	if w.Code != 200 || w.Body.String() != "admin" {
		t.Fatalf("prefixed host group: code=%d body=%q", w.Code, w.Body.String())
	}
	w = serve(r, "GET", "/api/ping", "blue.example.test")
	if w.Code != 200 || w.Body.String() != "default" {
		t.Fatalf("prefixed sibling: code=%d body=%q", w.Code, w.Body.String())
	}
}

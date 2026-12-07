package routing_test

import (
	"net/http"
	"net/http/httptest"
	"reflect"
	"strings"
	"testing"

	routing "github.com/go-ozzo/ozzo-routing/v2"
	"github.com/go-ozzo/ozzo-routing/v2/fault"
)

func TestBaselineGroupedPipeline(t *testing.T) {
	r := routing.New()
	var trace []string
	r.Use(func(c *routing.Context) error {
		trace = append(trace, "before")
		err := c.Next()
		trace = append(trace, "after")
		return err
	})
	g := r.Group("/api")
	g.Get("/docs/<id>", func(c *routing.Context) error { return c.Write(c.Param("id")) }).Name("doc")
	w := httptest.NewRecorder()
	r.ServeHTTP(w, httptest.NewRequest("GET", "http://blue.example.test/api/docs/7", nil))
	if w.Code != 200 || w.Body.String() != "7" || strings.Join(trace, ",") != "before,after" {
		t.Fatalf("code=%d body=%q trace=%v", w.Code, w.Body.String(), trace)
	}
	if got := r.Route("doc").URL("id", "8"); got != "/api/docs/8" {
		t.Fatal(got)
	}
	t.Log("BASELINE grouped GET status=200 id=7 trace=before,after URL=/api/docs/8")
}

func TestBaselineMethodsErrorsAndAbort(t *testing.T) {
	r := routing.New()
	r.Get("/docs/<id>", func(c *routing.Context) error { return c.Write(c.Param("id")) })
	for _, c := range []struct {
		method, path string
		code         int
		allow        string
	}{
		{"POST", "/docs/7", 405, "GET, OPTIONS"}, {"OPTIONS", "/docs/7", 200, "GET, OPTIONS"}, {"GET", "/missing", 404, ""},
	} {
		w := httptest.NewRecorder()
		r.ServeHTTP(w, httptest.NewRequest(c.method, c.path, nil))
		if w.Code != c.code || w.Header().Get("Allow") != c.allow {
			t.Fatalf("%s: code=%d Allow=%q", c.method, w.Code, w.Header().Get("Allow"))
		}
	}
	e := routing.New()
	e.Use(fault.ErrorHandler(nil))
	e.Get("/fail", func(c *routing.Context) error { return routing.NewHTTPError(409, "conflict") })
	w := httptest.NewRecorder()
	e.ServeHTTP(w, httptest.NewRequest("GET", "/fail", nil))
	if w.Code != 409 || w.Body.String() != "conflict" {
		t.Fatalf("code=%d body=%q", w.Code, w.Body.String())
	}
	called := false
	e.Get("/stop", func(c *routing.Context) error { c.Abort(); return c.Write("stop") }, func(c *routing.Context) error { called = true; return nil })
	w = httptest.NewRecorder()
	e.ServeHTTP(w, httptest.NewRequest("GET", "/stop", nil))
	if called || w.Body.String() != "stop" {
		t.Fatalf("called=%v body=%q", called, w.Body.String())
	}
	t.Log("BASELINE POST=405 OPTIONS=200 Allow=GET, OPTIONS missing=404 HTTPError=409 Abort=stopped")
}

func TestBaselineHostObservation(t *testing.T) {
	r := routing.New()
	r.Get("/docs/<id>", func(c *routing.Context) error { return c.Write(c.Param("id")) })
	for _, host := range []string{"admin.example.test", "blue.example.test"} {
		req := httptest.NewRequest("GET", "/docs/7", nil)
		req.Host = host
		w := httptest.NewRecorder()
		r.ServeHTTP(w, req)
		if w.Code != http.StatusOK || w.Body.String() != "7" {
			t.Fatalf("host=%s code=%d body=%q", host, w.Code, w.Body.String())
		}
	}
	_, has := reflect.TypeOf(&r.RouteGroup).MethodByName("HostGroup")
	t.Logf("OBSERVATION existing default route accepts both hosts; HostGroup method present=%v", has)
}

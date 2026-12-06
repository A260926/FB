// Copyright 2013 Julien Schmidt. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be found
// in the LICENSE file.

package httprouter

import (
	"net/http"
	"net/http/httptest"
	"reflect"
	"testing"
)

func newConstrainedRouter() *Router {
	r := New()
	r.HandleConstrained(http.MethodGet, "/files/new",
		func(w http.ResponseWriter, req *http.Request, ps Params) {
			w.WriteHeader(http.StatusOK)
			w.Write([]byte("static-new"))
		}, nil)
	r.HandleConstrained(http.MethodGet, "/files/:id",
		func(w http.ResponseWriter, req *http.Request, ps Params) {
			w.Write([]byte("id:" + ps.ByName("id")))
		}, map[string]ParamConstraint{"id": isPositiveInt})
	r.HandleConstrained(http.MethodGet, "/files/:slug",
		func(w http.ResponseWriter, req *http.Request, ps Params) {
			w.Write([]byte("slug:" + ps.ByName("slug")))
		}, nil)
	r.HandleConstrained(http.MethodGet, "/files/:slug/history",
		func(w http.ResponseWriter, req *http.Request, ps Params) {
			w.Write([]byte("history:" + ps.ByName("slug")))
		}, nil)
	return r
}

func TestConstrainedRouterDispatch(t *testing.T) {
	r := newConstrainedRouter()

	cases := []struct {
		method, target, body string
		code                 int
	}{
		{http.MethodGet, "/files/new", "static-new", http.StatusOK},
		{http.MethodGet, "/files/123", "id:123", http.StatusOK},
		{http.MethodGet, "/files/abc", "slug:abc", http.StatusOK},
	}
	for _, tc := range cases {
		req := httptest.NewRequest(tc.method, tc.target, nil)
		w := httptest.NewRecorder()
		r.ServeHTTP(w, req)
		if w.Code != tc.code || w.Body.String() != tc.body {
			t.Errorf("%s %s: code=%d body=%q, want code=%d body=%q",
				tc.method, tc.target, w.Code, w.Body.String(), tc.code, tc.body)
		}
	}
}

// A full path runs exactly one handler: the fixed branch fails to complete
// /files/new/history, the matcher backtracks, and only the slug handler runs.
func TestConstrainedRouterBacktrackSingleHandler(t *testing.T) {
	r := newConstrainedRouter()

	var staticCalls, idCalls, slugCalls, historyCalls int
	r.HandleConstrained(http.MethodPost, "/files/new",
		func(http.ResponseWriter, *http.Request, Params) { staticCalls++ }, nil)
	r.HandleConstrained(http.MethodPost, "/files/:id",
		func(http.ResponseWriter, *http.Request, Params) { idCalls++ },
		map[string]ParamConstraint{"id": isPositiveInt})
	r.HandleConstrained(http.MethodPost, "/files/:slug/history",
		func(http.ResponseWriter, *http.Request, Params) { historyCalls++ }, nil)
	r.HandleConstrained(http.MethodPost, "/files/:slug",
		func(http.ResponseWriter, *http.Request, Params) { slugCalls++ }, nil)

	req := httptest.NewRequest(http.MethodPost, "/files/new/history", nil)
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)

	if w.Code != http.StatusOK {
		t.Fatalf("code = %d, want 200", w.Code)
	}
	if historyCalls != 1 || staticCalls != 0 || idCalls != 0 || slugCalls != 0 {
		t.Fatalf("handler invocation wrong: static=%d id=%d slug=%d history=%d",
			staticCalls, idCalls, slugCalls, historyCalls)
	}
}

// Different methods may carry different constraints. A method whose constraint
// rejects the concrete segment must not appear in the Allow header.
func TestConstrainedRouterMethodNotAllowed(t *testing.T) {
	r := New()
	// GET accepts digits via :id and anything else via :slug.
	r.HandleConstrained(http.MethodGet, "/files/:id",
		func(http.ResponseWriter, *http.Request, Params) {},
		map[string]ParamConstraint{"id": isPositiveInt})
	r.HandleConstrained(http.MethodGet, "/files/:slug",
		func(http.ResponseWriter, *http.Request, Params) {}, nil)
	// PUT only accepts digits.
	r.HandleConstrained(http.MethodPut, "/files/:id",
		func(http.ResponseWriter, *http.Request, Params) {},
		map[string]ParamConstraint{"id": isPositiveInt})

	// A non-digit segment: GET matches through :slug, PUT's digits constraint
	// fails, so PUT must be excluded from Allow.
	req := httptest.NewRequest(http.MethodDelete, "/files/foo", nil)
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != http.StatusMethodNotAllowed {
		t.Fatalf("code = %d, want 405", w.Code)
	}
	if allow := w.Header().Get("Allow"); allow != "GET, OPTIONS" {
		t.Fatalf("Allow = %q, want %q (PUT must be excluded)", allow, "GET, OPTIONS")
	}

	// A digit segment matches both registered methods.
	req = httptest.NewRequest(http.MethodDelete, "/files/7", nil)
	w = httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if allow := w.Header().Get("Allow"); allow != "GET, OPTIONS, PUT" {
		t.Fatalf("Allow = %q, want %q", allow, "GET, OPTIONS, PUT")
	}
}

// Automatic OPTIONS uses the same constrained matching when building Allow.
func TestConstrainedRouterOptions(t *testing.T) {
	r := New()
	r.HandleConstrained(http.MethodGet, "/files/:id",
		func(http.ResponseWriter, *http.Request, Params) {},
		map[string]ParamConstraint{"id": isPositiveInt})
	r.HandleConstrained(http.MethodGet, "/files/:slug",
		func(http.ResponseWriter, *http.Request, Params) {}, nil)
	r.HandleConstrained(http.MethodPut, "/files/:id",
		func(http.ResponseWriter, *http.Request, Params) {},
		map[string]ParamConstraint{"id": isPositiveInt})

	req := httptest.NewRequest(http.MethodOptions, "/files/foo", nil)
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != http.StatusOK {
		t.Fatalf("code = %d, want 200", w.Code)
	}
	if allow := w.Header().Get("Allow"); allow != "GET, OPTIONS" {
		t.Fatalf("Allow = %q, want %q", allow, "GET, OPTIONS")
	}

	// Nothing matches an unknown route, so OPTIONS yields 404.
	req = httptest.NewRequest(http.MethodOptions, "/nope", nil)
	w = httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != http.StatusNotFound {
		t.Fatalf("code = %d, want 404", w.Code)
	}
}

func TestConstrainedRouterTrailingSlashRedirect(t *testing.T) {
	r := New()
	r.HandleConstrained(http.MethodGet, "/files/:slug/history",
		func(http.ResponseWriter, *http.Request, Params) {}, nil)
	r.HandleConstrained(http.MethodPatch, "/files/:slug/history",
		func(http.ResponseWriter, *http.Request, Params) {}, nil)

	// GET gets a 301, other methods a 308.
	req := httptest.NewRequest(http.MethodGet, "/files/abc/history/", nil)
	w := httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != http.StatusMovedPermanently ||
		w.Header().Get("Location") != "/files/abc/history" {
		t.Fatalf("GET TSR: code=%d location=%q", w.Code, w.Header().Get("Location"))
	}

	req = httptest.NewRequest(http.MethodPatch, "/files/abc/history/", nil)
	w = httptest.NewRecorder()
	r.ServeHTTP(w, req)
	if w.Code != http.StatusPermanentRedirect ||
		w.Header().Get("Location") != "/files/abc/history" {
		t.Fatalf("PATCH TSR: code=%d location=%q", w.Code, w.Header().Get("Location"))
	}
}

func TestConstrainedRouterFixedPathRedirect(t *testing.T) {
	r := newConstrainedRouter()

	cases := []struct {
		in, location string
	}{
		// Fixed branch casing is fully canonicalized.
		{"/FILES/NEW", "/files/new"},
		// The dynamic segment is preserved; later static text is corrected.
		{"/files/abc/HISTORY", "/files/abc/history"},
	}
	for _, tc := range cases {
		req := httptest.NewRequest(http.MethodGet, tc.in, nil)
		w := httptest.NewRecorder()
		r.ServeHTTP(w, req)
		if w.Code != http.StatusMovedPermanently {
			t.Errorf("%s: code = %d, want 301", tc.in, w.Code)
		}
		if loc := w.Header().Get("Location"); loc != tc.location {
			t.Errorf("%s: location = %q, want %q", tc.in, loc, tc.location)
		}
	}
}

func TestConstrainedRouterLookup(t *testing.T) {
	r := newConstrainedRouter()

	handle, params, tsr := r.Lookup(http.MethodGet, "/files/42")
	if handle == nil || tsr {
		t.Fatalf("Lookup /files/42: handle=%v tsr=%v", handle != nil, tsr)
	}
	if want := (Params{Param{"id", "42"}}); !reflect.DeepEqual(params, want) {
		t.Fatalf("params = %v, want %v", params, want)
	}

	// Backtracking lookup yields the slug parameter.
	handle, params, _ = r.Lookup(http.MethodGet, "/files/new/history")
	if handle == nil {
		t.Fatal("expected handle for /files/new/history")
	}
	if want := (Params{Param{"slug", "new"}}); !reflect.DeepEqual(params, want) {
		t.Fatalf("params = %v, want %v", params, want)
	}

	// A miss returns no params and no handle.
	handle, params, _ = r.Lookup(http.MethodGet, "/files")
	if handle != nil || params != nil {
		t.Fatalf("Lookup miss: handle=%v params=%v", handle, params)
	}
}

// The params pool is borrowed and returned on every request, including
// backtracking ones. Repeated use must never leak a previous request's values.
func TestConstrainedRouterParamsPoolReuse(t *testing.T) {
	r := newConstrainedRouter()

	// Directly exercise the pool reset semantics.
	psp := r.getParams()
	*psp = append(*psp, Param{"stale", "value"})
	r.putParams(psp)
	again := r.getParams()
	if len(*again) != 0 {
		t.Fatalf("borrowed params not reset: %v", *again)
	}
	r.putParams(again)

	// Many sequential requests, mixing branches that backtrack.
	targets := []string{
		"/files/new/history",
		"/files/123",
		"/files/abc",
		"/files/77/history",
		"/files/new",
	}
	want := map[string]Params{
		"/files/new/history": {Param{"slug", "new"}},
		"/files/123":         {Param{"id", "123"}},
		"/files/abc":         {Param{"slug", "abc"}},
		"/files/77/history":  {Param{"slug", "77"}},
		"/files/new":         nil,
	}
	for i := 0; i < 50; i++ {
		target := targets[i%len(targets)]
		_, params, _ := r.Lookup(http.MethodGet, target)
		if !reflect.DeepEqual(params, want[target]) {
			t.Fatalf("iteration %d target %s: params = %v, want %v",
				i, target, params, want[target])
		}
	}
}

func TestConstrainedRouterValidation(t *testing.T) {
	r := New()
	noop := func(http.ResponseWriter, *http.Request, Params) {}

	if recv := catchPanic(func() {
		r.HandleConstrained("", "/x", noop, nil)
	}); recv == nil {
		t.Error("expected panic for empty method")
	}
	if recv := catchPanic(func() {
		r.HandleConstrained(http.MethodGet, "noslash", noop, nil)
	}); recv == nil {
		t.Error("expected panic for path without leading slash")
	}
	if recv := catchPanic(func() {
		r.HandleConstrained(http.MethodGet, "/x", nil, nil)
	}); recv == nil {
		t.Error("expected panic for nil handle")
	}
	if recv := catchPanic(func() {
		r.HandleConstrained(http.MethodGet, "/files/:id", noop,
			map[string]ParamConstraint{"unknown": isPositiveInt})
	}); recv == nil {
		t.Error("expected panic for constraint on an unknown parameter")
	}
}

func TestConstrainedRouterSaveMatchedRoutePath(t *testing.T) {
	r := New()
	r.SaveMatchedRoutePath = true
	var matched string
	r.HandleConstrained(http.MethodGet, "/files/:slug/history",
		func(_ http.ResponseWriter, _ *http.Request, ps Params) {
			matched = ps.MatchedRoutePath()
		}, nil)

	req := httptest.NewRequest(http.MethodGet, "/files/new/history", nil)
	r.ServeHTTP(httptest.NewRecorder(), req)
	if matched != "/files/:slug/history" {
		t.Fatalf("matched route = %q", matched)
	}
}

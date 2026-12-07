// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package mux

import (
	"errors"
	"net/http"
	"net/http/httptest"
	"testing"

	"github.com/gorilla/mux/task_support/taskcheck"
)

func taskHandler() http.Handler {
	return http.HandlerFunc(func(http.ResponseWriter, *http.Request) {})
}

// TestTaskNormal covers the happy-path analyses: genuinely disjoint
// regexps, real overlaps (with method selection and witness ordering),
// nested PathPrefix subrouters and empty/cyclic automata.
func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- Genuinely disjoint parameter regexps report nothing. ---
		dis := NewRouter()
		dis.Handle("/a/{x:[0-9]+}", taskHandler()).Methods("GET")
		dis.Handle("/a/{y:[a-z]+}", taskHandler()).Methods("GET")
		xs, err := dis.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "disjoint analysis error: %v", err)
		c.Check(len(xs) == 0, "disjoint regexps produced %d conflicts: %#v", len(xs), xs)

		// Disjoint literal prefixes are also disjoint, even though the
		// templates "look similar".
		lit := NewRouter()
		lit.Handle("/orders/new", taskHandler())
		lit.Handle("/orders/{id:[0-9]+}", taskHandler())
		xs, err = lit.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "literal analysis error: %v", err)
		c.Check(len(xs) == 0, "literal prefix wrongly conflicts: %#v", xs)

		// --- Real overlap: witness, method choice and ordering. ---
		ov := NewRouter()
		numeric := ov.Handle("/v/{id:[0-9]+}", taskHandler()).Methods("GET").Name("numeric")
		exact := ov.Handle("/v/12", taskHandler()).Methods("GET").Name("exact")
		ov.Handle("/v/12", taskHandler()).Methods("POST").Name("post")
		xs, err = ov.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "overlap analysis error: %v", err)
		c.Check(len(xs) == 1, "want exactly one overlap, got %d: %#v", len(xs), xs)
		if len(xs) == 1 {
			c.Check(xs[0].RouteA == numeric && xs[0].RouteB == exact,
				"conflict routes not in registration order: %#v", xs[0])
			c.Check(xs[0].Method == "GET", "want GET witness method, got %q", xs[0].Method)
			c.Check(xs[0].Path == "/v/12", "want /v/12 witness, got %q", xs[0].Path)
		}

		// Byte-smallest shared method and byte-lexicographically smallest
		// shortest witness.
		mm := NewRouter()
		mm.Handle("/m", taskHandler()).Methods("POST", "GET")
		mm.Handle("/m", taskHandler()).Methods("GET", "DELETE")
		xs, err = mm.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "method analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Method == "GET",
			"byte-smallest common method wrong: %#v", xs)

		w := NewRouter()
		w.Handle("/w/{x:[0-9]+}", taskHandler())
		w.Handle("/w/{y:[0-9][0-9]}", taskHandler())
		xs, err = w.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "witness analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Path == "/w/00",
			"shortest/lex-smallest witness wrong: %#v", xs)

		// --- Nested PathPrefix inheritance through subrouters. ---
		nested := NewRouter()
		nested.PathPrefix("/api").Subrouter().
			PathPrefix("/v1").Subrouter().
			Handle("/users/{id:[0-9]+}", taskHandler()).Methods("GET")
		leaf := nested.Handle("/api/v1/users/7", taskHandler()).Methods("GET")
		xs, err = nested.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "nested analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].RouteB == leaf && xs[0].Path == "/api/v1/users/7",
			"nested prefix conflict wrong: %#v", xs)

		// --- Empty-string and cyclic (star) automata terminate and pick
		// the empty repetition as the shortest witness. ---
		cyc := NewRouter()
		cyc.Handle("/c/{x:(?:a|b)*}", taskHandler())
		cyc.Handle("/c/{y:(?:a*b*)*}", taskHandler())
		xs, err = cyc.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "cyclic analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Path == "/c/",
			"cyclic shortest witness wrong: %#v", xs)

		opt := NewRouter()
		opt.Handle("/e/{x:(?:a|)}", taskHandler())
		opt.Handle("/e/{y:a?}", taskHandler())
		xs, err = opt.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "empty-alt analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Path == "/e/",
			"empty-alternative witness wrong: %#v", xs)

		// Routes without Methods are selectable for GET.
		nomethod := NewRouter()
		nomethod.Handle("/n", taskHandler())
		nomethod.Handle("/n", taskHandler())
		xs, err = nomethod.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "no-method analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Method == "GET" && xs[0].Path == "/n",
			"default GET conflict wrong: %#v", xs)

		// Multiple sibling leaves under one prefix mount must each keep
		// only their own suffix constraint (guards against shared-slice
		// clobbering of inherited constraints).
		sib := NewRouter()
		sibMount := sib.PathPrefix("/p").Subrouter()
		sibA := sibMount.Handle("/a", taskHandler()).Methods("GET")
		sibB := sibMount.Handle("/b", taskHandler()).Methods("GET")
		sibC := sib.Handle("/p/a", taskHandler()).Methods("GET")
		xs, err = sib.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "sibling analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].RouteA == sibA && xs[0].RouteB == sibC &&
			xs[0].Path == "/p/a", "sibling mount conflict wrong: %#v", xs)
		if len(xs) == 1 {
			c.Check(xs[0].RouteA != sibB && xs[0].RouteB != sibB,
				"the /p/b sibling must stay out of the /p/a conflict")
		}

		// Methods inherited through a subrouter chain intersect with the
		// leaf's own Methods.
		inh := NewRouter()
		inhSub := inh.PathPrefix("/h").Methods("GET").Subrouter()
		inhLeaf := inhSub.Handle("/x", taskHandler()).Methods("GET", "POST")
		inh.Handle("/h/x", taskHandler()).Methods("POST")
		xs, err = inh.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "inherited methods analysis error: %v", err)
		c.Check(len(xs) == 0, "mount GET restriction must isolate the POST route: %#v", xs)
		_ = inhLeaf
	})
}

// TestTaskInteraction checks that every witness is accepted by the real
// Route.Match machinery, pairs follow traversal order i<j exactly once,
// pure subrouter mounts are not results, and ordinary serving/URL building
// is untouched by analysis.
func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		r := NewRouter()
		h := taskHandler()
		rA := r.Handle("/v/{id:[0-9]+}", h).Methods("GET").Name("numeric")
		rB := r.Handle("/v/12", h).Methods("GET").Name("exact")
		rC := r.Handle("/v/12", h).Methods("POST").Name("post")
		mount := r.PathPrefix("/org/{org}").Subrouter()
		rD := mount.Handle("/item/{id:[0-9]+}", h).Methods("GET").Name("item")
		rE := r.Handle("/org/acme/item/1", h).Methods("GET").Name("flat")

		xs, err := r.AnalyzeConflicts(8192, 128)
		c.Check(err == nil, "analysis error: %v", err)

		// Traversal-order index map, depth-first like Router.Walk.
		index := map[*Route]int{}
		err = r.Walk(func(rt *Route, _ *Router, _ []*Route) error {
			index[rt] = len(index)
			return nil
		})
		c.Check(err == nil, "walk error: %v", err)

		seen := map[[2]*Route]bool{}
		for _, x := range xs {
			// Each unordered pair appears once, ordered i<j.
			c.Check(index[x.RouteA] < index[x.RouteB],
				"pair not in traversal order: %s <> %s", x.RouteA.name, x.RouteB.name)
			pair := [2]*Route{x.RouteA, x.RouteB}
			c.Check(!seen[pair], "pair reported twice: %s <> %s", x.RouteA.name, x.RouteB.name)
			seen[pair] = true

			// The witness must be accepted by both real routes, with the
			// reported method. No handler runs through Match itself.
			req := httptest.NewRequest(x.Method, "http://example.test"+x.Path, nil)
			var ma, mb RouteMatch
			c.Check(x.RouteA.Match(req, &ma), "RouteA rejects its own witness %q", x.Path)
			c.Check(x.RouteB.Match(req, &mb), "RouteB rejects its own witness %q", x.Path)
		}

		// Expected conflict set: numeric<->exact, item<->flat. The POST
		// route is method-isolated, and the PathPrefix mount itself is a
		// pure subrouter mount that must not appear.
		c.Check(len(xs) == 2, "want 2 conflicts, got %d: %#v", len(xs), xs)
		c.Check(seen[[2]*Route{rA, rB}], "numeric/exact pair missing")
		c.Check(seen[[2]*Route{rD, rE}], "item/flat pair missing")
		c.Check(!seen[[2]*Route{rA, rC}] && !seen[[2]*Route{rB, rC}],
			"method-isolated POST route leaked into a conflict")
		mountRoute := r.routes[3]
		for _, x := range xs {
			c.Check(x.RouteA != mountRoute && x.RouteB != mountRoute,
				"pure subrouter mount reported as leaf")
		}

		// Method isolation alone: same path, disjoint methods.
		iso := NewRouter()
		iso.Handle("/m", h).Methods("GET")
		iso.Handle("/m", h).Methods("POST")
		xs, err = iso.AnalyzeConflicts(4096, 128)
		c.Check(err == nil, "isolation analysis error: %v", err)
		c.Check(len(xs) == 0, "method-isolated routes conflict: %#v", xs)

		// Ordinary ServeHTTP behavior is unchanged.
		rec := httptest.NewRecorder()
		r.ServeHTTP(rec, httptest.NewRequest("GET", "http://example.test/org/acme/item/1", nil))
		c.Check(rec.Code == http.StatusOK, "ServeHTTP status changed: %d", rec.Code)

		// URL building is unchanged.
		u, err := r.Get("item").URL("org", "b", "id", "3")
		c.Check(err == nil, "URL build error: %v", err)
		c.Check(u != nil && u.Path == "/org/b/item/3", "URL build changed: %#v", u)

		// The route table itself is untouched.
		c.Check(len(r.routes) == 5, "route table mutated by analysis")
	})
}

// TestTaskFailure covers budget exhaustion, invalid parameters, route
// definition errors and unsupported conditions (whose user callbacks must
// never execute).
func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := taskHandler()

		// --- State budget: unknown must never be reported as "no conflict". ---
		budget := NewRouter()
		budget.Handle("/k/{x:[0-9]+}", h)
		budget.Handle("/k/{y:[0-9]+}", h)
		xs, err := budget.AnalyzeConflicts(1, 128)
		c.Check(errors.Is(err, ErrAnalysisBudget), "tiny maxStates: want ErrAnalysisBudget, got %v", err)
		c.Check(len(xs) == 0, "budget failure must return empty results, got %d", len(xs))

		// --- Length budget: shortest witness exceeds maxWitnessBytes. ---
		long := NewRouter()
		long.Handle("/z/{x:[0-9]{5}}", h)
		long.Handle("/z/{y:[0-9]{5}}", h)
		xs, err = long.AnalyzeConflicts(100000, 4)
		c.Check(errors.Is(err, ErrAnalysisBudget), "small maxWitnessBytes: want ErrAnalysisBudget, got %v", err)
		c.Check(len(xs) == 0, "length-budget failure must return empty results")
		// The same pair succeeds once the length budget covers the witness.
		xs, err = long.AnalyzeConflicts(100000, 16)
		c.Check(err == nil, "budgeted analysis error: %v", err)
		c.Check(len(xs) == 1 && xs[0].Path == "/z/00000", "budgeted witness wrong: %#v", xs)

		// --- Budgets must be positive. ---
		plain := NewRouter()
		plain.Handle("/a", h)
		_, err = plain.AnalyzeConflicts(0, 128)
		c.Check(err != nil, "maxStates=0 accepted")
		_, err = plain.AnalyzeConflicts(4096, 0)
		c.Check(err != nil, "maxWitnessBytes=0 accepted")
		_, err = plain.AnalyzeConflicts(-3, -1)
		c.Check(err != nil, "negative budgets accepted")

		// --- Route definition errors surface and abort the analysis. ---
		broken := NewRouter()
		broken.Handle("/ok", h)
		bad := broken.NewRoute().Path("/bad/{")
		c.Check(bad.GetError() != nil, "fixture: expected broken route error")
		xs, err = broken.AnalyzeConflicts(4096, 128)
		c.Check(err != nil && len(xs) == 0, "broken route must fail analysis with empty results, got %v %#v", err, xs)

		// --- MatcherFunc is unsupported and must never be invoked. ---
		called := false
		mf := NewRouter()
		mf.Handle("/u", h)
		mf.NewRoute().Path("/u").MatcherFunc(func(*http.Request, *RouteMatch) bool {
			called = true
			return true
		}).Handler(h)
		xs, err = mf.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "MatcherFunc: want ErrAnalysisUnsupported, got %v", err)
		c.Check(!called, "unsupported MatcherFunc callback was executed")
		c.Check(len(xs) == 0, "unsupported failure must return empty results")

		// --- Other unsupported conditions are refused, never ignored. ---
		head := NewRouter()
		head.Handle("/h", h).Headers("X-Token", "t")
		_, err = head.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "Headers should be unsupported: %v", err)

		hreq := NewRouter()
		hreq.Handle("/q", h).HeadersRegexp("X", "a+")
		_, err = hreq.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "HeadersRegexp should be unsupported: %v", err)

		q := NewRouter()
		q.Handle("/q", h).Queries("page", "1")
		_, err = q.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "Queries should be unsupported: %v", err)

		sc := NewRouter()
		sc.Handle("/s", h).Schemes("https")
		_, err = sc.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "Schemes should be unsupported: %v", err)

		ho := NewRouter()
		ho.NewRoute().Host("example.test").Path("/ho").Handler(h)
		_, err = ho.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "Host should be unsupported: %v", err)

		uni := NewRouter()
		uni.NewRoute().Path("/é/{x:[0-9]+}").Handler(h)
		_, err = uni.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "non-ASCII literal should be unsupported: %v", err)

		prop := NewRouter()
		prop.NewRoute().Path("/p/{x:[\\p{L}]+}").Handler(h)
		_, err = prop.AnalyzeConflicts(4096, 128)
		c.Check(errors.Is(err, ErrAnalysisUnsupported), "Unicode property class should be unsupported: %v", err)

		// Analysis leaves the router usable afterwards.
		rec := httptest.NewRecorder()
		plain.ServeHTTP(rec, httptest.NewRequest("GET", "http://example.test/a", nil))
		c.Check(rec.Code == http.StatusOK, "router unusable after failed analysis")
	})
}

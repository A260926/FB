// Copyright 2013 Julien Schmidt. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be found
// in the LICENSE file.

package httprouter

import (
	"reflect"
	"testing"
)

// isPositiveInt accepts a non-empty run of decimal digits (a positive integer
// segment).
func isPositiveInt(s string) bool {
	if s == "" {
		return false
	}
	for i := 0; i < len(s); i++ {
		if s[i] < '0' || s[i] > '9' {
			return false
		}
	}
	return true
}

// startsWithA accepts any non-empty segment beginning with the letter 'a'.
func startsWithA(s string) bool {
	return len(s) > 0 && s[0] == 'a'
}

func constrainedTree() *node {
	tree := &node{}
	add := func(path, tag string, c map[string]ParamConstraint) {
		tree.addRouteConstrained(path, fakeHandler(tag), c)
	}

	add("/files/new", "static-new", nil)
	add("/files/:id", "id", map[string]ParamConstraint{"id": isPositiveInt})
	add("/files/:slug", "slug", nil)
	add("/files/:slug/history", "slug-history", nil)
	return tree
}

func TestConstrainedTreeBasic(t *testing.T) {
	tree := constrainedTree()

	checkRequests(t, tree, testRequests{
		// Fixed branch wins over every parameter.
		{"/files/new", false, "static-new", nil},
		// The decimal-only parameter takes digits.
		{"/files/123", false, "id", Params{Param{"id", "123"}}},
		{"/files/0", false, "id", Params{Param{"id", "0"}}},
		// Everything else falls through to the unconstrained parameter.
		{"/files/abc", false, "slug", Params{Param{"slug", "abc"}}},
		{"/files/12a", false, "slug", Params{Param{"slug", "12a"}}},
		// No segment means no match: parameters only match non-empty segments.
		{"/files/", true, "", nil},
	})

	checkPriorities(t, tree)
}

func TestConstrainedTreeBacktrack(t *testing.T) {
	tree := constrainedTree()

	// /files/new/history cannot finish on the fixed branch, so the matcher
	// must backtrack to the :slug parameter and continue to /history.
	handler, psp, tsr := tree.getValue("/files/new/history", getParams)
	if handler == nil {
		t.Fatal("expected a handle for /files/new/history via backtracking")
	}
	if tsr {
		t.Error("did not expect a trailing-slash recommendation")
	}
	handler(nil, nil, nil)
	if fakeHandlerValue != "slug-history" {
		t.Fatalf("wrong handle %q, want slug-history", fakeHandlerValue)
	}
	want := Params{Param{"slug", "new"}}
	if !reflect.DeepEqual(*psp, want) {
		t.Fatalf("params = %v, want %v", *psp, want)
	}

	// Digits take the :id branch, but /history only hangs below :slug, so the
	// matcher must abandon :id (dropping its param) and retry with :slug.
	handler, psp, _ = tree.getValue("/files/42/history", getParams)
	if handler == nil {
		t.Fatal("expected a handle for /files/42/history")
	}
	handler(nil, nil, nil)
	if fakeHandlerValue != "slug-history" {
		t.Fatalf("wrong handle %q, want slug-history", fakeHandlerValue)
	}
	want = Params{Param{"slug", "42"}}
	if !reflect.DeepEqual(*psp, want) {
		t.Fatalf("params = %v, want %v", *psp, want)
	}
}

func TestConstrainedTreeFailedBranchRollsBack(t *testing.T) {
	tree := constrainedTree()

	// The fixed branch matches "new" but has no "deep" child; neither
	// parameter branch can complete the path either. No parameter collected by
	// the failed fixed/param attempts may survive.
	handler, psp, _ := tree.getValue("/files/new/deep/end", getParams)
	if handler != nil {
		t.Fatal("expected no handle")
	}
	if psp == nil {
		t.Fatal("expected an allocated, empty params slice")
	}
	if len(*psp) != 0 {
		t.Fatalf("failed lookup leaked params: %v", *psp)
	}
}

func TestConstrainedTreeOrdering(t *testing.T) {
	tree := &node{}
	add := func(path, tag string, c map[string]ParamConstraint) {
		tree.addRouteConstrained(path, fakeHandler(tag), c)
	}
	// Registration order: digits, a-prefix, then unconstrained.
	add("/r/:id", "digits", map[string]ParamConstraint{"id": isPositiveInt})
	add("/r/:ap", "a-prefix", map[string]ParamConstraint{"ap": startsWithA})
	add("/r/:any", "any", nil)

	cases := []struct {
		path, route string
		ps          Params
	}{
		{"/r/7", "digits", Params{Param{"id", "7"}}},
		{"/r/apple", "a-prefix", Params{Param{"ap", "apple"}}},
		// Digits also start with... not 'a', so a-prefix is skipped for them,
		// but they never reach it because the digits branch wins anyway.
		{"/r/zzz", "any", Params{Param{"any", "zzz"}}},
	}
	for _, tc := range cases {
		handler, psp, _ := tree.getValue(tc.path, getParams)
		if handler == nil {
			t.Fatalf("no handle for %s", tc.path)
		}
		handler(nil, nil, nil)
		if fakeHandlerValue != tc.route {
			t.Errorf("%s routed to %q, want %q", tc.path, fakeHandlerValue, tc.route)
		}
		if !reflect.DeepEqual(*psp, tc.ps) {
			t.Errorf("%s params = %v, want %v", tc.path, *psp, tc.ps)
		}
	}
	checkPriorities(t, tree)
}

func TestConstrainedTreeMultiLevelStaticFallback(t *testing.T) {
	tree := &node{}
	add := func(path, tag string) {
		tree.addRouteConstrained(path, fakeHandler(tag), nil)
	}
	add("/a/b/c", "abc")
	add("/a/b/:x", "abx")
	add("/a/:y/c", "ayc")
	add("/a/:y/:z", "ayz")

	cases := []struct {
		path, route string
		ps          Params
	}{
		{"/a/b/c", "abc", nil},
		{"/a/b/q", "abx", Params{Param{"x", "q"}}},
		{"/a/p/c", "ayc", Params{Param{"y", "p"}}},
		{"/a/p/q", "ayz", Params{Param{"y", "p"}, Param{"z", "q"}}},
	}
	for _, tc := range cases {
		handler, psp, _ := tree.getValue(tc.path, getParams)
		if handler == nil {
			t.Fatalf("no handle for %s", tc.path)
		}
		handler(nil, nil, nil)
		if fakeHandlerValue != tc.route {
			t.Errorf("%s routed to %q, want %q", tc.path, fakeHandlerValue, tc.route)
		}
		var got Params
		if psp != nil {
			got = *psp
		}
		if !reflect.DeepEqual(got, tc.ps) {
			t.Errorf("%s params = %v, want %v", tc.path, got, tc.ps)
		}
	}
	checkPriorities(t, tree)
}

func TestConstrainedTreeCatchAll(t *testing.T) {
	tree := &node{}
	tree.addRouteConstrained("/ca/static", fakeHandler("static"), nil)
	tree.addRouteConstrained("/ca/:id", fakeHandler("id"),
		map[string]ParamConstraint{"id": isPositiveInt})
	tree.addRouteConstrained("/ca/*rest", fakeHandler("catch"), nil)

	checkRequests(t, tree, testRequests{
		{"/ca/static", false, "static", nil},
		{"/ca/9", false, "id", Params{Param{"id", "9"}}},
		// A non-digit, multi-segment path skips the single-segment :id and is
		// consumed by the catch-all.
		{"/ca/x/y", false, "catch", Params{Param{"rest", "/x/y"}}},
		{"/ca/anything", false, "catch", Params{Param{"rest", "/anything"}}},
	})
	checkPriorities(t, tree)
}

// Registration order must not change matching priority or corrupt a catch-all
// registered before its static/parameter siblings.
func TestConstrainedTreeCatchAllRegisteredFirst(t *testing.T) {
	tree := &node{}
	tree.addRouteConstrained("/ca/*rest", fakeHandler("catch"), nil)
	tree.addRouteConstrained("/ca/static", fakeHandler("static"), nil)
	tree.addRouteConstrained("/ca/:id", fakeHandler("id"),
		map[string]ParamConstraint{"id": isPositiveInt})

	checkRequests(t, tree, testRequests{
		{"/ca/static", false, "static", nil},
		{"/ca/9", false, "id", Params{Param{"id", "9"}}},
		{"/ca/x/y", false, "catch", Params{Param{"rest", "/x/y"}}},
		{"/ca/", false, "catch", Params{Param{"rest", "/"}}},
	})
	checkPriorities(t, tree)
}

// A parameter leaf added after a longer route under the same parameter must
// still match, while the longer suffix keeps working.
func TestConstrainedTreeLeafAfterSuffix(t *testing.T) {
	tree := &node{}
	tree.addRouteConstrained("/r/:id/x", fakeHandler("x"),
		map[string]ParamConstraint{"id": isPositiveInt})
	tree.addRouteConstrained("/r/:id", fakeHandler("leaf"),
		map[string]ParamConstraint{"id": isPositiveInt})

	checkRequests(t, tree, testRequests{
		{"/r/9", false, "leaf", Params{Param{"id", "9"}}},
		{"/r/9/x", false, "x", Params{Param{"id", "9"}}},
		// Non-digits satisfy neither constrained branch.
		{"/r/a", true, "", nil},
	})
	checkPriorities(t, tree)
}

// Two constrained parameters within one path.
func TestConstrainedTreeTwoParams(t *testing.T) {
	tree := &node{}
	tree.addRouteConstrained("/o/:a/:b", fakeHandler("ab"),
		map[string]ParamConstraint{"a": isPositiveInt, "b": isPositiveInt})

	checkRequests(t, tree, testRequests{
		{"/o/1/2", false, "ab", Params{Param{"a", "1"}, Param{"b", "2"}}},
	})

	// :b rejects "x"; the whole lookup fails and every collected parameter is
	// rolled back to an empty list.
	handler, psp, _ := tree.getValue("/o/1/x", getParams)
	if handler != nil {
		t.Fatal("expected no handle when the second constraint fails")
	}
	if psp == nil || len(*psp) != 0 {
		t.Fatalf("expected empty params after rollback, got %v", psp)
	}
	checkPriorities(t, tree)
}

func TestConstrainedTreeTrailingSlash(t *testing.T) {
	tree := &node{}
	add := func(path, tag string, c map[string]ParamConstraint) {
		tree.addRouteConstrained(path, fakeHandler(tag), c)
	}
	add("/files/:slug/history/", "history-slash", nil)
	add("/files/:id", "id", map[string]ParamConstraint{"id": isPositiveInt})

	// Requesting the non-slash form recommends the redirect to the slash leaf,
	// reached through the parameter branch.
	if _, _, tsr := tree.getValue("/files/abc/history", nil); !tsr {
		t.Error("expected TSR recommendation for /files/abc/history")
	}
	// The slash form matches directly.
	if h, _, _ := tree.getValue("/files/abc/history/", getParams); h == nil {
		t.Error("expected handle for /files/abc/history/")
	}
}

func TestConstrainedTreeCaseInsensitive(t *testing.T) {
	tree := constrainedTree()

	cases := []struct {
		in, out string
		found   bool
	}{
		// Fixed branch canonicalizes its own casing.
		{"/FILES/NEW", "/files/new", true},
		{"/Files/New", "/files/new", true},
		// Parameter segment keeps the requested spelling, later static text is
		// corrected.
		{"/files/ABC/HISTORY", "/files/ABC/history", true},
		{"/FILES/123", "/files/123", true},
		// Unknown route stays unfound.
		{"/files/abc/missing", "", false},
	}
	for _, tc := range cases {
		got, found := tree.findCaseInsensitivePath(tc.in, true)
		if found != tc.found {
			t.Errorf("findCaseInsensitivePath(%q) found = %v, want %v", tc.in, found, tc.found)
			continue
		}
		if found && got != tc.out {
			t.Errorf("findCaseInsensitivePath(%q) = %q, want %q", tc.in, got, tc.out)
		}
	}
}

func TestConstrainedTreeDuplicatesAndConflicts(t *testing.T) {
	// Duplicate handle on a parameter.
	tree := &node{}
	tree.addRouteConstrained("/f/:id", fakeHandler("a"),
		map[string]ParamConstraint{"id": isPositiveInt})
	if recv := catchPanic(func() {
		tree.addRouteConstrained("/f/:id", fakeHandler("b"),
			map[string]ParamConstraint{"id": isPositiveInt})
	}); recv == nil {
		t.Error("expected panic on duplicate parameter handle")
	}

	// Same name registered once constrained and once unconstrained.
	if recv := catchPanic(func() {
		tree.addRouteConstrained("/f/:id", fakeHandler("c"), nil)
	}); recv == nil {
		t.Error("expected panic on constraint mismatch for :id")
	}

	// Duplicate static route.
	static := &node{}
	static.addRouteConstrained("/a/b", fakeHandler("x"), nil)
	if recv := catchPanic(func() {
		static.addRouteConstrained("/a/b", fakeHandler("y"), nil)
	}); recv == nil {
		t.Error("expected panic on duplicate static handle")
	}

	// Duplicate catch-all.
	catch := &node{}
	catch.addRouteConstrained("/p/*rest", fakeHandler("x"), nil)
	if recv := catchPanic(func() {
		catch.addRouteConstrained("/p/*rest", fakeHandler("y"), nil)
	}); recv == nil {
		t.Error("expected panic on duplicate catch-all handle")
	}
}

func TestConstrainedTreeLegacyConflictPreserved(t *testing.T) {
	// Routes created through the old interface keep the old "a wildcard
	// excludes fixed siblings" conflict rule.
	tree := &node{}
	tree.addRoute("/cmd/:tool", fakeHandler("legacy"))
	if recv := catchPanic(func() {
		tree.addRoute("/cmd/vet", fakeHandler("fixed"))
	}); recv == nil {
		t.Error("expected legacy wildcard conflict panic")
	}

	// The constrained interface also refuses to add a fixed sibling next to a
	// legacy single wildcard rather than silently changing its semantics.
	if recv := catchPanic(func() {
		tree.addRouteConstrained("/cmd/vet", fakeHandler("fixed"), nil)
	}); recv == nil {
		t.Error("expected conflict panic when coexisting with a legacy wildcard")
	}
}

func TestConstrainedTreeStaticOnly(t *testing.T) {
	// Constrained registration without any wildcard behaves like the plain
	// tree and never creates groups.
	tree := &node{}
	tree.addRouteConstrained("/a/b/c", fakeHandler("abc"), nil)
	tree.addRouteConstrained("/a/b/d", fakeHandler("abd"), nil)

	checkRequests(t, tree, testRequests{
		{"/a/b/c", false, "abc", nil},
		{"/a/b/d", false, "abd", nil},
		{"/a/b/e", true, "", nil},
	})
	checkPriorities(t, tree)
}

// Ensure the constraint predicate is actually consulted on every lookup.
func TestConstrainedTreePredicateInvoked(t *testing.T) {
	var calls int
	called := func(s string) bool {
		calls++
		return isPositiveInt(s)
	}
	tree := &node{}
	tree.addRouteConstrained("/x/:n", fakeHandler("n"),
		map[string]ParamConstraint{"n": called})
	tree.addRouteConstrained("/x/:other", fakeHandler("other"), nil)

	if h, _, _ := tree.getValue("/x/5", getParams); h == nil {
		t.Fatal("expected handle")
	}
	if calls == 0 {
		t.Error("constraint predicate was never invoked")
	}

	calls = 0
	// A non-matching segment consults the predicate, fails, then falls through.
	if h, _, _ := tree.getValue("/x/zz", getParams); h == nil {
		t.Fatal("expected fallback handle")
	}
	if calls == 0 {
		t.Error("constraint predicate was not invoked for a non-digit segment")
	}
}

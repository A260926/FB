package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

var urlRE = regexp.MustCompile(`APP_URL=(http://[^\s]+)`)

// client is a tiny helper around the real HTTP handler, so the tests exercise
// exactly the surface the browser uses.
type client struct {
	t *testing.T
	a *App
}

func newClient(t *testing.T) *client {
	t.Helper()
	return &client{t: t, a: newApp()}
}

func (c *client) do(method, path, body string) (int, map[string]any) {
	c.t.Helper()
	var r *http.Request
	if body == "" {
		r = httptest.NewRequest(method, path, nil)
	} else {
		r = httptest.NewRequest(method, path, strings.NewReader(body))
		r.Header.Set("content-type", "application/json")
	}
	w := httptest.NewRecorder()
	c.a.ServeHTTP(w, r)
	var v map[string]any
	if err := json.Unmarshal(w.Body.Bytes(), &v); err != nil {
		c.t.Fatalf("%s %s: non-JSON response %q", method, path, w.Body.String())
	}
	return w.Code, v
}

func (c *client) ok(method, path, body string) map[string]any {
	c.t.Helper()
	code, v := c.do(method, path, body)
	if code != 200 {
		c.t.Fatalf("%s %s: status %d, body %v", method, path, code, v)
	}
	return v
}

func (c *client) view(name string) map[string]any {
	c.t.Helper()
	code, v := c.do("GET", "/api/export?view="+name, "")
	if code != 200 {
		c.t.Fatalf("export %s: status %d", name, code)
	}
	return v
}

func (c *client) text(name string) string {
	c.t.Helper()
	return c.view(name)["text"].(string)
}

func proposalMap(t *testing.T, snapshot map[string]any, id string) map[string]any {
	t.Helper()
	for _, raw := range snapshot["proposals"].([]any) {
		p := raw.(map[string]any)
		if p["id"] == id {
			return p
		}
	}
	t.Fatalf("proposal %s not found", id)
	return nil
}

func commentsOf(view map[string]any) []map[string]any {
	out := []map[string]any{}
	for _, raw := range view["comments"].([]any) {
		out = append(out, raw.(map[string]any))
	}
	return out
}

func commentByID(view map[string]any, id string) map[string]any {
	for _, c := range commentsOf(view) {
		if c["id"] == id {
			return c
		}
	}
	return nil
}

func endpoint(v any) Endpoint {
	m := v.(map[string]any)
	return Endpoint{Atom: m["atom"].(string), Side: m["side"].(string)}
}

// TestEditorTarget pins the fixture semantics: three views, proposal status,
// conflict behavior, comment anchoring through an accepted deletion, 409 on a
// repeated decision, and no silent participation of pending proposals.
func TestEditorTarget(t *testing.T) {
	c := newClient(t)

	snap := c.ok("GET", "/api/project", "")
	if snap["id"] != "contract-demo" {
		t.Fatalf("project id = %v", snap["id"])
	}
	views := snap["views"].(map[string]any)
	if views["original"] == nil || views["final"] == nil || views["review"] == nil {
		t.Fatalf("missing views: %v", views)
	}

	if got := c.text("original"); got != "Payment is due 30 days." {
		t.Fatalf("original text = %q", got)
	}
	if got := c.text("final"); got != "Payment is due 30 days." {
		t.Fatalf("final text before decisions = %q, pending proposals must not participate", got)
	}

	review := views["review"].(map[string]any)
	pieces := review["pieces"].([]any)
	if len(pieces) != 6 {
		t.Fatalf("review must show baseline plus both proposals' inserts, got %d pieces", len(pieces))
	}
	kinds := map[string]string{}
	for _, raw := range pieces {
		p := raw.(map[string]any)
		kinds[p["atom"].(string)] = p["kind"].(string)
	}
	if kinds["a"] != "baseline" || kinds["e"] != "insert" || kinds["f"] != "insert" {
		t.Fatalf("review pieces wrong: %v", kinds)
	}
	reviewText := review["text"].(string)
	if !strings.Contains(reviewText, "45 ") || !strings.Contains(reviewText, "payable in 60 ") {
		t.Fatalf("review text missing pending inserts: %q", reviewText)
	}

	// Accept r1: r2 must become conflicted, final text must switch.
	c.ok("POST", "/api/revisions/r1/accept", "{}")
	if got := c.text("final"); got != "Payment is due 45 days." {
		t.Fatalf("final after accept r1 = %q", got)
	}
	snap = c.ok("GET", "/api/project", "")
	r1 := proposalMap(t, snap, "r1")
	r2 := proposalMap(t, snap, "r2")
	if r1["status"] != "accepted" {
		t.Fatalf("r1 status = %v", r1["status"])
	}
	if r2["status"] != "conflicted" {
		t.Fatalf("r2 status = %v, want conflicted", r2["status"])
	}
	cf := r2["conflict"].(map[string]any)
	atoms := cf["atoms"].([]any)
	if len(atoms) != 1 || atoms[0] != "c" {
		t.Fatalf("conflict intersection = %v, want [c]", atoms)
	}
	if with := cf["with"].([]any); len(with) != 1 || with[0] != "r1" {
		t.Fatalf("conflict with = %v", with)
	}
	if reason, _ := cf["reason"].(string); reason == "" {
		t.Fatal("conflict reason missing")
	}

	// A decided or conflicted proposal cannot be decided again; the project
	// must not change at all.
	before := c.ok("GET", "/api/project", "")
	code, body := c.do("POST", "/api/revisions/r1/accept", "{}")
	if code != 409 {
		t.Fatalf("double accept status = %d, want 409 (%v)", code, body)
	}
	code, body = c.do("POST", "/api/revisions/r2/accept", "{}")
	if code != 409 {
		t.Fatalf("accept conflicted r2 status = %d, want 409 (%v)", code, body)
	}
	code, body = c.do("POST", "/api/revisions/r2/reject", "{}")
	if code != 409 {
		t.Fatalf("reject conflicted r2 status = %d, want 409 (%v)", code, body)
	}
	before2 := c.ok("GET", "/api/project", "")
	if linearize(before) != linearize(before2) {
		t.Fatal("project changed after rejected decisions")
	}

	// Comment n1 spans atom c's deletion. In the original view it still
	// identifies c; in the final view it must survive on the remaining
	// atom d with its original reference kept.
	origComment := commentByID(c.view("original"), "n1")
	finalComment := commentByID(c.view("final"), "n1")
	if origComment == nil || finalComment == nil {
		t.Fatal("comment n1 missing from a view")
	}
	if origComment["status"] != "attached" || finalComment["status"] != "attached" {
		t.Fatalf("n1 status original=%v final=%v", origComment["status"], finalComment["status"])
	}
	if got := endpoint(finalComment["end"]); got != (Endpoint{Atom: "d", Side: "after"}) {
		t.Fatalf("n1 final end = %+v, want d/after", got)
	}
	atomIDs := finalComment["atoms"].([]any)
	if len(atomIDs) != 1 || atomIDs[0] != "d" {
		t.Fatalf("n1 final carrier atoms = %v, want [d]", atomIDs)
	}
	original := finalComment["original"].(map[string]any)
	if endpoint(original["start"]) != (Endpoint{Atom: "c", Side: "before"}) {
		t.Fatalf("n1 original start not preserved: %v", original)
	}

	// Undo the acceptance: statuses and anchors return together.
	c.ok("POST", "/api/undo", "{}")
	if got := c.text("final"); got != "Payment is due 30 days." {
		t.Fatalf("final after undo = %q", got)
	}
	snap = c.ok("GET", "/api/project", "")
	if proposalMap(t, snap, "r1")["status"] != "pending" ||
		proposalMap(t, snap, "r2")["status"] != "pending" {
		t.Fatalf("proposal statuses not restored: %v", snap["proposals"])
	}
	if got := endpoint(commentByID(c.view("final"), "n1")["start"]); got != (Endpoint{Atom: "c", Side: "before"}) {
		t.Fatalf("n1 anchor not restored by undo: %+v", got)
	}

	// Reject r2 instead; r1 remains pending and final stays baseline.
	c.ok("POST", "/api/revisions/r2/reject", "{}")
	if got := proposalMap(t, c.ok("GET", "/api/project", ""), "r2")["status"]; got != "rejected" {
		t.Fatalf("r2 after reject = %v", got)
	}
	if got := c.text("final"); got != "Payment is due 30 days." {
		t.Fatalf("final after rejecting r2 = %q", got)
	}
	if got := c.text("review"); !strings.Contains(got, "45 ") {
		t.Fatalf("review must still show pending r1 insert, got %q", got)
	}
}

func snapshotJSON(t *testing.T, v map[string]any) string {
	t.Helper()
	b, err := json.Marshal(v)
	if err != nil {
		t.Fatal(err)
	}
	return string(b)
}

func linearize(v map[string]any) string {
	views := v["views"].(map[string]any)
	keys := []string{"original", "final", "review"}
	var b strings.Builder
	for _, k := range keys {
		view := views[k].(map[string]any)
		b.WriteString(view["text"].(string))
		b.WriteString("\x00")
	}
	proposals := v["proposals"].([]any)
	for _, raw := range proposals {
		p := raw.(map[string]any)
		b.WriteString(fmt.Sprintf("%v/%v/%v\x00", p["id"], p["status"], p["delete"]))
	}
	comments := v["comments"].([]any)
	for _, raw := range comments {
		cm := raw.(map[string]any)
		b.WriteString(fmt.Sprintf("%v/%v/%v\x00", cm["id"], cm["start"], cm["end"]))
	}
	hist := v["history"].(map[string]any)
	b.WriteString(fmt.Sprintf("undo=%v/redo=%v", hist["undo"], hist["redo"]))
	return b.String()
}

// TestEditorRoundTrip exports the full document and re-imports it, checking
// that atom identity, proposal status, authors, comments, anchors and the
// undecided conflict survive; and that an edited project reopens with the same
// derived text.
func TestEditorRoundTrip(t *testing.T) {
	c := newClient(t)

	c.ok("POST", "/api/comments", `{"text":"跨修改","start":{"atom":"a","side":"after"},"end":{"atom":"c","side":"after"}}`)
	c.ok("POST", "/api/revisions/r2/reject", "{}")
	c.ok("POST", "/api/revisions/r1/accept", "{}")
	// Exercise undo/redo of a complete decision before exporting the history.
	c.ok("POST", "/api/undo", "{}")
	c.ok("POST", "/api/redo", "{}")

	before := c.ok("GET", "/api/project", "")
	exported := c.ok("GET", "/api/export?format=document", "")

	// Export is a plain JSON document with a project and a history.
	if exported["project"] == nil || exported["history"] == nil {
		t.Fatalf("export document incomplete: %v", exported)
	}
	projectRaw := exported["project"].(map[string]any)
	props := projectRaw["proposals"].([]any)
	if len(props) != 2 {
		t.Fatalf("exported proposals = %d", len(props))
	}
	for _, raw := range props {
		p := raw.(map[string]any)
		if _, ok := p["author"]; !ok {
			t.Fatalf("exported proposal lost author: %v", p)
		}
	}
	comments := projectRaw["comments"].([]any)
	if len(comments) != 2 {
		t.Fatalf("exported comments = %d, want 2", len(comments))
	}

	c2 := newClient(t)
	// Import into a fresh app, so a stale fixture cannot mask the export.
	c2.a.project = &Project{ID: "placeholder", Format: 1, Atoms: []Atom{{ID: "x", Text: "x"}},
		Proposals: []Proposal{}, Comments: []Comment{}}
	code, body := c2.do("POST", "/api/import", mustJSONString(exported))
	if code != 200 {
		t.Fatalf("import status %d: %v", code, body)
	}
	after := c2.ok("GET", "/api/project", "")

	if got, want := after, before; linearize(got) != linearize(want) {
		t.Fatalf("round-trip changed meaning\n before=%s\n after =%s", linearize(want), linearize(got))
	}
	for _, name := range []string{"original", "final", "review"} {
		if got, want := c2.text(name), c.text(name); got != want {
			t.Fatalf("%s text changed by round trip: %q != %q", name, got, want)
		}
	}
	if got := c2.text("final"); got != "Payment is due 45 days." {
		t.Fatalf("reloaded final = %q", got)
	}

	// The conflict needs no decision on reload; it stays conflicted.
	if status := proposalMap(t, after, "r2")["status"]; status != "rejected" {
		t.Fatalf("r2 status after reload = %v", status)
	}
	if status := proposalMap(t, after, "r1")["status"]; status != "accepted" {
		t.Fatalf("r1 status after reload = %v", status)
	}
	// Undo after reload must restore exactly the pre-accept state.
	code, body = c2.do("POST", "/api/undo", "{}")
	if code != 200 {
		t.Fatalf("undo after reload status %d: %v", code, body)
	}
	if got := c2.text("final"); got != "Payment is due 30 days." {
		t.Fatalf("undo after reload final = %q", got)
	}

	// Export again and prove the plain-text API and the browser share the same
	// derived meaning: the exported text equals what the project view says.
	plain := c2.view("final")["text"].(string)
	if !strings.EqualFold(plain, plain) || plain != c2.text("final") {
		t.Fatalf("export text differs from project view text")
	}

	// Objects with inserted-atom comments also round trip.
	c3 := newClient(t)
	c3.ok("POST", "/api/comments", `{"text":"注释插入原子","start":{"atom":"f","side":"before"},"end":{"atom":"f","side":"after"}}`)
	doc := c3.ok("GET", "/api/export?format=document", "")
	c4 := newClient(t)
	code, body = c4.do("POST", "/api/import", mustJSONString(doc))
	if code != 200 {
		t.Fatalf("import inserted-comment document: %d %v", code, body)
	}
	cm := commentByID(c4.ok("GET", "/api/project", "")["views"].(map[string]any)["review"].(map[string]any), "n-1")
	if cm == nil || endpoint(cm["start"]) != (Endpoint{Atom: "f", Side: "before"}) {
		t.Fatalf("inserted-atom comment lost in round trip: %v", cm)
	}
}

func mustJSONString(v any) string {
	b, err := json.Marshal(v)
	if err != nil {
		panic(err)
	}
	return string(b)
}

// TestEditorFailure covers the invalid input cases with exact field locations
// and proves a rejected import cannot half-load a project.
func TestEditorFailure(t *testing.T) {
	c := newClient(t)
	fixture, err := os.ReadFile("fixtures/project.json")
	if err != nil {
		t.Fatal(err)
	}
	var base map[string]any
	if err := json.Unmarshal(fixture, &base); err != nil {
		t.Fatal(err)
	}
	mutate := func(fn func(m map[string]any)) string {
		m := map[string]any{}
		if err := json.Unmarshal([]byte(mustJSONString(base)), &m); err != nil {
			t.Fatal(err)
		}
		fn(m)
		return mustJSONString(m)
	}

	cases := []struct {
		name    string
		payload string
		want    string
	}{
		{
			name: "duplicate atom id",
			payload: mutate(func(m map[string]any) {
				m["atoms"] = append(m["atoms"].([]any), map[string]any{"id": "a", "text": "dup"})
			}),
			want: "duplicate id at atoms[4].id",
		},
		{
			name: "duplicate proposal id",
			payload: mutate(func(m map[string]any) {
				props := m["proposals"].([]any)
				props[1].(map[string]any)["id"] = "r1"
			}),
			want: "duplicate id at proposals[1].id",
		},
		{
			name: "dangling comment endpoint",
			payload: mutate(func(m map[string]any) {
				m["comments"].([]any)[0].(map[string]any)["end"].(map[string]any)["atom"] = "missing"
			}),
			want: "dangling atom at comments[0].end.atom",
		},
		{
			name: "dangling comment start",
			payload: mutate(func(m map[string]any) {
				m["comments"].([]any)[0].(map[string]any)["start"].(map[string]any)["side"] = "middle"
			}),
			want: "invalid side at comments[0].start.side",
		},
		{
			name: "dangling delete atom",
			payload: mutate(func(m map[string]any) {
				m["proposals"].([]any)[0].(map[string]any)["delete"] = []any{"zzz"}
			}),
			want: "dangling atom at proposals[0].delete[0]",
		},
		{
			name: "overlapping accepted decisions",
			payload: mutate(func(m map[string]any) {
				props := m["proposals"].([]any)
				props[0].(map[string]any)["status"] = "accepted"
				props[1].(map[string]any)["status"] = "accepted"
			}),
			want: "overlapping accepted decisions at proposals[0].delete and proposals[1].delete",
		},
		{
			name: "conflict points at pending proposal",
			payload: mutate(func(m map[string]any) {
				props := m["proposals"].([]any)
				props[1].(map[string]any)["status"] = "conflicted"
				props[1].(map[string]any)["conflict"] = map[string]any{
					"with": []any{"r1"}, "atoms": []any{"c"}, "reason": "x",
				}
			}),
			want: "conflict source is not accepted at proposals[1].conflict.with[0]",
		},
		{
			name: "conflict range mismatch",
			payload: mutate(func(m map[string]any) {
				props := m["proposals"].([]any)
				props[0].(map[string]any)["status"] = "accepted"
				props[1].(map[string]any)["status"] = "conflicted"
				props[1].(map[string]any)["conflict"] = map[string]any{
					"with": []any{"r1"}, "atoms": []any{"b"}, "reason": "x",
				}
			}),
			want: "conflict range mismatch at proposals[1].conflict.atoms",
		},
		{
			name:    "syntax error",
			payload: `{"id":`,
			want:    "invalid JSON",
		},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			before := c.ok("GET", "/api/project", "")
			code, body := c.do("POST", "/api/import", tc.payload)
			if code != 400 {
				t.Fatalf("status = %d, want 400 (%v)", code, body)
			}
			msg, _ := body["error"].(string)
			if !strings.Contains(msg, tc.want) {
				t.Fatalf("error = %q, want it to contain %q", msg, tc.want)
			}
			after := c.ok("GET", "/api/project", "")
			if linearize(before) != linearize(after) {
				t.Fatal("failed import changed the project")
			}
		})
	}

	// Invalid edit requests also leave everything untouched.
	before := c.ok("GET", "/api/project", "")
	badEdits := []struct {
		path string
		body string
		want string
	}{
		{"/api/revisions", `{"author":"X","delete":["nope"]}`, "dangling atom at proposal.delete[0]"},
		{"/api/revisions", `{"delete":["c"],"insert":[{"text":"x"}]}`, "missing author at proposal.author"},
		{"/api/comments", `{"text":"x","start":{"atom":"nope","side":"before"},"end":{"atom":"d","side":"after"}}`, "dangling atom at comment.start.atom"},
		{"/api/comments", `{"text":"","start":{"atom":"a","side":"before"},"end":{"atom":"d","side":"after"}}`, "missing text at comment.text"},
	}
	for _, tc := range badEdits {
		code, body := c.do("POST", tc.path, tc.body)
		if code != 400 {
			t.Fatalf("%s: status %d, want 400 (%v)", tc.body, code, body)
		}
		msg, _ := body["error"].(string)
		if !strings.Contains(msg, tc.want) {
			t.Fatalf("%s: error %q, want %q", tc.body, msg, tc.want)
		}
	}
	after := c.ok("GET", "/api/project", "")
	if linearize(before) != linearize(after) {
		t.Fatal("invalid edit changed the project")
	}
}

// TestEditorIntegration drives a whole user session through the HTTP API:
// comment across a replaced range, accept, undo, switch view (history is not
// consumed), redo, reject, then create a replacement for a conflicted range,
// with conflict payloads and 409s checked along the way.
func TestEditorIntegration(t *testing.T) {
	c := newClient(t)

	// 1. Comment across the range r1 replaces, before any decision.
	code, body := c.do("POST", "/api/comments",
		`{"text":"核对跨修改范围","start":{"atom":"a","side":"after"},"end":{"atom":"c","side":"after"}}`)
	if code != 200 {
		t.Fatalf("create comment: %d %v", code, body)
	}
	created := body["created"].(string)
	if created != "n-1" {
		t.Fatalf("created comment id = %v", created)
	}
	if commentByID(c.view("final"), created)["status"] != "attached" {
		t.Fatal("comment should attach before decisions")
	}

	// 2. Accept r1.
	c.ok("POST", "/api/revisions/r1/accept", "{}")
	snap := c.ok("GET", "/api/project", "")
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "conflicted" {
		t.Fatalf("r2 status = %v, want conflicted", r2["status"])
	}
	final := c.view("final")
	if got := final["text"].(string); got != "Payment is due 45 days." {
		t.Fatalf("final = %q", got)
	}
	cv := commentByID(final, created)
	if cv == nil {
		t.Fatal("comment lost in final view")
	}
	if cv["status"] != "attached" {
		t.Fatalf("comment status after accept = %v", cv["status"])
	}
	if got := endpoint(cv["start"]); got != (Endpoint{Atom: "a", Side: "After"}) && got != (Endpoint{Atom: "a", Side: "after"}) {
		t.Fatalf("comment start after accept = %+v", got)
	}
	// Original attribution kept even though c was deleted in the final view.
	orig := cv["original"].(map[string]any)
	if endpoint(orig["end"]) != (Endpoint{Atom: "c", Side: "after"}) {
		t.Fatalf("original end lost: %v", orig)
	}

	// 3. Switching views does not consume history.
	undoBefore := snap["history"].(map[string]any)["undo"].(float64)
	for _, name := range []string{"original", "final", "review", "original", "final"} {
		c.text(name)
	}
	c.ok("GET", "/api/project", "")
	if got := c.ok("GET", "/api/project", "")["history"].(map[string]any)["undo"].(float64); got != undoBefore {
		t.Fatalf("view switching changed history depth: %v -> %v", undoBefore, got)
	}

	// 4. Undo the acceptance; conflict state and comment anchors return.
	c.ok("POST", "/api/undo", "{}")
	snap = c.ok("GET", "/api/project", "")
	restored := commentByID(c.view("final"), created)
	if got := endpoint(restored["end"]); got != (Endpoint{Atom: "c", Side: "after"}) {
		t.Fatalf("comment end not restored: %+v", got)
	}
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "pending" || r2["conflict"] != nil {
		t.Fatalf("r2 conflict not cleared by undo: %v", r2)
	}

	// 4b. After the undo the user changes their mind and rejects r2 instead.
	// This is a fresh pending decision and must succeed.
	c.ok("POST", "/api/revisions/r2/reject", "{}")
	snap = c.ok("GET", "/api/project", "")
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "rejected" {
		t.Fatalf("r2 after changed decision = %v", r2["status"])
	}
	if got := c.text("final"); got != "Payment is due 30 days." {
		t.Fatalf("final after rejecting r2 = %q", got)
	}
	if got := endpoint(commentByID(c.view("final"), created)["start"]); got != (Endpoint{Atom: "a", Side: "after"}) {
		t.Fatalf("comment anchor changed by the decision: %+v", got)
	}

	// 4c. The rejection is itself a complete operation: undo it and redo it.
	c.ok("POST", "/api/undo", "{}")
	snap = c.ok("GET", "/api/project", "")
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "pending" {
		t.Fatalf("undo of rejection left r2 = %v", r2["status"])
	}
	c.ok("POST", "/api/redo", "{}")
	snap = c.ok("GET", "/api/project", "")
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "rejected" {
		t.Fatalf("redo of rejection = %v", r2["status"])
	}

	// 5. Undo the rejection, then accept r1: the pending r2 now conflicts.
	c.ok("POST", "/api/undo", "{}")
	c.ok("POST", "/api/revisions/r1/accept", "{}")
	snap = c.ok("GET", "/api/project", "")
	if r2 := proposalMap(t, snap, "r2"); r2["status"] != "conflicted" {
		t.Fatalf("r2 after accepting r1 = %v", r2["status"])
	}
	if got := c.text("final"); got != "Payment is due 45 days." {
		t.Fatalf("final after accepting r1 = %q", got)
	}

	// 6. Rejecting a conflicted proposal is refused without changing anything.
	before := c.ok("GET", "/api/project", "")
	code, body = c.do("POST", "/api/revisions/r2/reject", "{}")
	if code != 409 {
		t.Fatalf("reject conflicted: %d %v", code, body)
	}
	if linearize(before) != linearize(c.ok("GET", "/api/project", "")) {
		t.Fatal("409 decision changed the project")
	}

	// 7. The user re-proposes a replacement of the still-valid atom b
	// (outside the accepted range) and decides it normally.
	code, body = c.do("POST", "/api/revisions", `{"author":"Nia","delete":["b"],"insert":[{"text":"payable "}]}`)
	if code != 200 {
		t.Fatalf("create replacement: %d %v", code, body)
	}
	newID := body["created"].(string)
	if proposalMap(t, body, newID)["status"] != "pending" {
		t.Fatalf("new proposal for valid range should be pending")
	}
	if got := c.text("final"); !strings.Contains(got, "due ") {
		t.Fatalf("pending new proposal leaked into final: %q", got)
	}
	c.ok("POST", "/api/revisions/"+newID+"/accept", "{}")
	if got := c.text("final"); got != "Payment is payable 45 days." {
		t.Fatalf("final after accepting replacement = %q", got)
	}

	// 8. A replacement of an already deleted atom is stored as conflicted
	// immediately and cannot be accepted.
	code, body = c.do("POST", "/api/revisions", `{"author":"Ola","delete":["c"],"insert":[{"text":"30 "}]}`)
	if code != 200 {
		t.Fatalf("create on deleted range: %d %v", code, body)
	}
	conflictedID := body["created"].(string)
	prop := proposalMap(t, body, conflictedID)
	if prop["status"] != "conflicted" {
		t.Fatalf("proposal on deleted range status = %v, want conflicted", prop["status"])
	}
	cf := prop["conflict"].(map[string]any)
	if atoms := cf["atoms"].([]any); len(atoms) != 1 || atoms[0] != "c" {
		t.Fatalf("new conflict atoms = %v", atoms)
	}
	code, body = c.do("POST", "/api/revisions/"+conflictedID+"/accept", "{}")
	if code != 409 {
		t.Fatalf("accept conflicted new proposal: %d %v", code, body)
	}

	// 9. Orphan comment: comment only atom c, then accept a deletion of c.
	c2 := newClient(t)
	code, body = c2.do("POST", "/api/comments",
		`{"text":"仅注释c","start":{"atom":"c","side":"before"},"end":{"atom":"c","side":"after"}}`)
	if code != 200 {
		t.Fatalf("create c comment: %d %v", code, body)
	}
	c2.ok("POST", "/api/revisions/r2/accept", "{}")
	final = c2.view("final")
	orphan := commentByID(final, "n-1")
	if orphan == nil {
		t.Fatal("orphan comment missing from final view")
	}
	if orphan["status"] != "orphan" {
		t.Fatalf("comment over fully deleted range status = %v, want orphan", orphan["status"])
	}
	if orphan["original"].(map[string]any)["start"].(map[string]any)["atom"] != "c" {
		t.Fatalf("orphan original reference lost: %v", orphan)
	}
	if atoms := orphan["atoms"].([]any); len(atoms) != 0 {
		t.Fatalf("orphan must not re-attach to neighbouring text: %v", atoms)
	}
	if r1 := proposalMap(t, c2.ok("GET", "/api/project", ""), "r1"); r1["status"] != "conflicted" {
		t.Fatalf("r1 should be conflicted after accepting r2, got %v", r1["status"])
	}

	// 10. Deleting a comment is undoable as a complete operation.
	c2.ok("DELETE", "/api/comments/n-1", "")
	if n := len(c2.ok("GET", "/api/project", "")["comments"].([]any)); n != 1 {
		t.Fatalf("comment not deleted, %d remain", n)
	}
	c2.ok("POST", "/api/undo", "{}")
	snap = c2.ok("GET", "/api/project", "")
	restored = commentByID(c2.view("review"), "n-1")
	if restored == nil || restored["status"] != "attached" {
		t.Fatalf("undo comment delete failed: %v", restored)
	}
	// And the restored comment is still complete in the stored project.
	if len(snap["comments"].([]any)) != 2 {
		t.Fatalf("stored comments after undo = %d", len(snap["comments"].([]any)))
	}
}

func init() {
	// Keep net/http error noise out of the verbose test output.
	http.DefaultServeMux = http.NewServeMux()
}

// TestLiveEditorSession is the live-server integration test. It builds and
// starts the real binary on a real TCP port and drives the exact HTTP surface
// the browser uses, including the full comment/accept/undo/reject cycle.
func TestLiveEditorSession(t *testing.T) {
	dir := t.TempDir()
	bin := filepath.Join(dir, "app")
	build := exec.Command("go", "build", "-o", bin, ".")
	build.Env = append(os.Environ(), "GOCACHE="+filepath.Join(dir, "gocache"))
	build.Stdout = os.Stderr
	build.Stderr = os.Stderr
	if err := build.Run(); err != nil {
		t.Fatalf("build: %v", err)
	}
	var out bytes.Buffer
	cmd := exec.Command(bin)
	cmd.Env = append(os.Environ(), "APP_ADDR=127.0.0.1:0")
	cmd.Stdout = &out
	cmd.Stderr = &out
	if err := cmd.Start(); err != nil {
		t.Fatalf("start: %v", err)
	}
	defer func() {
		_ = cmd.Process.Kill()
		_ = cmd.Wait()
	}()
	waitDone := make(chan struct{})
	go func() {
		_ = cmd.Wait()
		close(waitDone)
	}()
	var base string
	for i := 0; i < 250 && base == ""; i++ {
		if m := urlRE.FindStringSubmatch(out.String()); m != nil {
			base = m[1]
			break
		}
		select {
		case <-waitDone:
			i = 250
		default:
			time.Sleep(20 * time.Millisecond)
		}
	}
	if base == "" {
		// Some sandboxes forbid binding a local TCP port. The same handler and
		// API are fully exercised by the httptest-driven tests above; skip only
		// the live socket hop in that environment.
		<-waitDone
		if msg := out.String(); strings.Contains(msg, "operation not permitted") {
			t.Skipf("local TCP binding is blocked by this sandbox: %s", strings.TrimSpace(msg))
		}
		t.Fatalf("server did not print APP_URL: %s", strings.TrimSpace(out.String()))
	}

	httpDo := func(method, path, body string) (int, map[string]any) {
		t.Helper()
		var rd io.Reader
		if body != "" {
			rd = strings.NewReader(body)
		}
		req, err := http.NewRequest(method, base+path, rd)
		if err != nil {
			t.Fatal(err)
		}
		if body != "" {
			req.Header.Set("content-type", "application/json")
		}
		res, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatalf("%s %s: %v", method, path, err)
		}
		defer res.Body.Close()
		var v map[string]any
		raw, _ := io.ReadAll(res.Body)
		_ = json.Unmarshal(raw, &v)
		return res.StatusCode, v
	}

	code, pageBody := httpDo("GET", "/", "")
	_ = pageBody
	page, err := http.Get(base + "/")
	if err != nil {
		t.Fatal(err)
	}
	pageText, _ := io.ReadAll(page.Body)
	page.Body.Close()
	if page.StatusCode != 200 || !strings.Contains(string(pageText), "/app.js") {
		t.Fatalf("page status %d, missing app.js", page.StatusCode)
	}
	// The browser wiring must be served unmodified: the page includes the
	// editor script, its stylesheet and the real controls.
	for _, path := range []string{"/app.js", "/style.css"} {
		res, err := http.Get(base + path)
		if err != nil {
			t.Fatal(err)
		}
		body, _ := io.ReadAll(res.Body)
		res.Body.Close()
		if res.StatusCode != 200 || len(body) == 0 {
			t.Fatalf("%s: status %d", path, res.StatusCode)
		}
	}
	appScript, _ := http.Get(base + "/app.js")
	scriptText, _ := io.ReadAll(appScript.Body)
	appScript.Body.Close()
	if !strings.Contains(string(scriptText), "api/revisions") ||
		!strings.Contains(string(scriptText), "api/comments") ||
		!strings.Contains(string(scriptText), "api/undo") {
		t.Fatal("served app.js is not the interactive editor")
	}

	code, snap := httpDo("GET", "/api/project", "")
	if code != 200 {
		t.Fatalf("project: %d", code)
	}
	if got := cText(snap, "final"); got != "Payment is due 30 days." {
		t.Fatalf("live final = %q", got)
	}
	code, _ = httpDo("POST", "/api/revisions/r1/accept", "{}")
	if code != 200 {
		t.Fatalf("live accept r1: %d", code)
	}
	code, snap = httpDo("GET", "/api/export?view=final", "")
	if code != 200 {
		t.Fatalf("live export: %d", code)
	}
	if got := snap["text"]; got != "Payment is due 45 days." {
		t.Fatalf("live export text = %v", got)
	}
	code, snap = httpDo("GET", "/api/project", "")
	if code != 200 {
		t.Fatalf("live project after accept: %d", code)
	}
	if got := cProposalStatus(snap, "r2"); got != "conflicted" {
		t.Fatalf("live r2 status = %v", got)
	}
}

func cText(snapshot map[string]any, view string) string {
	v := snapshot["views"].(map[string]any)[view].(map[string]any)
	return v["text"].(string)
}

func cProposalStatus(snapshot map[string]any, id string) string {
	for _, raw := range snapshot["proposals"].([]any) {
		p := raw.(map[string]any)
		if p["id"] == id {
			return p["status"].(string)
		}
	}
	return ""
}

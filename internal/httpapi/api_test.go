package httpapi

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"forkrelay/fixtures"
	"forkrelay/internal/model"
)

func post(t *testing.T, h http.Handler, path string, payload any) *httptest.ResponseRecorder {
	t.Helper()
	body, _ := json.Marshal(payload)
	req := httptest.NewRequest(http.MethodPost, path, bytes.NewReader(body))
	req.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

func fixtureScenario(t *testing.T, name string) model.Scenario {
	t.Helper()
	raw, err := fixtures.FS.ReadFile(name)
	if err != nil {
		t.Fatalf("read fixture %s: %v", name, err)
	}
	var sc model.Scenario
	if err := json.Unmarshal(raw, &sc); err != nil {
		t.Fatalf("parse fixture %s: %v", name, err)
	}
	return sc
}

func TestHealth(t *testing.T) {
	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/api/health", nil)
	New().ServeHTTP(rec, req)
	if rec.Code != 200 {
		t.Fatalf("status %d", rec.Code)
	}
	var body map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &body); err != nil {
		t.Fatal(err)
	}
	if body["offline"] != true {
		t.Fatalf("offline flag missing")
	}
}

func TestJSModulesServed(t *testing.T) {
	for _, name := range []string{"app.js", "render.js", "geometry.js", "state.js", "report.js", "preview.js", "api.js"} {
		rec := httptest.NewRecorder()
		req := httptest.NewRequest(http.MethodGet, "/js/"+name, nil)
		New().ServeHTTP(rec, req)
		if rec.Code != 200 {
			t.Fatalf("%s: status %d", name, rec.Code)
		}
		if ct := rec.Header().Get("Content-Type"); !strings.HasPrefix(ct, "text/javascript") {
			t.Fatalf("%s: content type %q", name, ct)
		}
	}
}

func TestIndexServesPage(t *testing.T) {
	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/", nil)
	New().ServeHTTP(rec, req)
	if rec.Code != 200 {
		t.Fatalf("status %d", rec.Code)
	}
	if ct := rec.Header().Get("Content-Type"); !strings.HasPrefix(ct, "text/html") {
		t.Fatalf("content type %q", ct)
	}
	if !strings.Contains(rec.Body.String(), "分叉接力") {
		t.Fatalf("index body missing title")
	}
}

func TestValidateReportsIssues(t *testing.T) {
	sc := fixtureScenario(t, "fair_swap.json")
	sc.Course.Edges[0].Directions = nil
	rec := post(t, New(), "/api/validate", map[string]any{"scenario": sc})
	var resp validateResponse
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if resp.OK {
		t.Fatalf("expected invalid")
	}
	if !strings.Contains(resp.Issues[0].Message, "方向") {
		t.Fatalf("unexpected issue %+v", resp.Issues[0])
	}
}

func TestRoutesEndpoint(t *testing.T) {
	sc := fixtureScenario(t, "fair_swap.json")
	rec := post(t, New(), "/api/routes", map[string]any{"scenario": sc})
	var resp routesResponse
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if !resp.OK {
		t.Fatalf("routes not ok: %+v", resp.Issues)
	}
	if len(resp.Legs) != 2 {
		t.Fatalf("want 2 legs, got %d", len(resp.Legs))
	}
	for _, leg := range resp.Legs {
		if len(leg.Routes) != 2 {
			t.Fatalf("leg %d wants 2 routes, got %d", leg.Leg.Number, len(leg.Routes))
		}
	}
}

func TestSolveFairFixture(t *testing.T) {
	sc := fixtureScenario(t, "three_teams_four_legs.json")
	rec := post(t, New(), "/api/solve", map[string]any{"scenario": sc})
	var resp solveResponse
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if !resp.OK || resp.Result == nil {
		t.Fatalf("solve failed: %+v", resp)
	}
	if resp.Result.Status != "fair" {
		t.Fatalf("want fair, got %s (%s)", resp.Result.Status, resp.Result.Reason)
	}
	if !resp.Result.Fairness.Balanced {
		t.Fatalf("not balanced")
	}
	if len(resp.Result.Teams) != 3 {
		t.Fatalf("want 3 teams, got %d", len(resp.Result.Teams))
	}
}

func TestSolveCounterexampleFixture(t *testing.T) {
	sc := fixtureScenario(t, "equal_total_unbalanced.json")
	rec := post(t, New(), "/api/solve", map[string]any{"scenario": sc})
	var resp solveResponse
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if resp.Result == nil || resp.Result.Status != "unsat" {
		t.Fatalf("want unsat, got %+v", resp.Result)
	}
	if !resp.Result.LengthCheck.EqualTotals {
		t.Fatalf("counterexample should have equal totals")
	}
	if resp.Result.LengthCheck.CountsEqual {
		t.Fatalf("counts must not be equal")
	}
	if len(resp.Result.UnbalancedEdges) == 0 {
		t.Fatalf("no unbalanced edges listed")
	}
	if len(resp.Result.Conflicts.ConflictLocks) == 0 {
		t.Fatalf("no conflict locks listed")
	}
}

func TestForbiddenFixtureReportsInvalidLock(t *testing.T) {
	sc := fixtureScenario(t, "forbidden_pair.json")
	rec := post(t, New(), "/api/solve", map[string]any{"scenario": sc})
	var resp solveResponse
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if resp.Result == nil || resp.Result.Code != "invalid-lock-route" {
		t.Fatalf("want invalid-lock-route, got %+v", resp.Result)
	}
}

func TestFixtureListing(t *testing.T) {
	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/api/fixtures", nil)
	New().ServeHTTP(rec, req)
	var body struct {
		Fixtures []struct {
			Name string `json:"name"`
			Path string `json:"path"`
		} `json:"fixtures"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &body); err != nil {
		t.Fatal(err)
	}
	if len(body.Fixtures) < 4 {
		t.Fatalf("want at least 4 fixtures, got %d", len(body.Fixtures))
	}
	for _, f := range body.Fixtures {
		if f.Name == "sample" {
			t.Fatalf("input-material sample must not be listed as a scenario")
		}
	}
}

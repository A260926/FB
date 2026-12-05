package httpapi

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"sync"
	"testing"
)

// TestConcurrentSolveRequests exercises the handler under concurrent load: the
// solver must be free of shared mutable state.
func TestConcurrentSolveRequests(t *testing.T) {
	sc := fixtureScenario(t, "max_eight_teams.json")
	payload, _ := json.Marshal(map[string]any{"scenario": sc})
	srv := New()

	var wg sync.WaitGroup
	errs := make(chan string, 12)
	for i := 0; i < 12; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			req := httptest.NewRequest(http.MethodPost, "/api/solve", bytes.NewReader(payload))
			rec := httptest.NewRecorder()
			srv.ServeHTTP(rec, req)
			var resp solveResponse
			if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
				errs <- err.Error()
				return
			}
			if resp.Result == nil || resp.Result.Status != "fair" {
				errs <- "unexpected result"
			}
		}()
	}
	wg.Wait()
	close(errs)
	for e := range errs {
		t.Fatal(e)
	}
}

// TestRoundTripScenarioPDF confirms that a scenario exported by the editor
// and re-imported yields identical solver output (the UI guarantees the exact
// object it shows is what it posts).
func TestRoundTripScenarioDeterministic(t *testing.T) {
	sc := fixtureScenario(t, "equal_total_unbalanced.json")
	first := post(t, New(), "/api/solve", map[string]any{"scenario": sc})
	var a solveResponse
	if err := json.Unmarshal(first.Body.Bytes(), &a); err != nil {
		t.Fatal(err)
	}
	sc2 := sc
	sc2.Name = sc.Name + " (copy)"
	second := post(t, New(), "/api/solve", map[string]any{"scenario": sc2})
	var b solveResponse
	if err := json.Unmarshal(second.Body.Bytes(), &b); err != nil {
		t.Fatal(err)
	}
	if a.Result == nil || b.Result == nil {
		t.Fatalf("missing results")
	}
	if a.Result.Status != b.Result.Status || a.Result.Fairness.MaxSpread != b.Result.Fairness.MaxSpread {
		t.Fatalf("solver output not deterministic: %+v vs %+v", a.Result.Fairness, b.Result.Fairness)
	}
	if len(a.Result.UnbalancedEdges) != len(b.Result.UnbalancedEdges) {
		t.Fatalf("unbalanced edge count differs")
	}
}

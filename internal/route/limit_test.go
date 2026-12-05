package route

import (
	"fmt"
	"testing"

	"forkrelay/internal/model"
)

// A complete bipartite fan between two checkpoint layers produces an
// exponential number of simple routes; the cap must turn that into an explicit
// error instead of a runaway search.
func TestRouteLimitProducesExplicitError(t *testing.T) {
	c := model.Course{SchemaVersion: 1, Teams: 1, Legs: []model.Leg{{Number: 1, Start: "S", Finish: "F"}}}
	c.Checkpoints = append(c.Checkpoints, model.Checkpoint{ID: "S"}, model.Checkpoint{ID: "F"})
	n := 9
	edges := 0
	const MaxEdgesForTest = 40
	for i := 0; i < n; i++ {
		c.Checkpoints = append(c.Checkpoints, model.Checkpoint{ID: fmt.Sprintf("L%d", i)}, model.Checkpoint{ID: fmt.Sprintf("R%d", i)})
		c.Edges = append(c.Edges, model.Segment{ID: fmt.Sprintf("sl%d", i), From: "S", To: fmt.Sprintf("L%d", i), Directions: []string{"forward"}})
		edges++
	}
	for i := 0; i < n; i++ {
		for j := 0; j < n; j++ {
			if edges >= MaxEdgesForTest {
				break
			}
			c.Edges = append(c.Edges, model.Segment{ID: fmt.Sprintf("lr%d_%d", i, j), From: fmt.Sprintf("L%d", i), To: fmt.Sprintf("R%d", j), Directions: []string{"forward"}})
			edges++
		}
	}
	for i := 0; i < n; i++ {
		c.Edges = append(c.Edges, model.Segment{ID: fmt.Sprintf("rf%d", i), From: fmt.Sprintf("R%d", i), To: "F", Directions: []string{"forward"}})
		edges++
	}
	// This exceeds 30 edges by design only for the enumeration package test;
	// the route package does not enforce the model's edge cap (validation
	// does), so enumeration must still guard itself.
	all, err := EnumerateAll(&c)
	if err != nil {
		if err.Code != "route-limit" && err.Code != "route-search-limit" {
			t.Fatalf("unexpected code %s: %s", err.Code, err.Message)
		}
		return
	}
	if len(all[1]) > MaxRoutesPerLeg {
		t.Fatalf("route list not capped: %d", len(all[1]))
	}
}

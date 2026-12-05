package route

import (
	"testing"

	"forkrelay/internal/model"
)

func TestRouteIDNoCollisionForWeirdEdgeIDs(t *testing.T) {
	c := model.Course{
		SchemaVersion: 1,
		Teams:         1,
		Legs:          []model.Leg{{Number: 1, Start: "S", Finish: "F"}},
		Checkpoints:   []model.Checkpoint{{ID: "S"}, {ID: "F"}},
		Edges: []model.Segment{
			{ID: "a>b", From: "S", To: "F", Directions: []string{"forward", "reverse"}, Length: 10},
			{ID: "a", From: "S", To: "F", Directions: []string{"forward", "reverse"}, Length: 10},
		},
	}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	seen := map[string]bool{}
	for _, r := range all[1] {
		if seen[r.ID] {
			t.Fatalf("route ID collision: %s", r.ID)
		}
		seen[r.ID] = true
	}
	// Only the forward traversal of each segment goes S->F; the reverse
	// traversal goes away from the finish and cannot form a simple route.
	if len(seen) != 2 {
		t.Fatalf("want 2 distinct forward routes, got %d: %v", len(seen), seen)
	}
}

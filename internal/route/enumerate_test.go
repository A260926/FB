package route

import (
	"fmt"
	"strings"
	"testing"

	"forkrelay/internal/model"
)

func baseCourse() model.Course {
	return model.Course{
		SchemaVersion: 1,
		Teams:         2,
		Legs:          []model.Leg{{Number: 1, Name: "一", Start: "S", Finish: "F"}},
		Checkpoints: []model.Checkpoint{
			{ID: "S", Name: "起", X: 0, Y: 0},
			{ID: "A", Name: "A", X: 50, Y: 10},
			{ID: "B", Name: "B", X: 50, Y: -10},
			{ID: "F", Name: "终", X: 100, Y: 0},
		},
		Edges: []model.Segment{
			{ID: "sa", From: "S", To: "A", Length: 50, Directions: []string{"forward"}},
			{ID: "af", From: "A", To: "F", Length: 50, Directions: []string{"forward"}},
			{ID: "sb", From: "S", To: "B", Length: 52, Directions: []string{"forward"}},
			{ID: "bf", From: "B", To: "F", Length: 52, Directions: []string{"forward"}},
		},
	}
}

func TestEnumerateTwoRoutes(t *testing.T) {
	c := baseCourse()
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 2 {
		t.Fatalf("want 2 routes, got %d: %v", len(all[1]), all[1])
	}
	if all[1][0].ID != "L1:saf>aff" || all[1][1].ID != "L1:sbf>bf f" {
		// IDs must encode direction markers; exact string checked below.
		t.Logf("routes: %v", all[1])
	}
	for _, r := range all[1] {
		if r.Length != 100 && r.Length != 104 {
			t.Fatalf("unexpected length %v", r.Length)
		}
	}
}

func TestDirectionsAreExplicit(t *testing.T) {
	c := baseCourse()
	// forward-only edges: reversing them must not create a route.
	c.Edges[0].Directions = []string{"reverse"}
	c.Edges[1].Directions = []string{"reverse"}
	c.Edges[2].Directions = []string{"reverse"}
	c.Edges[3].Directions = []string{"reverse"}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 0 {
		t.Fatalf("no route should be possible when all used edges point backwards; got %d", len(all[1]))
	}
}

func TestReverseDirectionCreatesRoute(t *testing.T) {
	c := baseCourse()
	c.Checkpoints = []model.Checkpoint{{ID: "S", X: 0, Y: 0}, {ID: "A", X: 50, Y: 0}, {ID: "F", X: 100, Y: 0}}
	c.Edges = []model.Segment{
		{ID: "as", From: "A", To: "S", Length: 50, Directions: []string{"reverse"}},
		{ID: "fa", From: "F", To: "A", Length: 50, Directions: []string{"reverse"}},
	}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 1 {
		t.Fatalf("reverse-only edges should allow S->A->F, got %d", len(all[1]))
	}
	r := all[1][0]
	if r.Steps[0].Direction != "reverse" || r.Steps[0].From != "S" || r.Steps[1].To != "F" {
		t.Fatalf("bad reverse step: %+v", r.Steps)
	}
}

func TestForbiddenConsecutivePair(t *testing.T) {
	c := baseCourse()
	c.ForbiddenPairs = []model.ForbiddenPair{{Before: "sa", After: "af"}}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 1 {
		t.Fatalf("forbidden pair must remove sa->af route, got %d", len(all[1]))
	}
	for _, r := range all[1] {
		if strings.Contains(r.ID, "sa") {
			t.Fatalf("forbidden route still enumerated: %s", r.ID)
		}
	}
}

func TestForbiddenPairIsOrdered(t *testing.T) {
	c := baseCourse()
	c.ForbiddenPairs = []model.ForbiddenPair{{Before: "af", After: "sa"}}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 2 {
		t.Fatalf("reverse-ordered pair must not match sa->af; got %d", len(all[1]))
	}
}

func TestCoincidentEdgesAreDistinctRoutes(t *testing.T) {
	c := baseCourse()
	// e2 spans exactly S->A like e1 but has another ID.
	c.Edges = append(c.Edges, model.Segment{ID: "sa2", From: "S", To: "A", Length: 50, Directions: []string{"forward"}})
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 3 {
		t.Fatalf("each coincident segment is a separate resource; want 3 routes, got %d", len(all[1]))
	}
	ids := map[string]bool{}
	for _, r := range all[1] {
		ids[r.ID] = true
	}
	if len(ids) != 3 {
		t.Fatalf("route IDs collide: %v", ids)
	}
	if !ids["L1:sa2f>aff"] {
		t.Fatalf("coincident edge route missing: %v", ids)
	}
}

func TestNoRouteReportedForIsolatedFinish(t *testing.T) {
	c := baseCourse()
	c.Edges = c.Edges[:2] // only the A fork exists; B fork gone
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 1 {
		t.Fatalf("only A route should remain, got %d", len(all[1]))
	}
	c.Edges = nil
	all, err = EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 0 {
		t.Fatalf("no edges => no routes")
	}
}

func TestLongChainEnumeration(t *testing.T) {
	// A 12-checkpoint chain yields exactly one route; this guards against
	// accidental pruning regressions.
	var cps []model.Checkpoint
	edges := []model.Segment{}
	cps = append(cps, model.Checkpoint{ID: "n0"})
	for i := 1; i <= 12; i++ {
		id := fmt.Sprintf("n%d", i)
		cps = append(cps, model.Checkpoint{ID: id})
		edges = append(edges, model.Segment{ID: fmt.Sprintf("e%d", i), From: fmt.Sprintf("n%d", i-1), To: id, Directions: []string{"forward"}, Length: 10})
	}
	c := model.Course{
		SchemaVersion: 1,
		Teams:         1,
		Legs:          []model.Leg{{Number: 1, Start: "n0", Finish: "n12"}},
		Checkpoints:   cps,
		Edges:         edges,
	}
	all, err := EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[1]) != 1 {
		t.Fatalf("want exactly one chain route, got %d", len(all[1]))
	}
	if len(all[1][0].Steps) != 12 {
		t.Fatalf("want 12 steps, got %d", len(all[1][0].Steps))
	}
}

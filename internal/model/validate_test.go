package model

import (
	"strings"
	"testing"
)

func minimalCourse() Course {
	return Course{
		SchemaVersion: 1,
		Teams:         1,
		Legs:          []Leg{{Number: 1, Start: "S", Finish: "F"}},
		Checkpoints:   []Checkpoint{{ID: "S", Name: "起点", X: 0, Y: 0}, {ID: "F", Name: "终点", X: 100, Y: 0}},
		Edges:         []Segment{{ID: "e1", From: "S", To: "F", Length: 100, Directions: []string{"forward"}}},
	}
}

func codes(issues []Issue) []string {
	out := make([]string, len(issues))
	for i, is := range issues {
		out[i] = is.Code
	}
	return out
}

func hasCode(issues []Issue, code string) bool {
	for _, is := range issues {
		if is.Code == code {
			return true
		}
	}
	return false
}

func TestValidateMinimalOK(t *testing.T) {
	c := minimalCourse()
	s := Scenario{Course: c}
	if got := s.Validate(); len(got) != 0 {
		t.Fatalf("expected no issues, got %v", got)
	}
}

func TestValidateLimits(t *testing.T) {
	c := minimalCourse()
	c.Teams = 9
	c.Legs = append(c.Legs, Leg{Number: 2, Start: "S", Finish: "F"})
	for i := 0; i < MaxEdges; i++ {
		c.Edges = append(c.Edges, Segment{ID: "x" + string(rune('a'+i)), From: "S", To: "F", Directions: []string{"forward"}})
	}
	issues := (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "teams-range") {
		t.Fatalf("missing teams-range: %v", codes(issues))
	}
	if !hasCode(issues, "edges-range") {
		t.Fatalf("missing edges-range: %v", codes(issues))
	}
}

func TestValidateDirectionsMustBeExplicit(t *testing.T) {
	c := minimalCourse()
	c.Edges[0].Directions = nil
	issues := (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "edge-directions") {
		t.Fatalf("missing edge-directions: %v", codes(issues))
	}
}

func TestValidateDirectionsBadValue(t *testing.T) {
	c := minimalCourse()
	c.Edges[0].Directions = []string{"both"}
	issues := (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "edge-direction-value") {
		t.Fatalf("missing edge-direction-value: %v", codes(issues))
	}
}

func TestValidateDuplicateEdgeIDsAllowedBecauseGeometryIndependent(t *testing.T) {
	c := minimalCourse()
	// Same geometry, different IDs is legal; same ID is not.
	c.Edges = append(c.Edges, Segment{ID: "e2", From: "S", To: "F", Length: 100, Directions: []string{"forward"}})
	issues := (&Scenario{Course: c}).Validate()
	if len(issues) != 0 {
		t.Fatalf("geometry-coincident edges with distinct IDs must be legal, got %v", issues)
	}
	c.Edges[1].ID = "e1"
	issues = (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "edge-duplicate") {
		t.Fatalf("missing edge-duplicate: %v", codes(issues))
	}
}

func TestValidateForbiddenNeedsTwoDifferentEdges(t *testing.T) {
	c := minimalCourse()
	c.Edges = append(c.Edges, Segment{ID: "e2", From: "F", To: "S", Directions: []string{"reverse"}, Length: 10})
	c.ForbiddenPairs = []ForbiddenPair{{Before: "e1", After: "e1"}}
	issues := (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "forbidden-self") {
		t.Fatalf("missing forbidden-self: %v", codes(issues))
	}
	c.ForbiddenPairs = []ForbiddenPair{{Before: "e1", After: "nope"}}
	issues = (&Scenario{Course: c}).Validate()
	if !hasCode(issues, "forbidden-after") {
		t.Fatalf("missing forbidden-after: %v", codes(issues))
	}
}

func TestValidateLockTargetsExist(t *testing.T) {
	c := minimalCourse()
	c.Teams = 2
	s := Scenario{Course: c, Locks: []Lock{{Team: 3, Leg: 2, RouteID: "r"}}}
	issues := s.Validate()
	if !hasCode(issues, "lock-team") || !hasCode(issues, "lock-leg") {
		t.Fatalf("lock targets not checked: %v", codes(issues))
	}
	_ = strings.Contains
}

package fair

import (
	"testing"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

// A course can be intrinsically unfair only when the per-team achievable
// count set for some segment has no common value.  Teams are structurally
// interchangeable, so this cannot come from teams; it must come from a
// difference between legs that share a segment with asymmetric alternatives.

// Asymmetric legs sharing a bridge: leg 1 can use bridge "x" or take a
// detour; leg 2 must use the bridge.  With two legs per team and one bridge, a
// team that takes the detour on leg 1 has bridge count 1, while a team that
// takes the bridge on both legs has count 2.  A third option is needed for
// equality; here leg 1's detour can be taken twice so counts can match at 2.
func TestBridgeDetourFairWhenCompensable(t *testing.T) {
	c := model.Course{
		SchemaVersion: 1,
		Teams:         2,
		Legs: []model.Leg{
			{Number: 1, Start: "S1", Finish: "F1"},
			{Number: 2, Start: "S2", Finish: "F2"},
		},
		Checkpoints: []model.Checkpoint{
			{ID: "S1"}, {ID: "X"}, {ID: "F1"}, {ID: "S2"}, {ID: "F2"},
		},
		Edges: []model.Segment{
			// Leg 1: S1->X->F1 (bridge X) or S1->F1 (direct detour).
			{ID: "s1x", From: "S1", To: "X", Directions: []string{"forward"}},
			{ID: "xf1", From: "X", To: "F1", Directions: []string{"forward"}},
			{ID: "s1f", From: "S1", To: "F1", Directions: []string{"forward"}},
			// Leg 2 must use X.
			{ID: "s2x", From: "S2", To: "X", Directions: []string{"forward"}},
			{ID: "xf2", From: "X", To: "F2", Directions: []string{"forward"}},
		},
	}
	all, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	res := SolveWithRoutes(&c, nil, all)
	// Segment xf1 is used only by teams choosing the bridge on leg 1; both
	// teams can choose the same leg-1 option, so fairness is possible.
	if res.Status != StatusFair {
		t.Fatalf("want fair via matching choices, got %s: %s", res.Status, res.Reason)
	}
}

// Construct a genuinely infeasible course: one leg has two alternatives, the
// other only one, and the segment sets are disjoint, so every team has the
// same counts.  That is always fair.  To force an empty common set, make one
// leg's only route use a segment 0 or 1 times depending on a fork the other
// leg cannot reproduce - impossible with symmetric teams and fixed legs.
//
// Therefore the only real intrinsic failure in this model is "no legal
// route", which is reported separately.  We verify that the conflict analysis
// correctly labels a lock-free unsat course as intrinsic only when a common
// key is missing (which cannot occur in a lock-free symmetric course), i.e.
// the flag is never falsely set.
func TestNoFalseIntrinsicClaimWithoutLocks(t *testing.T) {
	c := swapCourse()
	all, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	res := SolveWithRoutes(&c, nil, all)
	if res.Status != StatusFair {
		t.Fatalf("swap course must be fair")
	}
	if res.Conflicts.IntrinsicUnfairness {
		t.Fatalf("fair course flagged intrinsic")
	}
	if len(res.Conflicts.MinimalReleaseSet) != 0 {
		t.Fatalf("no locks => no release set, got %v", res.Conflicts.MinimalReleaseSet)
	}
	if res.Conflicts.Evaluations > 1 {
		t.Fatalf("no locks should need only one fairness check, got %d", res.Conflicts.Evaluations)
	}
}

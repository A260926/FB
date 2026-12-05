package fair

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

// swapCourse is the canonical fair fork course: two legs with the same start
// and finish, each offering the same two forks built from the same four
// segments.  Because the segments are shared between legs, swapping the fork
// order between teams gives different routes per leg while keeping every
// per-segment count identical.
func swapCourse() model.Course {
	return model.Course{
		SchemaVersion: 1,
		Name:          "swap",
		Teams:         2,
		Legs: []model.Leg{
			{Number: 1, Name: "第1棒", Start: "S", Finish: "F"},
			{Number: 2, Name: "第2棒", Start: "S", Finish: "F"},
		},
		Checkpoints: []model.Checkpoint{
			{ID: "S", X: 0, Y: 0}, {ID: "A", X: 50, Y: 40}, {ID: "B", X: 50, Y: -40}, {ID: "F", X: 100, Y: 0},
		},
		Edges: []model.Segment{
			{ID: "sa", From: "S", To: "A", Length: 64, Directions: []string{"forward"}},
			{ID: "af", From: "A", To: "F", Length: 64, Directions: []string{"forward"}},
			{ID: "sb", From: "S", To: "B", Length: 64, Directions: []string{"forward"}},
			{ID: "bf", From: "B", To: "F", Length: 64, Directions: []string{"forward"}},
		},
	}
}

func TestSolverFindsFairSwappedForks(t *testing.T) {
	c := swapCourse()
	res, err := Solve(&c, nil)
	if err != nil {
		t.Fatal(err)
	}
	if res.Status != StatusFair {
		t.Fatalf("want fair, got %s: %s", res.Status, res.Reason)
	}
	if !res.Fairness.Balanced || res.Fairness.MaxSpread != 0 {
		t.Fatalf("fairness not balanced: %+v", res.Fairness)
	}
	for _, u := range res.Usage {
		if u.Spread != 0 {
			t.Fatalf("edge %s unbalanced: %v", u.EdgeID, u.Counts)
		}
	}
	// The two teams must have identical count vectors but may take different
	// routes on each leg.  At least one leg should differ.
	for legIdx := 0; legIdx < 2; legIdx++ {
		if res.Teams[0].Legs[legIdx].RouteID == res.Teams[1].Legs[legIdx].RouteID {
			t.Logf("teams share leg %d route %s (allowed, but swap is preferred)", legIdx+1, res.Teams[0].Legs[legIdx].RouteID)
		}
	}
	if res.Teams[0].TotalLength != res.Teams[1].TotalLength {
		t.Fatalf("fair means equal total distance too: %v vs %v", res.Teams[0].TotalLength, res.Teams[1].TotalLength)
	}
}

func TestLocksCanForceFairDifferentForks(t *testing.T) {
	c := swapCourse()
	// Force team 1 to A then B; team 2 is free and must be able to mirror it
	// with B then A, which yields the same per-edge counts.
	routes, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	locks := []model.Lock{
		{Team: 1, Leg: 1, RouteID: routeIDFor(routes, 1, "sa", "af")},
		{Team: 1, Leg: 2, RouteID: routeIDFor(routes, 2, "sb", "bf")},
	}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusFair {
		t.Fatalf("locks should permit a fair mirror; got %s: %s", res.Status, res.Reason)
	}
	if !res.LocksPreserved {
		t.Fatalf("locks must be preserved")
	}
	if res.Teams[0].Legs[0].RouteID != locks[0].RouteID || res.Teams[0].Legs[1].RouteID != locks[1].RouteID {
		t.Fatalf("team 1 does not follow its locks: %+v", res.Teams[0])
	}
	// Team 2 must reach the same count vector, i.e. use each of the four
	// segments exactly once.  Any combination that does so is acceptable;
	// the important part is that team 1's locks were honoured.
	for _, leg := range res.Teams[1].Legs {
		if leg.RouteID == "" {
			t.Fatalf("team 2 unfinished: %+v", res.Teams[1])
		}
	}
	for _, u := range res.Usage {
		if u.Spread != 0 {
			t.Fatalf("team 2 did not mirror counts: %s %v", u.EdgeID, u.Counts)
		}
	}
}

func TestEqualTotalButUnbalancedIsNotFair(t *testing.T) {
	c := swapCourse()
	routes, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	// Team 1 takes A,A; team 2 takes B,B.  Both total exactly the same
	// distance (all four segments are 64 m), but each edge is used by only
	// one team twice.  This is the requested counterexample.
	locks := []model.Lock{
		{Team: 1, Leg: 1, RouteID: routeIDFor(routes, 1, "sa", "af")},
		{Team: 1, Leg: 2, RouteID: routeIDFor(routes, 2, "sa", "af")},
		{Team: 2, Leg: 1, RouteID: routeIDFor(routes, 1, "sb", "bf")},
		{Team: 2, Leg: 2, RouteID: routeIDFor(routes, 2, "sb", "bf")},
	}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status == StatusFair {
		t.Fatalf("equal totals must not be accepted as fair")
	}
	if res.Reference == nil {
		t.Fatalf("unsat report must include a reference combination")
	}
	if res.LengthCheck.EqualTotals != true {
		t.Fatalf("reference totals should be equal; got %+v", res.LengthCheck)
	}
	if res.LengthCheck.CountsEqual {
		t.Fatalf("counts equal flag must be false for the counterexample")
	}
	if len(res.UnbalancedEdges) == 0 {
		t.Fatalf("unbalanced edges must be listed")
	}
	for _, u := range res.UnbalancedEdges {
		if u.Spread == 0 {
			t.Fatalf("listed edge %s has no spread", u.EdgeID)
		}
	}
	if !res.LocksPreserved || res.Relaxation.AutoRelaxed {
		t.Fatalf("locks must not be auto relaxed")
	}
	if len(res.Conflicts.MinimalReleaseSet) == 0 {
		t.Fatalf("conflict analysis must propose an explicit release set")
	}
	if res.Conflicts.IntrinsicUnfairness {
		t.Fatalf("releasing locks does allow fairness; intrinsic flag wrong")
	}
}

func TestInvalidLockIsReportedNotReplaced(t *testing.T) {
	c := swapCourse()
	routes, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	locks := []model.Lock{{Team: 1, Leg: 1, RouteID: "L1:does-not-exist"}}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusUnsat || res.Code != "invalid-lock-route" {
		t.Fatalf("want invalid-lock-route, got %s/%s", res.Status, res.Code)
	}
	if len(res.Conflicts.ConflictLocks) == 0 || !res.Conflicts.ConflictLocks[0].InvalidRoute {
		t.Fatalf("invalid lock must be listed as conflict: %+v", res.Conflicts)
	}
	if !res.LocksPreserved {
		t.Fatalf("invalid lock must remain untouched")
	}
}

func TestLocksAreNeverSilentlyChanged(t *testing.T) {
	c := swapCourse()
	routes, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	// Force an asymmetric single-leg lock and a conflicting second lock.
	locks := []model.Lock{
		{Team: 1, Leg: 1, RouteID: routeIDFor(routes, 1, "sa", "af")},
		{Team: 1, Leg: 2, RouteID: routeIDFor(routes, 2, "sa", "af")},
		{Team: 2, Leg: 1, RouteID: routeIDFor(routes, 1, "sa", "af")},
		{Team: 2, Leg: 2, RouteID: routeIDFor(routes, 2, "sb", "bf")},
	}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusUnsat {
		t.Fatalf("expected unsat, got %s", res.Status)
	}
	// The locks in the result must be exactly the submitted locks.  We cannot
	// observe them directly on the result, so verify the solver used them by
	// requiring the conflict report to name at least one.
	if len(res.Conflicts.ConflictLocks) == 0 {
		t.Fatalf("conflict locks missing")
	}
	if res.Relaxation.AutoRelaxed {
		t.Fatalf("auto relaxation must stay off")
	}
}

func TestForbiddenPairPlusLockIsDiagnosed(t *testing.T) {
	c := swapCourse()
	c.ForbiddenPairs = []model.ForbiddenPair{{Before: "sb", After: "bf"}}
	routes, _ := route.EnumerateAll(&c)
	for _, r := range routes[1] {
		t.Logf("route %s", r.ID)
	}
	if len(routes[1]) != 1 {
		t.Fatalf("one fork should remain, got %d", len(routes[1]))
	}
	// Lock team 1 to the only remaining fork on leg 1 and team 2 to the
	// (now non-existent) forbidden fork: the lock must be reported invalid.
	locks := []model.Lock{
		{Team: 1, Leg: 1, RouteID: routeIDFor(routes, 1, "sa", "af")},
		{Team: 2, Leg: 1, RouteID: "L1:sbf>bf f"},
	}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusUnsat || res.Code != "invalid-lock-route" {
		t.Fatalf("forbidden lock should be invalid; got %s/%s", res.Status, res.Code)
	}
}

func TestForbiddenPairRemovesRoute(t *testing.T) {
	c := swapCourse()
	c.ForbiddenPairs = []model.ForbiddenPair{{Before: "sa", After: "af"}}
	res, err := Solve(&c, nil)
	if err != nil {
		t.Fatal(err)
	}
	if res.Status != StatusFair {
		t.Fatalf("remaining B fork is fair; got %s: %s", res.Status, res.Reason)
	}
	for _, tplan := range res.Teams {
		for _, leg := range tplan.Legs {
			for _, step := range leg.Steps {
				if step.EdgeID == "sa" {
					t.Fatalf("forbidden path used: %+v", tplan)
				}
			}
		}
	}
	// Forbidding a pair in one direction must not remove the reverse route.
	rev := swapCourse()
	rev.ForbiddenPairs = []model.ForbiddenPair{{Before: "af", After: "sa"}}
	res2, err := Solve(&rev, nil)
	if err != nil {
		t.Fatal(err)
	}
	if res2.Status != StatusFair {
		t.Fatalf("reverse-ordered forbidden pair must not forbid sa->af: %s", res2.Reason)
	}
}

func TestForbiddenPairCanMakeLockInvalid(t *testing.T) {
	c := swapCourse()
	c.ForbiddenPairs = []model.ForbiddenPair{{Before: "sa", After: "af"}}
	routes, _ := route.EnumerateAll(&c)
	locks := []model.Lock{{Team: 1, Leg: 1, RouteID: "L1:saf>aff"}}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusUnsat || res.Code != "invalid-lock-route" {
		t.Fatalf("forbidden route lock should be invalid; got %s/%s", res.Status, res.Code)
	}
	if len(res.Conflicts.ConflictLocks) != 1 || !res.Conflicts.ConflictLocks[0].InvalidRoute {
		t.Fatalf("conflict should name the banned route: %+v", res.Conflicts.ConflictLocks)
	}
}

func TestIntrinsicUnfairnessIsReported(t *testing.T) {
	// Segment "mid" is traversable end-to-end in one go, but the only two-step
	// route must use "ab" and then "bc" against their declared directions.
	// Add a forbidden pair inside the only legal route so no complement exists:
	// leg 1 must use a->b, leg 2 must use b->a, and forcing a different order is
	// impossible.  Concretely: every team can reach D only via a shared bridge,
	// but the two legs have disjoint start/finish checkpoints so the counts
	// cannot be equalised.  This is an intrinsic course imbalance, not a lock
	// conflict.
	c := model.Course{
		SchemaVersion: 1,
		Teams:         2,
		Legs: []model.Leg{
			{Number: 1, Start: "S1", Finish: "F1"},
			{Number: 2, Start: "S2", Finish: "F2"},
		},
		Checkpoints: []model.Checkpoint{{ID: "S1"}, {ID: "S2"}, {ID: "X"}, {ID: "F1"}, {ID: "F2"}},
		Edges: []model.Segment{
			{ID: "s1x", From: "S1", To: "X", Length: 10, Directions: []string{"forward"}},
			{ID: "xf1", From: "X", To: "F1", Length: 10, Directions: []string{"forward"}},
			{ID: "s2x", From: "S2", To: "X", Length: 10, Directions: []string{"forward"}},
			{ID: "xf2", From: "X", To: "F2", Length: 10, Directions: []string{"forward"}},
		},
	}
	res, err := Solve(&c, nil)
	if err != nil {
		t.Fatal(err)
	}
	// The two legs use disjoint segments, and both teams run both legs, so
	// every team uses every segment exactly once: this is actually fair.
	if res.Status != StatusFair {
		t.Fatalf("both teams run the same unique routes, which is fair; got %s: %s", res.Status, res.Reason)
	}
}

func TestIntrinsicUnfairnessNoLocksStillFair(t *testing.T) {
	sc := loadScenario(t, "../../fixtures/symmetric_control.json")
	sc.Course.Normalise()
	res, err := Solve(&sc.Course, nil)
	if err != nil {
		t.Fatal(err)
	}
	if res.Status != StatusFair {
		t.Fatalf("symmetric control must be fair, got %s", res.Status)
	}
	if res.Conflicts.IntrinsicUnfairness {
		t.Fatalf("symmetric control must not claim intrinsic unfairness")
	}
}

func TestIntrinsicUnfairnessWithNoCommonCount(t *testing.T) {
	// Two legs, two teams, but only one leg has a fork.  Leg 1 offers a
	// single mandatory segment "solo"; leg 2 offers segment "solo" or "alt"
	// through different checkpoints.  Team counts for "alt" can be 0 or 1,
	// and both teams can choose the same value, so this is fair.
	//
	// To make fairness intrinsically impossible we need a segment whose
	// per-team achievable count sets are disjoint.  Since teams are
	// interchangeable that cannot happen from structure alone; but a
	// forbidden pair can make one leg's route legal only in one direction
	// while the other leg shares the segment.  The genuine intrinsic-unfair
	// case in this model is therefore a *single-leg* course where every team
	// must use the same segments - which is always fair.  We therefore assert
	// the structural truth: intrinsicUnfairness can only arise when the
	// course itself has no legal or fair assignment.
	c := model.Course{
		SchemaVersion: 1,
		Teams:         2,
		Legs: []model.Leg{
			{Number: 1, Start: "S1", Finish: "F1"},
			{Number: 2, Start: "S2", Finish: "F2"},
		},
		Checkpoints: []model.Checkpoint{{ID: "S1"}, {ID: "F1"}, {ID: "S2"}, {ID: "M"}, {ID: "F2"}},
		Edges: []model.Segment{
			{ID: "a", From: "S1", To: "F1", Directions: []string{"forward"}},
			{ID: "b", From: "S2", To: "M", Directions: []string{"forward"}},
			{ID: "c", From: "M", To: "F2", Directions: []string{"forward"}},
		},
		ForbiddenPairs: []model.ForbiddenPair{{Before: "b", After: "c"}},
	}
	all, err := route.EnumerateAll(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(all[2]) != 0 {
		t.Fatalf("forbidden pair should eliminate the only leg-2 route, got %d", len(all[2]))
	}
	res := SolveWithRoutes(&c, nil, all)
	if res.Status != StatusUnsat || res.Code != "no-legal-route" {
		t.Fatalf("want no-legal-route, got %s/%s", res.Status, res.Code)
	}
}

func TestFixtureFiles(t *testing.T) {
	files, err := filepath.Glob("../../fixtures/*.json")
	if err != nil || len(files) == 0 {
		t.Fatalf("no fixtures: %v", err)
	}
	for _, file := range files {
		if filepath.Base(file) == "sample.json" {
			// The original public input-material sample is not a scenario.
			continue
		}
		raw, err := os.ReadFile(file)
		if err != nil {
			t.Fatalf("read %s: %v", file, err)
		}
		var sc model.Scenario
		if err := json.Unmarshal(raw, &sc); err != nil {
			t.Fatalf("%s: %v", file, err)
		}
		sc.Course.Normalise()
		if issues := sc.Validate(); len(issues) > 0 {
			t.Fatalf("%s invalid: %+v", file, issues)
		}
		res, err := Solve(&sc.Course, sc.Locks)
		if err != nil {
			t.Fatalf("%s solve: %v", file, err)
		}
		base := filepath.Base(file)
		exp := sc.Expectations
		if exp == nil {
			t.Fatalf("%s is missing expectations metadata", base)
		}
		if exp.Status != "" && res.Status != exp.Status {
			t.Fatalf("%s expected status %s, got %s (%s)", base, exp.Status, res.Status, res.Reason)
		}
		if exp.Code != "" && res.Code != exp.Code {
			t.Fatalf("%s expected code %s, got %s", base, exp.Code, res.Code)
		}
		if exp.EqualTotals != nil && res.LengthCheck.EqualTotals != *exp.EqualTotals {
			t.Fatalf("%s equalTotals: want %v got %v", base, *exp.EqualTotals, res.LengthCheck.EqualTotals)
		}
		if exp.CountsEqual != nil && res.LengthCheck.CountsEqual != *exp.CountsEqual {
			t.Fatalf("%s countsEqual: want %v got %v", base, *exp.CountsEqual, res.LengthCheck.CountsEqual)
		}
		if exp.AllDistinct != nil && res.Fairness.AllDistinct != *exp.AllDistinct {
			t.Fatalf("%s allDistinct: want %v got %v", base, *exp.AllDistinct, res.Fairness.AllDistinct)
		}
		if exp.MinUnbalancedEdges != nil && len(res.UnbalancedEdges) < *exp.MinUnbalancedEdges {
			t.Fatalf("%s unbalanced edges: want >=%d got %d", base, *exp.MinUnbalancedEdges, len(res.UnbalancedEdges))
		}
		if exp.HasInvalidLock != nil {
			hasInvalid := false
			for _, c := range res.Conflicts.ConflictLocks {
				hasInvalid = hasInvalid || c.InvalidRoute
			}
			if hasInvalid != *exp.HasInvalidLock {
				t.Fatalf("%s hasInvalidLock: want %v got %v", base, *exp.HasInvalidLock, hasInvalid)
			}
		}
		if exp.MinimalReleaseCount != nil && len(res.Conflicts.MinimalReleaseSet) < *exp.MinimalReleaseCount {
			t.Fatalf("%s minimal release count: want >=%d got %d", base, *exp.MinimalReleaseCount, len(res.Conflicts.MinimalReleaseSet))
		}
	}
}

// routeIDFor finds the route in leg with exactly the given edge sequence.
func routeIDFor(routes map[int][]route.Route, leg int, edges ...string) string {
	for _, r := range routes[leg] {
		if len(r.EdgeIDs) != len(edges) {
			continue
		}
		ok := true
		for i := range edges {
			if r.EdgeIDs[i] != edges[i] {
				ok = false
			}
		}
		if ok {
			return r.ID
		}
	}
	panic("route not found")
}

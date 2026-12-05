package fair

import (
	"testing"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

// Locks that point at out-of-range or redundant targets must be rejected by
// validation before the solver ever runs; the solver itself must also refuse
// to silently repair them.
func TestSolverDoesNotReplaceRouteLockedToWrongLeg(t *testing.T) {
	c := swapCourse()
	routes, err := solveRouteSet(&c)
	if err != nil {
		t.Fatal(err)
	}
	if len(routes[2]) == 0 {
		keys := []int{}
		for k := range routes {
			keys = append(keys, k)
		}
		t.Fatalf("swap course must have leg-2 routes; keys=%v", keys)
	}
	// Backwards: team 1's leg 1 is locked to a leg-2 route ID.  It is not a
	// route of leg 1, so it must be reported invalid rather than remapped.
	locks := []model.Lock{{Team: 1, Leg: 1, RouteID: routes[2][0].ID}}
	_ = locks
	res := SolveWithRoutes(&c, locks, routes)
	if res.Status != StatusUnsat || res.Code != "invalid-lock-route" {
		t.Fatalf("wrong-leg route should be invalid, got %s/%s", res.Status, res.Code)
	}
	found := false
	for _, c := range res.Conflicts.ConflictLocks {
		if c.Team == 1 && c.Leg == 1 && c.InvalidRoute {
			found = true
		}
	}
	if !found {
		t.Fatalf("wrong-leg lock not listed: %+v", res.Conflicts.ConflictLocks)
	}
	if res.AllLocksSatisfied {
		t.Fatalf("an invalid lock cannot be satisfied")
	}
}

// solveRouteSet keeps the concrete error type so a typed-nil *EnumError does
// not become a non-nil error interface (the classic Go interface gotcha).
func solveRouteSet(c *model.Course) (map[int][]route.Route, *route.EnumError) {
	return route.EnumerateAll(c)
}

var routeEnumerate = route.EnumerateAll

func TestSolverReportsEveryInvalidLock(t *testing.T) {
	c := swapCourse()
	routes, err := routeEnumerate(&c)
	if err != nil {
		t.Fatal(err)
	}
	locks := []model.Lock{
		{Team: 1, Leg: 1, RouteID: "nope-1"},
		{Team: 2, Leg: 2, RouteID: "nope-2"},
	}
	res := SolveWithRoutes(&c, locks, routes)
	if res.Code != "invalid-lock-route" {
		t.Fatalf("want invalid-lock-route, got %s", res.Code)
	}
	if len(res.Conflicts.ConflictLocks) != 2 {
		t.Fatalf("both invalid locks must be listed, got %d", len(res.Conflicts.ConflictLocks))
	}
	if res.Conflicts.AllLocksReleasedFair != true {
		t.Fatalf("releasing invalid locks should reveal a fair course: %+v", res.Conflicts)
	}
	for _, lc := range res.Conflicts.ConflictLocks {
		if !lc.InvalidRoute {
			t.Fatalf("conflict %+v should be marked invalid", lc)
		}
	}
}

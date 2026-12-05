// Command solvecheck prints a solver summary for one scenario file.  It is a
// development aid, not part of the offline editor runtime.
package main

import (
	"encoding/json"
	"fmt"
	"os"

	"forkrelay/internal/fair"
	"forkrelay/internal/model"
)

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: solvecheck scenario.json")
		os.Exit(2)
	}
	raw, err := os.ReadFile(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	var sc model.Scenario
	if err := json.Unmarshal(raw, &sc); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	sc.Course.Normalise()
	if issues := sc.Validate(); len(issues) > 0 {
		for _, is := range issues {
			fmt.Println("invalid:", is.Code, is.Message)
		}
		os.Exit(1)
	}
	res, err := fair.Solve(&sc.Course, sc.Locks)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Printf("status=%s code=%s maxSpread=%d sumSpread=%d steps=%d distinct=%d allDistinct=%v\n",
		res.Status, res.Code, res.Fairness.MaxSpread, res.Fairness.SumSpread, res.SolverSteps,
		res.Fairness.DistinctAssignments, res.Fairness.AllDistinct)
	fmt.Println(res.Reason)
	for _, t := range res.Teams {
		fmt.Printf("team %d total=%.1f\n", t.Team, t.TotalLength)
		for _, l := range t.Legs {
			fmt.Printf("  leg %d route %s %.1f m\n", l.Leg, l.RouteID, l.Length)
		}
	}
	for _, u := range res.Usage {
		fmt.Printf("edge %-4s counts=%v spread=%d\n", u.EdgeID, u.Counts, u.Spread)
	}
	for _, u := range res.UnbalancedEdges {
		fmt.Printf("unbalanced %-4s counts=%v common=%v forcedByLock=%v unavoidable=%v reason=%s\n",
			u.EdgeID, u.TeamCounts, u.CommonValues, u.ForcedByLock, u.Unavoidable, u.Reason)
	}
	if len(res.Conflicts.ConflictLocks) > 0 {
		fmt.Println("conflict locks:")
		for _, c := range res.Conflicts.ConflictLocks {
			fmt.Printf("  team %d leg %d -> %s invalid=%v individually=%v reason=%s\n", c.Team, c.Leg, c.RouteID, c.InvalidRoute, c.IndividuallyBlocking, c.Reason)
		}
	}
	fmt.Printf("minimal release set: %v\n", res.Conflicts.MinimalReleaseSet)
}

// Package fair solves the fork-combination problem.  Fairness is defined on
// per-segment cumulative usage counts: after all teams have run all legs, every
// team must have used each training segment the same number of times.  Total
// distance is reported for comparison only; it is never the fairness test.
package fair

import (
	"fmt"
	"math"
	"sort"
	"strings"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

const (
	StatusFair   = "fair"
	StatusUnfair = "unfair"
	StatusUnsat  = "unsat"
)

type RouteDetail struct {
	Leg     int          `json:"leg"`
	RouteID string       `json:"routeId"`
	Length  float64      `json:"length"`
	Steps   []route.Step `json:"steps"`
	EdgeIDs []string     `json:"edgeIds"`
}

type TeamPlan struct {
	Team        int           `json:"team"`
	Legs        []RouteDetail `json:"legs"`
	TotalLength float64       `json:"totalLength"`
	SegmentUses int           `json:"segmentUses"`
}

type ReferencePlan struct {
	Label           string     `json:"label"`
	Description     string     `json:"description"`
	AllLocksApplied bool       `json:"allLocksApplied"`
	Teams           []TeamPlan `json:"teams"`
}

type EdgeUsage struct {
	EdgeID     string   `json:"edgeId"`
	EdgeIndex  int      `json:"-"`
	From       string   `json:"from"`
	To         string   `json:"to"`
	Directions []string `json:"directions"`
	Length     float64  `json:"length"`
	Counts     []int    `json:"counts"`
	Max        int      `json:"max"`
	Min        int      `json:"min"`
	Spread     int      `json:"spread"`
	Balanced   bool     `json:"balanced"`
}

type UnbalancedEdge struct {
	EdgeID        string   `json:"edgeId"`
	From          string   `json:"from"`
	To            string   `json:"to"`
	Length        float64  `json:"length"`
	Directions    []string `json:"directions"`
	TeamCounts    []int    `json:"teamCounts"`
	AllowedValues [][]int  `json:"allowedValues"`
	CommonValues  []int    `json:"commonValues"`
	Spread        int      `json:"spread"`
	Unavoidable   bool     `json:"unavoidable"`
	ForcedByLock  bool     `json:"forcedByLock"`
	BlamedLock    bool     `json:"blamedLock"`
	Reason        string   `json:"reason"`
}

type Fairness struct {
	Criterion           string `json:"criterion"`
	Balanced            bool   `json:"balanced"`
	MaxSpread           int    `json:"maxSpread"`
	SumSpread           int    `json:"sumSpread"`
	CommonKey           string `json:"commonKey,omitempty"`
	DistinctAssignments int    `json:"distinctAssignments"`
	AllDistinct         bool   `json:"allDistinct"`
	Explanation         string `json:"explanation"`
}

type LockConflict struct {
	Team                 int      `json:"team"`
	Leg                  int      `json:"leg"`
	RouteID              string   `json:"routeId"`
	InvalidRoute         bool     `json:"invalidRoute"`
	IndividuallyBlocking bool     `json:"individuallyBlocking"`
	InMinimalReleaseSet  bool     `json:"inMinimalReleaseSet"`
	ForcedEdges          []string `json:"forcedEdges,omitempty"`
	Reason               string   `json:"reason"`
}

type ConflictReport struct {
	ConflictLocks        []LockConflict `json:"conflictLocks"`
	IndividuallyBlocking []model.Lock   `json:"individuallyBlockingLocks"`
	MinimalReleaseSet    []model.Lock   `json:"minimalReleaseSet"`
	AllLocksReleasedFair bool           `json:"allLocksReleasedFair"`
	IntrinsicUnfairness  bool           `json:"intrinsicUnfairness"`
	Note                 string         `json:"note"`
	Evaluations          int            `json:"evaluations"`
}

type Relaxation struct {
	Attempted   bool   `json:"attempted"`
	AutoRelaxed bool   `json:"autoRelaxed"`
	Note        string `json:"note"`
}

type LengthCheck struct {
	EqualTotals bool    `json:"equalTotals"`
	CountsEqual bool    `json:"countsEqual"`
	MaxTotal    float64 `json:"maxTotal"`
	MinTotal    float64 `json:"minTotal"`
	Detail      string  `json:"detail"`
}

type Result struct {
	Code              string           `json:"code"`
	Status            string           `json:"status"`
	Reason            string           `json:"reason"`
	Fairness          Fairness         `json:"fairness"`
	Teams             []TeamPlan       `json:"teams"`
	Reference         *ReferencePlan   `json:"reference,omitempty"`
	Usage             []EdgeUsage      `json:"usage"`
	UnbalancedEdges   []UnbalancedEdge `json:"unbalancedEdges"`
	LocksPreserved    bool             `json:"locksPreserved"`
	AllLocksSatisfied bool             `json:"allLocksSatisfied"`
	Conflicts         ConflictReport   `json:"conflicts"`
	Relaxation        Relaxation       `json:"relaxation"`
	LengthCheck       LengthCheck      `json:"lengthCheck"`
	SolverSteps       int              `json:"solverSteps"`
}

type solveError struct {
	Code    string
	Message string
	Team    int
	Leg     int
	RouteID string
}

func (e *solveError) Error() string { return e.Message }

func lockKey(l model.Lock) string { return fmt.Sprintf("%d/%d/%s", l.Team, l.Leg, l.RouteID) }

func sameLock(a, b model.Lock) bool { return lockKey(a) == lockKey(b) }

func lockMap(locks []model.Lock) map[int]map[int]string {
	fixed := make(map[int]map[int]string, len(locks))
	for _, l := range locks {
		if fixed[l.Team] == nil {
			fixed[l.Team] = make(map[int]string)
		}
		fixed[l.Team][l.Leg] = l.RouteID
	}
	return fixed
}

func buildTeams(c *model.Course, all map[int][]route.Route, locks []model.Lock) ([]*profileSet, *solveError) {
	fixed := lockMap(locks)
	sets := make([]*profileSet, 0, c.Teams)
	for t := 1; t <= c.Teams; t++ {
		set, err := buildProfiles(t, c.Legs, all, len(c.Edges), fixed[t])
		if err != nil {
			return nil, err
		}
		sets = append(sets, set)
	}
	return sets, nil
}

func commonKeys(sets []*profileSet) map[string]bool {
	if len(sets) == 0 {
		return map[string]bool{}
	}
	common := make(map[string]bool, len(sets[0].byKey))
	for key := range sets[0].byKey {
		common[key] = true
	}
	for _, set := range sets[1:] {
		for key := range common {
			if _, ok := set.byKey[key]; !ok {
				delete(common, key)
			}
		}
		if len(common) == 0 {
			return common
		}
	}
	return common
}

func fairUnder(c *model.Course, all map[int][]route.Route, locks []model.Lock) (bool, *solveError) {
	sets, err := buildTeams(c, all, locks)
	if err != nil {
		return false, err
	}
	return len(commonKeys(sets)) > 0, nil
}

func lockExists(all map[int][]route.Route, l model.Lock) bool {
	for _, r := range all[l.Leg] {
		if r.ID == l.RouteID {
			return true
		}
	}
	return false
}

func splitValidLocks(all map[int][]route.Route, locks []model.Lock) (valid, invalid []model.Lock) {
	for _, l := range locks {
		if lockExists(all, l) {
			valid = append(valid, l)
		} else {
			invalid = append(invalid, l)
		}
	}
	return
}

// Solve enumerates routes and solves the combination problem.  It never
// changes, drops or relaxes a lock.  When fairness is impossible the result is
// StatusUnsat and carries explicit conflict and imbalance diagnostics.
func Solve(c *model.Course, locks []model.Lock) (*Result, error) {
	all, enumErr := route.EnumerateAll(c)
	if enumErr != nil {
		return nil, enumErr
	}
	return SolveWithRoutes(c, locks, all), nil
}

// SolveWithRoutes is the testable core; it accepts pre-enumerated routes.
func SolveWithRoutes(c *model.Course, locks []model.Lock, all map[int][]route.Route) *Result {
	res := &Result{
		LocksPreserved: true,
		Fairness:       Fairness{Criterion: "per-edge-usage-counts"},
		Relaxation: Relaxation{
			Attempted:   true,
			AutoRelaxed: false,
			Note:        "求解器不会自动改动锁定项；所有锁定都原样保留。",
		},
		Conflicts: ConflictReport{},
	}
	res.SolverSteps++

	for _, leg := range c.Legs {
		if len(all[leg.Number]) == 0 {
			res.Code = "no-legal-route"
			res.Status = StatusUnsat
			res.Reason = fmt.Sprintf("第 %d 棒没有任何合法路线；请检查方向声明与禁连规则。", leg.Number)
			res.Fairness.Explanation = res.Reason
			res.Conflicts.Note = "没有可求解的路线集合，锁定项无解说明不适用。"
			return res
		}
	}

	validLocks, invalidLocks := splitValidLocks(all, locks)
	sets, buildErr := buildTeams(c, all, validLocks)
	if buildErr != nil {
		res.Code = buildErr.Code
		res.Status = StatusUnsat
		res.Reason = buildErr.Message
		res.Fairness.Explanation = buildErr.Message
		res.Conflicts.Note = "课程或锁定无法构造路线组合。"
		return res
	}
	res.Usage = emptyUsage(c, c.Teams)
	res.SolverSteps++

	common := commonKeys(sets)
	if len(common) > 0 && len(invalidLocks) == 0 {
		applyFair(res, c, all, sets, common)
		res.AllLocksSatisfied = true
		res.Conflicts.Note = "全部锁定项均被满足，无需任何冲突说明。"
		return res
	}

	res.Status = StatusUnsat
	res.Fairness.Balanced = false
	res.AllLocksSatisfied = len(invalidLocks) == 0
	if len(invalidLocks) > 0 {
		res.Code = "invalid-lock-route"
		res.Reason = "存在指向不存在或非法路线的锁定项；求解器不会替换这些锁定。"
	} else {
		res.Code = "no-fair-combination"
		res.Reason = "保留全部锁定项时不存在公平组合；锁定项未被自动修改，请查看冲突锁定与失衡路段。"
	}
	res.Fairness.Explanation = "公平判定为：每支队伍在每一个训练段上的累计使用次数必须完全相等。"

	refProfs := bestEffort(sets)
	res.Reference = &ReferencePlan{
		Label:           "最接近公平的合法组合（仍遵守全部有效锁定，但不是公平解）",
		Description:     "仅用于解释失衡，不是求解结果，也不会替换任何锁定。",
		AllLocksApplied: len(invalidLocks) == 0,
		Teams:           teamPlans(c, all, refProfs),
	}
	res.Usage = usageFromProfiles(c, c.Teams, refProfs)
	res.Fairness.MaxSpread, res.Fairness.SumSpread = spreadSummary(res.Usage)
	res.LengthCheck = lengthCheck(res.Reference.Teams)

	res.Conflicts = analyzeConflicts(c, all, locks, validLocks, invalidLocks)
	res.UnbalancedEdges = unbalancedReport(c, all, res.Usage, unbalancedInputs{
		allValid:             validLocks,
		individuallyBlocking: res.Conflicts.IndividuallyBlocking,
		releaseSet:           res.Conflicts.MinimalReleaseSet,
	})
	res.SolverSteps += res.Conflicts.Evaluations
	_ = res.Conflicts.Evaluations
	return res
}

func applyFair(res *Result, c *model.Course, all map[int][]route.Route, sets []*profileSet, common map[string]bool) {
	key, profiles := bestCommonKey(sets, common)
	res.Code = "fair"
	res.Status = StatusFair
	res.Fairness.Balanced = true
	res.Fairness.MaxSpread = 0
	res.Fairness.SumSpread = 0
	res.Fairness.CommonKey = key0(key)
	res.Fairness.Explanation = "每支队伍在每一训练段上的使用次数完全相同；因此各队总距离也必然相等。"
	res.Reason = "存在公平组合：所有训练段的队伍使用次数均相等。"
	res.Teams = teamPlans(c, all, profiles)
	res.Usage = usageFromProfiles(c, c.Teams, profiles)
	res.LengthCheck = lengthCheck(res.Teams)
	res.LengthCheck.CountsEqual = true
	res.Fairness.DistinctAssignments, res.Fairness.AllDistinct = distinctAssignmentCount(profiles, c.Teams)
	if !res.Fairness.AllDistinct {
		res.Fairness.Explanation += fmt.Sprintf(" 课程目前只提供 %d 种不同分叉组合，部分队伍必须重复同一组合；这仍是公平的，但可考虑增加平行训练段或棒次。", res.Fairness.DistinctAssignments)
		res.Reason += fmt.Sprintf("（%d 种不同组合，未达到每队各不相同）", res.Fairness.DistinctAssignments)
	}
	res.SolverSteps += 3
}

func distinctAssignmentCount(profiles []profile, teams int) (int, bool) {
	seen := map[string]bool{}
	for _, p := range profiles {
		seen[p.routeTuple] = true
	}
	n := len(seen)
	if n > teams {
		n = teams
	}
	return n, n == teams && teams > 1
}

func key0(key string) string {
	parts := make([]string, len(key))
	for i := 0; i < len(key); i++ {
		parts[i] = fmt.Sprintf("%d", key[i])
	}
	return strings.Join(parts, ",")
}

func emptyUsage(c *model.Course, teams int) []EdgeUsage {
	usage := make([]EdgeUsage, len(c.Edges))
	for i, e := range c.Edges {
		usage[i] = EdgeUsage{EdgeID: e.ID, EdgeIndex: i, From: e.From, To: e.To, Directions: append([]string(nil), e.Directions...), Length: e.Length, Counts: make([]int, teams)}
	}
	return usage
}

func usageFromProfiles(c *model.Course, teams int, profiles []profile) []EdgeUsage {
	usage := emptyUsage(c, teams)
	for t, p := range profiles {
		for e := range usage {
			usage[e].Counts[t] = int(p.counts[e])
		}
	}
	for i := range usage {
		recomputeUsage(&usage[i])
	}
	return usage
}

func recomputeUsage(u *EdgeUsage) {
	u.Max, u.Min = 0, 1<<30
	for _, c := range u.Counts {
		if c > u.Max {
			u.Max = c
		}
		if c < u.Min {
			u.Min = c
		}
	}
	u.Spread = u.Max - u.Min
	u.Balanced = u.Spread == 0
}

func spreadSummary(usage []EdgeUsage) (maxSpread, sumSpread int) {
	for _, u := range usage {
		if u.Spread > maxSpread {
			maxSpread = u.Spread
		}
		sumSpread += u.Spread
	}
	return
}

func bestCommonKey(sets []*profileSet, common map[string]bool) (string, []profile) {
	keys := make([]string, 0, len(common))
	for k := range common {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	// Among fair keys every team has the same per-edge counts and therefore
	// the same total distance, so diversity is the primary objective: prefer
	// a key for which every team has enough distinct route tuples to avoid
	// running an identical fork assignment.  Lexicographic key order is the
	// deterministic final tie-break.
	bestKey := keys[0]
	bestCapacity := -1
	for _, key := range keys {
		capacity := -1
		for _, set := range sets {
			n := len(set.byKey[key])
			if capacity < 0 || n < capacity {
				capacity = n
			}
		}
		if capacity > bestCapacity {
			bestKey, bestCapacity = key, capacity
		}
	}
	perTeam := make([]string, len(sets))
	for i := range perTeam {
		perTeam[i] = bestKey
	}
	profiles := assignDistinctMulti(sets, perTeam)
	return bestKey, profiles
}

// assignDistinctMulti picks, for each team, a route tuple with the required
// count vector for that team.  Teams should run different fork combinations
// where the course permits it, so previously used tuples are avoided; ties
// are broken by total distance and then by stable tuple order.
func assignDistinctMulti(sets []*profileSet, keys []string) []profile {
	used := map[string]bool{}
	// legRoute[t][leg] = route ID; used to prefer per-leg novely so teams do
	// not all run the same fork on the same leg when the course allows a
	// different order.
	legRoute := make([]map[int]string, len(sets))
	out := make([]profile, len(sets))
	for t, set := range sets {
		if t >= len(keys) || keys[t] == "" {
			if len(set.profiles) > 0 {
				out[t] = set.profiles[0]
			}
			continue
		}
		cands := set.byKey[keys[t]]
		if len(cands) == 0 {
			continue
		}
		chosen := -1
		chosenScore := -1
		for i, cand := range cands {
			score := 0
			if used[cand.routeTuple] {
				score += 1000
			}
			for leg, routeID := range cand.routes {
				for u := 0; u < t; u++ {
					if legRoute[u] != nil && legRoute[u][leg] == routeID {
						score++
					}
				}
			}
			if chosen < 0 || score < chosenScore ||
				(score == chosenScore && betterProfile(cand, cands[chosen])) {
				chosen = i
				chosenScore = score
			}
		}
		out[t] = cands[chosen]
		used[cands[chosen].routeTuple] = true
		legRoute[t] = cands[chosen].routes
	}
	return out
}

func teamPlans(c *model.Course, all map[int][]route.Route, profiles []profile) []TeamPlan {
	plans := make([]TeamPlan, len(profiles))
	for t, p := range profiles {
		plan := TeamPlan{Team: t + 1}
		for _, leg := range c.Legs {
			id := p.routes[leg.Number]
			var r route.Route
			for _, cand := range all[leg.Number] {
				if cand.ID == id {
					r = cand
					break
				}
			}
			plan.Legs = append(plan.Legs, RouteDetail{Leg: leg.Number, RouteID: id, Length: r.Length, Steps: r.Steps, EdgeIDs: r.EdgeIDs})
			plan.TotalLength += r.Length
			plan.SegmentUses += len(r.Steps)
		}
		plans[t] = plan
	}
	return plans
}

func lengthCheck(teams []TeamPlan) LengthCheck {
	lc := LengthCheck{}
	if len(teams) == 0 {
		return lc
	}
	lc.MaxTotal, lc.MinTotal = teams[0].TotalLength, teams[0].TotalLength
	equal := true
	for _, t := range teams {
		if t.TotalLength > lc.MaxTotal {
			lc.MaxTotal = t.TotalLength
		}
		if t.TotalLength < lc.MinTotal {
			lc.MinTotal = t.TotalLength
		}
		if math.Abs(t.TotalLength-teams[0].TotalLength) > 1e-6 {
			equal = false
		}
	}
	lc.EqualTotals = equal
	if equal {
		lc.Detail = "各队总距离相等；总距离相等不等于公平，仍须比较逐段累计使用次数。"
	} else {
		lc.Detail = fmt.Sprintf("各队总距离不等（最大 %.1f m，最小 %.1f m）。", lc.MaxTotal, lc.MinTotal)
	}
	return lc
}

// analyzeConflicts determines which locks stand in the way.  It never mutates
// the lock list.
//
//   - IndividuallyBlocking: releasing exactly this one lock restores fairness.
//   - MinimalReleaseSet: an inclusion-minimal set of locks whose release makes
//     fairness possible.  Removing any one of them is not enough; adding any
//     one released lock back makes fairness impossible again.
//
// Both lists are only candidates for the coach to confirm.  The locks in the
// actual scenario remain untouched.
func analyzeConflicts(c *model.Course, all map[int][]route.Route, locks, valid, invalid []model.Lock) ConflictReport {
	report := ConflictReport{
		Note: "求解器未自动删除或改写任何锁定；以下为需要教练确认的冲突诊断。",
	}
	allReleasedFair, err := fairUnder(c, all, nil)
	report.AllLocksReleasedFair = err == nil && allReleasedFair
	report.Evaluations++
	if !report.AllLocksReleasedFair {
		report.IntrinsicUnfairness = true
		report.MinimalReleaseSet = []model.Lock{}
		report.Note = "即使释放全部锁定项也不存在公平组合；问题来自课程可用路线本身，而不是某一条锁定。"
		if len(locks) == 0 {
			report.Note = "未设置锁定项，且课程可用路线本身不存在公平组合；不需要也不会改动任何锁定。"
		}
		return report
	}
	if len(locks) == 0 {
		report.Note = "未设置任何锁定项，且课程本身存在公平组合。"
		return report
	}

	// Only valid locks participate in the fairness search: an invalid lock
	// can never be satisfied, so keeping it in the trial would mask every
	// other conflict.  Invalid locks are named separately in the report.
	for _, l := range valid {
		ok, err := fairUnder(c, all, withoutLock(valid, l))
		report.Evaluations++
		if err == nil && ok {
			report.IndividuallyBlocking = append(report.IndividuallyBlocking, l)
		}
	}

	// The findings above are sufficient to identify the guilty locks only
	// when they are singly blocking; otherwise build an inclusion-minimal
	// release set.  Removing all *valid* locks is known to be fair (checked
	// above, invalid locks are ignored by the solver anyway).
	var release []model.Lock
	if len(report.IndividuallyBlocking) > 0 && len(invalid) == 0 {
		// By definition releasing any single one of these restores fairness,
		// so a one-element release set is already inclusion-minimal.
		release = []model.Lock{report.IndividuallyBlocking[0]}
	}
	if release == nil && len(valid) > 0 {
		pruned, evals := minimalReleaseSet(c, all, valid)
		report.Evaluations += evals
		release = pruned
	}
	release = append(release, invalid...)
	report.MinimalReleaseSet = sortedLockList(release)

	conflictKeys := map[string]bool{}
	for _, l := range report.IndividuallyBlocking {
		conflictKeys[lockKey(l)] = true
	}
	for _, l := range release {
		conflictKeys[lockKey(l)] = true
	}
	for _, l := range invalid {
		conflictKeys[lockKey(l)] = true
	}
	for _, l := range locks {
		if !conflictKeys[lockKey(l)] {
			continue
		}
		lc := LockConflict{Team: l.Team, Leg: l.Leg, RouteID: l.RouteID}
		lc.InvalidRoute = !lockExists(all, l)
		for _, x := range report.IndividuallyBlocking {
			if sameLock(x, l) {
				lc.IndividuallyBlocking = true
				break
			}
		}
		for _, x := range release {
			if sameLock(x, l) {
				lc.InMinimalReleaseSet = true
				break
			}
		}
		lc.ForcedEdges = forcedEdges(all, l)
		switch {
		case lc.InvalidRoute:
			lc.Reason = "锁定路线不存在或在该棒不合法；该锁定无法被满足。"
		case lc.IndividuallyBlocking:
			lc.Reason = "仅释放这一条锁定即可恢复公平。"
		case lc.InMinimalReleaseSet:
			lc.Reason = "属于一组最小释放候选；全部保留时无公平组合。"
		default:
			lc.Reason = "与冲突锁定共同作用。"
		}
		report.ConflictLocks = append(report.ConflictLocks, lc)
	}
	report.MinimalReleaseSet = sortedLockList(release)
	return report
}

// minimalReleaseSet finds an inclusion-minimal subset of valid locks whose
// release makes the course fair.  It starts with every lock released and
// tries to put each lock back; a lock is kept only when fairness survives
// with it.  The result is minimal in the sense that every lock it contains is
// necessary: adding any one of them back destroys fairness, and removing any
// one leaves fairness intact.
func minimalReleaseSet(c *model.Course, all map[int][]route.Route, valid []model.Lock) ([]model.Lock, int) {
	evals := 1 // all locks released is known fair by the caller
	var kept []model.Lock
	for _, l := range valid {
		trial := append(append([]model.Lock(nil), kept...), l)
		ok, err := fairUnder(c, all, trial)
		evals++
		if err == nil && ok {
			kept = trial
		}
	}
	release := make([]model.Lock, 0, len(valid))
	for _, l := range valid {
		if !containsLock(kept, l) {
			release = append(release, l)
		}
	}
	return release, evals
}

func withoutLock(locks []model.Lock, target model.Lock) []model.Lock {
	out := make([]model.Lock, 0, len(locks))
	for _, l := range locks {
		if sameLock(l, target) {
			continue
		}
		out = append(out, l)
	}
	return out
}

func containsLock(locks []model.Lock, target model.Lock) bool {
	for _, l := range locks {
		if sameLock(l, target) {
			return true
		}
	}
	return false
}

func forcedEdges(all map[int][]route.Route, l model.Lock) []string {
	for _, r := range all[l.Leg] {
		if r.ID != l.RouteID {
			continue
		}
		out := make([]string, len(r.Steps))
		for i, s := range r.Steps {
			tag := "顺"
			if s.Direction == "reverse" {
				tag = "反"
			}
			out[i] = fmt.Sprintf("%s(%s)", s.EdgeID, tag)
		}
		return out
	}
	return nil
}

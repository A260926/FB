package fair

import (
	"fmt"
	"sort"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

// unbalancedInputs supplies the lock information used to describe an
// unbalanced edge: all valid locks, the ones that block individually, and the
// minimal release candidate set.
type unbalancedInputs struct {
	allValid             []model.Lock
	individuallyBlocking []model.Lock
	releaseSet           []model.Lock
}

// edgeCapability records which per-team usage counts a course can realise for
// one segment, ignoring locks entirely.  It answers "which counts are possible
// in principle?" so an imbalance can be classified as intrinsic or caused by
// the chosen combination / locks.
type edgeCapability struct {
	allowed [][]int
	common  []int
	reason  string
}

func capabilityOf(c *model.Course, all map[int][]route.Route, edgeIndex int) edgeCapability {
	perTeam := make([][]int, c.Teams)
	for t := 1; t <= c.Teams; t++ {
		set, err := buildProfiles(t, c.Legs, all, len(c.Edges), nil)
		if err != nil {
			return edgeCapability{reason: err.Message}
		}
		perTeam[t-1] = profileValues(set)[edgeIndex]
	}
	caps := edgeCapability{allowed: perTeam}
	if len(perTeam) == 0 {
		return caps
	}
	inter := map[int]bool{}
	for _, v := range perTeam[0] {
		inter[v] = true
	}
	for _, vs := range perTeam[1:] {
		next := map[int]bool{}
		for v := range inter {
			for _, x := range vs {
				if x == v {
					next[v] = true
					break
				}
			}
		}
		inter = next
	}
	for v := range inter {
		caps.common = append(caps.common, v)
	}
	sort.Ints(caps.common)
	switch {
	case len(caps.common) == 0:
		caps.reason = "各队在该段可取得的次数范围没有交集，此段本身即使公平不可能。"
	case len(caps.common) == 1:
		caps.reason = fmt.Sprintf("该段在无锁定时唯一共同可取值是 %d", caps.common[0])
	default:
		caps.reason = fmt.Sprintf("该段在无锁定时共同可取值 %v", caps.common)
	}
	return caps
}

func routesThrough(lock model.Lock, all map[int][]route.Route, edgeID string) bool {
	for _, r := range all[lock.Leg] {
		if r.ID != lock.RouteID {
			continue
		}
		for _, id := range r.EdgeIDs {
			if id == edgeID {
				return true
			}
		}
	}
	return false
}

func anyRouteThrough(locks []model.Lock, all map[int][]route.Route, edgeID string) bool {
	for _, l := range locks {
		if routesThrough(l, all, edgeID) {
			return true
		}
	}
	return false
}

// unbalancedReport lists only the edges whose chosen team counts differ.
// Each entry states whether the difference is avoidable (a combination
// choice), forced by a compatible lock, or caused by a lock that the conflict
// analysis identifies as blocking.
func unbalancedReport(c *model.Course, all map[int][]route.Route, usage []EdgeUsage, in unbalancedInputs) []UnbalancedEdge {
	var out []UnbalancedEdge
	var capsCache []*edgeCapability
	if len(usage) > 0 {
		capsCache = make([]*edgeCapability, len(usage))
	}
	for e := range usage {
		u := usage[e]
		if u.Spread == 0 {
			continue
		}
		if capsCache[e] == nil {
			caps := capabilityOf(c, all, e)
			capsCache[e] = &caps
		}
		caps := *capsCache[e]
		entry := UnbalancedEdge{
			EdgeID:        u.EdgeID,
			From:          u.From,
			To:            u.To,
			Length:        u.Length,
			Directions:    u.Directions,
			TeamCounts:    append([]int(nil), u.Counts...),
			AllowedValues: caps.allowed,
			CommonValues:  caps.common,
			Spread:        u.Spread,
		}
		blamed := anyRouteThrough(in.releaseSet, all, u.EdgeID) ||
			anyRouteThrough(in.individuallyBlocking, all, u.EdgeID)
		locked := anyRouteThrough(in.allValid, all, u.EdgeID)
		entry.BlamedLock = blamed
		entry.ForcedByLock = locked
		switch {
		case len(caps.common) == 0:
			entry.Unavoidable = true
			entry.Reason = caps.reason
		case blamed:
			entry.Reason = fmt.Sprintf("冲突锁定路线经过该段；锁定保持不变，因此该段次数无法调整。%s。", caps.reason)
		case locked:
			entry.Reason = fmt.Sprintf("有兼容锁定路线固定了该段的使用次数；它本身不是冲突来源。%s。", caps.reason)
		case len(caps.common) == 1:
			entry.Reason = fmt.Sprintf("该段存在唯一共同可取值 %d；参考组合取到了不同值，属于组合选择层面的失衡。", caps.common[0])
		default:
			entry.Reason = fmt.Sprintf("该段存在共同可取值 %v；参考组合未统一取值，属于组合选择层面的失衡。", caps.common)
		}
		out = append(out, entry)
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Spread != out[j].Spread {
			return out[i].Spread > out[j].Spread
		}
		return out[i].EdgeID < out[j].EdgeID
	})
	return out
}

// UnbalancedEdgesFor is a convenience API for diagnostics-only callers.
func UnbalancedEdgesFor(c *model.Course, all map[int][]route.Route, locks []model.Lock) []UnbalancedEdge {
	sets, err := buildTeams(c, all, locks)
	if err != nil {
		return nil
	}
	refProfs := bestEffort(sets)
	rep := analyzeConflicts(c, all, locks, locks, nil)
	return unbalancedReport(c, all, usageFromProfiles(c, c.Teams, refProfs), unbalancedInputs{
		allValid:             locks,
		individuallyBlocking: rep.IndividuallyBlocking,
		releaseSet:           rep.MinimalReleaseSet,
	})
}

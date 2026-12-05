package fair

import (
	"fmt"
	"sort"
	"strings"

	"forkrelay/internal/model"
	"forkrelay/internal/route"
)

// maxProfilesPerTeam caps route-combination enumeration per team.  With four
// legs and the route cap this is far above any realistic course, but it keeps
// an accidentally imported pathological course from hanging the solver.
const maxProfilesPerTeam = 250000

type profile struct {
	key         string
	routeTuple  string
	counts      []uint8
	routes      map[int]string
	length      float64
	segmentUses int
}

func (p profile) clone() profile {
	return profile{
		key:         p.key,
		routeTuple:  p.routeTuple,
		counts:      append([]uint8(nil), p.counts...),
		routes:      cloneFixed(p.routes),
		length:      p.length,
		segmentUses: p.segmentUses,
	}
}

type profileSet struct {
	team     int
	profiles []profile
	byKey    map[string][]profile
	byTuple  map[string]profile
}

func countKey(counts []uint8) string {
	var b strings.Builder
	b.Grow(len(counts))
	for _, c := range counts {
		b.WriteByte(c)
	}
	return b.String()
}

// routeTuple identifies one combination of route IDs.  Two teams with the same
// tuple have exactly the same fork assignment, so tuple identity is what
// "different forks" is measured with.
func routeTuple(routes map[int]string) string {
	legs := make([]int, 0, len(routes))
	for leg := range routes {
		legs = append(legs, leg)
	}
	sort.Ints(legs)
	parts := make([]string, len(legs))
	for i, leg := range legs {
		parts[i] = fmt.Sprintf("%d=%s", leg, routes[leg])
	}
	return strings.Join(parts, ";")
}

func betterProfile(a, b profile) bool {
	if a.length != b.length {
		return a.length < b.length
	}
	return a.routeTuple < b.routeTuple
}

// buildProfiles enumerates every route combination a team can run under its
// fixed legs.  fixed maps leg number -> route ID for locked legs.
//
// Profiles are grouped by per-edge count vector (for fairness) but every
// distinct route tuple is retained, because two tuples with the same counts
// are different fork assignments and teams should be able to take different
// ones without breaking fairness.
func buildProfiles(team int, legs []model.Leg, all map[int][]route.Route, edgeCount int, fixed map[int]string) (*profileSet, *solveError) {
	options := make([][]route.Route, len(legs))
	for i, leg := range legs {
		rs := all[leg.Number]
		if len(rs) == 0 {
			return nil, &solveError{Code: "leg-no-route", Leg: leg.Number,
				Message: fmt.Sprintf("第 %d 棒没有合法路线", leg.Number)}
		}
		if want, ok := fixed[leg.Number]; ok {
			var chosen *route.Route
			for ri := range rs {
				if rs[ri].ID == want {
					chosen = &rs[ri]
					break
				}
			}
			if chosen == nil {
				return nil, &solveError{Code: "lock-route-missing", Team: team, Leg: leg.Number, RouteID: want,
					Message: fmt.Sprintf("队 %d 第 %d 棒不存在合法路线 %q（锁定项无法满足）", team, leg.Number, want)}
			}
			options[i] = []route.Route{*chosen}
		} else {
			options[i] = rs
		}
	}

	product := 1
	for _, o := range options {
		if product > maxProfilesPerTeam/len(o) {
			return nil, &solveError{Code: "route-combination-limit",
				Message: fmt.Sprintf("队 %d 的路线组合超过上限 %d", team, maxProfilesPerTeam)}
		}
		product *= len(o)
	}

	set := &profileSet{
		team:     team,
		byKey:    make(map[string][]profile, product),
		byTuple:  make(map[string]profile, product),
		profiles: make([]profile, 0, product),
	}
	indexes := make([]int, len(legs))
	for {
		counts := make([]uint8, edgeCount)
		routes := make(map[int]string, len(legs))
		length := 0.0
		uses := 0
		for li, leg := range legs {
			r := options[li][indexes[li]]
			routes[leg.Number] = r.ID
			length += r.Length
			uses += len(r.Steps)
			for _, ei := range r.EdgeIndex {
				counts[ei]++
			}
		}
		tuple := routeTuple(routes)
		if _, exists := set.byTuple[tuple]; !exists {
			p := profile{
				key:         countKey(counts),
				routeTuple:  tuple,
				counts:      counts,
				routes:      routes,
				length:      length,
				segmentUses: uses,
			}
			set.profiles = append(set.profiles, p)
			set.byTuple[tuple] = p
			set.byKey[p.key] = append(set.byKey[p.key], p)
		}

		done := false
		for li := len(legs) - 1; li >= 0; li-- {
			indexes[li]++
			if indexes[li] < len(options[li]) {
				break
			}
			indexes[li] = 0
			if li == 0 {
				done = true
			}
		}
		if done {
			break
		}
	}

	for key := range set.byKey {
		sort.Slice(set.byKey[key], func(i, j int) bool {
			return betterProfile(set.byKey[key][i], set.byKey[key][j])
		})
	}
	sort.Slice(set.profiles, func(i, j int) bool { return set.profiles[i].routeTuple < set.profiles[j].routeTuple })
	return set, nil
}

func cloneFixed(m map[int]string) map[int]string {
	out := make(map[int]string, len(m))
	for k, v := range m {
		out[k] = v
	}
	return out
}

// profileValues returns the distinct per-edge count values a team can
// realise.  Used by the imbalance report.
func profileValues(set *profileSet) [][]int {
	if set == nil {
		return nil
	}
	edgeCount := 0
	if len(set.profiles) > 0 {
		edgeCount = len(set.profiles[0].counts)
	}
	out := make([][]int, edgeCount)
	seen := make([]map[uint8]bool, edgeCount)
	for e := 0; e < edgeCount; e++ {
		seen[e] = map[uint8]bool{}
	}
	for _, p := range set.profiles {
		for e, v := range p.counts {
			seen[e][v] = true
		}
	}
	for e := 0; e < edgeCount; e++ {
		for v := 0; v <= 255; v++ {
			if seen[e][uint8(v)] {
				out[e] = append(out[e], v)
			}
		}
	}
	return out
}

func (set *profileSet) countVector(key string) []uint8 {
	if list := set.byKey[key]; len(list) > 0 {
		return list[0].counts
	}
	return nil
}

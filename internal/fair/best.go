package fair

import (
	"sort"

	"forkrelay/internal/model"
)

// bestEffort chooses, from each team's achievable count vectors, the
// combination whose final per-edge counts are as nearly equal as possible
// across teams.  It is used only for diagnostics: the chosen combination still
// honours every requested lock; it is a concrete illustration of what the
// locked course can do, not a replacement for the locks.
//
// "As nearly equal as possible" means lexicographic minimisation of
// (max per-edge spread across teams, sum of per-edge spreads), with total
// distance as the last tie-break.
func bestEffort(sets []*profileSet) []profile {
	keysPer := make([][]string, len(sets))
	for i, set := range sets {
		for key := range set.byKey {
			keysPer[i] = append(keysPer[i], key)
		}
		sort.Strings(keysPer[i])
	}
	keys, ok := searchBestKeys(sets, keysPer)
	if !ok {
		return greedyBest(sets)
	}
	return assignDistinctMulti(sets, keys)
}

// searchBestKeys performs the exhaustive product search when small enough and
// falls back to a deterministic greedy choice otherwise.
func searchBestKeys(sets []*profileSet, keysPer [][]string) ([]string, bool) {
	if len(sets) == 0 || len(keysPer[0]) == 0 {
		return nil, false
	}
	product := 1
	for _, ks := range keysPer {
		if len(ks) == 0 {
			return nil, false
		}
		if product > 4000000/len(ks) {
			return greedyKeys(sets, keysPer), true
		}
		product *= len(ks)
	}
	dims := len(sets[0].countVector(keysPer[0][0]))
	choice := make([]int, len(keysPer))
	// matrix[e][t] holds team t's usage count on edge e.
	matrix := make([][]int, dims)
	for e := range matrix {
		matrix[e] = make([]int, len(sets))
	}
	var best []string
	bestMax, bestSum, bestLen := 0, 0, 0.0
	haveBest := false
	var walk func(depth int)
	walk = func(depth int) {
		if depth == len(keysPer) {
			length := 0.0
			chosen := make([]string, len(keysPer))
			for t, ci := range choice {
				key := keysPer[t][ci]
				chosen[t] = key
				p := sets[t].byKey[key][0]
				length += p.length
				for e, v := range p.counts {
					matrix[e][t] = int(v)
				}
			}
			maxSpread, sumSpread := matrixSpread(matrix)
			if !haveBest || maxSpread < bestMax ||
				(maxSpread == bestMax && (sumSpread < bestSum ||
					(sumSpread == bestSum && length < bestLen))) {
				haveBest = true
				bestMax, bestSum, bestLen = maxSpread, sumSpread, length
				best = append([]string(nil), chosen...)
			}
			return
		}
		for i := range keysPer[depth] {
			choice[depth] = i
			walk(depth + 1)
		}
	}
	walk(0)
	return best, haveBest
}

// matrixSpread returns (max over edges of max-min, sum of max-min) for the
// per-edge per-team matrices.
func matrixSpread(matrix [][]int) (maxSpread, sumSpread int) {
	for _, row := range matrix {
		if len(row) == 0 {
			continue
		}
		lo, hi := row[0], row[0]
		for _, v := range row {
			if v < lo {
				lo = v
			}
			if v > hi {
				hi = v
			}
		}
		spread := hi - lo
		if spread > maxSpread {
			maxSpread = spread
		}
		sumSpread += spread
	}
	return maxSpread, sumSpread
}

func spreadOfCounts(counts []int) (maxSpread, sumSpread int) {
	if len(counts) == 0 {
		return 0, 0
	}
	lo, hi := counts[0], counts[0]
	for _, v := range counts {
		if v < lo {
			lo = v
		}
		if v > hi {
			hi = v
		}
	}
	for range counts {
		sumSpread += hi - lo
	}
	return hi - lo, sumSpread
}

// greedyKeys picks keys one team at a time, each minimising the current
// per-edge spread.  Deterministic and only used for pathological search sizes.
func greedyKeys(sets []*profileSet, keysPer [][]string) []string {
	dims := 0
	for _, ks := range keysPer {
		if len(ks) > 0 {
			dims = len(sets[0].countVector(ks[0]))
			break
		}
	}
	matrix := make([][]int, dims)
	for e := range matrix {
		matrix[e] = make([]int, len(sets))
		// Seed each row with the team's maximum possible count so an unfilled
		// team looks insufficient rather than free.
		for t := range matrix[e] {
			max := 0
			for _, key := range keysPer[t] {
				v := int(sets[t].byKey[key][0].counts[e])
				if v > max {
					max = v
				}
			}
			matrix[e][t] = max
		}
	}
	out := make([]string, len(sets))
	taken := make([]bool, len(sets))
	chosenCount := make([]int, len(sets))
	for round := 0; round < len(sets); round++ {
		bestTeam, bestKey := -1, ""
		bestMax, bestSum, bestLen := 0, 0, 0.0
		for t, ks := range keysPer {
			if taken[t] {
				continue
			}
			for _, key := range ks {
				prospective := cloneMatrix(matrix)
				p := sets[t].byKey[key][0]
				for e, v := range p.counts {
					prospective[e][t] = int(v)
				}
				maxSpread, sumSpread := matrixSpread(prospective)
				if bestTeam < 0 || maxSpread < bestMax ||
					(maxSpread == bestMax && (sumSpread < bestSum ||
						(sumSpread == bestSum && p.length < bestLen))) {
					bestTeam, bestKey, bestMax, bestSum, bestLen = t, key, maxSpread, sumSpread, p.length
				}
			}
		}
		if bestTeam < 0 {
			break
		}
		out[bestTeam] = bestKey
		taken[bestTeam] = true
		chosenCount[bestTeam] = 1
		for e, v := range sets[bestTeam].byKey[bestKey][0].counts {
			matrix[e][bestTeam] = int(v)
		}
	}
	_ = chosenCount
	return out
}

func cloneMatrix(m [][]int) [][]int {
	out := make([][]int, len(m))
	for i, row := range m {
		out[i] = append([]int(nil), row...)
	}
	return out
}

func greedyBest(sets []*profileSet) []profile {
	keysPer := make([][]string, len(sets))
	for i, set := range sets {
		for key := range set.byKey {
			keysPer[i] = append(keysPer[i], key)
		}
		sort.Strings(keysPer[i])
	}
	return assignDistinctMulti(sets, greedyKeys(sets, keysPer))
}

// sortedLockList returns locks in a stable order for reports.
func sortedLockList(locks []model.Lock) []model.Lock {
	out := append([]model.Lock(nil), locks...)
	sort.Slice(out, func(i, j int) bool {
		if out[i].Team != out[j].Team {
			return out[i].Team < out[j].Team
		}
		if out[i].Leg != out[j].Leg {
			return out[i].Leg < out[j].Leg
		}
		return out[i].RouteID < out[j].RouteID
	})
	return out
}

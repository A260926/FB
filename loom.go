package main

import (
	"fmt"
	"math/bits"
	"sort"
)

// 尺寸上限来自 README 契约：1..4 综框、1..4 踏板、1..12 纬次、1..24 经线。
const (
	maxShafts   = 4
	maxTreadles = 4
	maxPicks    = 12
	maxWarps    = 24
)

// TieupLock 锁定 tieup[treadle][shaft] 必须等于 Value。
type TieupLock struct {
	Treadle int `json:"treadle"`
	Shaft   int `json:"shaft"`
	Value   int `json:"value"`
}

// TreadlingLock 锁定 treadling[pick] 必须等于 Treadle。
type TreadlingLock struct {
	Pick    int `json:"pick"`
	Treadle int `json:"treadle"`
}

// Locks 是两类锁定的集合。
type Locks struct {
	Tieup     []TieupLock     `json:"tieup"`
	Treadling []TreadlingLock `json:"treadling"`
}

// Project 是一份完整织造草图。Target 元素为 nil 表示该格不约束（JSON null）。
type Project struct {
	ID        string   `json:"id"`
	Format    int      `json:"format"`
	Shafts    int      `json:"shafts"`
	Treadles  int      `json:"treadles"`
	Threading []int    `json:"threading"`
	Tieup     [][]int  `json:"tieup"`
	Treadling []int    `json:"treadling"`
	Target    [][]*int `json:"target"`
	Locks     Locks    `json:"locks"`
}

// Proposal 是求解器给出的候选，只包含可改动的两部分。
type Proposal struct {
	Tieup     [][]int `json:"tieup"`
	Treadling []int   `json:"treadling"`
}

// Solution 是 /api/solve 的返回体。不可实现时只有 Feasible/Reason/ContradictionRows。
type Solution struct {
	Feasible          bool      `json:"feasible"`
	Cost              int       `json:"cost,omitempty"`
	Proposal          *Proposal `json:"proposal,omitempty"`
	Cloth             [][]int   `json:"cloth,omitempty"`
	Reason            string    `json:"reason,omitempty"`
	ContradictionRows []int     `json:"contradictionRows,omitempty"`
}

type failInfo struct {
	reason string
	rows   []int
}

type constraint struct{ shaft, bit int }

func cloneProject(p *Project) *Project {
	cp := *p
	cp.Threading = append([]int(nil), p.Threading...)
	cp.Treadling = append([]int(nil), p.Treadling...)
	cp.Tieup = make([][]int, len(p.Tieup))
	for i := range p.Tieup {
		cp.Tieup[i] = append([]int(nil), p.Tieup[i]...)
	}
	cp.Target = make([][]*int, len(p.Target))
	for i := range p.Target {
		cp.Target[i] = make([]*int, len(p.Target[i]))
		for j := range p.Target[i] {
			if p.Target[i][j] != nil {
				v := *p.Target[i][j]
				cp.Target[i][j] = &v
			}
		}
	}
	cp.Locks.Tieup = append([]TieupLock(nil), p.Locks.Tieup...)
	cp.Locks.Treadling = append([]TreadlingLock(nil), p.Locks.Treadling...)
	return &cp
}

// computeCloth 按 cloth[pick][warp] = tieup[treadling[pick]][threading[warp]] 逐格计算。
func computeCloth(p *Project) [][]int {
	cloth := make([][]int, len(p.Treadling))
	for i, tr := range p.Treadling {
		row := make([]int, len(p.Threading))
		for w, sh := range p.Threading {
			row[w] = p.Tieup[tr][sh]
		}
		cloth[i] = row
	}
	return cloth
}

func validateLocks(l Locks, shafts, treadles, picks int) error {
	tieupSeen := map[[2]int]int{}
	for _, lk := range l.Tieup {
		if lk.Treadle < 0 || lk.Treadle >= treadles || lk.Shaft < 0 || lk.Shaft >= shafts {
			return fmt.Errorf("tieup lock index out of range: {treadle:%d,shaft:%d}", lk.Treadle, lk.Shaft)
		}
		if lk.Value != 0 && lk.Value != 1 {
			return fmt.Errorf("tieup lock value must be 0 or 1, got %d", lk.Value)
		}
		key := [2]int{lk.Treadle, lk.Shaft}
		if prev, ok := tieupSeen[key]; ok && prev != lk.Value {
			return fmt.Errorf("conflicting tieup locks at treadle %d shaft %d", lk.Treadle, lk.Shaft)
		}
		tieupSeen[key] = lk.Value
	}
	treadSeen := map[int]int{}
	for _, lk := range l.Treadling {
		if lk.Pick < 0 || lk.Pick >= picks {
			return fmt.Errorf("treadling lock pick out of range: %d", lk.Pick)
		}
		if lk.Treadle < 0 || lk.Treadle >= treadles {
			return fmt.Errorf("treadling lock treadle out of range: %d", lk.Treadle)
		}
		if prev, ok := treadSeen[lk.Pick]; ok && prev != lk.Treadle {
			return fmt.Errorf("conflicting treadling locks at pick %d", lk.Pick)
		}
		treadSeen[lk.Pick] = lk.Treadle
	}
	return nil
}

// validateProject 校验整份草图的尺寸上限、索引和 0/1/null 取值。
func validateProject(p *Project) error {
	if p.Shafts < 1 || p.Shafts > maxShafts {
		return fmt.Errorf("shafts must be in 1..%d, got %d", maxShafts, p.Shafts)
	}
	if p.Treadles < 1 || p.Treadles > maxTreadles {
		return fmt.Errorf("treadles must be in 1..%d, got %d", maxTreadles, p.Treadles)
	}
	warps := len(p.Threading)
	if warps < 1 || warps > maxWarps {
		return fmt.Errorf("warp count must be in 1..%d, got %d", maxWarps, warps)
	}
	picks := len(p.Treadling)
	if picks < 1 || picks > maxPicks {
		return fmt.Errorf("pick count must be in 1..%d, got %d", maxPicks, picks)
	}
	for w, sh := range p.Threading {
		if sh < 0 || sh >= p.Shafts {
			return fmt.Errorf("threading[%d] shaft %d out of range", w, sh)
		}
	}
	for i, tr := range p.Treadling {
		if tr < 0 || tr >= p.Treadles {
			return fmt.Errorf("treadling[%d] treadle %d out of range", i, tr)
		}
	}
	if len(p.Tieup) != p.Treadles {
		return fmt.Errorf("tieup must have %d treadle rows, got %d", p.Treadles, len(p.Tieup))
	}
	for t, row := range p.Tieup {
		if len(row) != p.Shafts {
			return fmt.Errorf("tieup[%d] must have %d shaft columns, got %d", t, p.Shafts, len(row))
		}
		for s, v := range row {
			if v != 0 && v != 1 {
				return fmt.Errorf("tieup[%d][%d] must be 0 or 1, got %d", t, s, v)
			}
		}
	}
	if len(p.Target) != picks {
		return fmt.Errorf("target must have %d pick rows, got %d", picks, len(p.Target))
	}
	for i, row := range p.Target {
		if len(row) != warps {
			return fmt.Errorf("target[%d] must have %d warp columns, got %d", i, warps, len(row))
		}
		for w, v := range row {
			if v != nil && *v != 0 && *v != 1 {
				return fmt.Errorf("target[%d][%d] must be 0, 1 or null", i, w)
			}
		}
	}
	return validateLocks(p.Locks, p.Shafts, p.Treadles, picks)
}

// validateSolveRequest 校验 target 形状与当前草图一致，以及锁定索引。
func validateSolveRequest(p *Project, target [][]*int, locks Locks) error {
	if len(target) != len(p.Treadling) {
		return fmt.Errorf("target must have %d pick rows, got %d", len(p.Treadling), len(target))
	}
	for i, row := range target {
		if len(row) != len(p.Threading) {
			return fmt.Errorf("target[%d] must have %d warp columns, got %d", i, len(p.Threading), len(row))
		}
		for w, v := range row {
			if v != nil && *v != 0 && *v != 1 {
				return fmt.Errorf("target[%d][%d] must be 0, 1 or null", i, w)
			}
		}
	}
	return validateLocks(locks, p.Shafts, p.Treadles, len(p.Treadling))
}

// validateProposal 校验 apply 的候选与当前草图尺寸一致；threading 与尺寸不允许改动。
func validateProposal(p *Project, prop *Proposal) error {
	if len(prop.Tieup) != p.Treadles {
		return fmt.Errorf("proposal tieup must have %d rows, got %d", p.Treadles, len(prop.Tieup))
	}
	for t, row := range prop.Tieup {
		if len(row) != p.Shafts {
			return fmt.Errorf("proposal tieup[%d] must have %d columns, got %d", t, p.Shafts, len(row))
		}
		for s, v := range row {
			if v != 0 && v != 1 {
				return fmt.Errorf("proposal tieup[%d][%d] must be 0 or 1", t, s)
			}
		}
	}
	if len(prop.Treadling) != len(p.Treadling) {
		return fmt.Errorf("proposal treadling must have %d picks, got %d", len(p.Treadling), len(prop.Treadling))
	}
	for i, tr := range prop.Treadling {
		if tr < 0 || tr >= p.Treadles {
			return fmt.Errorf("proposal treadling[%d] treadle %d out of range", i, tr)
		}
	}
	return nil
}

// encodeTieup 把踏盘按“踏板优先、综框次之”的位串编码为整数，
// 位串第 0 位是最高有效位，因此整数从小到大即字典序（0 先于 1）。
func encodeTieup(tieup [][]int, treadles, shafts int) int {
	n := treadles * shafts
	code := 0
	for t := 0; t < treadles; t++ {
		for s := 0; s < shafts; s++ {
			if tieup[t][s] == 1 {
				code |= 1 << (n - 1 - (t*shafts + s))
			}
		}
	}
	return code
}

func decodeTieup(code, treadles, shafts int) [][]int {
	n := treadles * shafts
	tieup := make([][]int, treadles)
	for t := 0; t < treadles; t++ {
		tieup[t] = make([]int, shafts)
		for s := 0; s < shafts; s++ {
			if code&(1<<(n-1-(t*shafts+s))) != 0 {
				tieup[t][s] = 1
			}
		}
	}
	return tieup
}

// solve 在固定 threading 与尺寸下穷举共享踏盘与逐纬踏板，返回全局最小代价候选。
// 踏盘最多 4x4=16 位（65536 种），给定踏盘后每个纬次的踏板选择相互独立，
// 因此不需要 T^P 级联合穷举也能保证全局性：踏盘是所有纬次共享的，枚举覆盖它。
func solve(p *Project, target [][]*int, locks Locks) (*Solution, *failInfo) {
	shafts, treadles := p.Shafts, p.Treadles
	picks, warps := len(p.Treadling), len(p.Threading)

	// 1. 把每个纬次的目标压成 (综框 -> 要求位) 的约束，并检查同综框矛盾。
	pickReq := make([][]constraint, picks)
	badRows := map[int]bool{}
	badDetail := ""
	for i := 0; i < picks; i++ {
		req := map[int]int{}
		for w := 0; w < warps; w++ {
			v := target[i][w]
			if v == nil {
				continue
			}
			sh := p.Threading[w]
			if got, ok := req[sh]; ok && got != *v {
				if !badRows[i] {
					badRows[i] = true
					other := -1
					for ow := 0; ow < w; ow++ {
						if target[i][ow] != nil && p.Threading[ow] == sh {
							other = ow
							break
						}
					}
					badDetail = fmt.Sprintf(
						"infeasible: warp %d and %d share shaft %d but demand opposite bits",
						other, w, sh)
				}
			} else {
				req[sh] = *v
			}
		}
		shs := make([]int, 0, len(req))
		for sh := range req {
			shs = append(shs, sh)
		}
		sort.Ints(shs)
		for _, sh := range shs {
			pickReq[i] = append(pickReq[i], constraint{sh, req[sh]})
		}
	}
	if len(badRows) > 0 {
		rows := sortedRows(badRows)
		return nil, &failInfo{reason: badDetail, rows: rows}
	}

	// 2. 踏盘锁定转成位掩码，便于 O(1) 过滤枚举值。
	n := treadles * shafts
	lockMask, lockValues := 0, 0
	for _, lk := range locks.Tieup {
		bit := 1 << (n - 1 - (lk.Treadle*shafts + lk.Shaft))
		lockMask |= bit
		if lk.Value == 1 {
			lockValues |= bit
		}
	}
	treadleLocked := map[int]int{}
	for _, lk := range locks.Treadling {
		treadleLocked[lk.Pick] = lk.Treadle
	}

	currentCode := encodeTieup(p.Tieup, treadles, shafts)
	bestCost := n + picks + 1
	var bestTieup [][]int
	var bestTreadling []int

	// 3. 按位串字典序枚举所有踏盘；同代价时先遇到的即字典序最小候选。
	for code := 0; code < (1 << n); code++ {
		if code&lockMask != lockValues {
			continue
		}
		tieup := decodeTieup(code, treadles, shafts)
		tieCost := bits.OnesCount(uint(code ^ currentCode))
		treadling := make([]int, picks)
		total := tieCost
		dead := false
		for i := 0; i < picks; i++ {
			low, high := 0, treadles-1
			if lt, ok := treadleLocked[i]; ok {
				low, high = lt, lt
			}
			choice := -1
			choiceCost := 2
			for k := low; k <= high; k++ {
				if !rowSatisfied(pickReq[i], tieup[k]) {
					continue
				}
				c := 0
				if k != p.Treadling[i] {
					c = 1
				}
				// 最小纬次代价优先，其次最小踏板号 -> 该踏盘下字典序最小 treadling。
				if c < choiceCost || (c == choiceCost && k < choice) {
					choiceCost, choice = c, k
				}
			}
			if choice < 0 {
				dead = true
				break
			}
			treadling[i] = choice
			total += choiceCost
			if total >= bestCost {
				// 代价已不可能更优，提前剪掉该踏盘。
				dead = true
				break
			}
		}
		if dead {
			continue
		}
		bestCost = total
		bestTieup = tieup
		bestTreadling = append([]int(nil), treadling...)
	}

	if bestTieup == nil {
		return nil, diagnose(p, pickReq, locks, treadleLocked)
	}

	prop := &Proposal{Tieup: bestTieup, Treadling: bestTreadling}
	candidate := cloneProject(p)
	candidate.Tieup = prop.Tieup
	candidate.Treadling = prop.Treadling
	return &Solution{
		Feasible: true,
		Cost:     bestCost,
		Proposal: prop,
		Cloth:    computeCloth(candidate),
	}, nil
}

func rowSatisfied(reqs []constraint, tieupRow []int) bool {
	for _, c := range reqs {
		if tieupRow[c.shaft] != c.bit {
			return false
		}
	}
	return true
}

func sortedRows(m map[int]bool) []int {
	rows := make([]int, 0, len(m))
	for r := range m {
		rows = append(rows, r)
	}
	sort.Ints(rows)
	return rows
}

// diagnose 在穷举失败后给出可复查原因：逐纬次判断在踏盘锁定下是否还有潜在踏板，
// 并标出全部受影响纬次；单踏板共享冲突等联合不可行也列出相关纬次。
func diagnose(p *Project, pickReq [][]constraint, locks Locks, treadleLocked map[int]int) *failInfo {
	tieupLock := map[[2]int]int{}
	for _, lk := range locks.Tieup {
		tieupLock[[2]int{lk.Treadle, lk.Shaft}] = lk.Value
	}
	blocked := map[int]bool{}
	for i, reqs := range pickReq {
		low, high := 0, p.Treadles-1
		if lt, ok := treadleLocked[i]; ok {
			low, high = lt, lt
		}
		potential := false
		for k := low; k <= high; k++ {
			ok := true
			for _, c := range reqs {
				if v, locked := tieupLock[[2]int{k, c.shaft}]; locked && v != c.bit {
					ok = false
					break
				}
			}
			if ok {
				potential = true
				break
			}
		}
		if !potential {
			blocked[i] = true
		}
	}
	if len(blocked) > 0 {
		first := sortedRows(blocked)[0]
		reason := fmt.Sprintf("infeasible: pick %d cannot be satisfied under the locks", first)
		for _, c := range pickReq[first] {
			allBlocked := true
			low, high := 0, p.Treadles-1
			if lt, ok := treadleLocked[first]; ok {
				low, high = lt, lt
			}
			for k := low; k <= high; k++ {
				v, locked := tieupLock[[2]int{k, c.shaft}]
				if !locked || v == c.bit {
					allBlocked = false
					break
				}
			}
			if allBlocked {
				if c.bit == 1 {
					reason = fmt.Sprintf("infeasible: no treadle raises shaft %d", c.shaft)
				} else {
					reason = fmt.Sprintf("infeasible: no treadle lowers shaft %d", c.shaft)
				}
				break
			}
		}
		return &failInfo{reason: reason, rows: sortedRows(blocked)}
	}

	// 每个纬次单独看都可行，但共享踏盘（尤其只有一个踏板时）无法同时满足。
	all := map[int]bool{}
	for i, reqs := range pickReq {
		if len(reqs) > 0 {
			all[i] = true
		}
	}
	return &failInfo{
		reason: "infeasible: the shared tieup cannot satisfy all constrained picks at once",
		rows:   sortedRows(all),
	}
}

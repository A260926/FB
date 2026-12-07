package main

import (
	"fmt"
	"testing"
	"time"
)

// TestMaxDimensionsStress 在 4 综框 4 踏板 12 纬次 24 经线的上限下运行求解，
// 确保穷举规模可控、不会以超时伪装无解，并校验候选逐格满足目标与锁定。
func TestMaxDimensionsStress(t *testing.T) {
	p := &Project{
		ID: "max", Format: 1, Shafts: 4, Treadles: 4,
		Threading: make([]int, maxWarps),
		Tieup: [][]int{
			{1, 0, 0, 0},
			{0, 1, 0, 0},
			{0, 0, 1, 0},
			{0, 0, 0, 1},
		},
		Treadling: make([]int, maxPicks),
		Target:    make([][]*int, maxPicks),
		Locks: Locks{
			Tieup:     []TieupLock{{3, 3, 1}},
			Treadling: []TreadlingLock{{0, 0}},
		},
	}
	for w := range p.Threading {
		p.Threading[w] = w % maxShafts
	}
	for i := range p.Treadling {
		p.Treadling[i] = i % maxTreadles
	}
	// 目标取当前成布的逐格取反：同一纬次同综框的格仍保持一致（可行），
	// 但与现状处处不同，强制求解器真正改动；全部格都有约束（无 null）。
	base := computeCloth(p)
	for i := 0; i < maxPicks; i++ {
		p.Target[i] = make([]*int, maxWarps)
		for w := 0; w < maxWarps; w++ {
			v := 1 - base[i][w]
			p.Target[i][w] = &v
		}
	}
	mustProject(t, p)

	start := time.Now()
	sol, fail := solve(p, p.Target, p.Locks)
	elapsed := time.Since(start)
	if elapsed > 2*time.Second {
		t.Fatalf("max-dimension solve took %s, must not rely on timeout behavior", elapsed)
	}
	if fail != nil {
		t.Fatalf("max-dimension case unexpectedly infeasible: %s rows %v", fail.reason, fail.rows)
	}
	if sol.Cost < 0 || sol.Cost > maxTreadles*maxShafts+maxPicks {
		t.Fatalf("implausible cost %d", sol.Cost)
	}
	cand := cloneProject(p)
	cand.Tieup, cand.Treadling = sol.Proposal.Tieup, sol.Proposal.Treadling
	cloth := computeCloth(cand)
	if fmt.Sprint(cloth) != fmt.Sprint(sol.Cloth) {
		t.Fatal("returned cloth does not match recomputation")
	}
	for i, row := range p.Target {
		for w, v := range row {
			if v != nil && cloth[i][w] != *v {
				t.Fatalf("cloth[%d][%d]=%d violates target %d", i, w, cloth[i][w], *v)
			}
		}
	}
	if sol.Proposal.Tieup[3][3] != 1 || sol.Proposal.Treadling[0] != 0 {
		t.Fatal("max-dimension proposal violates locks")
	}

	// 穷举规模上限：2^16 个踏盘，必须全部覆盖到（通过全 1 目标可解性间接保证枚举未截断）。
	allOnes := make([][]*int, maxPicks)
	for i := range allOnes {
		allOnes[i] = make([]*int, maxWarps)
		one := 1
		for w := range allOnes[i] {
			allOnes[i][w] = &one
		}
	}
	sol2, fail2 := solve(p, allOnes, Locks{})
	if fail2 != nil {
		t.Fatalf("all-warp-up target should be feasible: %s", fail2.reason)
	}
	for i, row := range sol2.Cloth {
		for w, b := range row {
			if b != 1 {
				t.Fatalf("all-warp-up cloth[%d][%d]=%d", i, w, b)
			}
		}
	}
}

// TestSharedTieupJointInfeasible：无锁定、也无同综框矛盾，但只有一个踏板时
// 两个纬次对踏盘的要求互斥，联合不可行，必须给出原因和受影响纬次而非近似候选。
func TestSharedTieupJointInfeasible(t *testing.T) {
	p := &Project{
		ID: "joint", Format: 1, Shafts: 2, Treadles: 1,
		Threading: []int{0, 1},
		Tieup:     [][]int{{0, 0}},
		Treadling: []int{0, 0},
		Target: [][]*int{
			{intPtr(1), intPtr(0)},
			{intPtr(0), intPtr(1)},
		},
		Locks: Locks{},
	}
	mustProject(t, p)
	sol, fail := solve(p, p.Target, Locks{})
	if sol != nil {
		t.Fatal("joint-infeasible case must not return a proposal")
	}
	if fail == nil || len(fail.rows) != 2 || fail.rows[0] != 0 || fail.rows[1] != 1 {
		t.Fatalf("joint failure info = %+v", fail)
	}
}

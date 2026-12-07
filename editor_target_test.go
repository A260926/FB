package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"math/rand"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

// ---------- 测试辅助 ----------

func intPtr(v int) *int { return &v }

func mustProject(t *testing.T, p *Project) *Project {
	t.Helper()
	if err := validateProject(p); err != nil {
		t.Fatalf("project should be valid: %v", err)
	}
	return p
}

func baseFixture(t *testing.T) *Project {
	t.Helper()
	p := loadInitialProject()
	if p.ID != "loom-demo" {
		t.Fatalf("unexpected embedded fixture id %q", p.ID)
	}
	return cloneProject(p)
}

func postJSON(t *testing.T, h http.Handler, path string, body any) *httptest.ResponseRecorder {
	t.Helper()
	b, err := json.Marshal(body)
	if err != nil {
		t.Fatal(err)
	}
	r := httptest.NewRequest("POST", path, bytes.NewReader(b))
	r.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, r)
	return rec
}

func decodeSolution(t *testing.T, rec *httptest.ResponseRecorder) Solution {
	t.Helper()
	var s Solution
	if err := json.Unmarshal(rec.Body.Bytes(), &s); err != nil {
		t.Fatalf("decode solution: %v body=%s", err, rec.Body.String())
	}
	return s
}

// bruteForceReference 是独立于生产求解器的朴素联合穷举参照：
// 遍历所有踏盘矩阵与所有逐纬踏板组合（仅用于小尺寸），按 README 的
// 位串字典序 + treadling 数字数组字典序选全局最小代价，不共享生产代码路径。
type refResult struct {
	cost      int
	tieup     [][]int
	treadling []int
}

func bruteForceReference(p *Project, target [][]*int, locks Locks) *refResult {
	shafts, treadles := p.Shafts, p.Treadles
	picks, warps := len(p.Treadling), len(p.Threading)
	n := treadles * shafts

	tieupOK := func(tieup [][]int) bool {
		for _, lk := range locks.Tieup {
			if tieup[lk.Treadle][lk.Shaft] != lk.Value {
				return false
			}
		}
		return true
	}
	rowOK := func(i int, tieup [][]int, treadling []int) bool {
		k := treadling[i]
		for w := 0; w < warps; w++ {
			v := target[i][w]
			if v == nil {
				continue
			}
			if tieup[k][p.Threading[w]] != *v {
				return false
			}
		}
		return true
	}

	var best *refResult
	curCode := encodeTieup(p.Tieup, treadles, shafts)

	for code := 0; code < (1 << n); code++ {
		tieup := decodeTieup(code, treadles, shafts)
		if !tieupOK(tieup) {
			continue
		}
		tieCost := popCount(code ^ curCode)

		// 递归枚举 T^P 种 treadling，小尺寸下可控。
		treadling := make([]int, picks)
		var walk func(i, cost int)
		walk = func(i, cost int) {
			if best != nil && cost >= best.cost {
				return
			}
			if i == picks {
				if best == nil || cost < best.cost {
					cp := make([][]int, len(tieup))
					for r := range tieup {
						cp[r] = append([]int(nil), tieup[r]...)
					}
					best = &refResult{cost, cp, append([]int(nil), treadling...)}
				}
				return
			}
			locked := -1
			for _, lk := range locks.Treadling {
				if lk.Pick == i {
					locked = lk.Treadle
				}
			}
			for k := 0; k < treadles; k++ {
				if locked >= 0 && k != locked {
					continue
				}
				treadling[i] = k
				c := cost
				if k != p.Treadling[i] {
					c++
				}
				if rowOK(i, tieup, treadling) {
					walk(i+1, c)
				}
			}
		}
		walk(0, tieCost)
	}
	return best
}

func popCount(x int) int {
	c := 0
	for x != 0 {
		x &= x - 1
		c++
	}
	return c
}

// jsonEqual 做与指针地址无关的结构化比较（target 含 *int，不能用 fmt.Sprint）。
func jsonEqual(a, b any) bool {
	ba, err1 := json.Marshal(a)
	bb, err2 := json.Marshal(b)
	return err1 == nil && err2 == nil && bytes.Equal(ba, bb)
}

func randomProject(t *testing.T, rng *rand.Rand) (*Project, [][]*int, Locks) {
	shafts := 1 + rng.Intn(2)
	treadles := 1 + rng.Intn(2)
	warps := 1 + rng.Intn(3)
	picks := 1 + rng.Intn(3)
	threading := make([]int, warps)
	for w := range threading {
		threading[w] = rng.Intn(shafts)
	}
	tieup := make([][]int, treadles)
	for t := range tieup {
		tieup[t] = make([]int, shafts)
		for s := range tieup[t] {
			tieup[t][s] = rng.Intn(2)
		}
	}
	treadling := make([]int, picks)
	for i := range treadling {
		treadling[i] = rng.Intn(treadles)
	}
	target := make([][]*int, picks)
	for i := range target {
		target[i] = make([]*int, warps)
		for w := range target[i] {
			switch rng.Intn(3) {
			case 0:
				target[i][w] = intPtr(0)
			case 1:
				target[i][w] = intPtr(1)
			}
		}
	}
	locks := Locks{}
	if rng.Intn(2) == 0 {
		for t := 0; t < treadles; t++ {
			for s := 0; s < shafts; s++ {
				if rng.Intn(3) == 0 {
					locks.Tieup = append(locks.Tieup, TieupLock{t, s, rng.Intn(2)})
				}
			}
		}
		for i := 0; i < picks; i++ {
			if rng.Intn(4) == 0 {
				locks.Treadling = append(locks.Treadling, TreadlingLock{i, rng.Intn(treadles)})
			}
		}
	}
	proj := &Project{
		ID:        "fuzz",
		Format:    1,
		Shafts:    shafts,
		Treadles:  treadles,
		Threading: threading,
		Tieup:     tieup,
		Treadling: treadling,
		Target:    target,
		Locks:     locks,
	}
	if err := validateProject(proj); err != nil {
		t.Fatalf("random project invalid: %v", err)
	}
	return proj, target, locks
}

// ---------- TestEditorTarget：目标求解、契约样例、独立穷举对照 ----------

func TestEditorTarget(t *testing.T) {
	p := baseFixture(t)

	// README 明确小样例：仅 tieup[0][1] 0->1，cost=1，treadling 不变。
	sol, fail := solve(p, p.Target, p.Locks)
	if fail != nil {
		t.Fatalf("fixture target must be feasible: %s", fail.reason)
	}
	if sol.Cost != 1 {
		t.Fatalf("cost = %d, want 1", sol.Cost)
	}
	wantTieup := [][]int{{1, 1}, {0, 1}}
	if fmt.Sprint(sol.Proposal.Tieup) != fmt.Sprint(wantTieup) {
		t.Fatalf("tieup = %v, want %v", sol.Proposal.Tieup, wantTieup)
	}
	wantTreadling := []int{0, 1, 0, 1}
	if fmt.Sprint(sol.Proposal.Treadling) != fmt.Sprint(wantTreadling) {
		t.Fatalf("treadling = %v, want %v", sol.Proposal.Treadling, wantTreadling)
	}

	// 返回的成布必须逐格满足目标非 null 格，且由候选直接计算得到。
	cand := cloneProject(p)
	cand.Tieup = sol.Proposal.Tieup
	cand.Treadling = sol.Proposal.Treadling
	cloth := computeCloth(cand)
	if fmt.Sprint(cloth) != fmt.Sprint(sol.Cloth) {
		t.Fatalf("returned cloth %v != computed %v", sol.Cloth, cloth)
	}
	for i, row := range p.Target {
		for w, v := range row {
			if v != nil && cloth[i][w] != *v {
				t.Fatalf("cloth[%d][%d]=%d violates target %d", i, w, cloth[i][w], *v)
			}
		}
	}

	// 全 null 目标：当前设计本身即最优，cost=0 且候选等于现状。
	nullTarget := make([][]*int, len(p.Treadling))
	for i := range nullTarget {
		nullTarget[i] = make([]*int, len(p.Threading))
	}
	sol0, fail0 := solve(p, nullTarget, Locks{})
	if fail0 != nil || sol0.Cost != 0 {
		t.Fatalf("null target cost should be 0, got fail=%v sol=%+v", fail0, sol0)
	}
	if fmt.Sprint(sol0.Proposal.Tieup) != fmt.Sprint(p.Tieup) ||
		fmt.Sprint(sol0.Proposal.Treadling) != fmt.Sprint(p.Treadling) {
		t.Fatalf("null target proposal should equal current design")
	}

	// 小尺寸最优性：与独立联合穷举参照逐一比较（含可行性、代价、字典序候选）。
	rng := rand.New(rand.NewSource(20261208))
	for iter := 0; iter < 250; iter++ {
		proj, target, locks := randomProject(t, rng)
		ref := bruteForceReference(proj, target, locks)
		got, gotFail := solve(proj, target, locks)
		if ref == nil {
			if gotFail == nil {
				t.Fatalf("iter %d: reference says infeasible, solver returned solution", iter)
			}
			if len(gotFail.rows) == 0 {
				t.Fatalf("iter %d: infeasible result must list contradiction rows", iter)
			}
			continue
		}
		if gotFail != nil {
			t.Fatalf("iter %d: reference found cost %d, solver failed: %s", iter, ref.cost, gotFail.reason)
		}
		if got.Cost != ref.cost {
			t.Fatalf("iter %d: solver cost %d != reference cost %d", iter, got.Cost, ref.cost)
		}
		if fmt.Sprint(got.Proposal.Tieup) != fmt.Sprint(ref.tieup) ||
			fmt.Sprint(got.Proposal.Treadling) != fmt.Sprint(ref.treadling) {
			t.Fatalf("iter %d: solver picked %v/%v, reference minimum %v/%v",
				iter, got.Proposal.Tieup, got.Proposal.Treadling, ref.tieup, ref.treadling)
		}
		// 生产候选必须真实满足全部目标格与锁定。
		cp := cloneProject(proj)
		cp.Tieup, cp.Treadling = got.Proposal.Tieup, got.Proposal.Treadling
		cc := computeCloth(cp)
		for i, row := range target {
			for w, v := range row {
				if v != nil && cc[i][w] != *v {
					t.Fatalf("iter %d: proposal cloth violates target", iter)
				}
			}
		}
		for _, lk := range locks.Tieup {
			if got.Proposal.Tieup[lk.Treadle][lk.Shaft] != lk.Value {
				t.Fatalf("iter %d: proposal violates tieup lock", iter)
			}
		}
		for _, lk := range locks.Treadling {
			if got.Proposal.Treadling[lk.Pick] != lk.Treadle {
				t.Fatalf("iter %d: proposal violates treadling lock", iter)
			}
		}
	}
}

// ---------- TestEditorRoundTrip：apply/export/import 与成布一致性 ----------

func TestEditorRoundTrip(t *testing.T) {
	h := newApp()

	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/project", nil))
	if rec.Code != 200 {
		t.Fatalf("GET project status %d", rec.Code)
	}
	var p0 Project
	if err := json.Unmarshal(rec.Body.Bytes(), &p0); err != nil {
		t.Fatal(err)
	}

	// solve 只预览：不写回当前草图。
	solveRec := postJSON(t, h, "/api/solve", map[string]any{"target": p0.Target, "locks": p0.Locks})
	sol := decodeSolution(t, solveRec)
	if !sol.Feasible || sol.Cost != 1 {
		t.Fatalf("preview solve = %+v", sol)
	}
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/project", nil))
	var pBetween Project
	json.Unmarshal(rec.Body.Bytes(), &pBetween)
	if fmt.Sprint(pBetween.Tieup) != fmt.Sprint(p0.Tieup) {
		t.Fatal("solve must not mutate current design before apply")
	}

	// 明确 apply 后当前草图才改变，且对同一目标再求解 cost=0。
	applyRec := postJSON(t, h, "/api/apply", sol.Proposal)
	if applyRec.Code != 200 {
		t.Fatalf("apply status %d body %s", applyRec.Code, applyRec.Body.String())
	}
	var p1 Project
	json.Unmarshal(applyRec.Body.Bytes(), &p1)
	if fmt.Sprint(p1.Tieup) != fmt.Sprint(sol.Proposal.Tieup) {
		t.Fatal("apply did not replace tieup")
	}
	solveRec2 := postJSON(t, h, "/api/solve", map[string]any{"target": p0.Target, "locks": p0.Locks})
	sol2 := decodeSolution(t, solveRec2)
	if !sol2.Feasible || sol2.Cost != 0 {
		t.Fatalf("re-solve after apply should cost 0, got %+v", sol2)
	}

	// export -> import 完整往返，设计、目标、锁定全部保留。
	expRec := httptest.NewRecorder()
	h.ServeHTTP(expRec, httptest.NewRequest("GET", "/api/export", nil))
	if expRec.Code != 200 {
		t.Fatalf("export status %d", expRec.Code)
	}
	var exported Project
	if err := json.Unmarshal(expRec.Body.Bytes(), &exported); err != nil {
		t.Fatal(err)
	}
	impRec := postJSON(t, h, "/api/import", exported)
	if impRec.Code != 200 {
		t.Fatalf("import status %d body %s", impRec.Code, impRec.Body.String())
	}
	var reimported Project
	json.Unmarshal(impRec.Body.Bytes(), &reimported)
	if !jsonEqual(reimported, exported) {
		t.Fatal("export/import did not preserve the full design")
	}
	if len(reimported.Locks.Tieup) != len(exported.Locks.Tieup) ||
		len(reimported.Locks.Treadling) != len(exported.Locks.Treadling) {
		t.Fatal("export/import did not preserve locks")
	}

	// 非方形尺寸（5 经线 x 3 纬次、2 综框、3 踏板）也能往返，成布逐格一致。
	nonSquare := &Project{
		ID: "rect", Format: 1, Shafts: 2, Treadles: 3,
		Threading: []int{0, 1, 0, 1, 0},
		Tieup:     [][]int{{1, 0}, {0, 1}, {1, 1}},
		Treadling: []int{0, 2, 1},
		Target: [][]*int{
			{intPtr(1), nil, intPtr(1), nil, nil},
			{nil, intPtr(1), nil, intPtr(1), intPtr(1)},
			{intPtr(0), intPtr(1), nil, nil, intPtr(0)},
		},
		Locks: Locks{
			Tieup:     []TieupLock{{2, 0, 1}},
			Treadling: []TreadlingLock{{1, 2}},
		},
	}
	mustProject(t, nonSquare)
	impRec = postJSON(t, h, "/api/import", nonSquare)
	if impRec.Code != 200 {
		t.Fatalf("non-square import status %d: %s", impRec.Code, impRec.Body.String())
	}
	nsSol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": nonSquare.Target, "locks": nonSquare.Locks}))
	if !nsSol.Feasible {
		t.Fatalf("non-square target should be feasible under compatible locks")
	}
	for i, row := range nonSquare.Target {
		for w, v := range row {
			if v != nil && nsSol.Cloth[i][w] != *v {
				t.Fatalf("non-square cloth[%d][%d] mismatch", i, w)
			}
		}
	}
}

// ---------- TestEditorFailure：无解原因、受影响纬次、422 非法输入 ----------

func TestEditorFailure(t *testing.T) {
	h := newApp()
	p := baseFixture(t)

	// 同综框矛盾：warp0 与 warp2 同属综框 0，目标第 0 行要求相反。
	contraTarget := cloneTarget(p.Target)
	contraTarget[0] = []*int{intPtr(1), intPtr(0), intPtr(0), intPtr(0)}
	rec := postJSON(t, h, "/api/solve", map[string]any{"target": contraTarget, "locks": Locks{}})
	sol := decodeSolution(t, rec)
	if sol.Feasible {
		t.Fatal("same-shaft contradiction must be infeasible")
	}
	if !strings.Contains(sol.Reason, "shaft 0") || !strings.Contains(sol.Reason, "opposite") {
		t.Fatalf("reason must explain the shared-shaft conflict, got %q", sol.Reason)
	}
	found := false
	for _, r := range sol.ContradictionRows {
		if r == 0 {
			found = true
		}
	}
	if !found {
		t.Fatalf("contradictionRows must contain pick 0, got %v", sol.ContradictionRows)
	}
	if sol.Proposal != nil || sol.Cloth != nil {
		t.Fatal("infeasible response must not carry an approximate proposal")
	}

	// 锁定导致无解：两个踏板都被锁成不提升综框 0，而目标要求综框 0 的经线在上。
	lockTarget := cloneTarget(p.Target)
	lockTarget[0] = []*int{intPtr(1), intPtr(1), intPtr(1), intPtr(1)}
	locks := Locks{Tieup: []TieupLock{{0, 0, 0}, {1, 0, 0}}}
	rec = postJSON(t, h, "/api/solve", map[string]any{"target": lockTarget, "locks": locks})
	sol = decodeSolution(t, rec)
	if sol.Feasible {
		t.Fatal("locked-out shaft must be infeasible")
	}
	if !strings.Contains(sol.Reason, "no treadle raises shaft 0") {
		t.Fatalf("reason = %q, want no-treadle-raises explanation", sol.Reason)
	}
	if len(sol.ContradictionRows) == 0 {
		t.Fatal("locked failure must name affected picks")
	}

	// 同综框矛盾直接调用 solve 时给出的行集合与 HTTP 路径一致。
	_, fail := solve(p, contraTarget, Locks{})
	if fail == nil || len(fail.rows) == 0 || fail.rows[0] != 0 {
		t.Fatalf("direct solve contradiction info = %+v", fail)
	}

	// 422：非法尺寸、越界索引、非 0/1/null 值、非法锁定。
	badCases := []struct {
		name string
		body any
	}{
		{"wrong row count", map[string]any{
			"target": [][]*int{{intPtr(1)}}, "locks": Locks{},
		}},
		{"wrong column count", map[string]any{
			"target": [][]*int{
				{intPtr(1), intPtr(0), intPtr(1)},
				{intPtr(0), intPtr(1), intPtr(0)},
				{intPtr(1), intPtr(0), intPtr(1)},
				{intPtr(0), intPtr(1), intPtr(0)},
			}, "locks": Locks{},
		}},
		{"bad target value", map[string]any{
			"target": badTargetWith(p, 2), "locks": Locks{},
		}},
		{"null json where number expected", nil}, // 占位，下面特殊处理
		{"tieup lock out of range", map[string]any{
			"target": p.Target,
			"locks":  Locks{Tieup: []TieupLock{{9, 0, 1}}},
		}},
		{"treadling lock out of range", map[string]any{
			"target": p.Target,
			"locks":  Locks{Treadling: []TreadlingLock{{99, 0}}},
		}},
		{"lock value not binary", map[string]any{
			"target": p.Target,
			"locks":  Locks{Tieup: []TieupLock{{0, 0, 7}}},
		}},
	}
	for _, tc := range badCases {
		if tc.name == "null json where number expected" {
			r := httptest.NewRequest("POST", "/api/solve", strings.NewReader(`{"target":[[1,"x",0,1],[0,1,0,1],[1,1,1,1],[0,1,0,1]]}`))
			r.Header.Set("Content-Type", "application/json")
			rec = httptest.NewRecorder()
			h.ServeHTTP(rec, r)
		} else {
			rec = postJSON(t, h, "/api/solve", tc.body)
		}
		if rec.Code != http.StatusUnprocessableEntity {
			t.Fatalf("case %s: status = %d, want 422, body %s", tc.name, rec.Code, rec.Body.String())
		}
	}

	// 缺 target 也是 422。
	rec = postJSON(t, h, "/api/solve", map[string]any{"locks": Locks{}})
	if rec.Code != 422 {
		t.Fatalf("missing target status = %d, want 422", rec.Code)
	}

	// apply 非法候选 422：尺寸不符、越界、违反锁定。
	badProps := []Proposal{
		{Tieup: [][]int{{1}}, Treadling: p.Treadling},
		{Tieup: [][]int{{1, 0}, {0, 1}, {0, 0}}, Treadling: p.Treadling},
		{Tieup: [][]int{{1, 0}, {0, 9}}, Treadling: p.Treadling},
		{Tieup: p.Tieup, Treadling: []int{0, 1, 0, 7}},
	}
	for _, prop := range badProps {
		if rec = postJSON(t, h, "/api/apply", prop); rec.Code != 422 {
			t.Fatalf("bad proposal %+v -> status %d, want 422", prop, rec.Code)
		}
	}

	// import 超出尺寸上限必须 422，不能伪装成无解。
	badImport := cloneProject(baseFixture(t))
	badImport.Target = append(badImport.Target, make([]*int, len(badImport.Threading)))
	badImport.Treadling = append(badImport.Treadling, 0)
	for len(badImport.Treadling) <= maxPicks {
		badImport.Treadling = append(badImport.Treadling, 0)
		badImport.Target = append(badImport.Target, make([]*int, len(badImport.Threading)))
	}
	if rec = postJSON(t, h, "/api/import", badImport); rec.Code != 422 {
		t.Fatalf("oversized import status = %d, want 422", rec.Code)
	}
}

func cloneTarget(t [][]*int) [][]*int {
	cp := make([][]*int, len(t))
	for i := range t {
		cp[i] = make([]*int, len(t[i]))
		for j, v := range t[i] {
			if v != nil {
				x := *v
				cp[i][j] = &x
			}
		}
	}
	return cp
}

func badTargetWith(p *Project, bad int) [][]*int {
	t := cloneTarget(p.Target)
	t[0][0] = &bad
	return t
}

// ---------- TestEditorIntegration：端到端流程、锁定可实现、同代价候选、穷举对照 ----------

func TestEditorIntegration(t *testing.T) {
	h := newApp()

	// 0. 免监听复刻 sanity/consumer.mjs 的全部断言（沙箱禁止 TCP 绑定时由这里保证契约）：
	//    GET project -> solve 得 cost=1 与确定候选 -> 再 GET project 确认预览未写回。
	{
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/project", nil))
		if rec.Code != 200 {
			t.Fatalf("consumer: project status %d", rec.Code)
		}
		var p0 Project
		if err := json.Unmarshal(rec.Body.Bytes(), &p0); err != nil {
			t.Fatal(err)
		}
		r := postJSON(t, h, "/api/solve", map[string]any{"target": p0.Target, "locks": p0.Locks})
		var sol Solution
		if err := json.Unmarshal(r.Body.Bytes(), &sol); err != nil {
			t.Fatal(err)
		}
		if !sol.Feasible || sol.Cost != 1 {
			t.Fatalf("consumer: feasible=%v cost=%d", sol.Feasible, sol.Cost)
		}
		if fmt.Sprint(sol.Proposal.Tieup) != fmt.Sprint([][]int{{1, 1}, {0, 1}}) {
			t.Fatalf("consumer: tieup = %v", sol.Proposal.Tieup)
		}
		if fmt.Sprint(sol.Proposal.Treadling) != fmt.Sprint([]int{0, 1, 0, 1}) {
			t.Fatalf("consumer: treadling = %v", sol.Proposal.Treadling)
		}
		rec = httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/project", nil))
		var p1 Project
		json.Unmarshal(rec.Body.Bytes(), &p1)
		if fmt.Sprint(p1.Tieup) != fmt.Sprint(p0.Tieup) {
			t.Fatal("consumer: solve preview must not mutate current design")
		}
	}

	// 1. 完整流程：project -> solve 预览 -> apply -> 再次 solve cost 0 -> 成布一致。
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/api/project", nil))
	var p Project
	json.Unmarshal(rec.Body.Bytes(), &p)
	sol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": p.Target, "locks": p.Locks}))
	if !sol.Feasible || sol.Cost != 1 {
		t.Fatalf("integration solve = %+v", sol)
	}
	if rec = postJSON(t, h, "/api/apply", sol.Proposal); rec.Code != 200 {
		t.Fatalf("apply failed: %s", rec.Body.String())
	}
	sol2 := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": p.Target, "locks": p.Locks}))
	if !sol2.Feasible || sol2.Cost != 0 {
		t.Fatalf("post-apply solve = %+v", sol2)
	}

	// 2. 锁定后仍可实现：锁住一个本就为 1 的踏盘位与一个纬次踏板，候选必须遵守。
	goodLocks := Locks{
		Tieup:     []TieupLock{{0, 0, 1}},
		Treadling: []TreadlingLock{{2, 0}},
	}
	lsol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": p.Target, "locks": goodLocks}))
	if !lsol.Feasible {
		t.Fatal("compatible locks should still allow a solution")
	}
	if lsol.Proposal.Tieup[0][0] != 1 || lsol.Proposal.Treadling[2] != 0 {
		t.Fatal("proposal ignores compatible locks")
	}

	// 3. 两个同代价候选：1 综框 3 踏板，目标要求该纬纬在上；锁定原踏板保持经在上，
	//    只剩踏板 1 与踏板 2 能满足，二者代价同为 1，字典序必须选踏板 1。
	tie := &Project{
		ID: "tie", Format: 1, Shafts: 1, Treadles: 3,
		Threading: []int{0},
		Tieup:     [][]int{{1}, {0}, {0}},
		Treadling: []int{0},
		Target:    [][]*int{{intPtr(0)}},
		Locks:     Locks{Tieup: []TieupLock{{0, 0, 1}}},
	}
	mustProject(t, tie)
	postJSON(t, h, "/api/import", tie)
	tsol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": tie.Target, "locks": tie.Locks}))
	if !tsol.Feasible || tsol.Cost != 1 {
		t.Fatalf("tie case = %+v", tsol)
	}
	if tsol.Proposal.Treadling[0] != 1 {
		t.Fatalf("lexicographic tie should pick treadle 1, got %d", tsol.Proposal.Treadling[0])
	}
	ref := bruteForceReference(tie, tie.Target, tie.Locks)
	if ref == nil || ref.cost != 1 || ref.treadling[0] != 1 {
		t.Fatalf("reference disagrees on tie case: %+v", ref)
	}

	// 同代价但踏盘位串不同的候选：1 综框 2 踏板，两纬分别要 1、0，
	// 翻转任一踏盘位 + 改一个纬次都为 cost 2，位串 01 小于 10。
	tie2 := &Project{
		ID: "tie2", Format: 1, Shafts: 1, Treadles: 2,
		Threading: []int{0},
		Tieup:     [][]int{{0}, {0}},
		Treadling: []int{0, 0},
		Target:    [][]*int{{intPtr(1)}, {intPtr(0)}},
		Locks:     Locks{},
	}
	mustProject(t, tie2)
	postJSON(t, h, "/api/import", tie2)
	t2sol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": tie2.Target, "locks": Locks{}}))
	if !t2sol.Feasible || t2sol.Cost != 2 {
		t.Fatalf("tie2 case = %+v", t2sol)
	}
	if fmt.Sprint(t2sol.Proposal.Tieup) != fmt.Sprint([][]int{{0}, {1}}) ||
		fmt.Sprint(t2sol.Proposal.Treadling) != fmt.Sprint([]int{1, 0}) {
		t.Fatalf("tie2 picked %v / %v, want tieup [[0],[1]] treadling [1 0]",
			t2sol.Proposal.Tieup, t2sol.Proposal.Treadling)
	}
	ref2 := bruteForceReference(tie2, tie2.Target, Locks{})
	if ref2 == nil || fmt.Sprint(ref2.tieup) != fmt.Sprint(t2sol.Proposal.Tieup) ||
		fmt.Sprint(ref2.treadling) != fmt.Sprint(t2sol.Proposal.Treadling) {
		t.Fatalf("reference tie2 = %+v, solver = %+v", ref2, t2sol.Proposal)
	}

	// 4. 同综框矛盾经 HTTP 返回可复查原因，且不产生候选。
	bad := cloneTarget(tie2.Target)
	bad[0] = []*int{intPtr(1)}
	contra := &Project{
		ID: "contra", Format: 1, Shafts: 2, Treadles: 2,
		Threading: []int{0, 1, 0, 1},
		Tieup:     [][]int{{1, 0}, {0, 1}},
		Treadling: []int{0, 0},
		Target: [][]*int{
			{intPtr(1), intPtr(0), intPtr(0), intPtr(0)},
			{nil, nil, nil, nil},
		},
		Locks: Locks{},
	}
	mustProject(t, contra)
	postJSON(t, h, "/api/import", contra)
	csol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": contra.Target, "locks": Locks{}}))
	if csol.Feasible || csol.Proposal != nil || len(csol.ContradictionRows) != 1 ||
		csol.ContradictionRows[0] != 0 {
		t.Fatalf("contradiction integration = %+v", csol)
	}

	// 5. 非方形尺寸端到端：3 综框 4 踏板、6 经线 5 纬次，含锁定与 null 目标。
	rect := &Project{
		ID: "rect2", Format: 1, Shafts: 3, Treadles: 4,
		Threading: []int{0, 1, 2, 0, 1, 2},
		Tieup: [][]int{
			{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1},
		},
		Treadling: []int{0, 1, 2, 3, 0},
		Target: [][]*int{
			{intPtr(1), nil, intPtr(0), intPtr(1), nil, nil},
			{nil, intPtr(1), nil, nil, intPtr(1), intPtr(0)},
			{intPtr(0), intPtr(0), intPtr(1), nil, nil, intPtr(1)},
			{intPtr(1), intPtr(1), intPtr(1), intPtr(1), intPtr(1), intPtr(1)},
			{nil, nil, nil, intPtr(1), nil, intPtr(0)},
		},
		Locks: Locks{
			Tieup:     []TieupLock{{3, 2, 1}},
			Treadling: []TreadlingLock{{3, 3}},
		},
	}
	mustProject(t, rect)
	postJSON(t, h, "/api/import", rect)
	rsol := decodeSolution(t, postJSON(t, h, "/api/solve",
		map[string]any{"target": rect.Target, "locks": rect.Locks}))
	if !rsol.Feasible {
		t.Fatalf("rectangular case should be feasible: %+v", rsol)
	}
	for i, row := range rect.Target {
		for w, v := range row {
			if v != nil && rsol.Cloth[i][w] != *v {
				t.Fatalf("rect cloth[%d][%d]=%d want %d", i, w, rsol.Cloth[i][w], *v)
			}
		}
	}
	if rsol.Proposal.Tieup[3][2] != 1 || rsol.Proposal.Treadling[3] != 3 {
		t.Fatal("rectangular proposal violates locks")
	}
}

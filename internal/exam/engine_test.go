package exam

import (
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"
)

func loadDemoGraph(t *testing.T) *Graph {
	t.Helper()
	data, err := os.ReadFile("../../data/demo_graph.json")
	if err != nil {
		t.Fatalf("读取内置十二卡图失败: %v", err)
	}
	g, err := ParseGraph(data)
	if err != nil {
		t.Fatalf("演示图校验失败: %v", err)
	}
	if len(g.Cards) != 12 {
		t.Fatalf("演示图应有 12 张卡，实际 %d", len(g.Cards))
	}
	if len(g.Competencies) != 6 {
		t.Fatalf("演示图应有 6 个能力点，实际 %d", len(g.Competencies))
	}
	return g
}

func coveredIDs(cov CoverageReport) []string {
	ids := []string{}
	for _, it := range cov.Items {
		if it.Covered {
			ids = append(ids, it.Comp.ID)
		}
	}
	sort.Strings(ids)
	return ids
}

func findPlan(plans []Plan, route ...string) *Plan {
	for i := range plans {
		if len(plans[i].Route) == len(route) {
			match := true
			for j := range route {
				if plans[i].Route[j] != route[j] {
					match = false
				}
			}
			if match {
				return &plans[i]
			}
		}
	}
	return nil
}

func findItem(cov CoverageReport, compID string) *CoverageItem {
	for i := range cov.Items {
		if cov.Items[i].Comp.ID == compID {
			return &cov.Items[i]
		}
	}
	return nil
}

// TestSharedEvidenceWithdrawal mirrors fixtures/sample.json semantics:
// skillA has sources q1 and q3; skillB only q3. Abandoning q3 withdraws
// q3-unique evidence; skillA stays covered via the retained q1 source.
func TestSharedEvidenceWithdrawal(t *testing.T) {
	g := loadDemoGraph(t)
	s, err := NewSession(*g, "共享证据学员", 1200)
	if err != nil {
		t.Fatal(err)
	}

	// Q01's answer evidences TWO competency points at once: C_DOC and C_SAFE.
	rep, err := s.AddEvidence([]string{"C_DOC", "C_SAFE"}, "提到点检表记录和开工前安全确认")
	if err != nil {
		t.Fatalf("Q01 记录证据失败: %v", err)
	}
	if len(rep.AddedComps) != 2 {
		t.Fatalf("一个回答应新增 2 个能力点，实际 %v", rep.AddedComps)
	}

	// Q01 -> Q02; Q01 actual 100s (est 90).
	if err := s.Advance("Q02", 100); err != nil {
		t.Fatal(err)
	}
	// Q02 evidences C_OPS (unique to this branch) and C_SAFE (shared with Q01).
	rep2, err := s.AddEvidence([]string{"C_OPS", "C_SAFE"}, "说出接地、绝缘和防护罩检查")
	if err != nil {
		t.Fatalf("Q02 记录证据失败: %v", err)
	}
	if len(rep2.AddedComps) != 1 || rep2.AddedComps[0] != "C_OPS" {
		t.Fatalf("Q02 应只新增 C_OPS，实际 %v", rep2.AddedComps)
	}

	cov := s.CoverageReport(-1)
	if cov.CoveredCount != 3 {
		t.Fatalf("撤回前应覆盖 3 个能力点，实际 %d (%v)", cov.CoveredCount, coveredIDs(cov))
	}
	if safe := findItem(cov, "C_SAFE"); safe == nil || safe.Count != 2 {
		t.Fatalf("C_SAFE 应有 Q01/Q02 两个已确认来源，实际 %+v", safe)
	}

	// Return to Q01 and switch branch; Q02 encounter took 170s.
	br, err := s.Backtrack("", "Q01", 170)
	if err != nil {
		t.Fatalf("退回失败: %v", err)
	}
	if br.TargetCardID != "Q01" || len(br.AbandonedRounds) != 1 {
		t.Fatalf("退回报告异常: %+v", br)
	}
	if len(br.Withdrawn) != 2 {
		t.Fatalf("应撤回 Q02 的 2 条证据，实际 %d", len(br.Withdrawn))
	}
	if !containsString(br.RemovedCompIDs, "C_OPS") {
		t.Fatalf("C_OPS 是放弃路径独有证据，应被移除，removed=%v", br.RemovedCompIDs)
	}
	if !containsString(br.KeptSharedComps, "C_SAFE") {
		t.Fatalf("C_SAFE 另有 Q01 已确认来源，应保留，kept=%v", br.KeptSharedComps)
	}

	cov2 := s.CoverageReport(-1)
	if got := coveredIDs(cov2); len(got) != 2 || got[0] != "C_DOC" || got[1] != "C_SAFE" {
		t.Fatalf("撤回后应只剩 [C_DOC C_SAFE]，实际 %v", got)
	}
	safe := findItem(cov2, "C_SAFE")
	if safe == nil || safe.Count != 1 || safe.Sources[0].CardID != "Q01" {
		t.Fatalf("C_SAFE 应仅保留 Q01 来源，实际 %+v", safe)
	}
	// Withdrawn records are kept for replay but inactive.
	for _, e := range s.Evidence {
		if e.CardID == "Q02" && e.Active {
			t.Fatalf("Q02 证据 %s 应已标记 inactive", e.ID)
		}
	}
	if r := s.RoundByID(br.AbandonedRounds[0]); r == nil || r.Status != "abandoned" || r.ActualSec != 170 {
		t.Fatalf("被放弃回合状态/用时异常: %+v", r)
	}
	cur, _ := s.CurrentCard()
	if cur.ID != "Q01" || len(s.Trail) != 1 {
		t.Fatalf("退回后当前卡应为 Q01 且路径长度 1，实际 %s trail=%v", cur.ID, s.Trail)
	}

	// Now take the other branch Q01 -> Q03; the console sends cumulative
	// Q01 time (100 originally + extra engagement = 140).
	if err := s.Advance("Q03", 140); err != nil {
		t.Fatalf("换分支进入 Q03 失败: %v", err)
	}
	if cur, _ := s.CurrentCard(); cur.ID != "Q03" {
		t.Fatalf("换分支后应在 Q03，实际 %s", cur.ID)
	}
	// Abandoned Q02's real 170s still counts toward actual elapsed budget.
	if used := s.UsedSec(-1); used != 140+170 {
		t.Fatalf("实际已耗应含被放弃路径的真实用时 310s，实际 %d", used)
	}
}

// TestFixtureSampleSemantics runs the exact synthetic fixture from
// fixtures/sample.json through the engine.
func TestFixtureSampleSemantics(t *testing.T) {
	g := Graph{
		ID:                 "fixture-case-00285bb5",
		Root:               "q1",
		SuggestedBudgetSec: 600,
		Competencies:       []Competency{{ID: "skillA", Name: "能力A"}, {ID: "skillB", Name: "能力B"}},
		Cards: []Card{
			{ID: "q1", Title: "q1", Stem: "问题1", EstSec: 60, Covers: []string{"skillA"},
				Edges: []Edge{{To: "q3", Label: "去 q3"}}},
			{ID: "q3", Title: "q3", Stem: "问题3", EstSec: 60, Covers: []string{"skillA", "skillB"},
				Edges: []Edge{{To: "q2", Label: "去 q2"}}},
			{ID: "q2", Title: "q2", Stem: "问题2", EstSec: 60, Covers: []string{"skillA"}},
		},
	}
	s, err := NewSession(g, "fixture", 600)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := s.AddEvidence([]string{"skillA"}, "q1 的来源"); err != nil {
		t.Fatal(err)
	}
	if err := s.Advance("q3", 60); err != nil {
		t.Fatal(err)
	}
	if _, err := s.AddEvidence([]string{"skillA", "skillB"}, "q3 同时覆盖两点"); err != nil {
		t.Fatal(err)
	}
	br, err := s.Backtrack("", "q1", 60)
	if err != nil {
		t.Fatal(err)
	}
	_ = br
	got := coveredIDs(s.CoverageReport(-1))
	want := []string{"skillA"}
	if len(got) != len(want) || got[0] != want[0] {
		t.Fatalf("fixture 语义要求放弃 q3 后 expectedCovered=[skillA]，实际 %v", got)
	}
}

// TestEquivalentFollowUpDedup verifies cards in the same EquivGroup add
// sources but never double-count coverage, and the planner flags them.
func TestEquivalentFollowUpDedup(t *testing.T) {
	g := loadDemoGraph(t)

	// Equivalent pair EQ-LOCKOUT: Q09 then Q07 on one route.
	s, err := NewSession(*g, "等价追问学员", 1200)
	if err != nil {
		t.Fatal(err)
	}
	mustAdvance(t, s, "Q02", 100) // Q01 -> Q02
	mustAdvance(t, s, "Q09", 160) // Q02 -> Q09
	r1, err := s.AddEvidence([]string{"C_SAFE"}, "配电箱检修先验电、遮蔽邻柜")
	if err != nil {
		t.Fatal(err)
	}
	if len(r1.AddedComps) != 1 {
		t.Fatalf("Q09 首次记录 C_SAFE 应新增覆盖: %v", r1.AddedComps)
	}
	mustAdvance(t, s, "Q07", 150) // Q09 -> Q07 (equivalent scenario)
	r2, err := s.AddEvidence([]string{"C_SAFE"}, "挂牌上锁、钥匙个人保管")
	if err != nil {
		t.Fatal(err)
	}
	if len(r2.AddedComps) != 0 {
		t.Fatalf("等价追问不应新增覆盖计数，实际新增 %v", r2.AddedComps)
	}
	if len(r2.EquivDuplicates) != 1 {
		t.Fatalf("应标记 1 条等价重复，实际 %+v", r2.EquivDuplicates)
	}
	ed := r2.EquivDuplicates[0]
	if ed.CompID != "C_SAFE" || ed.EquivGroup != "EQ-LOCKOUT" || ed.PartnerCard != "Q09" {
		t.Fatalf("等价重复标记不正确: %+v", ed)
	}
	cov := s.CoverageReport(-1)
	if cov.CoveredCount != 1 {
		t.Fatalf("等价两卡只应计 1 个能力点，实际 %d", cov.CoveredCount)
	}
	safe := findItem(cov, "C_SAFE")
	if safe == nil || safe.Count != 2 {
		t.Fatalf("等价卡仍应保留两个确认来源（可互相佐证），实际 %+v", safe)
	}

	// Equivalent pair EQ-EMERG: Q08 -> Q11 in a fresh session.
	s2, err := NewSession(*g, "应急等价学员", 1200)
	if err != nil {
		t.Fatal(err)
	}
	mustAdvance(t, s2, "Q02", 100)
	mustAdvance(t, s2, "Q04", 180)
	mustAdvance(t, s2, "Q08", 200)
	if _, err := s2.AddEvidence([]string{"C_EMERG"}, "先断电、用绝缘物脱离"); err != nil {
		t.Fatal(err)
	}
	// View at Q08: the route Q11 -> Q12 must not count C_EMERG as new and
	// must explain the equivalence against the already-confirmed Q08.
	vAtQ08 := s2.BuildView(-1)
	p := findPlan(vAtQ08.Plans, "Q11", "Q12")
	if p == nil {
		t.Fatalf("规划中应包含路线 [Q11 Q12]，实际 %+v", vAtQ08.Plans)
	}
	if containsString(p.NewCompIDs, "C_EMERG") {
		t.Fatalf("等价的 Q11 不应把 C_EMERG 算作路线新增覆盖: %v", p.NewCompIDs)
	}
	if !containsString(p.NewCompIDs, "C_OPS") || !containsString(p.NewCompIDs, "C_DOC") {
		t.Fatalf("Q12 的 C_OPS/C_DOC 应是新增覆盖: %v", p.NewCompIDs)
	}
	joined := ""
	for _, n := range p.EquivNotes {
		joined += n + " | "
	}
	if !containsString(p.EquivNotes, "EQ-EMERG") && !strings.Contains(joined, "EQ-EMERG") {
		t.Fatalf("路线应给出等价去重说明: %v", p.EquivNotes)
	}

	mustAdvance(t, s2, "Q11", 150) // Q08 -> Q11
	r3, err := s2.AddEvidence([]string{"C_EMERG"}, "断电后用干粉/CO2 灭火")
	if err != nil {
		t.Fatal(err)
	}
	if len(r3.EquivDuplicates) != 1 || r3.EquivDuplicates[0].PartnerCard != "Q08" {
		t.Fatalf("Q11 应被识别为 Q08 的等价追问: %+v", r3.EquivDuplicates)
	}
	if cov := s2.CoverageReport(-1); cov.CoveredCount != 1 {
		t.Fatalf("应急等价对仍只计 1 个覆盖点，实际 %d", cov.CoveredCount)
	}
}

// TestBranchBudget checks remaining plans are computed from ACTUAL elapsed
// time, over-budget routes are flagged with added coverage and overrun, and
// the instructor is never blocked from continuing.
func TestBranchBudget(t *testing.T) {
	g := loadDemoGraph(t)
	s, err := NewSession(*g, "预算学员", 900) // 15 分钟总预算
	if err != nil {
		t.Fatal(err)
	}
	mustAdvance(t, s, "Q02", 120) // Q01 实际 120（预计 90）
	mustAdvance(t, s, "Q09", 200) // Q02 实际 200（预计 150）

	// Current card Q09 has been running 200s on the live stopwatch.
	v := s.BuildView(200)
	if v.Budget.UsedSec != 520 { // 120 + 200 + 200
		t.Fatalf("实际已耗应为 520s，实际 %d", v.Budget.UsedSec)
	}
	if v.Budget.RemainingSec != 380 {
		t.Fatalf("剩余预算应为 380s，实际 %d", v.Budget.RemainingSec)
	}
	if v.Budget.OverBudget {
		t.Fatal("当前总用时尚未超预算")
	}

	// Single branch Q09 -> Q07: est 150 fits.
	var bi *BranchInfo
	for i := range v.Branches {
		if v.Branches[i].Edge.To == "Q07" {
			bi = &v.Branches[i]
		}
	}
	if bi == nil {
		t.Fatal("Q09 应有指向 Q07 的分支")
	}
	if !bi.Fits || bi.OverSec != 0 || bi.EstSec != 150 {
		t.Fatalf("Q07 单卡分支应在预算内: %+v", bi)
	}
	if !containsString(bi.NewCompIDs, "C_SAFE") {
		t.Fatalf("Q07 分支应预告新增 C_SAFE 覆盖: %v", bi.NewCompIDs)
	}

	// Route Q07(150) -> Q10(120) -> Q12(120) = 390 > remaining 380.
	p := findPlan(v.Plans, "Q07", "Q10", "Q12")
	if p == nil {
		t.Fatalf("应规划出 Q07->Q10->Q12 路线: %+v", v.Plans)
	}
	if p.Fits || p.OverSec != 10 {
		t.Fatalf("该路线应超预算 10s 且标记不适合，fits=%v over=%d", p.Fits, p.OverSec)
	}
	wantNew := map[string]bool{"C_SAFE": true, "C_OPS": true, "C_DOC": true}
	if len(p.NewCompIDs) != 3 {
		t.Fatalf("路线应明确新增 C_SAFE/C_OPS/C_DOC，实际 %v", p.NewCompIDs)
	}
	for _, id := range p.NewCompIDs {
		if !wantNew[id] {
			t.Fatalf("路线新增覆盖出现意外能力点 %s", id)
		}
	}
	for _, c := range p.NewComps {
		if c.Name == "" {
			t.Fatal("新增覆盖应带能力点名称供大屏/控制台展示")
		}
	}

	// Over-budget continuation is allowed: follow Q09 -> Q07 anyway,
	// finalising Q09 at 200s.
	if err := s.Advance("Q07", 200); err != nil {
		t.Fatalf("超预算不应阻止教员继续: %v", err)
	}
	if cur, _ := s.CurrentCard(); cur.ID != "Q07" {
		t.Fatalf("应已进入 Q07，实际 %s", cur.ID)
	}
	v2 := s.BuildView(100)        // Q07 live 100
	if v2.Budget.UsedSec != 620 { // 120 + 200(Q02) + 200(Q09) + 100(Q07 live)
		t.Fatalf("继续后已耗应为 620s，实际 %d", v2.Budget.UsedSec)
	}
	if v2.Budget.RemainingSec != 280 {
		t.Fatalf("剩余应为 280s，实际 %d", v2.Budget.RemainingSec)
	}

	// A session already over the total budget still gets plans with explicit
	// overrun and coverage gains, and advancement still works.
	s2, err := NewSession(*g, "总预算超支学员", 300)
	if err != nil {
		t.Fatal(err)
	}
	mustAdvance(t, s2, "Q02", 120)
	mustAdvance(t, s2, "Q09", 200)
	v3 := s2.BuildView(200)
	if !v3.Budget.OverBudget || v3.Budget.OverSec != 220 {
		t.Fatalf("应已超总预算 220s: %+v", v3.Budget)
	}
	for _, pl := range v3.Plans {
		if pl.Fits || pl.OverSec <= 0 {
			t.Fatalf("超预算状态下所有路线都应报告超出秒数: %+v", pl)
		}
		if len(pl.NewCompIDs) == 0 {
			t.Fatalf("路线 %v 仍应显示新增覆盖", pl.Route)
		}
	}
	if err := s2.Advance("Q07", 200); err != nil {
		t.Fatalf("总预算超支后仍应允许继续: %v", err)
	}
}

// TestSaveResume persists a session (including a rollback) and reloads it
// from disk with the current question and active evidence intact.
func TestSaveResume(t *testing.T) {
	g := loadDemoGraph(t)
	dir := t.TempDir()
	st, err := NewStore(dir)
	if err != nil {
		t.Fatal(err)
	}
	s, err := NewSession(*g, "保存续考学员", 1200)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := s.AddEvidence([]string{"C_DOC"}, "Q01 记录规范"); err != nil {
		t.Fatal(err)
	}
	mustAdvance(t, s, "Q03", 100) // Q01 -> Q03
	if _, err := s.AddEvidence([]string{"C_DIAG", "C_OPS"}, "分段排查思路清晰"); err != nil {
		t.Fatal(err)
	}
	// Roll the Q03 branch back before saving.
	if _, err := s.Backtrack("", "Q01", 60); err != nil {
		t.Fatal(err)
	}
	if err := st.Save(s); err != nil {
		t.Fatalf("保存会话失败: %v", err)
	}

	loaded, err := st.Load(s.ID)
	if err != nil {
		t.Fatalf("重新加载会话失败: %v", err)
	}
	if cur, _ := loaded.CurrentCard(); cur.ID != "Q01" {
		t.Fatalf("恢复后应从当前问题 Q01 继续，实际 %s", cur.ID)
	}
	if len(loaded.Trail) != 1 {
		t.Fatalf("恢复后活动路径应只有 Q01，实际 %v", loaded.Trail)
	}
	active := loaded.ActiveEvidence()
	if len(active) != 1 || active[0].CompID != "C_DOC" || active[0].CardID != "Q01" {
		t.Fatalf("恢复后活动证据应只剩 Q01/C_DOC，实际 %+v", active)
	}
	if len(loaded.Evidence) != 3 {
		t.Fatalf("全部证据记录（含撤回）应保留 3 条，实际 %d", len(loaded.Evidence))
	}
	if len(loaded.Rounds) != 2 || loaded.Rounds[1].Status != "abandoned" {
		t.Fatalf("回合历史应保留 2 个回合且 Q03 为 abandoned: %+v", loaded.Rounds)
	}
	if loaded.Candidate != "保存续考学员" || loaded.BudgetSec != 1200 {
		t.Fatalf("会话元数据恢复错误: %+v", loaded)
	}
	if len(loaded.Graph.Cards) != 12 {
		t.Fatal("会话应携带建会时的图快照（12 卡）")
	}

	metas, err := st.List()
	if err != nil || len(metas) != 1 {
		t.Fatalf("会话列表应含 1 条，err=%v metas=%+v", err, metas)
	}
	if metas[0].CurrentCardID != "Q01" || metas[0].ActiveEvidence != 1 {
		t.Fatalf("列表元数据错误: %+v", metas[0])
	}
}

// TestGraphStoreEditReset checks the editable graph override lifecycle.
func TestGraphStoreEditReset(t *testing.T) {
	data, err := os.ReadFile("../../data/demo_graph.json")
	if err != nil {
		t.Fatal(err)
	}
	dir := t.TempDir()
	gs := &GraphStore{OverridePath: filepath.Join(dir, "graph.edited.json"), DefaultBytes: data}
	g, err := gs.Load()
	if err != nil {
		t.Fatal(err)
	}
	if len(g.Cards) != 12 {
		t.Fatalf("默认应加载 12 卡，实际 %d", len(g.Cards))
	}
	g.Cards[0].Title = "编辑后的开场卡"
	if err := gs.Save(g); err != nil {
		t.Fatalf("保存编辑图失败: %v", err)
	}
	g2, err := gs.Load()
	if err != nil {
		t.Fatal(err)
	}
	if g2.Cards[0].Title != "编辑后的开场卡" {
		t.Fatalf("编辑图未生效: %s", g2.Cards[0].Title)
	}
	if err := gs.Reset(); err != nil {
		t.Fatal(err)
	}
	g3, err := gs.Load()
	if err != nil {
		t.Fatal(err)
	}
	if g3.Cards[0].Title != "开场：日常点检与交接" {
		t.Fatalf("重置后应恢复内置演示图，实际 %s", g3.Cards[0].Title)
	}

	// Invalid graphs are rejected on save.
	bad := *g3
	bad.Cards = append(bad.Cards, Card{ID: "Q99", Title: "坏卡", Stem: "x", EstSec: 10, Covers: []string{"C_NOPE"}})
	if err := gs.Save(&bad); err == nil {
		t.Fatal("引用不存在能力点的图应校验失败")
	}
	if _, err := ParseGraph([]byte("{not json")); err == nil {
		t.Fatal("非法 JSON 应解析失败")
	}
}

func mustAdvance(t *testing.T, s *Session, to string, actualSec int) {
	t.Helper()
	if err := s.Advance(to, actualSec); err != nil {
		t.Fatalf("Advance(%s, %d) 失败: %v", to, actualSec, err)
	}
}

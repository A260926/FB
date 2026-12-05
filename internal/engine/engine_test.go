package engine

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func testRoster() []Player {
	return []Player{
		{ID: "p1", Name: "周一"},
		{ID: "p2", Name: "吴二"},
		{ID: "p3", Name: "郑三"},
		{ID: "p4", Name: "王四"},
		{ID: "p5", Name: "冯五"},
		{ID: "p6", Name: "陈六"},
		{ID: "b1", Name: "替补七"},
		{ID: "b2", Name: "替补八"},
		{ID: "l", Name: "自由人", Libero: true},
	}
}

func newTestMatch(t *testing.T) *Match {
	t.Helper()
	rot := []string{"p1", "p2", "p3", "p4", "p5", "p6"}
	m, err := NewMatch("t1", testRoster(), "l", rot, Home)
	if err != nil {
		t.Fatalf("NewMatch: %v", err)
	}
	return m
}

// 公开参考值：[a b c d e f] 获得发球权轮转后应为 [f a b c d e]。
func TestRotateCWFixture(t *testing.T) {
	got := RotateCW([]string{"a", "b", "c", "d", "e", "f"})
	want := []string{"f", "a", "b", "c", "d", "e"}
	for i := range want {
		if got[i] != want[i] {
			t.Fatalf("RotateCW = %v, want %v", got, want)
		}
	}
}

func TestFrontBackClassification(t *testing.T) {
	front := []int{2, 3, 4} // 3/4/5 号位
	back := []int{0, 1, 5}  // 1/2/6 号位
	for _, p := range front {
		if !IsFront(p) {
			t.Errorf("%d号位应为前排", p+1)
		}
	}
	for _, p := range back {
		if IsFront(p) {
			t.Errorf("%d号位应为后排", p+1)
		}
	}
}

// 撤销一次得分：发球方、轮转、接发站位与依赖那次轮转的合法性提示必须一起恢复。
func TestUndoScoreRestoresEverything(t *testing.T) {
	m := newTestMatch(t)

	// 普通换人组合 A 在2号位（索引1，后排）生效，合法性提示带当前位置。
	if err := m.NormalSub("A", "b1", 1); err != nil {
		t.Fatalf("NormalSub: %v", err)
	}
	if !hasWarningContaining(m.Warnings, "2号位") {
		t.Fatalf("换人提示应标明2号位: %v", m.Warnings)
	}
	rotBefore := append([]string(nil), m.Rotation...)

	// 主队先得一分（继续发球，不轮转）。
	if err := m.ScorePoint(Home); err != nil {
		t.Fatalf("ScorePoint: %v", err)
	}
	// 得分间隙拖开接发站位（轮转序号不变），下一次得分会把它定格进回合快照。
	if err := m.MovePlacement(PlacementSlot(0), PlacementSlot(3)); err != nil {
		t.Fatalf("MovePlacement: %v", err)
	}
	if m.Placement["s0"] != "p4" || m.Placement["s3"] != "p1" {
		t.Fatalf("站位互换未生效: %+v", m.Placement)
	}
	// 主队再得一分：拖开的站位随第 2 回合快照保存。
	if err := m.ScorePoint(Home); err != nil {
		t.Fatalf("ScorePoint: %v", err)
	}
	// 客队夺权得分：顺时针轮转，换人链随轮转到3号位（索引2，前排），站位复位。
	if err := m.ScorePoint(Away); err != nil {
		t.Fatalf("Away ScorePoint: %v", err)
	}
	if m.Server != Away || m.RotCount != 1 || m.ScoreHome != 2 || m.ScoreAway != 1 {
		t.Fatalf("得分后状态异常: server=%s rot=%d score=%d:%d", m.Server, m.RotCount, m.ScoreHome, m.ScoreAway)
	}
	wantRot := []string{"p6", "p1", "p2", "p3", "p4", "p5"}
	for i, w := range wantRot {
		if m.Rotation[i] != w {
			t.Fatalf("轮转结果 %v, want %v", m.Rotation, wantRot)
		}
	}
	if m.Subs[0].Position != 2 {
		t.Errorf("换人链应随轮转到索引2，实际 %d", m.Subs[0].Position)
	}
	// 合法性提示依赖那次轮转，位置应更新为3号位。
	if !hasWarningContaining(m.Warnings, "3号位") || hasWarningContaining(m.Warnings, "2号位") {
		t.Fatalf("轮转后提示位置未更新: %v", m.Warnings)
	}

	// 撤销这一分：全部恢复到该回合得分前定格的快照。
	if err := m.Undo(); err != nil {
		t.Fatalf("Undo: %v", err)
	}
	if m.Server != Home {
		t.Errorf("撤销后发球方应为 home，实际 %s", m.Server)
	}
	if m.RotCount != 0 {
		t.Errorf("撤销后轮转次数应为 0，实际 %d", m.RotCount)
	}
	if m.ScoreHome != 2 || m.ScoreAway != 0 {
		t.Errorf("撤销后比分应为 2:0，实际 %d:%d", m.ScoreHome, m.ScoreAway)
	}
	for i, w := range rotBefore {
		if m.Rotation[i] != w {
			t.Fatalf("撤销后轮转 %v，未恢复 %v", m.Rotation, rotBefore)
		}
	}
	if m.Subs[0].Position != 1 {
		t.Errorf("撤销后换人链位置应恢复为索引1，实际 %d", m.Subs[0].Position)
	}
	// 拖开的接发站位随快照恢复。
	if m.Placement["s0"] != "p4" || m.Placement["s3"] != "p1" {
		t.Errorf("撤销后接发站位未恢复: %+v", m.Placement)
	}
	// 依赖那次轮转的合法性提示必须一起恢复为2号位版本。
	if !hasWarningContaining(m.Warnings, "2号位") || hasWarningContaining(m.Warnings, "3号位") {
		t.Errorf("撤销后合法性提示未随轮转恢复: %v", m.Warnings)
	}
	last := m.Turns[len(m.Turns)-1]
	if last.No != 2 {
		t.Errorf("撤销后应停在第 2 回合，实际第 %d 回合", last.No)
	}

	// 一路撤销到开局应被拒绝。
	for m.Undo() == nil {
	}
	if err := m.Undo(); !errors.Is(err, ErrNoUndo) {
		t.Errorf("开局快照不可再撤销，got %v", err)
	}
}

func hasWarningContaining(warnings []string, frag string) bool {
	for _, w := range warnings {
		if strings.Contains(w, frag) {
			return true
		}
	}
	return false
}

// 被拦截的得分不落快照，撤销步数不受失败操作影响。
func TestBlockedScoreLeavesNoSnapshot(t *testing.T) {
	m := newTestMatch(t)
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	err := m.ScorePoint(Away) // 自由人将轮转到发球位
	if !errors.Is(err, ErrLiberoServe) {
		t.Fatalf("应拦截自由人发球，got %v", err)
	}
	if len(m.Turns) != 1 {
		t.Errorf("被拦截的得分不应产生回合快照，实际快照数 %d", len(m.Turns))
	}
	if m.Server != Home || m.RotCount != 0 {
		t.Errorf("被拦截后状态不得改变: server=%s rot=%d", m.Server, m.RotCount)
	}
}

// 自由人到前排：后排替换合法，轮转到前排/发球位前必须换回。
func TestLiberoFrontRowAndServe(t *testing.T) {
	m := newTestMatch(t)

	// 自由人不能直接上前排。
	for _, pos := range []int{2, 3, 4} {
		if err := m.LiberoSwap(pos); !errors.Is(err, ErrLiberoFront) {
			t.Errorf("%d号位应拦截自由人前排替换，got %v", pos+1, err)
		}
	}
	// 自由人不能在1号位（发球位）上场。
	if err := m.LiberoSwap(0); !errors.Is(err, ErrLiberoServe) {
		t.Errorf("1号位应拦截自由人发球，got %v", err)
	}

	// 5号位（后排）替换 p2 合法，并保留被替队员身份。
	if err := m.LiberoSwap(1); err != nil {
		t.Fatalf("LiberoSwap(5号位): %v", err)
	}
	lib := m.ActiveLibero()
	if lib == nil || lib.CourtID != "p2" || lib.BenchID != "l" {
		t.Fatalf("自由人替换链未保留被替队员身份: %+v", lib)
	}

	// 夺权轮转将把自由人从5号位带到4号位（前排），必须拦截。
	err := m.ScorePoint(Away)
	if !errors.Is(err, ErrFrontRotation) {
		t.Fatalf("应拦截自由人轮转到前排，got %v", err)
	}
	if len(m.Warnings) == 0 {
		t.Error("拦截时应同步给出前排换回提示")
	}

	// 换回后原队员身份恢复，轮转放行。
	if err := m.LiberoSwap(1); err != nil {
		t.Fatalf("LiberoSwap back: %v", err)
	}
	if m.Occupant(1) != "p2" {
		t.Errorf("换回后5号位应为 p2，实际 %s", m.Occupant(1))
	}
	if err := m.ScorePoint(Away); err != nil {
		t.Fatalf("换回后得分应放行: %v", err)
	}
}

// 自由人在场上时不能用普通换人洗掉替换链。
func TestNormalSubCannotWashLiberoChain(t *testing.T) {
	m := newTestMatch(t)
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	err := m.NormalSub("X", "b1", 5)
	if !errors.Is(err, ErrChainBlocked) {
		t.Fatalf("应拦截普通换人清洗自由人链，got %v", err)
	}
	// 其他位置的普通换人不受影响。
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatalf("无关位置普通换人应放行: %v", err)
	}
}

// 普通换人同一局只能原搭档互换。
func TestPairingLockedWithinSet(t *testing.T) {
	m := newTestMatch(t)

	if err := m.NormalSub("A", "b1", 3); err != nil { // b1 ↔ p4
		t.Fatalf("首次登记组合 A: %v", err)
	}
	// 同一组合换别人不行。
	if err := m.NormalSub("A", "b2", 3); !errors.Is(err, ErrPairMismatch) {
		t.Errorf("应拦截非原搭档，got %v", err)
	}
	// 同一替补在另一位置登记也不行（该位置 courtID 不同 → 搭档不符）。
	if err := m.NormalSub("A", "b1", 2); !errors.Is(err, ErrPairMismatch) {
		t.Errorf("组合 A 换位置应因搭档不符被拦截，got %v", err)
	}
	// 另一个组合可以正常登记。
	if err := m.NormalSub("B", "b2", 4); err != nil {
		t.Fatalf("组合 B 应可登记: %v", err)
	}
	// 原搭档在原位换回合法。
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatalf("原搭档换回应放行: %v", err)
	}
	if m.normalSubAt(3) != nil {
		t.Error("换回后该位置不应再有生效替换")
	}
	// 再次换上仍是同一对搭档，组合记录继续生效。
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatalf("同搭档再次换入应放行: %v", err)
	}
}

// 自由人替换随轮转移动，被替队员身份始终保留。
func TestLiberoIdentitySurvivesRotation(t *testing.T) {
	m := newTestMatch(t)
	if err := m.LiberoSwap(5); err != nil { // 6号位替 p6
		t.Fatal(err)
	}
	if err := m.LiberoSwap(5); err != nil { // 立即换回以便轮转
		t.Fatal(err)
	}
	// 轮转两次后再在新后排位置替换 p1。
	if err := m.ScorePoint(Away); err != nil {
		t.Fatal(err)
	}
	// 轮转后 p1 在2号位（索引1，后排）。
	if m.Rotation[1] != "p1" {
		t.Fatalf("轮转后 p1 应在2号位，实际 %s", m.Rotation[1])
	}
	if err := m.LiberoSwap(1); err != nil {
		t.Fatal(err)
	}
	lib := m.ActiveLibero()
	if lib.CourtID != "p1" {
		t.Fatalf("替换链应保留 p1 身份，got %s", lib.CourtID)
	}
	if err := m.LiberoSwap(1); err != nil {
		t.Fatal(err)
	}
	if m.Occupant(1) != "p1" {
		t.Errorf("换回后应恢复 p1，got %s", m.Occupant(1))
	}
}

// 拖动接发站位不改变轮转序号。
func TestPlacementDragKeepsRotation(t *testing.T) {
	m := newTestMatch(t)
	rotBefore := append([]string(nil), m.Rotation...)
	if err := m.MovePlacement(PlacementSlot(0), PlacementSlot(4)); err != nil {
		t.Fatal(err)
	}
	for i := range rotBefore {
		if m.Rotation[i] != rotBefore[i] {
			t.Fatalf("拖动站位改变了轮转序号: %v -> %v", rotBefore, m.Rotation)
		}
	}
	if m.Placement["s0"] != "p5" || m.Placement["s4"] != "p1" {
		t.Errorf("接发站位未互换: s0=%s s4=%s", m.Placement["s0"], m.Placement["s4"])
	}
}

// 上下场必须同步接发站位：场下队员不能残留在实际站位里，换回后布局还原。
func TestSubstitutionsSyncPlacementLayer(t *testing.T) {
	m := newTestMatch(t)

	// 普通换人 b1 顶替 p4：站位层里 p4 所在槽位应变为 b1。
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatal(err)
	}
	if m.Placement["s3"] != "b1" {
		t.Fatalf("换上后站位层应出现 b1，实际 s3=%s", m.Placement["s3"])
	}
	// 原搭档换回：b1 消失，p4 回到同一槽位。
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatal(err)
	}
	if m.Placement["s3"] != "p4" {
		t.Fatalf("换回后站位层应恢复 p4，实际 s3=%s", m.Placement["s3"])
	}

	// 自由人在6号位替换 p6。
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	if m.Placement["s5"] != "l" {
		t.Fatalf("自由人上场后 s5 应为自由人，实际 %s", m.Placement["s5"])
	}
	// 教练在自由人在场期间拖开别的站位，该布局在换回后应保留。
	if err := m.MovePlacement(PlacementSlot(0), PlacementSlot(2)); err != nil {
		t.Fatal(err)
	}
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	if m.Placement["s5"] != "p6" {
		t.Errorf("自由人换回后 s5 应恢复 p6，实际 %s", m.Placement["s5"])
	}
	for _, id := range m.Placement {
		if id == "l" {
			t.Fatal("换回后实际站位中不应再出现自由人")
		}
	}
	// 拖动过的其余槽位保持不变。
	if m.Placement["s0"] != "p3" || m.Placement["s2"] != "p1" {
		t.Errorf("换回不应破坏教练拖好的其余站位: %+v", m.Placement)
	}
}

// 局结束：替换资格清空，上一局回放仍可按回合查看。
func TestEndSetClearsEligibilityKeepsReplay(t *testing.T) {
	m := newTestMatch(t)
	if err := m.NormalSub("A", "b1", 3); err != nil {
		t.Fatal(err)
	}
	if err := m.ScorePoint(Home); err != nil {
		t.Fatal(err)
	}
	snapCount := len(m.Turns)
	if err := m.EndSet("2026-12-06T10:00:00Z"); err != nil {
		t.Fatalf("EndSet: %v", err)
	}
	if len(m.Sets) != 1 {
		t.Fatal("应归档一局")
	}
	archived := m.Sets[0]
	if len(archived.Turns) != snapCount {
		t.Errorf("归档回放应保留 %d 个回合，实际 %d", snapCount, len(archived.Turns))
	}
	// 回放中仍能看到当时的换人队形。
	found := false
	for _, turn := range archived.Turns {
		for _, s := range turn.Subs {
			if s.PairKey == "A" && s.BenchID == "b1" {
				found = true
			}
		}
	}
	if !found {
		t.Error("上一局回放中找不到当时的普通换人队形")
	}
	// 新一局资格清空：组合 A 可以重新登记给不同搭档。
	if len(m.Pairings) != 0 || len(m.Subs) != 0 {
		t.Fatal("新一局替换资格未清空")
	}
	if err := m.NormalSub("A", "b2", 0); err != nil {
		t.Fatalf("新局应允许重新登记组合 A: %v", err)
	}
	if m.CurrentSet != 2 || m.ScoreHome != 0 || m.ScoreAway != 0 {
		t.Errorf("新一局比分/局号未复位: set=%d %d:%d", m.CurrentSet, m.ScoreHome, m.ScoreAway)
	}
}

// 保存后重新加载，仍可按回合查看当时队形。
func TestStoreRoundTripAndReplay(t *testing.T) {
	dir := filepath.Join(t.TempDir(), "boards")
	store, err := NewStore(dir)
	if err != nil {
		t.Fatal(err)
	}
	m := newTestMatch(t)
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	if err := m.LiberoSwap(5); err != nil {
		t.Fatal(err)
	}
	// 先拖开接发站位；随后主队得分（继续发球、不轮转、不复位站位），
	// 该站位随下一次得分定格进回合快照。
	if err := m.MovePlacement("s0", "s3"); err != nil {
		t.Fatal(err)
	}
	if err := m.ScorePoint(Home); err != nil {
		t.Fatal(err)
	}
	if err := store.Save(m); err != nil {
		t.Fatalf("Save: %v", err)
	}
	loaded, err := store.Load("t1")
	if err != nil {
		t.Fatalf("Load: %v", err)
	}
	if loaded.RotCount != 0 || loaded.Server != Home || loaded.ScoreHome != 1 {
		t.Fatalf("重载状态错误: rot=%d server=%s score=%d:%d", loaded.RotCount, loaded.Server, loaded.ScoreHome, loaded.ScoreAway)
	}
	// 按回合回放：第 0 回合是开局，末回合包含拖动后的接发站位。
	first := loaded.Turns[0]
	if first.No != 0 || first.Placement["s0"] != "p1" {
		t.Errorf("开局回放异常: %+v", first)
	}
	last := loaded.Turns[len(loaded.Turns)-1]
	if last.Placement["s0"] != "p4" || last.Placement["s3"] != "p1" {
		t.Errorf("末回合接发站位未保留: %+v", last.Placement)
	}
	ids, err := store.List()
	if err != nil || len(ids) != 1 || ids[0] != "t1" {
		t.Errorf("List = %v, %v", ids, err)
	}
	// 路径穿越防护。
	if err := store.Save(&Match{ID: "../evil"}); !errors.Is(err, os.ErrInvalid) {
		t.Errorf("非法 ID 应被拒绝，got %v", err)
	}
}

// 示例训练过程的内置自检与归档完整性。
func TestDemoScenario(t *testing.T) {
	m, events, err := BuildDemoMatch()
	if err != nil {
		t.Fatalf("BuildDemoMatch: %v", err)
	}
	if len(events) == 0 {
		t.Fatal("示例过程应包含操作日志")
	}
	blocked := 0
	for _, e := range events {
		if !e.OK {
			blocked++
		}
	}
	if blocked < 3 {
		t.Errorf("示例应至少演示 3 次规则拦截，实际 %d", blocked)
	}
	if len(m.Sets) != 1 || len(m.Sets[0].Turns) != 7 {
		t.Fatalf("归档局回放不完整: %+v", m.Sets)
	}
	if m.CurrentSet != 2 {
		t.Fatalf("示例结束时应处于第 2 局，实际 %d", m.CurrentSet)
	}
}

// 初始轮转不允许自由人入场。
func TestNewMatchRejectsLiberoInRotation(t *testing.T) {
	rot := []string{"p1", "p2", "p3", "p4", "p5", "l"}
	if _, err := NewMatch("x", testRoster(), "l", rot, Home); err == nil {
		t.Fatal("自由人进入初始轮转应被拒绝")
	}
}

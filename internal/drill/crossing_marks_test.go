package drill

import (
	"strings"
	"testing"
)

// bottomLeftToR4 是 T1 从出口 A 经回路南廊进入教室4 的脚本路径。
var pathT1ToR4 = []string{"C_W", "C_L6", "C_SW", "C_B1", "R4"}

// bottomRightToR4 是 T2 从出口 B 经回路南廊到教室4 的脚本路径（用于同房间多来源）。
var pathT2ToR4 = []string{"C_E", "C_SE", "C_B2", "C_B1", "R4"}

// TestSearchMarksBoundToTeamAndRound 验证：
// 搜索完成绑定 (轮次, 房间, 队伍)；一队退回不清除他队记录；
// 撤回误标只删该队来源；重置轮次清空且新轮次不携带旧标记。
func TestSearchMarksBoundToTeamAndRound(t *testing.T) {
	s := MustNewDefaultStore()

	mustMovePath(t, s, "team-1", pathT1ToR4...)
	if _, err := s.MarkSearch("team-1", "R4"); err != nil {
		t.Fatalf("T1 标记 R4 失败：%v", err)
	}
	mustMovePath(t, s, "team-2", pathT2ToR4...)
	if _, err := s.MarkSearch("team-2", "R4"); err != nil {
		t.Fatalf("T2 标记 R4 失败：%v", err)
	}

	// 不在房间内不能标记（T3 在出口）。
	if _, err := s.MarkSearch("team-3", "R4"); err == nil {
		t.Fatal("T3 不在 R4，标记应被拒绝")
	}

	v := s.Snapshot()
	if len(v.Marks) != 2 {
		t.Fatalf("应有两条来源记录，实际 %d：%+v", len(v.Marks), v.Marks)
	}
	// 同房间 R4 有两个不同队伍来源。
	sources := map[string]bool{}
	for _, m := range v.Marks {
		if m.Round != 1 || m.RoomID != "R4" {
			t.Fatalf("标记归属错误：%+v", m)
		}
		sources[m.TeamID] = true
	}
	if !sources["team-1"] || !sources["team-2"] {
		t.Fatalf("R4 的搜索来源应包含 T1/T2，实际 %v", sources)
	}

	// T1 退回走廊（回到已搜房间之外），其记录与 T2 的记录都必须保留。
	if _, err := s.Move("team-1", "C_B1"); err != nil {
		t.Fatalf("T1 退回移动失败：%v", err)
	}
	v = s.Snapshot()
	if len(v.Marks) != 2 {
		t.Fatalf("小队退回不得清除任何完成记录，实际剩 %d 条", len(v.Marks))
	}
	t1View := v.Teams[0]
	if t1View.Current != "C_B1" || t1View.SearchCount != 1 {
		t.Fatalf("T1 位置/计数错误：current=%s count=%d", t1View.Current, t1View.SearchCount)
	}

	// 撤回 T1 的误标：只删 T1 来源，T2 对 R4 的完成记录必须还在。
	if _, err := s.UndoMark("team-1", "R4"); err != nil {
		t.Fatalf("撤回 T1 标记失败：%v", err)
	}
	v = s.Snapshot()
	if len(v.Marks) != 1 || v.Marks[0].TeamID != "team-2" || v.Marks[0].RoomID != "R4" {
		t.Fatalf("撤回应只删除 T1 来源，剩余应为 T2/R4，实际 %+v", v.Marks)
	}
	// 重复撤回同一来源应报错，而不是误删他队。
	if _, err := s.UndoMark("team-1", "R4"); err == nil {
		t.Fatal("撤回不存在的 T1 来源应返回规则错误")
	}
	// T2 的来源仍可独立撤回。
	if _, err := s.UndoMark("team-2", "R4"); err != nil {
		t.Fatalf("撤回 T2 标记失败：%v", err)
	}
	if len(s.Snapshot().Marks) != 0 {
		t.Fatal("两条来源都撤回后标记应为空")
	}

	// 重新建立一轮内的标记，然后重置：旧轮次标记不得带入新轮次。
	mustMovePath(t, s, "team-1", "R4") // T1 已在 C_B1，再进 R4
	if _, err := s.MarkSearch("team-1", "R4"); err != nil {
		t.Fatal(err)
	}
	if v := s.Snapshot(); v.Round.Number != 1 || len(v.Marks) != 1 {
		t.Fatalf("重置前应在第 1 轮且有 1 条标记，round=%d marks=%d", v.Round.Number, len(v.Marks))
	}
	v = s.ResetRound()
	if v.Round.Number != 2 {
		t.Fatalf("重置后轮次应为 2，实际 %d", v.Round.Number)
	}
	if len(v.Marks) != 0 {
		t.Fatalf("重置轮次必须清空全部标记，实际残留 %+v", v.Marks)
	}
	for _, tv := range v.Teams {
		if len(tv.Rope) != 0 || tv.Current != tv.TeamSeedStart() {
			t.Fatalf("重置后小队 %s 应回到出发节点且绳链清空：current=%s rope=%d",
				tv.ID, tv.Current, len(tv.Rope))
		}
	}
	for eid, closed := range v.Doors {
		if closed {
			t.Fatalf("重置后门 %s 应恢复开启", eid)
		}
	}

	// 新轮次的标记带新一轮号，与上一轮无关。
	mustMovePath(t, s, "team-1", pathT1ToR4...)
	if _, err := s.MarkSearch("team-1", "R4"); err != nil {
		t.Fatal(err)
	}
	v = s.Snapshot()
	if len(v.Marks) != 1 || v.Marks[0].Round != 2 || v.Marks[0].TeamID != "team-1" {
		t.Fatalf("新轮次标记应绑定 Round=2，实际 %+v", v.Marks)
	}
}

// TeamSeedStart 仅用于测试断言：从默认场景取该队出发节点。
func (tv TeamView) TeamSeedStart() string {
	for _, seed := range DefaultScenario().Teams {
		if seed.ID == tv.ID {
			return seed.StartNode
		}
	}
	return ""
}

// TestCrossingTeamsSwapAndDualDoorClosure 复现任务要求的“交叉小队”脚本：
// T1 走南廊西段进 R4，T2 走南廊东段进 R5；随后两队在回路南廊相向交叉、
// 互换房间并各自留下多来源标记；教员关闭两个出口门后，每队都只能因自己绳链上的门被切断
// 而需要退回，且 T1 不能借用 T2 铺过的东段绳链。
func TestCrossingTeamsSwapAndDualDoorClosure(t *testing.T) {
	s := MustNewDefaultStore()

	// 第一阶段：分别进入 R4 / R5 并标记。
	mustMovePath(t, s, "team-1", pathT1ToR4...)
	if _, err := s.MarkSearch("team-1", "R4"); err != nil {
		t.Fatal(err)
	}
	mustMovePath(t, s, "team-2", []string{"C_E", "C_SE", "C_B2", "R5"}...)
	if _, err := s.MarkSearch("team-2", "R5"); err != nil {
		t.Fatal(err)
	}

	// 交叉与换房：
	// T2 从 R5 退回 C_B2 再到 C_B1（经过 E_B2）；
	// T1 从 R4 退回 C_B1，再沿 E_B2 到 C_B2（与 T2 在同一走廊段相向交叉）；
	// T1 进入 R5 并标记（R5 的第二个来源）；T2 进入 R4 并标记（R4 的第二个来源）。
	mustMovePath(t, s, "team-2", "C_B2", "C_B1")
	mustMovePath(t, s, "team-1", "C_B1", "C_B2", "R5")
	if _, err := s.MarkSearch("team-1", "R5"); err != nil {
		t.Fatal(err)
	}
	mustMovePath(t, s, "team-2", "R4")
	if _, err := s.MarkSearch("team-2", "R4"); err != nil {
		t.Fatal(err)
	}

	v := s.Snapshot()
	if len(v.Marks) != 4 {
		t.Fatalf("交叉换房后应有 4 条来源记录，实际 %d", len(v.Marks))
	}
	key := map[string]bool{}
	for _, m := range v.Marks {
		key[m.RoomID+"|"+m.TeamID] = true
	}
	for _, want := range []string{"R4|team-1", "R4|team-2", "R5|team-1", "R5|team-2"} {
		if !key[want] {
			t.Errorf("缺少搜索来源 %s；现有 %v", want, key)
		}
	}

	// 交叉检测：T1/T2 应被识别为绳链共用 E_B2、D4、D5 并在多个节点交汇。
	var crossing *Crossing
	for i := range v.Crossings {
		c := v.Crossings[i]
		if (c.TeamA == "team-1" && c.TeamB == "team-2") || (c.TeamA == "team-2" && c.TeamB == "team-1") {
			crossing = &c
		}
	}
	if crossing == nil {
		t.Fatalf("应检测到 T1/T2 绳链交叉，crossings=%+v", v.Crossings)
	}
	shared := map[string]bool{}
	for _, seg := range crossing.SharedEdges {
		shared[seg.EdgeID] = true
	}
	for _, want := range []string{"E_B2", "D4", "D5"} {
		if !shared[want] {
			t.Errorf("交叉共用段应包含 %s，实际 %v", want, shared)
		}
	}

	// 只关出口门 A：T1 绳链经 DA 被切断；T2 自己的绳链经 DB 仍连通出口 B。
	if _, err := s.SetDoor("DA", true); err != nil {
		t.Fatal(err)
	}
	v = s.Snapshot()
	e1 := escapeByTeam(v, "team-1")
	e2 := escapeByTeam(v, "team-2")
	if e1.Status != EscapeBlocked || !e1.NeedRetreat {
		t.Fatalf("关 DA 后 T1 应 blocked/需退回：%+v", e1)
	}
	if len(e1.BlockedDoors) != 1 || e1.BlockedDoors[0].EdgeID != "DA" {
		t.Fatalf("T1 的阻断门应只有 DA（不得把 T2 绳链上的门算到 T1）：%+v", e1.BlockedDoors)
	}
	if e1.Retreat == nil || e1.Retreat.NodeID != "C_W" {
		t.Fatalf("T1 退回点应为 C_W，实际 %+v", e1.Retreat)
	}
	if e2.Status != EscapeOK {
		t.Fatalf("DA 关闭不应影响 T2 自有绳链回 EX_B：%+v", e2)
	}

	// 关键对照：此时整张地图（含 T2 铺过的南廊东段与出口 B 门）对 T1 当前位置 R5 仍有
	// 普通图路线到 EX_B，但那不是 T1 的绳链——T1 必须判为不可撤离。
	doors := map[string]bool{"DA": true, "DB": false}
	if !PlainGraphEscapeExists(DefaultScenario(), doors, "R5") {
		t.Fatal("对照前提：普通地图从 R5 经回路到出口 B 应存在路线")
	}
	if e1.Status == EscapeOK {
		t.Fatal("T1 不得借用地图上（或 T2 绳链上）未由本队铺设的路线")
	}

	// 再关出口门 B：两队各自被自己绳链上的门切断，屏幕必须分别解释原因与退回点。
	if _, err := s.SetDoor("DB", true); err != nil {
		t.Fatal(err)
	}
	v = s.Snapshot()
	e1 = escapeByTeam(v, "team-1")
	e2 = escapeByTeam(v, "team-2")
	e3 := escapeByTeam(v, "team-3") // T3 仍在 EX_A（出口节点本身）
	if e1.Status != EscapeBlocked || e2.Status != EscapeBlocked {
		t.Fatalf("双关门后 T1/T2 都应 blocked：T1=%s T2=%s", e1.Status, e2.Status)
	}
	if len(e1.BlockedDoors) != 1 || e1.BlockedDoors[0].EdgeID != "DA" {
		t.Fatalf("T1 仍应只被 DA 阻断：%+v", e1.BlockedDoors)
	}
	if len(e2.BlockedDoors) != 1 || e2.BlockedDoors[0].EdgeID != "DB" {
		t.Fatalf("T2 应只被 DB 阻断：%+v", e2.BlockedDoors)
	}
	if e2.Retreat == nil || e2.Retreat.NodeID != "C_E" {
		t.Fatalf("T2 退回点应为 C_E，实际 %+v", e2.Retreat)
	}
	joined1 := strings.Join(e1.Reasons, "\n")
	joined2 := strings.Join(e2.Reasons, "\n")
	if !strings.Contains(joined1, "出口门 A") || !strings.Contains(joined1, "第一小队") {
		t.Errorf("T1 解释应点名出口门 A 与本队名称：\n%s", joined1)
	}
	if !strings.Contains(joined2, "出口门 B") || !strings.Contains(joined2, "第二小队") {
		t.Errorf("T2 解释应点名出口门 B 与本队名称：\n%s", joined2)
	}
	if !strings.Contains(joined1, "未走路线") {
		t.Errorf("解释必须声明未铺绳路线不能冒充绳链：\n%s", joined1)
	}
	if e3.Status != EscapeOK {
		t.Fatalf("T3 一直在出口节点，应保持 ok：%+v", e3)
	}

	// 日志中应能看到关门重算与交叉过程事件。
	logText := ""
	for _, l := range v.Log {
		logText += l.Text + "\n"
	}
	for _, want := range []string{"教员关闭了门「出口门 A」", "教员关闭了门「出口门 B」", "完成搜索并标记「会议室」"} {
		if !strings.Contains(logText, want) {
			t.Errorf("事件日志缺少 %q", want)
		}
	}

	// 重置轮次：交叉脚本的全部状态清空，轮次递增。
	v = s.ResetRound()
	if v.Round.Number != 2 || len(v.Marks) != 0 || len(v.Crossings) != 0 {
		t.Fatalf("重置后应进入第 2 轮且标记/交叉清空：round=%d marks=%d crossings=%d",
			v.Round.Number, len(v.Marks), len(v.Crossings))
	}
	for _, e := range v.Escapes {
		if e.Status != EscapeOK {
			t.Errorf("重置后队伍 %s 回到出口应全部 ok，实际 %s", e.TeamID, e.Status)
		}
	}
}

// TestDoorStateIsPerRound 验证重置后门态恢复初始（全开），新一轮关门不影响旧轮语义。
func TestDoorStateIsPerRound(t *testing.T) {
	s := MustNewDefaultStore()
	if _, err := s.SetDoor("D3", true); err != nil {
		t.Fatal(err)
	}
	v := s.ResetRound()
	if v.Doors["D3"] {
		t.Fatal("重置后轮次的门状态必须恢复为开启")
	}
	if _, err := s.SetDoor("D3", true); err != nil {
		t.Fatal(err)
	}
	v = s.Snapshot()
	if !v.Doors["D3"] {
		t.Fatal("新一轮可以再次关门")
	}
}

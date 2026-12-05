package engine

import (
	"errors"
	"fmt"
)

// DemoEvent 记录示例训练过程中的一次操作（含被规则拦截的尝试）。
type DemoEvent struct {
	Seq    int    `json:"seq"`
	Action string `json:"action"`
	OK     bool   `json:"ok"`
	Detail string `json:"detail"`
}

// DemoRoster 返回示例名册：6 名场上队员、2 名替补、1 名自由人。
func DemoRoster() []Player {
	return []Player{
		{ID: "p1", Name: "周一"},
		{ID: "p2", Name: "吴二"},
		{ID: "p3", Name: "郑三"},
		{ID: "p4", Name: "王四"},
		{ID: "p5", Name: "冯五"},
		{ID: "p6", Name: "陈六"},
		{ID: "b1", Name: "替补·朱七"},
		{ID: "b2", Name: "替补·卫八"},
		{ID: "l", Name: "自由人·林守", Libero: true},
	}
}

// BuildDemoMatch 构造一局完整的示例训练过程：
// 含普通换人、自由人后排替换、自由人发球/前排拦截、替换链保护、
// 搭档限制、接发站位拖动、撤局归档与新局资格清空。
func BuildDemoMatch() (*Match, []DemoEvent, error) {
	rot := []string{"p1", "p2", "p3", "p4", "p5", "p6"}
	m, err := NewMatch("demo-training", DemoRoster(), "l", rot, Home)
	if err != nil {
		return nil, nil, err
	}
	log := []DemoEvent{}
	seq := 0
	record := func(action string, err error) {
		seq++
		ev := DemoEvent{Seq: seq, Action: action, OK: err == nil}
		if err != nil {
			ev.Detail = "被拦截：" + err.Error()
		} else {
			ev.Detail = m.Note
		}
		log = append(log, ev)
	}

	// 1) 普通换人：组合 A，替补 b1 在4号位顶替 p4。
	record("普通换人 A：b1 上，4号位", m.NormalSub("A", "b1", 3))
	// 2) 主队得分，继续发球，不轮转。
	record("主队得分", m.ScorePoint(Home))
	// 3) 自由人在6号位（后排）替换 p6，被替队员身份保留。
	record("自由人在6号位替换 p6", m.LiberoSwap(5))
	// 4) 主队再得分，仍不轮转；自由人留在后排。
	record("主队得分", m.ScorePoint(Home))
	// 5) 客队得分夺得发球权：自由人下一次轮转会到1号位发球，必须拦截。
	err = m.ScorePoint(Away)
	record("客队得分（自由人未换回）", err)
	if !errors.Is(err, ErrLiberoServe) {
		return nil, nil, fmt.Errorf("示例校验失败：应拦截自由人发球，得到 %v", err)
	}
	// 6) 试图用普通换人洗掉自由人替换链，同样拦截。
	err = m.NormalSub("B", "b2", 5)
	record("普通换人介入自由人位置", err)
	if !errors.Is(err, ErrChainBlocked) {
		return nil, nil, fmt.Errorf("示例校验失败：应拦截替换链清洗，得到 %v", err)
	}
	// 7) 自由人在原位换回 p6。
	record("自由人换回 p6", m.LiberoSwap(5))
	// 8) 客队得分成立：顺时针轮转，客队发球。
	record("客队得分并轮转", m.ScorePoint(Away))
	// 9) 同一换人组合想用别的替补，违反原搭档互换。
	err = m.NormalSub("A", "b2", 4)
	record("组合 A 改用 b2", err)
	if !errors.Is(err, ErrPairMismatch) {
		return nil, nil, fmt.Errorf("示例校验失败：应拦截非原搭档互换，得到 %v", err)
	}
	// 10) 自由人在2号位（后排）替换 p1，下一轮转将到前排。
	record("自由人在2号位替换 p1", m.LiberoSwap(1))
	// 11) 客队继续得分，不轮转，自由人仍在后排。
	record("客队得分", m.ScorePoint(Away))
	// 12) 主队夺回发球权：自由人将到前排4号位，拦截并提示换回。
	err = m.ScorePoint(Home)
	record("主队得分（自由人将到前排）", err)
	if !errors.Is(err, ErrFrontRotation) {
		return nil, nil, fmt.Errorf("示例校验失败：应拦截自由人到前排，得到 %v", err)
	}
	// 13) 按提示换回 p1。
	record("自由人换回 p1", m.LiberoSwap(1))
	// 14) 主队得分成立，再次顺时针轮转。
	record("主队得分并轮转", m.ScorePoint(Home))
	// 15) 拖开接发站位：s0 与 s2 实际站位互换，轮转序号不变。
	record("接发站位拖动 s0↔s2", m.MovePlacement(PlacementSlot(0), PlacementSlot(2)))
	// 16) 原搭档把组合 A 换回。
	record("组合 A 原搭档换回", m.NormalSub("A", "b1", 5))
	// 17) 主队再得一分（继续发球、不轮转、不复位站位），
	//     把拖开的接发站位与当前队形定格进本局最后一个回合快照。
	record("主队得分并定格最终队形", m.ScorePoint(Home))

	// 自检：比分、轮转与回合数符合脚本预期。
	if m.ScoreHome != 4 || m.ScoreAway != 2 {
		return nil, nil, fmt.Errorf("示例校验失败：比分应为 4:2，实际 %d:%d", m.ScoreHome, m.ScoreAway)
	}
	wantRot := []string{"p5", "p6", "p1", "p2", "p3", "p4"}
	if !equalStrings(m.Rotation, wantRot) {
		return nil, nil, fmt.Errorf("示例校验失败：轮转应为 %v，实际 %v", wantRot, m.Rotation)
	}
	if len(m.Turns) != 7 {
		return nil, nil, fmt.Errorf("示例校验失败：本局应留下 7 个回合快照，实际 %d", len(m.Turns))
	}
	last := m.Turns[len(m.Turns)-1]
	wantFinalPlacement := map[string]string{"s0": "p1", "s1": "p6", "s2": "p5", "s3": "p2", "s4": "p3", "s5": "p4"}
	for slot, want := range wantFinalPlacement {
		if last.Placement[slot] != want {
			return nil, nil, fmt.Errorf("示例校验失败：末回合接发站位 %s 应为 %s，实际 %s（%+v）",
				slot, want, last.Placement[slot], last.Placement)
		}
	}
	for _, id := range last.Placement {
		if id == "b1" || id == "b2" || id == m.LiberoID {
			return nil, nil, fmt.Errorf("示例校验失败：末回合站位中残留场下队员 %s", id)
		}
	}

	// 18) 结束本局：归档回放，清空本局换人资格。
	record("结束第1局", m.EndSet("2026-12-06T10:00:00Z"))
	if len(m.Sets) != 1 || len(m.Sets[0].Turns) != 7 {
		return nil, nil, fmt.Errorf("示例校验失败：归档局回放不完整")
	}
	if len(m.Pairings) != 0 || len(m.Subs) != 0 {
		return nil, nil, fmt.Errorf("示例校验失败：新一局替换资格未清空")
	}
	// 19) 新一局里组合 A 可以重新登记给不同队员，证明资格已按局清空。
	record("第2局重新登记组合 A（b2↔p1）", m.NormalSub("A", "b2", 0))
	if p := m.findPairing("A"); p == nil || p.BenchID != "b2" || p.CourtID != "p1" {
		return nil, nil, fmt.Errorf("示例校验失败：新局应允许重新登记换人组合")
	}
	return m, log, nil
}

func equalStrings(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

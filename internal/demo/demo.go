// Package demo 固化演示材料：十三人签表与一次“半决赛上游纠错”剧本。
// 剧本既被 HTTP 服务用于预置演示数据，也被测试与 fixtures 生成器复用，
// 保证文档、页面与测试引用的是同一份固定步骤。
package demo

import (
	"fmt"

	"fencing-camp/internal/app"
	"fencing-camp/internal/bracket"
)

// DemoID 是演示签表的固定标识。
const DemoID = "demo-13"

// Players 返回十三种子选手的固定名单。
func Players() []bracket.Player {
	names := []string{
		"赵锋", "钱锐", "孙铭", "李剑", "周霆", "吴昊", "郑钧",
		"王瀚", "冯磊", "陈鹏", "褚越", "卫然", "蒋涛",
	}
	ps := make([]bracket.Player, len(names))
	for i, n := range names {
		ps[i] = bracket.Player{Seed: i + 1, Name: n}
	}
	return ps
}

// 13 人放入 16 位镜像签表后的首轮结构（空位于种子 14/15/16）：
//
//	r1m0 赵锋1  vs 空位      → 轮空，赵锋自动晋级
//	r1m1 王瀚8  vs 冯磊9     → 纠错点（误记冯磊胜，实际王瀚胜）
//	r1m2 李剑4  vs 蒋涛13
//	r1m3 周霆5  vs 卫然12
//	r1m4 钱锐2  vs 空位      → 轮空
//	r1m5 郑钧7  vs 陈鹏10
//	r1m6 孙铭3  vs 空位      → 轮空
//	r1m7 吴昊6  vs 褚越11    → 先录弃权再撤回，验证弃权≠未录入

// Step 是演示剧本中的一个固定步骤。
type Step struct {
	No         int                    `json:"no"`
	Kind       string                 `json:"kind"`
	Title      string                 `json:"title"`
	Detail     string                 `json:"detail"`
	Entry      *bracket.Entry         `json:"entry,omitempty"`
	Blocked    []bracket.BlockedMatch `json:"blocked,omitempty"`
	Allowed    *bool                  `json:"allowed,omitempty"`
	Sources    []bracket.Source       `json:"sources,omitempty"`
	Assertions []string               `json:"assertions,omitempty"`
}

// Transcript 是完整演示记录。
type Transcript struct {
	CaseID      string           `json:"caseId"`
	Title       string           `json:"title"`
	Players     []bracket.Player `json:"players"`
	BracketSize int              `json:"bracketSize"`
	Steps       []Step           `json:"steps"`
	FinalView   bracket.Snapshot `json:"finalView"`
}

func score(round, index, sa, sb int) bracket.Entry {
	return bracket.Entry{Round: round, Index: index, ScoreA: sa, ScoreB: sb}
}

func walk(round, index, loserSeed int) bracket.Entry {
	return bracket.Entry{Round: round, Index: index, Walkover: true, LoserSeed: loserSeed}
}

// LoadStageA 在给定服务上构建“纠错前”的演示状态：
// 十三人签表、首轮全部处理、八强与两场半决赛均已确认。
func LoadStageA(svc *app.Service) error {
	if _, err := svc.Create(DemoID, Players()); err != nil {
		return err
	}
	// 先在 r1m7 录一场弃权再撤回：验证弃权与未录入是两种状态，
	// 撤回弃权后依赖链重新计算（此时该场回到 pending，尚无下游）。
	if _, err := svc.SubmitEntry(DemoID, walk(1, 7, 6)); err != nil {
		return err
	}
	if _, err := svc.Revert(DemoID, 1, 7); err != nil {
		return err
	}
	planned := []bracket.Entry{
		score(1, 7, 11, 15), // 吴昊6 vs 褚越11：褚越 15:11 胜
		score(1, 1, 13, 15), // 王瀚8 vs 冯磊9：误填冯磊(9) 15:13 胜（纠错点）
		score(1, 2, 15, 12), // 李剑4 vs 蒋涛13：李剑胜
		score(1, 3, 15, 11), // 周霆5 vs 卫然12：周霆胜
		score(1, 5, 15, 9),  // 郑钧7 vs 陈鹏10：郑钧胜
		// 八强
		score(2, 0, 15, 10), // 赵锋1 vs 冯磊9：赵锋胜
		score(2, 1, 14, 15), // 李剑4 vs 周霆5：周霆胜
		score(2, 2, 15, 9),  // 钱锐2 vs 郑钧7：钱锐胜
		score(2, 3, 10, 15), // 孙铭3 vs 褚越11：褚越胜
		// 半决赛：先确认不受影响的下半区，再确认上半区
		score(3, 1, 15, 13), // 钱锐2 vs 褚越11：钱锐胜（纠错全程保持原样）
		score(3, 0, 15, 12), // 赵锋1 vs 周霆5：赵锋胜
	}
	for _, e := range planned {
		if _, err := svc.SubmitEntry(DemoID, e); err != nil {
			return fmt.Errorf("stageA 录入 r%dm%d 失败: %w", e.Round, e.Index, err)
		}
	}
	return nil
}

// Run 执行完整纠错剧本并返回逐步记录，供页面 /api/demo 与 fixture 生成使用。
func Run() (*Transcript, error) {
	svc := app.New()
	if err := LoadStageA(svc); err != nil {
		return nil, err
	}
	t := &Transcript{
		CaseID:      DemoID,
		Title:       "十三人签表：半决赛上游纠错",
		Players:     Players(),
		BracketSize: 16,
	}
	add := func(kind, title, detail string, opts ...func(*Step)) Step {
		st := Step{No: len(t.Steps) + 1, Kind: kind, Title: title, Detail: detail}
		for _, o := range opts {
			o(&st)
		}
		t.Steps = append(t.Steps, st)
		return st
	}
	withEntry := func(e bracket.Entry) func(*Step) {
		return func(s *Step) { s.Entry = &e }
	}
	withAssertions := func(a ...string) func(*Step) {
		return func(s *Step) { s.Assertions = a }
	}

	add("stage-a", "纠错前状态已就绪",
		"13 人放入 16 位镜像签表，产生 3 个轮空；首轮、八强、两场半决赛均已确认。",
		withAssertions(
			"签表容量为 16，轮空 3 场：r1m0→赵锋(1)、r1m4→钱锐(2)、r1m6→孙铭(3)",
			"r1m1 误记为冯磊(9) 15:13 王瀚(8)，实际胜者应为王瀚",
			"半决赛 r3m0 赵锋胜、r3m1 钱锐胜",
		))

	// 拟议的纠正：首轮 r1m1 改判王瀚(8) 15:13 获胜。
	correction := score(1, 1, 15, 13)
	prev, err := svc.PreviewEntry(DemoID, correction)
	if err != nil {
		return nil, err
	}
	blockedStep := add("preview-blocked", "预览改判 r1m1：被下游成绩阻塞",
		"冯磊→王瀚的胜者变更会传导到 r2m0 与 r3m0，预览拒绝直接覆写旧比分。",
		withEntry(correction),
		withAssertions(
			"预览 allowed=false，受影响对阵 2 场：r2m0、r3m0",
			"阻塞清单逐场列出既有比分，不能把新选手替进旧比分",
		))
	blockedStep.Blocked = prev.Blocked
	allowed := prev.Allowed
	blockedStep.Allowed = &allowed

	if _, err := svc.SubmitEntry(DemoID, correction); err == nil {
		return nil, fmt.Errorf("被阻塞的改判不应提交成功")
	} else {
		add("submit-rejected", "直接提交改判被拒绝",
			"服务端返回 ErrBlocked："+err.Error(),
			withEntry(correction))
	}

	// 逐场撤销：先半决赛，再八强。
	if _, err := svc.Revert(DemoID, 3, 0); err != nil {
		return nil, err
	}
	add("revert", "撤销半决赛 r3m0",
		"r3m0 回到未录入、比分清空；此时再预览改判仍被 r2m0 阻塞。",
		withAssertions("r3m0 状态恢复 pending"))

	prev, err = svc.PreviewEntry(DemoID, correction)
	if err != nil {
		return nil, err
	}
	mid := add("preview-blocked", "再次预览：仍有一场阻塞",
		"半决赛已撤销，八强 r2m0 仍保留冯磊参赛的旧比分。",
		withEntry(correction))
	mid.Blocked = prev.Blocked
	allowed = prev.Allowed
	mid.Allowed = &allowed

	if _, err := svc.Revert(DemoID, 2, 0); err != nil {
		return nil, err
	}
	add("revert", "撤销八强 r2m0",
		"r2m0 回到未录入；上半区依赖链已全部松开，下半区 r3m1 从未被触碰。",
		withAssertions("r3m1 仍为 finished，钱锐(2) 15:13 褚越(11) 保持原样"))

	prev, err = svc.PreviewEntry(DemoID, correction)
	if err != nil {
		return nil, err
	}
	okStep := add("preview-allowed", "第三次预览：改判允许提交",
		"下游已无确认成绩，试算显示 r1m1 胜者变为王瀚(8)，r2m0 右槽位自动更新为王瀚。",
		withEntry(correction),
		withAssertions("预览 allowed=true，r2m0 阵容为赵锋(1) vs 王瀚(8)"))
	allowed = prev.Allowed
	okStep.Allowed = &allowed

	if _, err := svc.SubmitEntry(DemoID, correction); err != nil {
		return nil, err
	}
	add("submit", "提交改判",
		"r1m1 更正为王瀚 15:13 冯磊；轮空链重新推进，赵锋仍经 r1m0 轮空进入 r2m0 左槽位。",
		withEntry(correction),
		withAssertions("r1m1 胜者=8，r2m0 阵容 1 vs 8，状态 pending"))

	view, err := svc.Get(DemoID)
	if err != nil {
		return nil, err
	}
	if m := view.Rounds[2][1]; m.Winner != 2 || m.Status != bracket.StatusFinished {
		return nil, fmt.Errorf("下半区半决赛被误改：%+v", m)
	}
	add("assert", "核对另一半签表",
		"r3m1 钱锐 vs 褚越的确认成绩未受任何影响。",
		withAssertions("r3m1 胜者仍为 2 号钱锐，比分 15:13，状态 finished"))

	src, err := svc.Sources(DemoID, 2, 0)
	if err != nil {
		return nil, err
	}
	srcStep := add("sources", "查看 r2m0 成绩来源",
		"左槽位来自轮空自动晋级，右槽位来自首轮改判后的胜者。")
	srcStep.Sources = src

	// 重赛被撤销的两场。
	replay := []bracket.Entry{
		score(2, 0, 14, 15), // 赵锋1 vs 王瀚8：王瀚胜
		score(3, 0, 15, 11), // 王瀚8 vs 周霆5：王瀚胜
	}
	for _, e := range replay {
		if _, err := svc.SubmitEntry(DemoID, e); err != nil {
			return nil, err
		}
	}
	add("replay", "重赛八强与半决赛",
		"r2m0 王瀚 15:14 赵锋；r3m0 王瀚 15:11 周霆。决赛阵容随之更新。",
		withAssertions("决赛 r4m0 阵容为王瀚(8) vs 钱锐(2)，等待录入"))

	final, err := svc.Get(DemoID)
	if err != nil {
		return nil, err
	}
	fm := final.Rounds[3][0]
	if fm.SlotA != 8 || fm.SlotB != 2 {
		return nil, fmt.Errorf("决赛槽位异常：%+v", fm)
	}
	t.FinalView = final.View()
	return t, nil
}

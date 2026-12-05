package sim

import (
	"encoding/json"
	"math"
	"os"
	"path/filepath"
	"testing"
)

// stepEngine 以固定步长推进到最多 maxSeconds 逻辑秒，着陆则提前结束。
func stepEngine(t *testing.T, e *Engine, dt, maxSeconds float64) {
	t.Helper()
	n := int(math.Ceil(maxSeconds/dt)) + 1
	for i := 0; i < n; i++ {
		e.Step(dt)
		if s := e.Snapshot(); s.Status == StatusLanded {
			return
		}
	}
}

func loadScenarioFile(t *testing.T, name string) *Scenario {
	t.Helper()
	data, err := os.ReadFile(filepath.Join("..", "..", "scenarios", name))
	if err != nil {
		t.Fatalf("读取剧本 %s 失败: %v", name, err)
	}
	sc, err := ParseScenario(data)
	if err != nil {
		t.Fatalf("解析剧本 %s 失败: %v", name, err)
	}
	return sc
}

// TestGeometrySegmentRect 验证围栏线段相交的基本几何行为。
func TestGeometrySegmentRect(t *testing.T) {
	f := Fence{X0: -55, Y0: -40, X1: -35, Y1: 40, Top: 60}
	// 横穿围栏的航线
	te, _, ok := segmentRectEntry(Point2{X: -90, Y: 0}, Point2{X: 0, Y: 0}, f)
	if !ok {
		t.Fatal("横穿线段应与矩形相交")
	}
	wantT := float64(-55-(-90)) / float64(0-(-90)) // 35/90
	if math.Abs(te-wantT) > 1e-9 {
		t.Fatalf("入口参数 t=%v, want %v", te, wantT)
	}
	// 不相交的航线（从北侧绕过）
	if _, _, ok := segmentRectEntry(Point2{X: -90, Y: 100}, Point2{X: 0, Y: 100}, f); ok {
		t.Fatal("y=100 的航线不应与 y[−40,40] 围栏相交")
	}
	// 高度足够时不算冲突
	_, _, blocked := pathBlockedByFence(Pose{X: -90, Y: 0, Alt: 70}, Point2{X: 0, Y: 0}, f)
	if blocked {
		t.Fatal("高度 70 >= 围栏顶 60，应可越障，不应判定冲突")
	}
	_, _, blocked = pathBlockedByFence(Pose{X: -90, Y: 0, Alt: 40}, Point2{X: 0, Y: 0}, f)
	if !blocked {
		t.Fatal("高度 40 < 围栏顶 60 且航线穿围栏，应判定冲突")
	}
}

// TestPublicFixtureSampleRule 直接核对仓库公开夹具 fixtures/sample.json
// 的约定：link=restored 且 takeover=false 时，expectedMode 必须仍是 return-home。
func TestPublicFixtureSampleRule(t *testing.T) {
	data, err := os.ReadFile(filepath.Join("..", "..", "fixtures", "sample.json"))
	if err != nil {
		t.Fatalf("读取 fixtures/sample.json: %v", err)
	}
	var sample struct {
		Mode         string `json:"mode"`
		Phase        string `json:"phase"`
		Link         string `json:"link"`
		Takeover     bool   `json:"takeover"`
		ExpectedMode string `json:"expectedMode"`
	}
	if err := json.Unmarshal(data, &sample); err != nil {
		t.Fatalf("解析 sample.json: %v", err)
	}
	if sample.Link != "restored" || sample.Takeover {
		t.Fatalf("夹具前提不符: %+v", sample)
	}
	// 用引擎复现夹具处境：失联返航 → 链路恢复 → 未接管。
	e := NewEngine(DefaultConfig())
	if err := e.Command(Command{Cmd: "start"}); err != nil {
		t.Fatal(err)
	}
	if err := e.Command(Command{Cmd: "link_lost"}); err != nil {
		t.Fatal(err)
	}
	if err := e.Command(Command{Cmd: "link_restored"}); err != nil {
		t.Fatal(err)
	}
	s := e.Snapshot()
	if string(s.Link) != "ok" {
		t.Fatalf("链路应恢复为 ok，got %s", s.Link)
	}
	if string(s.Mode) != sample.ExpectedMode {
		t.Fatalf("未明确接管时模式必须保持 %q（夹具 expectedMode），got %q", sample.ExpectedMode, s.Mode)
	}
	if s.Takeover {
		t.Fatal("链路恢复不得自动置 takeover=true")
	}
	// 学生明确接管后才退出返航。
	if err := e.Command(Command{Cmd: "takeover"}); err != nil {
		t.Fatal(err)
	}
	s = e.Snapshot()
	if s.Mode != ModeManual || s.Phase != PhaseNone || !s.Takeover {
		t.Fatalf("明确接管后应进入手动且清除返航阶段，got mode=%s phase=%s takeover=%v", s.Mode, s.Phase, s.Takeover)
	}
}

// TestReturnLinkFenceScenario 执行主材料：回程恢复链路 + 围栏冲突等待 + 显式交权。
func TestReturnLinkFenceScenario(t *testing.T) {
	sc := loadScenarioFile(t, "case_return_link_fence.json")
	e := NewEngine(sc.Config)
	e.LoadScenario(sc)
	stepEngine(t, e, 0.1, 24)

	s := e.Snapshot()
	if s.Mode != ModeManual {
		t.Fatalf("剧本末尾学生接管后应为 manual，got %s", s.Mode)
	}

	// 必须出现 wait-fence 阶段，且停在围栏外。
	var sawWait bool
	for _, ev := range s.Events {
		if ev.PhaseTo == PhaseWaitFence {
			sawWait = true
			if ev.Wait == nil {
				t.Fatal("围栏等待事件必须携带 WaitInfo 解释数据")
			}
			if ev.Wait.ReturnAlt >= ev.Wait.FenceTop {
				t.Fatalf("等待前提应是返航高度 < 围栏顶: %v", ev.Wait)
			}
		}
		if ev.Reason == "" {
			t.Fatalf("事件 %d (%s) 缺少原因", ev.Seq, ev.Title)
		}
	}
	if !sawWait {
		t.Fatal("应进入 wait-fence 等待状态")
	}

	// 永远不得进入围栏水平投影（RTH 各阶段帧）。
	for _, f := range e.Replay().Frames {
		if f.Mode == ModeReturnHome && (f.Phase == PhaseReturn || f.Phase == PhaseWaitFence || f.Phase == PhaseClimb) {
			inside := f.X >= sc.Config.Fence.X0 && f.X <= sc.Config.Fence.X1 &&
				f.Y >= sc.Config.Fence.Y0 && f.Y <= sc.Config.Fence.Y1
			if inside && f.Alt < sc.Config.Fence.Top {
				t.Fatalf("无人机穿越了围栏禁飞体: frame t=%.2f pos=(%.2f,%.2f) alt=%.2f phase=%s", f.T, f.X, f.Y, f.Alt, f.Phase)
			}
			if f.Phase == PhaseWaitFence {
				if f.X > sc.Config.Fence.X0-1e-6 {
					t.Fatalf("等待点应在围栏边界外，got x=%.2f fence.X0=%.2f", f.X, sc.Config.Fence.X0)
				}
			}
		}
	}

	// 链路恢复后、接管前，必须存在 link=ok 但仍 return-home 的帧。
	var restoreTime, takeoverTime float64
	for _, ev := range s.Events {
		if ev.Kind == "link" && ev.LinkTo == LinkOK {
			restoreTime = ev.T
		}
		if ev.Title != "" && contains(ev.Title, "学生明确接管") {
			takeoverTime = ev.T
		}
	}
	if restoreTime <= 0 || takeoverTime <= restoreTime {
		t.Fatalf("剧本时间顺序异常 restore=%v takeover=%v", restoreTime, takeoverTime)
	}
	var sawRestoredRTH bool
	for _, f := range e.Replay().Frames {
		if f.T >= restoreTime && f.T < takeoverTime && f.Link == LinkOK && f.Mode == ModeReturnHome {
			sawRestoredRTH = true
		}
	}
	if !sawRestoredRTH {
		t.Fatal("回程中链路恢复后、学生接管前，模式必须仍是 return-home")
	}

	// 每条状态改变事件都有原因。
	for _, ev := range s.Events {
		if ev.Kind == "mode" || ev.Kind == "phase" || ev.Kind == "link" {
			if ev.Reason == "" {
				t.Fatalf("状态事件 %d 缺少原因", ev.Seq)
			}
		}
	}
}

// TestFenceWaitCanBeResolvedByReplan 验证等待状态可被教员解释性处置解除：
// 提高返航高度越过围栏顶部后，转入爬升并最终从上方通过、回到起降点着陆。
// 这里使用同一材料的配置但不装载定时剧本，避免剧本中的接管步骤干扰。
func TestFenceWaitCanBeResolvedByReplan(t *testing.T) {
	sc := loadScenarioFile(t, "case_return_link_fence.json")
	e := NewEngine(sc.Config)
	if err := e.Command(Command{Cmd: "start"}); err != nil {
		t.Fatal(err)
	}
	if err := e.Command(Command{Cmd: "link_lost"}); err != nil {
		t.Fatal(err)
	}
	// 推进到进入围栏等待（几何修正后约 t≈12s 停在围栏前 1m）。
	stepEngine(t, e, 0.1, 13)
	s := e.Snapshot()
	if s.Phase != PhaseWaitFence {
		t.Fatalf("应已进入围栏等待，got phase=%s t=%.1f pos=(%.1f,%.1f)", s.Phase, s.T, s.Pose.X, s.Pose.Y)
	}
	if s.Pose.X > sc.Config.Fence.X0-1e-6 {
		t.Fatalf("等待点必须在围栏边界外，x=%.2f", s.Pose.X)
	}
	// 高度仍冲突时重新规划到 50（< 60）：继续等待。
	if err := e.Command(Command{Cmd: "replan", ReturnAlt: 50}); err != nil {
		t.Fatal(err)
	}
	e.Step(0.1)
	if s2 := e.Snapshot(); s2.Phase != PhaseWaitFence {
		t.Fatalf("新高度仍低于围栏顶时应继续等待，got %s", s2.Phase)
	}
	// 提高到 70（> 60）：解除等待 → 爬升 → 越障回程 → 着陆。
	if err := e.Command(Command{Cmd: "replan", ReturnAlt: 70}); err != nil {
		t.Fatal(err)
	}
	stepEngine(t, e, 0.1, 60)
	s = e.Snapshot()
	if s.Status != StatusLanded {
		t.Fatalf("越障后应完成返航着陆，got status=%s phase=%s t=%.1f pos=(%.1f,%.1f) alt=%.1f",
			s.Status, s.Phase, s.T, s.Pose.X, s.Pose.Y, s.Pose.Alt)
	}
	if math.Abs(s.Pose.X-sc.Config.Home.X) > 1 || math.Abs(s.Pose.Y-sc.Config.Home.Y) > 1 {
		t.Fatalf("应回到起降点，got (%v,%v)", s.Pose.X, s.Pose.Y)
	}
}

// TestLowBatteryPriority 验证低电量强制下降覆盖普通返航，且水平位置保持。
func TestLowBatteryPriority(t *testing.T) {
	sc := loadScenarioFile(t, "case_low_battery_priority.json")
	e := NewEngine(sc.Config)
	e.LoadScenario(sc)

	var triggerT float64
	var triggerX float64
	var triggered bool
	dt := 0.1
	for i := 0; i < 400; i++ {
		e.Step(dt)
		s := e.Snapshot()
		if !triggered && s.Mode == ModeLowDescent {
			triggered = true
			triggerT = s.T
			triggerX = s.Pose.X
			if s.Phase != PhaseDescend {
				t.Fatalf("低电量接管应直接进入下降阶段，got %s", s.Phase)
			}
		}
		if s.Status == StatusLanded {
			break
		}
	}
	if !triggered {
		t.Fatal("应触发低电量强制下降")
	}
	if triggerT > 12 {
		t.Fatalf("电量 30、速率 1/s、阈值 20，应在 t≈10 触发，got %.1f", triggerT)
	}
	s := e.Snapshot()
	if s.Mode != ModeLowDescent || s.Phase != PhaseDone || s.Status != StatusLanded {
		t.Fatalf("最终应为低电量下降并着陆，got mode=%s phase=%s status=%s", s.Mode, s.Phase, s.Status)
	}
	// 强制下降期间水平位置不得继续朝 home 移动（就地下降）。
	if math.Abs(s.Pose.X-triggerX) > 0.5 {
		t.Fatalf("低电量下降应保持水平位置：触发 x=%.2f 着陆 x=%.2f", triggerX, s.Pose.X)
	}
	if s.Pose.Alt != 0 {
		t.Fatalf("着陆高度应为 0，got %v", s.Pose.Alt)
	}
	// 事件顺序中低电量事件必须带有“优先”原因。
	found := false
	for _, ev := range s.Events {
		if ev.ModeTo == ModeLowDescent && contains(ev.Reason, "优先于普通返航") {
			found = true
		}
	}
	if !found {
		t.Fatal("缺少说明优先级的低电量接管事件")
	}
}

// TestPauseFreezeConsistency 使用暂停剧本材料，精确验证暂停时
// 逻辑时间、电量、运动一起冻结，恢复后从同一冻结点一致继续。
func TestPauseFreezeConsistency(t *testing.T) {
	sc := loadScenarioFile(t, "case_pause_consistency.json")
	e := NewEngine(sc.Config)
	e.LoadScenario(sc)

	// 推进到剧本在 t≈5s 触发的教员暂停。
	for i := 0; i < 200; i++ {
		e.Step(0.1)
		if s := e.Snapshot(); s.Status == StatusPaused {
			break
		}
	}
	paused := e.Snapshot()
	if paused.Status != StatusPaused {
		t.Fatalf("剧本暂停点后应为 paused，got %s t=%.2f", paused.Status, paused.T)
	}
	if absDiff(paused.T, 5.0) > 0.15 {
		t.Fatalf("暂停应发生在逻辑 t≈5.0，got %.2f", paused.T)
	}
	pausedAlt := paused.Pose.Alt

	// 暂停期间推进 20 秒逻辑步：时间、电量、位姿、模式/阶段全部不得变化。
	for i := 0; i < 200; i++ {
		e.Step(0.1)
	}
	frozen := e.Snapshot()
	if frozen.T != paused.T {
		t.Fatalf("暂停后逻辑时间必须冻结: pauseT=%.3f now=%.3f", paused.T, frozen.T)
	}
	if frozen.Battery != paused.Battery {
		t.Fatalf("暂停后电量必须冻结: %.3f → %.3f（速率 %.2f%%/s）", paused.Battery, frozen.Battery, sc.Config.DrainPerSec)
	}
	if frozen.Pose != paused.Pose {
		t.Fatalf("暂停后位姿必须冻结: %+v → %+v", paused.Pose, frozen.Pose)
	}
	if frozen.Mode != paused.Mode || frozen.Phase != paused.Phase {
		t.Fatalf("暂停后模式/阶段必须冻结: %s/%s → %s/%s", paused.Mode, paused.Phase, frozen.Mode, frozen.Phase)
	}

	// 暂停期间学生操纵指令应被拒绝。
	if err := e.Command(Command{Cmd: "set_mode", Mode: ModeManual}); err == nil {
		t.Fatal("暂停时切换模式应被拒绝")
	}
	if err := e.Command(Command{Cmd: "manual_vector", X: 1}); err != nil {
		t.Fatal(err) // 输入可记录，但 tick 不推进故不产生运动
	}

	// 教员显式恢复后，时间/电量/运动从冻结点一致继续。
	if err := e.Command(Command{Cmd: "resume"}); err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 10; i++ {
		e.Step(0.1)
	}
	after := e.Snapshot()
	if absDiff(after.T, paused.T+1.0) > 0.02 {
		t.Fatalf("恢复后应推进约 1.0s: expect %.3f got %.3f", paused.T+1, after.T)
	}
	wantBattery := paused.Battery - sc.Config.DrainPerSec*1.0
	if math.Abs(after.Battery-wantBattery) > 1e-6 {
		t.Fatalf("恢复后电量应按速率继续消耗: expect %.4f got %.4f", wantBattery, after.Battery)
	}
	// 暂停时处于爬升阶段，恢复后高度应继续增加（运动恢复）。
	if after.Pose.Alt <= pausedAlt+2.5 {
		t.Fatalf("恢复后爬升运动应继续: pauseAlt=%.2f afterAlt=%.2f", pausedAlt, after.Pose.Alt)
	}
}

// TestStudentModeGuards 验证失联时学生指令被拒、恢复后未接管仍不能切模式。
func TestStudentModeGuards(t *testing.T) {
	e := NewEngine(DefaultConfig())
	_ = e.Command(Command{Cmd: "start"})
	// 失联前学生可切换定高。
	if err := e.Command(Command{Cmd: "set_mode", Mode: ModeAltHold}); err != nil {
		t.Fatalf("链路正常时应允许切定高: %v", err)
	}
	if err := e.Command(Command{Cmd: "link_lost"}); err != nil {
		t.Fatal(err)
	}
	if s := e.Snapshot(); s.Mode != ModeReturnHome {
		t.Fatalf("失联应自动进入返航，got %s", s.Mode)
	}
	// 失联中学生切手动必须被拒绝。
	if err := e.Command(Command{Cmd: "set_mode", Mode: ModeManual}); err == nil {
		t.Fatal("失联中切换手动应被拒绝")
	}
	// 恢复链路但不接管：切换仍按“明确接管”受理（因为指令本身即明确意图）？
	// 规则要求“学生明确接管后才退出返航”——学生点击手动按钮就是明确接管；
	// 这里先验证仅链路恢复不改变模式。
	if err := e.Command(Command{Cmd: "link_restored"}); err != nil {
		t.Fatal(err)
	}
	if s := e.Snapshot(); s.Mode != ModeReturnHome || s.Takeover {
		t.Fatalf("仅恢复链路不得交权: mode=%s takeover=%v", s.Mode, s.Takeover)
	}
	// 显式接管成功。
	if err := e.Command(Command{Cmd: "takeover"}); err != nil {
		t.Fatal(err)
	}
	if s := e.Snapshot(); s.Mode != ModeManual || !s.Takeover {
		t.Fatalf("显式接管后应为手动: %+v", s)
	}
}

func contains(s, sub string) bool {
	if len(sub) == 0 {
		return true
	}
	for i := 0; i+len(sub) <= len(s); i++ {
		if s[i:i+len(sub)] == sub {
			return true
		}
	}
	return false
}

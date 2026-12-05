package powerlab

import (
	"encoding/json"
	"os"
	"testing"
)

func stateOf(s Snapshot, id string) string {
	for _, r := range s.Rails {
		if r.ID == id {
			return r.State
		}
	}
	return "<missing>"
}

func railSnap(s Snapshot, id string) RailSnapshot {
	for _, r := range s.Rails {
		if r.ID == id {
			return r
		}
	}
	return RailSnapshot{}
}

func eventsOfKind(s Snapshot, kind string) []Event {
	var out []Event
	for _, ev := range s.Events {
		if ev.Kind == kind {
			out = append(out, ev)
		}
	}
	return out
}

// 读取公开参考输入，验证“观察窗内短暂跌落要重新计时”的参考值 190ms。
func TestFixtureReferenceReadyAt190(t *testing.T) {
	raw, err := os.ReadFile("../../fixtures/sample.json")
	if err != nil {
		t.Fatalf("读取 fixtures/sample.json 失败：%v", err)
	}
	var fi FixtureInput
	if err := json.Unmarshal(raw, &fi); err != nil {
		t.Fatalf("解析参考输入失败：%v", err)
	}
	if fi.ExpectedReadyAtMs != 190 {
		t.Fatalf("参考值期望 190，实际 %d", fi.ExpectedReadyAtMs)
	}

	eng, err := NewEngine(FixtureConfig(fi))
	if err != nil {
		t.Fatalf("NewEngine 失败：%v", err)
	}
	eng.Start()

	// 单帧达标不算：t=100 时第二段合格才累计 10ms，必须仍在观察。
	s100 := eng.Advance(100)
	if got := stateOf(s100, "fixture_rail"); got != StateObserving {
		t.Fatalf("t=100 状态 = %s, want observing（跌落后计时被重置）", got)
	}
	resets := eventsOfKind(s100, "stable_reset")
	if len(resets) != 1 {
		t.Fatalf("应当记录恰好 1 次计时清零，实际 %d", len(resets))
	}
	if resets[0].AtMs != 70 {
		t.Fatalf("清零时刻 = %d, want 70（第一段合格结束处）", resets[0].AtMs)
	}

	// t=180：第二段合格 [90,250] 只累计了 90ms，仍不能就绪。
	s180 := eng.Advance(80)
	if got := stateOf(s180, "fixture_rail"); got == StateReady {
		t.Fatalf("t=180 不应就绪，状态=%s", got)
	}

	// t=190：90 + 稳定窗 100 = 190，恰好就绪，与公开参考值一致。
	s190 := eng.Advance(10)
	if got := stateOf(s190, "fixture_rail"); got != StateReady {
		t.Fatalf("t=190 状态 = %s, want ready", got)
	}
	if s190.AtMs != fi.ExpectedReadyAtMs {
		t.Fatalf("就绪时刻 %d != 参考值 %d", s190.AtMs, fi.ExpectedReadyAtMs)
	}
}

// 三路级联必须依次上电：上游就绪后下游才离开关闭态；独立电源并行运行。
func TestSequentialCascadePowerUp(t *testing.T) {
	eng, err := NewEngine(DefaultConfig())
	if err != nil {
		t.Fatal(err)
	}
	s := eng.Start()

	if got := stateOf(s, "rail_12v"); got != StateRamping {
		t.Fatalf("启动瞬间 12V 应爬升，实际 %s", got)
	}
	if got := stateOf(s, "rail_1v8"); got != StateRamping {
		t.Fatalf("独立 1.8V 应并行爬升，实际 %s", got)
	}
	if got := stateOf(s, "rail_5v"); got != StateOff {
		t.Fatalf("5V 必须等待上游，实际 %s", got)
	}
	if got := stateOf(s, "rail_3v3"); got != StateOff {
		t.Fatalf("3.3V 必须保持关闭，实际 %s", got)
	}

	// t=180：12V 就绪（80 爬升 + 100 稳定窗），1.8V 更早就绪；5V 此刻才放行。
	s = eng.Advance(180)
	if got := stateOf(s, "rail_12v"); got != StateReady {
		t.Fatalf("12V 应在 180ms 就绪，实际 %s", got)
	}
	if got := stateOf(s, "rail_1v8"); got != StateReady {
		t.Fatalf("独立 1.8V 应在 140ms 就绪，实际 %s", got)
	}
	if got := stateOf(s, "rail_5v"); got != StateRamping {
		t.Fatalf("12V 就绪后 5V 才开始爬升，实际 %s", got)
	}
	if got := stateOf(s, "rail_3v3"); got != StateOff {
		t.Fatalf("3.3V 仍应关闭，实际 %s", got)
	}

	// t=340：5V 就绪（180+60+100），3.3V 放行。
	s = eng.Advance(160)
	if got := stateOf(s, "rail_5v"); got != StateReady {
		t.Fatalf("5V 应在 340ms 就绪，实际 %s", got)
	}
	if got := stateOf(s, "rail_3v3"); got != StateRamping {
		t.Fatalf("5V 就绪后 3.3V 才爬升，实际 %s", got)
	}

	// t=490：3.3V 就绪（340+50+100），四路全部就绪。
	s = eng.Advance(150)
	for _, id := range []string{"rail_12v", "rail_5v", "rail_3v3", "rail_1v8"} {
		if got := stateOf(s, id); got != StateReady {
			t.Fatalf("t=490 时 %s 应就绪，实际 %s", id, got)
		}
	}

	// 就绪事件必须严格按依赖顺序出现。
	var readyOrder []string
	for _, ev := range s.Events {
		if ev.Kind == "stable_ready" {
			readyOrder = append(readyOrder, ev.RailID)
		}
	}
	want := []string{"rail_1v8", "rail_12v", "rail_5v", "rail_3v3"}
	if len(readyOrder) != len(want) {
		t.Fatalf("就绪事件数 = %d, want %d（%v）", len(readyOrder), len(want), readyOrder)
	}
	for i := range want {
		if readyOrder[i] != want[i] {
			t.Fatalf("就绪顺序 = %v, want %v", readyOrder, want)
		}
	}
}

// 观察窗内的短暂跌落（合格带内、欠压门限之上）只重置计时，不触发失败动作。
func TestGlitchInsideWindowResetsTimer(t *testing.T) {
	cfg := Config{
		StableWindowMs: 100, SampleStepMs: 10,
		Rails: []RailConfig{{
			ID: "r", Name: "r", RampMs: 20, TargetVoltage: 5,
			GoodLow: 4.75, GoodHigh: 5.25, Undervoltage: 4.0,
			FaultAction: ActionRetry,
			Scenario:    []Glitch{{AtMs: 60, DurationMs: 30, Voltage: 4.5}},
		}},
	}
	eng, err := NewEngine(cfg)
	if err != nil {
		t.Fatal(err)
	}
	eng.Start()

	// 无扰动本应在 120ms 就绪；扰动 [60,90) 清零后应推迟到 190ms。
	s := eng.Advance(120)
	if got := stateOf(s, "r"); got != StateObserving {
		t.Fatalf("t=120 应仍在观察，实际 %s", got)
	}
	if rs := railSnap(s, "r"); rs.Attempt != 1 {
		t.Fatalf("合格带内跌落不应计为故障，attempt=%d", rs.Attempt)
	}
	s = eng.Advance(70)
	if got := stateOf(s, "r"); got != StateReady {
		t.Fatalf("t=190 应就绪，实际 %s", got)
	}
	if s.AtMs != 190 {
		t.Fatalf("就绪时刻 = %d, want 190", s.AtMs)
	}
}

// 就绪后的上游失稳：撤回就绪、按依赖逆序关闭下游，独立电源不受影响，恢复后自动按序重启。
func TestReadyRevokeAndReverseShutdown(t *testing.T) {
	eng, err := NewEngine(DefaultConfig())
	if err != nil {
		t.Fatal(err)
	}
	eng.Start()
	s := eng.Advance(490) // 四路全部就绪
	if got := stateOf(s, "rail_3v3"); got != StateReady {
		t.Fatalf("前置条件失败：3.3V 状态 %s", got)
	}

	// 默认场景在 t=500 让 5V 跌到 4.50V（低于合格下限、高于欠压门限）。
	s = eng.Advance(10)
	if got := stateOf(s, "rail_5v"); got != StateObserving {
		t.Fatalf("5V 就绪应被撤回为观察，实际 %s", got)
	}
	if got := stateOf(s, "rail_3v3"); got != StateOff {
		t.Fatalf("3.3V 应被逆序关断，实际 %s", got)
	}
	if got := stateOf(s, "rail_12v"); got != StateReady {
		t.Fatalf("12V 不受下游失稳影响，实际 %s", got)
	}
	if got := stateOf(s, "rail_1v8"); got != StateReady {
		t.Fatalf("独立 1.8V 必须继续显示实际状态（就绪），实际 %s", got)
	}
	revoked := eventsOfKind(s, "ready_revoked")
	if len(revoked) != 1 || revoked[0].RailID != "rail_5v" {
		t.Fatalf("应记录 1 次 5V 就绪撤回，实际 %+v", revoked)
	}
	off := eventsOfKind(s, "downstream_off")
	if len(off) != 1 || off[0].RailID != "rail_3v3" {
		t.Fatalf("应记录 3.3V 逆序关断，实际 %+v", off)
	}

	// 扰动 t=540 结束 → 5V 重新计时，t=640 就绪并放行 3.3V。
	s = eng.Advance(140)
	if got := stateOf(s, "rail_5v"); got != StateReady {
		t.Fatalf("5V 应在 640ms 重新就绪，实际 %s", got)
	}
	if got := stateOf(s, "rail_3v3"); got != StateRamping {
		t.Fatalf("3.3V 应在 640ms 自动重新爬升，实际 %s", got)
	}
	s = eng.Advance(150) // 640+50+100=790
	if got := stateOf(s, "rail_3v3"); got != StateReady {
		t.Fatalf("3.3V 应在 790ms 重新就绪，实际 %s", got)
	}
}

// 多级链路验证真正的“逆序”：最下游先关、逐层向上。
func TestReverseOrderAcrossFourChain(t *testing.T) {
	cfg := Config{
		StableWindowMs: 50, SampleStepMs: 10,
		Rails: []RailConfig{
			baseRail("A"),
			withDeps(baseRail("B", "A")),
			withDeps(baseRail("C", "B")),
			withDeps(baseRail("D", "C")),
		},
	}
	cfg.Rails[1].Scenario = []Glitch{{AtMs: 1000, DurationMs: 20, Voltage: 4.5}}
	eng, err := NewEngine(cfg)
	if err != nil {
		t.Fatal(err)
	}
	eng.Start()
	s := eng.Advance(900) // 扰动在 t=1000，先确认四路全部就绪
	for _, id := range []string{"A", "B", "C", "D"} {
		if stateOf(s, id) != StateReady {
			t.Fatalf("前置条件：%s 应就绪，实际 %s", id, stateOf(s, id))
		}
	}
	s = eng.Advance(101) // 跨过 t=1000 扰动边界，B 跌落并级联
	var order []string
	for _, ev := range s.Events {
		if ev.Kind == "downstream_off" {
			order = append(order, ev.RailID)
		}
	}
	want := []string{"D", "C"}
	if len(order) != len(want) {
		t.Fatalf("逆序关断事件 = %v, want %v", order, want)
	}
	for i := range want {
		if order[i] != want[i] {
			t.Fatalf("关断顺序 = %v, want %v（最下游优先）", order, want)
		}
	}
}

// 旧启动未结束时重新启动：旧代次定时事件不能让新一轮误变就绪。
func TestRetryGenerationIsolation(t *testing.T) {
	cfg := Config{
		StableWindowMs: 100, SampleStepMs: 10,
		Rails: []RailConfig{baseRail("r")}, // ramp 50
	}
	eng, err := NewEngine(cfg)
	if err != nil {
		t.Fatal(err)
	}
	eng.Start() // 第 1 轮
	s := eng.Advance(60)
	if got := stateOf(s, "r"); got != StateObserving {
		t.Fatalf("前置条件：第 1 轮应在观察，实际 %s", got)
	}

	eng.Start() // 第 2 轮：旧轮稳定窗定时器（t=150）作废
	s = eng.Snapshot()
	if s.Generation != 2 {
		t.Fatalf("代次 = %d, want 2", s.Generation)
	}
	if got := stateOf(s, "r"); got != StateRamping {
		t.Fatalf("新一轮应从爬升开始，实际 %s", got)
	}

	// 推进到 t=200：旧轮若未隔离会在 t=150 误报就绪；新轮 110 才开始观察，210 才就绪。
	s = eng.Advance(140)
	if got := stateOf(s, "r"); got != StateObserving {
		t.Fatalf("旧代次事件导致误就绪：状态 %s", got)
	}
	if rs := railSnap(s, "r"); rs.Generation != 2 {
		t.Fatalf("电源轨代次 = %d, want 2", rs.Generation)
	}
	for _, ev := range eventsOfKind(s, "stable_ready") {
		if ev.Generation == 1 {
			t.Fatalf("第 1 轮不应产生就绪事件：%+v", ev)
		}
	}
	s = eng.Advance(20)
	if got := stateOf(s, "r"); got != StateReady {
		t.Fatalf("新一轮应在 210ms 正常就绪，实际 %s", got)
	}
}

// 爬升中途重试：旧爬升到期事件被取消，新一轮按自己的爬升起点计时。
func TestRestartMidRampCancelsOldRamp(t *testing.T) {
	cfg := Config{
		StableWindowMs: 100, SampleStepMs: 10,
		Rails: []RailConfig{baseRail("r")}, // ramp 50
	}
	eng, _ := NewEngine(cfg)
	eng.Start()
	eng.Advance(10)      // 第 1 轮爬升中，旧爬升定时器在 t=50 到期
	eng.Start()          // 第 2 轮从 t=10 重新爬升，新爬升定时器在 t=60 到期
	s := eng.Advance(49) // t=59：旧定时器若未取消早已在 t=50 触发
	if got := stateOf(s, "r"); got != StateRamping {
		t.Fatalf("t=59 应仍在新轮爬升中，实际 %s", got)
	}
	s = eng.Advance(2) // t=61：新轮爬升结束
	if got := stateOf(s, "r"); got != StateObserving {
		t.Fatalf("新轮爬升应在 t=60 进入观察，实际 %s", got)
	}
}

func TestFaultActions(t *testing.T) {
	t.Run("retry 重新爬升", func(t *testing.T) {
		cfg := Config{StableWindowMs: 100, SampleStepMs: 10, Rails: []RailConfig{{
			ID: "r", Name: "r", RampMs: 20, TargetVoltage: 5,
			GoodLow: 4.75, GoodHigh: 5.25, Undervoltage: 4.0, FaultAction: ActionRetry,
			Scenario: []Glitch{{AtMs: 50, DurationMs: 20, Voltage: 3.0}},
		}}}
		eng, _ := NewEngine(cfg)
		eng.Start()
		s := eng.Advance(60)
		if got := stateOf(s, "r"); got != StateRamping {
			t.Fatalf("欠压故障后应重新爬升，实际 %s", got)
		}
		if rs := railSnap(s, "r"); rs.Attempt != 2 {
			t.Fatalf("attempt = %d, want 2", rs.Attempt)
		}
		if len(eventsOfKind(s, "fault_retry")) != 1 {
			t.Fatal("应记录 fault_retry 事件")
		}
		s = eng.Advance(200)
		if got := stateOf(s, "r"); got != StateReady {
			t.Fatalf("重试后应能恢复就绪，实际 %s", got)
		}
	})

	t.Run("shutdown 关断并阻塞下游", func(t *testing.T) {
		cfg := Config{StableWindowMs: 100, SampleStepMs: 10, Rails: []RailConfig{
			{
				ID: "up", Name: "up", RampMs: 20, TargetVoltage: 5,
				GoodLow: 4.75, GoodHigh: 5.25, Undervoltage: 4.0, FaultAction: ActionShutdown,
				Scenario: []Glitch{{AtMs: 50, DurationMs: 20, Voltage: 3.0}},
			},
			withDeps(baseRail("down", "up")),
		}}
		eng, _ := NewEngine(cfg)
		eng.Start()
		s := eng.Advance(60)
		if got := stateOf(s, "up"); got != StateFailed {
			t.Fatalf("up 应失败关断，实际 %s", got)
		}
		if got := stateOf(s, "down"); got != StateBlocked {
			t.Fatalf("down 应被阻塞，实际 %s", got)
		}
		s = eng.Advance(300)
		if got := stateOf(s, "up"); got != StateFailed {
			t.Fatalf("shutdown 必须保持失败，实际 %s", got)
		}
	})
}

// 依赖环：环内全部阻塞并给出具体环路，环外独立电源继续走到就绪。
func TestCycleBlocksRingButIndependentRuns(t *testing.T) {
	eng, err := NewEngine(CycleConfig())
	if err != nil {
		t.Fatal(err)
	}
	if !eng.cycle.HasCycle {
		t.Fatal("应检测到环")
	}
	wantPath := []string{"cyc_a", "cyc_c", "cyc_b", "cyc_a"}
	for i := range wantPath {
		if eng.cycle.Path[i] != wantPath[i] {
			t.Fatalf("环路 = %v, want %v", eng.cycle.Path, wantPath)
		}
	}
	eng.Start()
	s := eng.Advance(200)
	for _, id := range []string{"cyc_a", "cyc_b", "cyc_c"} {
		if got := stateOf(s, id); got != StateBlocked {
			t.Fatalf("%s 应阻塞，实际 %s", id, got)
		}
		if rs := railSnap(s, id); rs.BlockReason == "" {
			t.Fatalf("%s 缺少阻塞原因说明", id)
		}
	}
	if got := stateOf(s, "rail_iso"); got != StateReady {
		t.Fatalf("环外独立电源应照常就绪，实际 %s", got)
	}
}

// 课堂临时注入欠压扰动也要立即生效。
func TestInjectGlitchUndervoltage(t *testing.T) {
	cfg := Config{StableWindowMs: 100, SampleStepMs: 10, Rails: []RailConfig{baseRail("r")}}
	eng, _ := NewEngine(cfg)
	eng.Start()
	s := eng.Advance(200)
	if got := stateOf(s, "r"); got != StateReady {
		t.Fatalf("前置条件：应就绪，实际 %s", got)
	}
	s = eng.InjectGlitch("r", Glitch{DurationMs: 10, Voltage: 2.0})
	if got := stateOf(s, "r"); got != StateRamping {
		t.Fatalf("注入欠压应触发 retry 重新爬升，实际 %s", got)
	}
}

func withDeps(r RailConfig) RailConfig { return r }

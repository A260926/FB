package powerlab

import "testing"

// 级联关断必须取消下游尚未触发的爬升定时器：
// 下游在关闭期间不应收到“爬升结束等待”之类的幽灵事件。
func TestCascadeCancelsDownstreamTimers(t *testing.T) {
	cfg := Config{
		StableWindowMs: 50, SampleStepMs: 10,
		Rails: []RailConfig{
			baseRail("A"),
			withDeps(baseRail("B", "A")),
			withDeps(baseRail("C", "B")),
		},
	}
	// 时序：A 100 就绪 → B 150 爬升完/200 就绪 → C 200 开始爬升、250 结束。
	// B 在 220 跌落时 C 仍在爬升，C 手里有一个 t=250 的待触发爬升定时器。
	cfg.Rails[1].Scenario = []Glitch{{AtMs: 220, DurationMs: 20, Voltage: 4.5}}
	eng, err := NewEngine(cfg)
	if err != nil {
		t.Fatal(err)
	}
	eng.Start()
	s := eng.Advance(221)
	if got := stateOf(s, "C"); got != StateOff {
		t.Fatalf("B 跌落后 C 应被逆序关断，实际 %s", got)
	}
	offAt := s.AtMs

	// 推进越过 C 旧爬升定时器（t=250）：被取消就不会有幽灵 ramp_done_wait。
	// B 在 t=290 重新就绪，C 重启后爬升 50 + 观察 50，t=390 才再次就绪。
	s = eng.Advance(220)
	for _, ev := range s.Events {
		if ev.RailID == "C" && ev.AtMs > offAt && ev.Kind == "ramp_done_wait" {
			t.Fatalf("关断后出现幽灵爬升回调 %s @%d（C 当时为关闭态）", ev.Kind, ev.AtMs)
		}
	}

	// B 恢复就绪后 C 自动重启，并最终重新就绪。
	if got := stateOf(s, "B"); got != StateReady {
		t.Fatalf("B 应已恢复就绪，实际 %s", got)
	}
	if got := stateOf(s, "C"); got != StateReady {
		t.Fatalf("C 应随上游恢复自动重启并就绪，实际 %s", got)
	}
}

// 同一扰动持续期间只允许触发一次 retry，不能反复重启爬升。
func TestSingleFaultPerGlitch(t *testing.T) {
	cfg := Config{
		StableWindowMs: 100, SampleStepMs: 10,
		Rails: []RailConfig{{
			ID: "r", Name: "r", RampMs: 20, TargetVoltage: 5,
			GoodLow: 4.75, GoodHigh: 5.25, Undervoltage: 4.0, FaultAction: ActionRetry,
			Scenario: []Glitch{{AtMs: 40, DurationMs: 80, Voltage: 3.0}},
		}},
	}
	eng, _ := NewEngine(cfg)
	eng.Start()
	s := eng.Advance(120) // 扰动 [40,120) 持续覆盖多次重估
	retries := eventsOfKind(s, "fault_retry")
	if len(retries) != 1 {
		t.Fatalf("一次扰动只应触发 1 次 fault_retry，实际 %d", len(retries))
	}
}

// 大跳推进与等价的小步推进必须收敛到同一最终状态（定时器即时 tick 的确定性）。
func TestBigJumpMatchesSmallSteps(t *testing.T) {
	jump := func() Snapshot {
		eng, _ := NewEngine(DefaultConfig())
		eng.Start()
		return eng.Advance(790)
	}
	step := func() Snapshot {
		eng, _ := NewEngine(DefaultConfig())
		eng.Start()
		var s Snapshot
		for t := int64(0); t < 790; t += 10 {
			s = eng.Advance(10)
		}
		return s
	}
	a, b := jump(), step()
	if a.AtMs != b.AtMs {
		t.Fatalf("虚拟时刻不一致：%d vs %d", a.AtMs, b.AtMs)
	}
	for i := range a.Rails {
		if a.Rails[i].State != b.Rails[i].State {
			t.Fatalf("%s 状态不一致：大跳=%s 小步=%s",
				a.Rails[i].ID, a.Rails[i].State, b.Rails[i].State)
		}
	}
}

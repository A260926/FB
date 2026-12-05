package sim

import (
	"io/fs"
	"os"
	"path/filepath"
	"testing"
)

// runScenarioMaterial 按固定步长执行一份剧本材料并返回引擎。
func runScenarioMaterial(t *testing.T, sc *Scenario, dt, maxSeconds float64) *Engine {
	t.Helper()
	e := NewEngine(sc.Config)
	e.LoadScenario(sc)
	stepEngine(t, e, dt, maxSeconds)
	return e
}

// evaluateExpect 执行剧本 JSON 中声明的课堂断言。
func evaluateExpect(t *testing.T, sc *Scenario, e *Engine) {
	t.Helper()
	ex := sc.Expect
	s := e.Snapshot()
	rep := e.Replay()

	if ex.FinalMode != "" && s.Mode != ex.FinalMode {
		t.Errorf("[%s] finalMode: got %s want %s", sc.ID, s.Mode, ex.FinalMode)
	}
	if ex.FinalPhase != "" && s.Phase != ex.FinalPhase {
		t.Errorf("[%s] finalPhase: got %s want %s", sc.ID, s.Phase, ex.FinalPhase)
	}
	if ex.FinalStatus != "" && s.Status != ex.FinalStatus {
		t.Errorf("[%s] finalStatus: got %s want %s", sc.ID, s.Status, ex.FinalStatus)
	}
	if ex.LinkAtEnd != "" && s.Link != ex.LinkAtEnd {
		t.Errorf("[%s] linkAtEnd: got %s want %s", sc.ID, s.Link, ex.LinkAtEnd)
	}
	if ex.MinEvents > 0 && len(s.Events) < ex.MinEvents {
		t.Errorf("[%s] events=%d want >= %d", sc.ID, len(s.Events), ex.MinEvents)
	}

	seenModes := map[Mode]bool{}
	seenPhases := map[Phase]bool{}
	for _, f := range rep.Frames {
		seenModes[f.Mode] = true
		seenPhases[f.Phase] = true
	}
	for _, ev := range s.Events {
		if ev.ModeTo != "" {
			seenModes[ev.ModeTo] = true
		}
		if ev.PhaseTo != "" {
			seenPhases[ev.PhaseTo] = true
		}
	}
	for _, m := range ex.ModesSeen {
		if !seenModes[m] {
			t.Errorf("[%s] 未出现模式 %s；实际 %v", sc.ID, m, modeKeys(seenModes))
		}
	}
	for _, p := range ex.PhasesSeen {
		if !seenPhases[p] {
			t.Errorf("[%s] 未出现阶段 %s；实际 %v", sc.ID, p, phaseKeys(seenPhases))
		}
	}
	for _, sub := range ex.EventTitlesContain {
		ok := false
		for _, ev := range s.Events {
			if contains(ev.Title, sub) {
				ok = true
				break
			}
		}
		if !ok {
			t.Errorf("[%s] 事件标题应包含 %q", sc.ID, sub)
		}
	}
	for _, sub := range ex.EventReasonsContain {
		ok := false
		for _, ev := range s.Events {
			if contains(ev.Reason, sub) {
				ok = true
				break
			}
		}
		if !ok {
			t.Errorf("[%s] 事件原因应包含 %q", sc.ID, sub)
		}
	}

	if ex.WaitFence {
		found := false
		for _, ev := range s.Events {
			if ev.PhaseTo == PhaseWaitFence {
				found = true
			}
		}
		if !found {
			t.Errorf("[%s] 应出现 wait-fence 等待事件", sc.ID)
		}
	}

	if ex.NeverCrossFence {
		f := sc.Config.Fence
		for _, fr := range rep.Frames {
			inFootprint := fr.X >= f.X0 && fr.X <= f.X1 && fr.Y >= f.Y0 && fr.Y <= f.Y1
			if inFootprint && fr.Alt < f.Top-1e-6 {
				t.Errorf("[%s] 帧 t=%.2f 进入围栏投影且高度不足: (%.2f,%.2f) alt=%.2f", sc.ID, fr.T, fr.X, fr.Y, fr.Alt)
			}
		}
	}

	if ex.LinkRestoreNoTakeover {
		var restoreT float64
		for _, ev := range s.Events {
			if ev.Kind == "link" && ev.LinkTo == LinkOK {
				restoreT = ev.T
			}
		}
		if restoreT == 0 {
			t.Errorf("[%s] 缺少链路恢复事件", sc.ID)
		}
		ok := false
		for _, fr := range rep.Frames {
			if fr.T >= restoreT && fr.Link == LinkOK && fr.Mode == ModeReturnHome {
				ok = true
			}
		}
		if !ok {
			t.Errorf("[%s] 链路恢复后应存在 link=ok 且仍 return-home 的帧", sc.ID)
		}
	}

	if ex.PauseFreeze != nil {
		pf := ex.PauseFreeze
		// 暂停与恢复事件的时刻应与剧本声明一致（步长量化内）。
		var pauseEv, resumeEv *Event
		for i := range s.Events {
			ev := &s.Events[i]
			if contains(ev.Title, "教员暂停模拟") {
				pauseEv = ev
			}
			if contains(ev.Title, "教员继续模拟") {
				resumeEv = ev
			}
		}
		if pauseEv == nil || resumeEv == nil {
			t.Errorf("[%s] 缺少暂停/继续事件", sc.ID)
		} else {
			if absDiff(pauseEv.T, pf.PauseAt) > pf.AdvanceDt*1.5 {
				t.Errorf("[%s] 暂停时刻 t=%.2f 偏离声明 %.2f", sc.ID, pauseEv.T, pf.PauseAt)
			}
			if absDiff(resumeEv.T, pf.ResumeAt) > pf.AdvanceDt*1.5 {
				t.Errorf("[%s] 恢复时刻 t=%.2f 偏离声明 %.2f", sc.ID, resumeEv.T, pf.ResumeAt)
			}
		}
		// 暂停窗口内不得出现新的逻辑帧（暂停帧记录在暂停时刻）。
		for _, fr := range rep.Frames {
			if fr.T > pf.PauseAt+pf.AdvanceDt*1.5 && fr.T < pf.ResumeAt-1e-9 {
				t.Errorf("[%s] 暂停窗口内出现帧 t=%.2f，冻结被破坏", sc.ID, fr.T)
			}
		}
	}
}

func modeKeys(m map[Mode]bool) []Mode {
	out := make([]Mode, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	return out
}

func phaseKeys(p map[Phase]bool) []Phase {
	out := make([]Phase, 0, len(p))
	for k := range p {
		out = append(out, k)
	}
	return out
}

func absDiff(a, b float64) float64 {
	if a > b {
		return a - b
	}
	return b - a
}

// TestScenarioMaterials 执行仓库 scenarios/ 下全部剧本材料及其声明断言。
func TestScenarioMaterials(t *testing.T) {
	dir := filepath.Join("..", "..", "scenarios")
	entries, err := os.ReadDir(dir)
	if err != nil {
		t.Fatalf("读取 scenarios 目录: %v", err)
	}
	if len(entries) < 3 {
		t.Fatalf("应至少附带 3 份剧本材料，got %d", len(entries))
	}
	for _, ent := range entries {
		if ent.IsDir() || filepath.Ext(ent.Name()) != ".json" {
			continue
		}
		t.Run(ent.Name(), func(t *testing.T) {
			sc := loadScenarioFile(t, ent.Name())
			e := runScenarioMaterial(t, sc, 0.1, 45)
			evaluateExpect(t, sc, e)
		})
	}
}

// TestLoadScenariosFS 验证可从 fs.FS（如 go:embed）加载剧本。
func TestLoadScenariosFS(t *testing.T) {
	fsys := os.DirFS(filepath.Join("..", ".."))
	scs, err := LoadScenariosFS(fsys, "scenarios")
	if err != nil {
		t.Fatalf("LoadScenariosFS: %v", err)
	}
	if len(scs) < 3 {
		t.Fatalf("从 FS 加载剧本数量异常: %d", len(scs))
	}
	ids := map[string]bool{}
	for _, sc := range scs {
		ids[sc.ID] = true
	}
	for _, want := range []string{"case_return_link_fence", "case_low_battery_priority", "case_pause_consistency"} {
		if !ids[want] {
			t.Errorf("缺少剧本 %s", want)
		}
	}
	var _ fs.FS = fsys
}

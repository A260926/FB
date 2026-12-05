package powerlab

import "testing"

func baseRail(id string, deps ...string) RailConfig {
	return RailConfig{
		ID: id, Name: id, DependsOn: deps, RampMs: 50,
		TargetVoltage: 5, GoodLow: 4.75, GoodHigh: 5.25,
		Undervoltage: 4.0, FaultAction: ActionRetry,
	}
}

func TestDetectCyclesReportsConcreteLoop(t *testing.T) {
	cfg := Config{
		StableWindowMs: 100, SampleStepMs: 10,
		Rails: []RailConfig{
			baseRail("A", "C"),
			baseRail("B", "A"),
			baseRail("C", "B"),
			baseRail("D"), // 环外独立电源
		},
	}
	rep := cfg.DetectCycles()
	if !rep.HasCycle {
		t.Fatal("应当检测到依赖环")
	}
	want := []string{"A", "C", "B", "A"}
	if len(rep.Path) != len(want) {
		t.Fatalf("环路长度 = %d (%v), want %v", len(rep.Path), rep.Path, want)
	}
	for i := range want {
		if rep.Path[i] != want[i] {
			t.Fatalf("环路 = %v, want %v", rep.Path, want)
		}
	}
}

func TestDetectCyclesNone(t *testing.T) {
	cfg := DefaultConfig()
	if rep := cfg.DetectCycles(); rep.HasCycle {
		t.Fatalf("默认示例不应有环：%v", rep.Path)
	}
	order := cfg.TopoOrder()
	pos := map[string]int{}
	for i, id := range order {
		pos[id] = i
	}
	for _, r := range cfg.Rails {
		for _, dep := range r.DependsOn {
			if pos[dep] >= pos[r.ID] {
				t.Fatalf("拓扑序错误：%s 应排在 %s 之前，order=%v", dep, r.ID, order)
			}
		}
	}
}

func TestValidateRejectsBadConfigs(t *testing.T) {
	cases := []struct {
		name string
		edit func(*Config)
	}{
		{"空配置", func(c *Config) { c.Rails = nil }},
		{"重复 id", func(c *Config) { c.Rails = append(c.Rails, baseRail("A")) }},
		{"依赖不存在", func(c *Config) { c.Rails[0].DependsOn = []string{"ghost"} }},
		{"自依赖", func(c *Config) { c.Rails[0].DependsOn = []string{"A"} }},
		{"门限倒置", func(c *Config) { c.Rails[0].GoodHigh = 4 }},
		{"欠压门限过高", func(c *Config) { c.Rails[0].Undervoltage = 5 }},
		{"未知失败动作", func(c *Config) { c.Rails[0].FaultAction = "explode" }},
		{"负爬升时长", func(c *Config) { c.Rails[0].RampMs = -1 }},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			cfg := Config{StableWindowMs: 100, SampleStepMs: 10, Rails: []RailConfig{baseRail("A")}}
			tc.edit(&cfg)
			cfg.Normalize()
			if err := cfg.Validate(); err == nil {
				t.Fatal("期望校验失败，实际通过")
			}
		})
	}
}

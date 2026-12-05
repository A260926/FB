package powerlab

// 本文件提供课堂内置示例：三路级联 + 一路独立、依赖环示例，
// 以及把 fixtures/sample.json 的公开参考值适配成单电源轨场景的构造器。

// FixtureInput 与 fixtures/sample.json 的字段一一对应。
type FixtureInput struct {
	StableWindowMs       int64      `json:"stableWindowMs"`
	VoltageGoodIntervals [][2]int64 `json:"voltageGoodIntervals"`
	ExpectedReadyAtMs    int64      `json:"expectedReadyAtMs"`
}

// DefaultConfig：12V → 5V → 3.3V 三路级联，外加一路完全独立的 1.8V。
// 预设扰动覆盖“观察窗抖动重新计时”和“就绪撤回 + 逆序掉电 + 自动恢复”。
func DefaultConfig() Config {
	return Config{
		StableWindowMs: 100,
		SampleStepMs:   10,
		Rails: []RailConfig{
			{
				ID: "rail_12v", Name: "12V 主电源", DependsOn: nil,
				RampMs: 80, TargetVoltage: 12.0, GoodLow: 11.4, GoodHigh: 12.6,
				Undervoltage: 10.2, FaultAction: ActionRetry,
			},
			{
				ID: "rail_5v", Name: "5V 外设电源", DependsOn: []string{"rail_12v"},
				RampMs: 60, TargetVoltage: 5.0, GoodLow: 4.75, GoodHigh: 5.25,
				Undervoltage: 4.25, FaultAction: ActionRetry,
				Scenario: []Glitch{
					// 就绪后的短暂跌落：撤回本路就绪并逆序关闭 3.3V，恢复后自动重启。
					{AtMs: 500, DurationMs: 40, Voltage: 4.50},
				},
			},
			{
				ID: "rail_3v3", Name: "3.3V 逻辑电源", DependsOn: []string{"rail_5v"},
				RampMs: 50, TargetVoltage: 3.3, GoodLow: 3.135, GoodHigh: 3.465,
				Undervoltage: 2.8, FaultAction: ActionRetry,
			},
			{
				ID: "rail_1v8", Name: "1.8V 辅助电源（独立）", DependsOn: nil,
				RampMs: 40, TargetVoltage: 1.8, GoodLow: 1.71, GoodHigh: 1.89,
				Undervoltage: 1.53, FaultAction: ActionShutdown,
			},
		},
	}
}

// CycleConfig：A → C → B → A 构成依赖环，另含一条不受环影响的独立电源轨。
func CycleConfig() Config {
	return Config{
		StableWindowMs: 100,
		SampleStepMs:   10,
		Rails: []RailConfig{
			{ID: "cyc_a", Name: "环内电源 A", DependsOn: []string{"cyc_c"}, RampMs: 50, TargetVoltage: 1.0, FaultAction: ActionRetry},
			{ID: "cyc_b", Name: "环内电源 B", DependsOn: []string{"cyc_a"}, RampMs: 50, TargetVoltage: 1.0, FaultAction: ActionRetry},
			{ID: "cyc_c", Name: "环内电源 C", DependsOn: []string{"cyc_b"}, RampMs: 50, TargetVoltage: 1.0, FaultAction: ActionRetry},
			{ID: "rail_iso", Name: "独立电源（环外）", DependsOn: nil, RampMs: 40, TargetVoltage: 2.5, FaultAction: ActionRetry},
		},
	}
}

// FixtureConfig 把公开参考输入适配成单电源轨配置。
// 合格区间之间的空隙被翻译成“合格带内的短暂跌落”扰动：
// 电压取合格下限的 95%（仍高于欠压门限），因此只触发重新计时、不触发失败动作。
func FixtureConfig(fi FixtureInput) Config {
	target := 5.0
	goodLow := 4.75
	goodHigh := 5.25
	uv := goodLow * 0.8 // 3.80，跌落电压 4.5125 仍在欠压门限之上
	dipVoltage := round3(goodLow * 0.95)

	var glitches []Glitch
	for i := 0; i+1 < len(fi.VoltageGoodIntervals); i++ {
		end := fi.VoltageGoodIntervals[i][1]
		nextStart := fi.VoltageGoodIntervals[i+1][0]
		if nextStart > end {
			glitches = append(glitches, Glitch{
				AtMs:       end,
				DurationMs: nextStart - end,
				Voltage:    dipVoltage,
			})
		}
	}
	window := fi.StableWindowMs
	if window <= 0 {
		window = 100
	}
	return Config{
		StableWindowMs: window,
		SampleStepMs:   10,
		Rails: []RailConfig{{
			ID: "fixture_rail", Name: "参考输入电源轨",
			RampMs:        0,
			TargetVoltage: target,
			GoodLow:       goodLow,
			GoodHigh:      goodHigh,
			Undervoltage:  uv,
			FaultAction:   ActionRetry,
			Scenario:      glitches,
		}},
	}
}

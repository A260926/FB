package powerlab

import (
	"errors"
	"fmt"
)

// 状态常量：JSON 中直接使用这些英文码，前端按 StateText 映射中文解释。
const (
	StateOff       = "off"       // 关闭
	StateRamping   = "ramping"   // 爬升中
	StateObserving = "observing" // 稳定观察中
	StateReady     = "ready"     // 就绪
	StateFailed    = "failed"    // 失败（关断动作）
	StateBlocked   = "blocked"   // 阻塞（依赖环或上游失败）
)

// 失败动作。
const (
	ActionRetry    = "retry"    // 重新爬升
	ActionShutdown = "shutdown" // 关断并保持失败，等待手动处理
)

// Glitch 是教师预设或课堂上注入的合成电压扰动。
// AtMs 相对每一轮启动的时刻（虚拟毫秒），区间为 [AtMs, AtMs+DurationMs)。
type Glitch struct {
	AtMs       int64   `json:"atMs"`
	DurationMs int64   `json:"durationMs"`
	Voltage    float64 `json:"voltage"`
}

// RailConfig 描述一条电源轨：依赖、爬升、合格门限与失败动作。
// 所有电压只用于合成显示，不连接任何真实硬件。
type RailConfig struct {
	ID            string   `json:"id"`
	Name          string   `json:"name"`
	DependsOn     []string `json:"dependsOn"`
	RampMs        int64    `json:"rampMs"`
	TargetVoltage float64  `json:"targetVoltage"`
	GoodLow       float64  `json:"goodLow"`
	GoodHigh      float64  `json:"goodHigh"`
	Undervoltage  float64  `json:"undervoltage"`
	FaultAction   string   `json:"faultAction"`
	Scenario      []Glitch `json:"scenario"`
}

// Config 是教师配置的完整内容。
type Config struct {
	StableWindowMs int64        `json:"stableWindowMs"`
	SampleStepMs   int64        `json:"sampleStepMs"`
	Rails          []RailConfig `json:"rails"`
}

// CycleReport 给出依赖环的具体环路；无环时 HasCycle 为 false。
type CycleReport struct {
	HasCycle bool     `json:"hasCycle"`
	Path     []string `json:"path"`
	Message  string   `json:"message"`
}

// Normalize 填充缺省门限与采样步长，便于教师只写最少字段。
func (c *Config) Normalize() {
	if c.StableWindowMs <= 0 {
		c.StableWindowMs = 100
	}
	if c.SampleStepMs <= 0 {
		c.SampleStepMs = 10
	}
	for i := range c.Rails {
		r := &c.Rails[i]
		if r.Name == "" {
			r.Name = r.ID
		}
		if r.GoodLow == 0 {
			r.GoodLow = round3(r.TargetVoltage * 0.95)
		}
		if r.GoodHigh == 0 {
			r.GoodHigh = round3(r.TargetVoltage * 1.05)
		}
		if r.Undervoltage == 0 {
			r.Undervoltage = round3(r.TargetVoltage * 0.85)
		}
		if r.FaultAction == "" {
			r.FaultAction = ActionRetry
		}
	}
}

// Validate 检查硬性错误（环不算硬错误，由 DetectCycles 单独报告，
// 这样环内电源被阻塞时，独立电源仍可照常运行）。
func (c *Config) Validate() error {
	if c.StableWindowMs <= 0 {
		return errors.New("stableWindowMs 必须为正数")
	}
	if c.SampleStepMs <= 0 {
		return errors.New("sampleStepMs 必须为正数")
	}
	if len(c.Rails) == 0 {
		return errors.New("至少需要配置一条电源轨")
	}
	ids := map[string]bool{}
	for _, r := range c.Rails {
		if r.ID == "" {
			return errors.New("存在没有 id 的电源轨")
		}
		if ids[r.ID] {
			return fmt.Errorf("电源轨 id 重复：%s", r.ID)
		}
		ids[r.ID] = true
	}
	for _, r := range c.Rails {
		if r.RampMs < 0 {
			return fmt.Errorf("电源轨 %s 的 rampMs 不能为负", r.ID)
		}
		if r.TargetVoltage <= 0 {
			return fmt.Errorf("电源轨 %s 的 targetVoltage 必须为正", r.ID)
		}
		if !(r.GoodLow < r.GoodHigh) {
			return fmt.Errorf("电源轨 %s 的合格门限无效：goodLow 必须小于 goodHigh", r.ID)
		}
		if r.Undervoltage >= r.GoodLow {
			return fmt.Errorf("电源轨 %s 的欠压门限必须低于合格下限", r.ID)
		}
		if r.FaultAction != ActionRetry && r.FaultAction != ActionShutdown {
			return fmt.Errorf("电源轨 %s 的失败动作只能是 retry 或 shutdown", r.ID)
		}
		seen := map[string]bool{}
		for _, dep := range r.DependsOn {
			if dep == r.ID {
				return fmt.Errorf("电源轨 %s 不能依赖自身", r.ID)
			}
			if !ids[dep] {
				return fmt.Errorf("电源轨 %s 依赖了不存在的电源轨 %s", r.ID, dep)
			}
			if seen[dep] {
				return fmt.Errorf("电源轨 %s 的依赖 %s 重复", r.ID, dep)
			}
			seen[dep] = true
		}
		for _, g := range r.Scenario {
			if g.DurationMs <= 0 {
				return fmt.Errorf("电源轨 %s 的扰动时长必须为正", r.ID)
			}
			if g.AtMs < 0 {
				return fmt.Errorf("电源轨 %s 的扰动时刻不能为负", r.ID)
			}
		}
	}
	return nil
}

// DetectCycles 用 DFS 染色找第一条回边，并还原具体环路，如 A -> B -> C -> A。
func (c *Config) DetectCycles() CycleReport {
	adj := map[string][]string{}
	for _, r := range c.Rails {
		adj[r.ID] = append(adj[r.ID], r.DependsOn...)
	}
	const (
		white = 0
		gray  = 1
		black = 2
	)
	color := map[string]int{}
	var stack []string
	onStack := map[string]bool{}

	var dfs func(string) []string
	dfs = func(u string) []string {
		color[u] = gray
		stack = append(stack, u)
		onStack[u] = true
		for _, v := range adj[u] {
			switch color[v] {
			case white:
				if p := dfs(v); p != nil {
					return p
				}
			case gray:
				// 回边 u -> v：从栈中 v 的位置切出完整环。
				path := []string{}
				start := 0
				for stack[start] != v {
					start++
				}
				path = append(path, stack[start:]...)
				path = append(path, v)
				return path
			}
		}
		stack = stack[:len(stack)-1]
		onStack[u] = false
		color[u] = black
		return nil
	}

	// 按配置顺序遍历，保证报告的环路确定、可读。
	for _, r := range c.Rails {
		if color[r.ID] == white {
			if path := dfs(r.ID); path != nil {
				msg := "检测到依赖环："
				for i, n := range path {
					if i > 0 {
						msg += " -> "
					}
					msg += n
				}
				msg += "；环内电源轨保持阻塞，环外独立电源不受影响。"
				return CycleReport{HasCycle: true, Path: path, Message: msg}
			}
		}
	}
	return CycleReport{HasCycle: false}
}

// TopoOrder 返回拓扑顺序（被依赖者在前），并尽量保持教师的配置顺序：
// 每轮挑选配置中最靠前的可放行节点。环内节点排到最后，不阻塞其余节点排序。
func (c *Config) TopoOrder() []string {
	indeg := map[string]int{}
	for _, r := range c.Rails {
		indeg[r.ID] = len(r.DependsOn)
	}
	dependents := map[string][]string{}
	for _, r := range c.Rails {
		for _, dep := range r.DependsOn {
			dependents[dep] = append(dependents[dep], r.ID)
		}
	}
	var order []string
	emitted := map[string]bool{}
	for len(order) < len(c.Rails) {
		picked := ""
		for _, r := range c.Rails {
			if !emitted[r.ID] && indeg[r.ID] == 0 {
				picked = r.ID
				break
			}
		}
		if picked == "" {
			break // 剩余节点全部在环内
		}
		emitted[picked] = true
		order = append(order, picked)
		for _, v := range dependents[picked] {
			indeg[v]--
		}
	}
	for _, r := range c.Rails {
		if !emitted[r.ID] {
			order = append(order, r.ID)
		}
	}
	return order
}

func round3(v float64) float64 {
	return float64(int64(v*1000+sign(v)*0.5)) / 1000
}

func sign(v float64) float64 {
	if v < 0 {
		return -1
	}
	return 1
}

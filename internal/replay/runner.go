// Package replay 提供“可控消息回放”：把预置的消息脚本逐条喂给
// 与 HTTP 服务完全相同的 core.Reduce 状态机，并对每一步结果和
// 最终状态执行声明式断言，产出可在命令行、go test 和网页回放面板
// 中复用的验证报告。
package replay

import (
	"stagecue/internal/core"
)

// Step 是回放中的一条消息及其处理结果。
type Step struct {
	Index   int          `json:"index"`
	Msg     core.Msg     `json:"msg"`
	Outcome core.Outcome `json:"outcome"`
}

// CheckResult 是一条断言的执行结果。
type CheckResult struct {
	ID     string `json:"id"`
	Name   string `json:"name"`
	Desc   string `json:"desc"`
	Pass   bool   `json:"pass"`
	Detail string `json:"detail,omitempty"`
}

// ScriptReport 是单个消息脚本的回放报告。
type ScriptReport struct {
	ID          string        `json:"id"`
	Title       string        `json:"title"`
	Description string        `json:"description,omitempty"`
	Pass        bool          `json:"pass"`
	Steps       []Step        `json:"steps"`
	Checks      []CheckResult `json:"checks"`
	Final       core.State    `json:"final"`
}

// ScenarioReport 是一个验证主题下全部脚本的报告。
type ScenarioReport struct {
	ID          string          `json:"id"`
	Title       string          `json:"title"`
	Description string          `json:"description,omitempty"`
	Pass        bool            `json:"pass"`
	Scripts     []*ScriptReport `json:"scripts"`
}

// CheckFn 在完整回放后的运行句柄上断言。
type CheckFn func(r *Run) (pass bool, detail string)

// Check 是一条命名断言。
type Check struct {
	ID   string
	Name string
	Desc string
	Fn   CheckFn
}

// Script 是一段可控消息脚本。
type Script struct {
	ID          string
	Title       string
	Description string
	Messages    []core.Msg
	Checks      []*Check
}

// Scenario 是一个验证主题（对应一张/一组排练卡片的验证目标）。
type Scenario struct {
	ID          string
	Title       string
	Description string
	Scripts     []*Script
}

// Run 保存一次脚本回放的过程数据，供断言使用。
type Run struct {
	script *Script
	state  *core.State
	steps  []Step
	states []core.State // states[i] 是第 i 条消息应用后的状态深拷贝
}

// StepAt 返回第 i 步。
func (r *Run) StepAt(i int) Step { return r.steps[i] }

// OutcomeAt 返回第 i 条消息的处理结果。
func (r *Run) OutcomeAt(i int) core.Outcome { return r.steps[i].Outcome }

// StateAt 返回第 i 条消息应用后的状态。
func (r *Run) StateAt(i int) *core.State { return &r.states[i] }

// Final 返回最终状态。
func (r *Run) Final() *core.State { return r.state }

// CardAt 返回某一步状态中的卡片。
func (r *Run) CardAt(i int, cardID string) *core.Card {
	return r.states[i].FindCard(cardID)
}

// FinalCard 返回最终状态中的卡片。
func (r *Run) FinalCard(cardID string) *core.Card { return r.state.FindCard(cardID) }

// RunScript 在全新种子状态上回放一个脚本并执行全部断言。
func RunScript(scr *Script) *ScriptReport {
	r := &Run{script: scr, state: core.SeedState()}
	for i, m := range scr.Messages {
		out := core.Reduce(r.state, m)
		r.steps = append(r.steps, Step{Index: i, Msg: m, Outcome: out})
		r.states = append(r.states, *core.CloneState(r.state))
	}

	rep := &ScriptReport{
		ID:          scr.ID,
		Title:       scr.Title,
		Description: scr.Description,
		Steps:       r.steps,
	}
	passAll := true
	for _, ch := range scr.Checks {
		pass, detail := ch.Fn(r)
		if !pass {
			passAll = false
		}
		rep.Checks = append(rep.Checks, CheckResult{
			ID: ch.ID, Name: ch.Name, Desc: ch.Desc, Pass: pass, Detail: detail,
		})
	}
	rep.Pass = passAll
	rep.Final = *r.state
	return rep
}

// RunScenario 回放一个主题下的全部脚本。
func RunScenario(id string) *ScenarioReport {
	sc := FindScenario(id)
	if sc == nil {
		return nil
	}
	rep := &ScenarioReport{ID: sc.ID, Title: sc.Title, Description: sc.Description}
	passAll := true
	for _, scr := range sc.Scripts {
		sr := RunScript(scr)
		if !sr.Pass {
			passAll = false
		}
		rep.Scripts = append(rep.Scripts, sr)
	}
	rep.Pass = passAll
	return rep
}

// RunAll 回放全部主题。
func RunAll() []*ScenarioReport {
	out := make([]*ScenarioReport, 0, len(Scenarios))
	for _, sc := range Scenarios {
		out = append(out, RunScenario(sc.ID))
	}
	return out
}

// FindScenario 按 ID 查找主题。
func FindScenario(id string) *Scenario {
	for _, sc := range Scenarios {
		if sc.ID == id {
			return sc
		}
	}
	return nil
}

// FindScript 按脚本 ID 查找（跨主题）。
func FindScript(id string) (*Scenario, *Script) {
	for _, sc := range Scenarios {
		for _, scr := range sc.Scripts {
			if scr.ID == id {
				return sc, scr
			}
		}
	}
	return nil, nil
}

// RunPrefix 只回放脚本前 upTo 条消息，供网页“单步回放”使用。
func RunPrefix(scriptID string, upTo int) ([]Step, *core.State) {
	_, scr := FindScript(scriptID)
	if scr == nil {
		return nil, nil
	}
	if upTo < 0 {
		upTo = 0
	}
	if upTo > len(scr.Messages) {
		upTo = len(scr.Messages)
	}
	st := core.SeedState()
	steps := make([]Step, 0, upTo)
	for i := 0; i < upTo; i++ {
		m := scr.Messages[i]
		out := core.Reduce(st, m)
		steps = append(steps, Step{Index: i, Msg: m, Outcome: out})
	}
	return steps, st
}

// CheckSpec 是暴露给浏览器的断言元数据（不含判定函数）。
type CheckSpec struct {
	ID   string `json:"id"`
	Name string `json:"name"`
	Desc string `json:"desc,omitempty"`
}

// ScriptDTO 是脚本的可序列化描述。
type ScriptDTO struct {
	ID          string      `json:"id"`
	Title       string      `json:"title"`
	Description string      `json:"description,omitempty"`
	Messages    []core.Msg  `json:"messages"`
	Checks      []CheckSpec `json:"checks"`
}

// ScenarioDTO 是主题的可序列化描述。
type ScenarioDTO struct {
	ID          string      `json:"id"`
	Title       string      `json:"title"`
	Description string      `json:"description,omitempty"`
	Scripts     []ScriptDTO `json:"scripts"`
}

// ScenarioDTOs 返回全部回放脚本的 DTO。
func ScenarioDTOs() []ScenarioDTO {
	out := make([]ScenarioDTO, 0, len(Scenarios))
	for _, sc := range Scenarios {
		dto := ScenarioDTO{ID: sc.ID, Title: sc.Title, Description: sc.Description}
		for _, scr := range sc.Scripts {
			sd := ScriptDTO{
				ID: scr.ID, Title: scr.Title, Description: scr.Description,
				Messages: scr.Messages,
			}
			for _, ch := range scr.Checks {
				sd.Checks = append(sd.Checks, CheckSpec{ID: ch.ID, Name: ch.Name, Desc: ch.Desc})
			}
			dto.Scripts = append(dto.Scripts, sd)
		}
		out = append(out, dto)
	}
	return out
}

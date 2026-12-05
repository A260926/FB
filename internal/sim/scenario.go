package sim

import (
	"encoding/json"
	"fmt"
	"io/fs"
	"sort"
)

// Command 是作用于引擎的一条操作指令（HTTP API 与剧本共用）。
type Command struct {
	Cmd        string  `json:"cmd"`              // configure|start|pause|resume|reset|link_lost|link_restored|set_mode|takeover|manual_vector|set_speed|replan|load_scenario
	Config     *Config `json:"config,omitempty"` // configure
	Start      bool    `json:"start,omitempty"`  // configure 后是否立即开钟
	Mode       Mode    `json:"mode,omitempty"`   // set_mode
	X          float64 `json:"x,omitempty"`      // manual_vector 归一化分量
	Y          float64 `json:"y,omitempty"`
	Z          float64 `json:"z,omitempty"`
	Speed      float64 `json:"speed,omitempty"`      // set_speed 逻辑时间倍率
	ReturnAlt  float64 `json:"returnAlt,omitempty"`  // replan 新返航高度
	ScenarioID string  `json:"scenarioId,omitempty"` // load_scenario
}

// ScriptStep 是剧本中在指定逻辑时刻触发的指令。
type ScriptStep struct {
	At float64 `json:"at"`
	Command
}

// Expect 是剧本材料附带的课堂断言（由 scenarios_test.go 执行）。
type Expect struct {
	FinalMode             Mode               `json:"finalMode,omitempty"`
	FinalPhase            Phase              `json:"finalPhase,omitempty"`
	FinalStatus           Status             `json:"finalStatus,omitempty"`
	LinkAtEnd             Link               `json:"linkAtEnd,omitempty"`
	ModesSeen             []Mode             `json:"modesSeen,omitempty"`
	PhasesSeen            []Phase            `json:"phasesSeen,omitempty"`
	EventTitlesContain    []string           `json:"eventTitlesContain,omitempty"`
	EventReasonsContain   []string           `json:"eventReasonsContain,omitempty"`
	MinEvents             int                `json:"minEvents,omitempty"`
	NeverCrossFence       bool               `json:"neverCrossFence,omitempty"`
	WaitFence             bool               `json:"waitFence,omitempty"`
	LinkRestoreNoTakeover bool               `json:"linkRestoreNoTakeover,omitempty"`
	PauseFreeze           *PauseFreezeExpect `json:"pauseFreeze,omitempty"`
}

// PauseFreezeExpect 描述暂停一致性断言窗口。
type PauseFreezeExpect struct {
	PauseAt   float64 `json:"pauseAt"`
	ResumeAt  float64 `json:"resumeAt"`
	AdvanceDt float64 `json:"advanceDt"`
	Steps     int     `json:"steps"`
}

// Scenario 是一份可重复执行的课堂剧本材料。
type Scenario struct {
	ID          string       `json:"id"`
	Title       string       `json:"title"`
	Description string       `json:"description"`
	Tags        []string     `json:"tags"`
	Config      Config       `json:"config"`
	Script      []ScriptStep `json:"script"`
	Expect      Expect       `json:"expect"`
	Source      string       `json:"-"`
}

// ParseScenario 解析一份剧本 JSON。
func ParseScenario(data []byte) (*Scenario, error) {
	var sc Scenario
	if err := json.Unmarshal(data, &sc); err != nil {
		return nil, fmt.Errorf("解析剧本失败: %w", err)
	}
	if sc.ID == "" || sc.Title == "" {
		return nil, fmt.Errorf("剧本缺少 id/title")
	}
	cfg, err := sc.Config.Validate()
	if err != nil {
		return nil, fmt.Errorf("剧本 %s 配置无效: %w", sc.ID, err)
	}
	sc.Config = cfg
	for i := range sc.Script {
		if sc.Script[i].At < 0 {
			return nil, fmt.Errorf("剧本 %s 第 %d 步时间为负", sc.ID, i)
		}
		if sc.Script[i].Cmd == "" {
			return nil, fmt.Errorf("剧本 %s 第 %d 步缺少 cmd", sc.ID, i)
		}
	}
	sort.SliceStable(sc.Script, func(i, j int) bool { return sc.Script[i].At < sc.Script[j].At })
	return &sc, nil
}

// LoadScenariosFS 从 embed/磁盘 FS 的 scenarios 目录加载全部 *.json。
func LoadScenariosFS(fsys fs.FS, dir string) ([]*Scenario, error) {
	entries, err := fs.ReadDir(fsys, dir)
	if err != nil {
		return nil, fmt.Errorf("读取剧本目录 %s: %w", dir, err)
	}
	var out []*Scenario
	for _, ent := range entries {
		if ent.IsDir() || !hasJSONSuffix(ent.Name()) {
			continue
		}
		data, err := fs.ReadFile(fsys, dir+"/"+ent.Name())
		if err != nil {
			return nil, err
		}
		sc, err := ParseScenario(data)
		if err != nil {
			return nil, err
		}
		sc.Source = ent.Name()
		out = append(out, sc)
	}
	sort.Slice(out, func(i, j int) bool { return out[i].ID < out[j].ID })
	return out, nil
}

func hasJSONSuffix(name string) bool {
	return len(name) >= 5 && name[len(name)-5:] == ".json"
}

// ScenarioSummary 是列表接口用的精简信息。
type ScenarioSummary struct {
	ID          string   `json:"id"`
	Title       string   `json:"title"`
	Description string   `json:"description"`
	Tags        []string `json:"tags"`
	Source      string   `json:"source"`
}

func (s *Scenario) Summary() ScenarioSummary {
	return ScenarioSummary{ID: s.ID, Title: s.Title, Description: s.Description, Tags: s.Tags, Source: s.Source}
}

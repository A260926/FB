// Package app implements the biased roller-follower cam motion designer:
// validated project model, quintic Hermite motion rebuild in real radian
// intervals, continuous extremum analysis, geometry, HTTP API and the
// embedded native HTML/JavaScript page.
package app

import (
	"encoding/json"
	"fmt"
	"math"
)

// TwoPi is the closed cycle length in radians.
const TwoPi = 2 * math.Pi

// Input domain bounds fixed by CONTRACT.md.
const (
	minBaseRadius   = 1.0
	maxBaseRadius   = 10000.0
	minRollerRadius = 0.01
	maxRollerRadius = 1000.0
	maxKnots        = 32
	minKnots        = 2
	minGap          = 0.001
	maxLift         = 1000.0
	maxD1           = 1000.0
	maxD2           = 10000.0
	seamTol         = 1e-10
	negLiftTol      = 1e-9
	angleMergeTol   = 1e-8
	valueTieTol     = 1e-7
)

// Knot is one node of the angle table. Theta is a real angular coordinate in
// radians; D1/D2 are the first/second angular derivatives s'(theta)/s”(theta).
type Knot struct {
	ID    string  `json:"id"`
	Theta float64 `json:"theta"`
	Lift  float64 `json:"lift"`
	D1    float64 `json:"d1"`
	D2    float64 `json:"d2"`
}

// Project is the complete editable project JSON (the same shape as
// data/scenario.json and as GET /project's "project" field).
type Project struct {
	Provenance    string  `json:"provenance,omitempty"`
	BaseRadius    float64 `json:"baseRadius"`
	RollerRadius  float64 `json:"rollerRadius"`
	Offset        float64 `json:"offset"`
	PressureLimit float64 `json:"pressureLimit"`
	Knots         []Knot  `json:"knots"`
}

// FieldError is the structured 422 error body. At least code is present;
// path and/or segmentId locate the invalid revision.
type FieldError struct {
	Code      string  `json:"code"`
	Message   string  `json:"message"`
	Path      string  `json:"path,omitempty"`
	SegmentID string  `json:"segmentId,omitempty"`
	Theta     float64 `json:"theta,omitempty"`
	Value     float64 `json:"value,omitempty"`
}

func fe(code, message string) *FieldError {
	return &FieldError{Code: code, Message: message}
}

func (e *FieldError) withPath(p string) *FieldError {
	e.Path = p
	return e
}

// ParseProject decodes a full project body. It also accepts the
// {"version":N,"project":{...}} envelope returned by GET /project so a saved
// whole response can be re-imported directly.
func ParseProject(body []byte) (*Project, *FieldError) {
	var env struct {
		Project json.RawMessage `json:"project"`
	}
	if err := json.Unmarshal(body, &env); err != nil {
		return nil, fe("request.invalid_json", "请求体不是合法 JSON: "+err.Error())
	}
	raw := body
	if len(env.Project) > 0 && string(env.Project) != "null" {
		raw = env.Project
	}
	var p Project
	if err := json.Unmarshal(raw, &p); err != nil {
		return nil, fe("request.invalid_json", "项目 JSON 解析失败: "+err.Error())
	}
	return &p, nil
}

func finite(v float64) bool { return !math.IsNaN(v) && !math.IsInf(v, 0) }

// Validate checks every input domain rule and the periodic seam equality.
// It normalizes only tiny endpoint representation drift (first -> 0,
// last -> 2*pi). Motion rebuilding itself happens in BuildModel.
func Validate(p *Project) *FieldError {
	if p == nil {
		return fe("project.empty", "项目为空")
	}
	if !finite(p.BaseRadius) || p.BaseRadius < minBaseRadius || p.BaseRadius > maxBaseRadius {
		return fe("validation.baseRadius", "baseRadius 必须是 [1,10000] 内的有限数").withPath("baseRadius")
	}
	if !finite(p.RollerRadius) || p.RollerRadius < minRollerRadius || p.RollerRadius > maxRollerRadius {
		return fe("validation.rollerRadius", "rollerRadius 必须是 [0.01,1000] 内的有限数").withPath("rollerRadius")
	}
	if !finite(p.Offset) {
		return fe("validation.offset", "offset 必须是有限数").withPath("offset")
	}
	if math.Abs(p.Offset) >= p.BaseRadius+p.RollerRadius {
		return fe("validation.offset", "要求 |offset| < baseRadius+rollerRadius").withPath("offset")
	}
	y0 := math.Sqrt((p.BaseRadius+p.RollerRadius)*(p.BaseRadius+p.RollerRadius) - p.Offset*p.Offset)
	if !finite(y0) || y0 < 1 {
		return fe("validation.offset", "要求 y0=sqrt((Rb+r)^2-e^2) >= 1").withPath("offset")
	}
	if !finite(p.PressureLimit) || p.PressureLimit < 0 || p.PressureLimit >= math.Pi/2 {
		return fe("validation.pressureLimit", "pressureLimit 必须在 [0, pi/2) 内").withPath("pressureLimit")
	}
	n := len(p.Knots)
	if n < minKnots || n > maxKnots {
		return fe("validation.knots", "knots 数量必须在 2..32 之间").withPath("knots")
	}
	ids := make(map[string]bool, n)
	for i := range p.Knots {
		k := &p.Knots[i]
		if k.ID == "" {
			return fe("validation.knotId", "结点 id 不能为空").withPath(fmt.Sprintf("knots[%d].id", i))
		}
		if ids[k.ID] {
			return fe("validation.knotId", "结点 id 必须唯一，重复: "+k.ID).
				withPath(fmt.Sprintf("knots[%d].id", i))
		}
		ids[k.ID] = true
		if !finite(k.Theta) {
			return fe("validation.theta", fmt.Sprintf("结点 %s 的 theta 必须有限", k.ID)).
				withPath(fmt.Sprintf("knots[%d].theta", i))
		}
		if !finite(k.Lift) || k.Lift < 0 || k.Lift > maxLift {
			return fe("validation.lift", fmt.Sprintf("结点 %s 的 lift 必须在 [0,1000] 内", k.ID)).
				withPath(fmt.Sprintf("knots[%d].lift", i))
		}
		if !finite(k.D1) || k.D1 < -maxD1 || k.D1 > maxD1 {
			return fe("validation.d1", fmt.Sprintf("结点 %s 的 d1 必须在 [-1000,1000] 内（长度/弧度）", k.ID)).
				withPath(fmt.Sprintf("knots[%d].d1", i))
		}
		if !finite(k.D2) || k.D2 < -maxD2 || k.D2 > maxD2 {
			return fe("validation.d2", fmt.Sprintf("结点 %s 的 d2 必须在 [-10000,10000] 内（长度/弧度²）", k.ID)).
				withPath(fmt.Sprintf("knots[%d].d2", i))
		}
	}
	// Endpoint angle rules with a hair of representation tolerance; snap.
	if math.Abs(p.Knots[0].Theta) > 1e-12 {
		return fe("validation.theta", "第一个结点 theta 必须为 0").withPath("knots[0].theta")
	}
	p.Knots[0].Theta = 0
	last := &p.Knots[n-1]
	if math.Abs(last.Theta-TwoPi) > 1e-12 {
		return fe("validation.theta", "最后一个结点 theta 必须为 2*pi").
			withPath(fmt.Sprintf("knots[%d].theta", n-1))
	}
	last.Theta = TwoPi
	for i := 0; i+1 < n; i++ {
		if p.Knots[i+1].Theta <= p.Knots[i].Theta {
			return fe("validation.theta", fmt.Sprintf("theta 必须严格递增（结点 %s）", p.Knots[i+1].ID)).
				withPath(fmt.Sprintf("knots[%d].theta", i+1))
		}
		if h := p.Knots[i+1].Theta - p.Knots[i].Theta; h < minGap {
			return fe("validation.theta", fmt.Sprintf(
				"相邻结点角度差必须 >= 0.001 弧度（%s -> %s, h=%.12g）",
				p.Knots[i].ID, p.Knots[i+1].ID, h)).
				withPath(fmt.Sprintf("knots[%d].theta", i+1))
		}
	}
	first, end := p.Knots[0], p.Knots[n-1]
	if math.Abs(first.Lift-end.Lift) > seamTol ||
		math.Abs(first.D1-end.D1) > seamTol ||
		math.Abs(first.D2-end.D2) > seamTol {
		return fe("project.seam_mismatch", "首尾结点的 lift/d1/d2 必须以绝对 1e-10 相等以构成闭合周期").withPath("knots")
	}
	return nil
}

// ParseAndBuild decodes, validates and rebuilds a project from raw JSON.
func ParseAndBuild(body []byte) (*Model, *FieldError) {
	p, ferr := ParseProject(body)
	if ferr != nil {
		return nil, ferr
	}
	return BuildModel(*p)
}

package main

import (
	"encoding/json"
	"fmt"
	"math"
)

// C 是复数，JSON 中固定序列化为 [re, im]。
type C struct {
	R float64
	I float64
}

func (c C) MarshalJSON() ([]byte, error) {
	return json.Marshal([2]float64{c.R, c.I})
}

func (c *C) UnmarshalJSON(data []byte) error {
	var a [2]float64
	if err := json.Unmarshal(data, &a); err != nil {
		return err
	}
	c.R, c.I = a[0], a[1]
	return nil
}

func cAdd(a, b C) C     { return C{a.R + b.R, a.I + b.I} }
func cSub(a, b C) C     { return C{a.R - b.R, a.I - b.I} }
func cNeg(a C) C        { return C{-a.R, -a.I} }
func cMul(a, b C) C     { return C{a.R*b.R - a.I*b.I, a.R*b.I + a.I*b.R} }
func cConj(a C) C       { return C{a.R, -a.I} }
func cMulI(a C) C       { return C{-a.I, a.R} } // i * a
func cAbs2(a C) float64 { return a.R*a.R + a.I*a.I }

// Condition 是经典条件，Equals 用指针以便区分缺省与 0。
type Condition struct {
	Bit    string `json:"bit"`
	Equals *int   `json:"equals"`
}

// Gate 是线路中的一步。Target/Control 用指针，缺省不得被当成 0 号位。
type Gate struct {
	ID      string     `json:"id"`
	Op      string     `json:"op"`
	Target  *int       `json:"target,omitempty"`
	Control *int       `json:"control,omitempty"`
	Bit     string     `json:"bit,omitempty"`
	If      *Condition `json:"if,omitempty"`
}

// Project 是可保存、可导出的线路原文。计算缓存不属于项目。
type Project struct {
	ID      string `json:"id"`
	Format  *int   `json:"format,omitempty"`
	Qubits  *int   `json:"qubits"`
	Initial string `json:"initial"`
	Gates   []Gate `json:"gates"`
}

// HistoryEntry 记录一次测量的门 id 与结果；FORGET 不抹掉调试历史。
type HistoryEntry struct {
	Gate    string `json:"gate"`
	Outcome int    `json:"outcome"`
}

// Branch 是一个概率分支：振幅始终归一化，Weight 是无条件概率。
type Branch struct {
	Weight     float64        `json:"weight"`
	Amplitudes []C            `json:"amplitudes"`
	Classical  map[string]int `json:"classical"`
	History    []HistoryEntry `json:"history"`
}

// Checkpoint 是某一步之后的完整快照。
type Checkpoint struct {
	After         *string  `json:"after"`
	Branches      []Branch `json:"branches"`
	Density       [][]C    `json:"density"`
	DiscardedMass float64  `json:"discardedMass"`
}

// RunResult 是 POST /api/run 的返回结构。
type RunResult struct {
	Checkpoints []Checkpoint `json:"checkpoints"`
}

type runRequest struct {
	Project Project `json:"project"`
}

type gateError struct {
	id  string
	msg string
}

func (e *gateError) Error() string {
	if e.id == "" {
		return e.msg
	}
	return fmt.Sprintf("gate %q: %s", e.id, e.msg)
}

func gateErr(id, format string, args ...any) error {
	return &gateError{id: id, msg: fmt.Sprintf(format, args...)}
}

func projErr(format string, args ...any) error {
	return &gateError{msg: fmt.Sprintf(format, args...)}
}

const (
	maxQubits   = 6
	maxGates    = 64
	maxMeasures = 8
	probEps     = 1e-14
	nameLimit   = 128
)

var unitaryOps = map[string]bool{"H": true, "X": true, "Z": true, "S": true, "CNOT": true}

func inQubitRange(p *int, n int) bool {
	return p != nil && *p >= 0 && *p < n
}

// validateProject 做全部结构校验；任何错误都带具体门 id（项目级错误除外）。
func validateProject(p *Project) error {
	if p.ID == "" {
		return projErr("project id is required")
	}
	if len(p.ID) > nameLimit {
		return projErr("project id too long")
	}
	if p.Format != nil && *p.Format != 1 {
		return projErr("unsupported format %d, only format 1 is accepted", *p.Format)
	}
	if p.Qubits == nil {
		return projErr("qubits is required")
	}
	n := *p.Qubits
	if n < 1 || n > maxQubits {
		return projErr("qubits must be in 1..%d, got %d", maxQubits, n)
	}
	if len(p.Initial) != n {
		return projErr("initial must be a %d-bit 0/1 string, got %q", n, p.Initial)
	}
	initIndex := 0
	for k, ch := range p.Initial {
		if ch != '0' && ch != '1' {
			return projErr("initial must contain only 0/1, got %q", p.Initial)
		}
		if ch == '1' {
			initIndex |= 1 << (n - 1 - k)
		}
	}
	_ = initIndex

	if len(p.Gates) > maxGates {
		return projErr("at most %d gates, got %d", maxGates, len(p.Gates))
	}
	seen := make(map[string]bool, len(p.Gates))
	measures := 0
	for i := range p.Gates {
		g := &p.Gates[i]
		if g.ID == "" {
			return gateErr(g.ID, "gate id is required at position %d", i)
		}
		if len(g.ID) > nameLimit {
			return gateErr(g.ID, "gate id too long")
		}
		if seen[g.ID] {
			return gateErr(g.ID, "duplicate gate id")
		}
		seen[g.ID] = true

		switch g.Op {
		case "H", "X", "Z", "S":
			if !inQubitRange(g.Target, n) {
				return gateErr(g.ID, "%s needs a target qubit in 0..%d", g.Op, n-1)
			}
			if g.Control != nil {
				return gateErr(g.ID, "%s does not take a control qubit", g.Op)
			}
		case "CNOT":
			if !inQubitRange(g.Control, n) {
				return gateErr(g.ID, "CNOT needs a control qubit in 0..%d", n-1)
			}
			if !inQubitRange(g.Target, n) {
				return gateErr(g.ID, "CNOT needs a target qubit in 0..%d", n-1)
			}
			if *g.Control == *g.Target {
				return gateErr(g.ID, "CNOT control and target must be different qubits")
			}
		case "MEASURE":
			measures++
			if measures > maxMeasures {
				return gateErr(g.ID, "at most %d MEASURE gates are allowed", maxMeasures)
			}
			if !inQubitRange(g.Target, n) {
				return gateErr(g.ID, "MEASURE needs a target qubit in 0..%d", n-1)
			}
			if g.Control != nil {
				return gateErr(g.ID, "MEASURE does not take a control qubit")
			}
			if g.Bit == "" {
				return gateErr(g.ID, "MEASURE needs a classical bit name")
			}
			if len(g.Bit) > nameLimit {
				return gateErr(g.ID, "classical bit name too long")
			}
			if g.If != nil {
				return gateErr(g.ID, "MEASURE cannot carry an if condition")
			}
		case "FORGET":
			if g.Bit == "" {
				return gateErr(g.ID, "FORGET needs a classical bit name")
			}
			if len(g.Bit) > nameLimit {
				return gateErr(g.ID, "classical bit name too long")
			}
			if g.Target != nil || g.Control != nil {
				return gateErr(g.ID, "FORGET only takes a classical bit")
			}
			if g.If != nil {
				return gateErr(g.ID, "FORGET cannot carry an if condition")
			}
		default:
			return gateErr(g.ID, "unknown op %q, only H/X/Z/S/CNOT/MEASURE/FORGET are accepted", g.Op)
		}

		if g.If != nil {
			if !unitaryOps[g.Op] {
				return gateErr(g.ID, "only unitary gates may carry an if condition")
			}
			if g.If.Bit == "" {
				return gateErr(g.ID, "if.bit is required")
			}
			if len(g.If.Bit) > nameLimit {
				return gateErr(g.ID, "if.bit name too long")
			}
			if g.If.Equals == nil {
				return gateErr(g.ID, "if.equals is required and must be 0 or 1")
			}
			if *g.If.Equals != 0 && *g.If.Equals != 1 {
				return gateErr(g.ID, "if.equals must be 0 or 1, got %d", *g.If.Equals)
			}
		}
	}
	return nil
}

func initialState(p *Project) ([]C, int) {
	n := *p.Qubits
	dim := 1 << n
	psi := make([]C, dim)
	idx := 0
	for k, ch := range p.Initial {
		if ch == '1' {
			idx |= 1 << (n - 1 - k)
		}
	}
	psi[idx] = C{R: 1}
	return psi, dim
}

func cloneBranches(bs []Branch) []Branch {
	out := make([]Branch, len(bs))
	for i, b := range bs {
		amp := make([]C, len(b.Amplitudes))
		copy(amp, b.Amplitudes)
		classical := make(map[string]int, len(b.Classical))
		for k, v := range b.Classical {
			classical[k] = v
		}
		hist := make([]HistoryEntry, len(b.History))
		copy(hist, b.History)
		out[i] = Branch{Weight: b.Weight, Amplitudes: amp, Classical: classical, History: hist}
	}
	return out
}

func applyUnitary(psi []C, g Gate, n int) {
	dim := 1 << n
	tbit := 1 << (n - 1 - *g.Target)
	if g.Op == "CNOT" {
		cbit := 1 << (n - 1 - *g.Control)
		for i := 0; i < dim; i++ {
			if i&cbit != 0 && i&tbit == 0 {
				psi[i], psi[i|tbit] = psi[i|tbit], psi[i]
			}
		}
		return
	}
	block := tbit << 1
	inv := C{R: 1 / math.Sqrt2}
	for base := 0; base < dim; base += block {
		for j := 0; j < tbit; j++ {
			i0, i1 := base+j, base+j+tbit
			a, b := psi[i0], psi[i1]
			switch g.Op {
			case "H":
				psi[i0] = cMul(inv, cAdd(a, b))
				psi[i1] = cMul(inv, cSub(a, b))
			case "X":
				psi[i0], psi[i1] = b, a
			case "Z":
				psi[i1] = cNeg(b)
			case "S":
				psi[i1] = cMulI(b)
			}
		}
	}
}

// runProject 枚举全部非零测量分支，逐步生成 checkpoints。
func runProject(p *Project) (*RunResult, error) {
	if err := validateProject(p); err != nil {
		return nil, err
	}
	n := *p.Qubits
	dim := 1 << n
	psi0, _ := initialState(p)

	branches := []Branch{{
		Weight:     1,
		Amplitudes: psi0,
		Classical:  map[string]int{},
		History:    []HistoryEntry{},
	}}
	discarded := 0.0

	checkpoints := make([]Checkpoint, 0, len(p.Gates)+1)
	checkpoints = append(checkpoints, makeCheckpoint(nil, branches, dim, discarded))

	for gi := range p.Gates {
		g := p.Gates[gi]
		next := cloneBranches(branches)

		switch g.Op {
		case "MEASURE":
			children := make([]Branch, 0, len(next)*2)
			tbit := 1 << (n - 1 - *g.Target)
			for _, b := range next {
				var p0, p1 float64
				for i, a := range b.Amplitudes {
					if i&tbit == 0 {
						p0 += cAbs2(a)
					} else {
						p1 += cAbs2(a)
					}
				}
				for _, out := range []int{0, 1} {
					prob := p0
					if out == 1 {
						prob = p1
					}
					if prob <= probEps {
						// 零/近零分支丢弃，无条件质量单独累计，不与其他分支合并。
						discarded += b.Weight * prob
						continue
					}
					child := Branch{
						Weight:     b.Weight * prob,
						Amplitudes: make([]C, dim),
						Classical:  make(map[string]int, len(b.Classical)+1),
						History:    make([]HistoryEntry, 0, len(b.History)+1),
					}
					norm := math.Sqrt(prob)
					for i, a := range b.Amplitudes {
						bit := (i & tbit) != 0
						if (out == 1) == bit {
							child.Amplitudes[i] = C{R: a.R / norm, I: a.I / norm}
						}
					}
					for k, v := range b.Classical {
						child.Classical[k] = v
					}
					child.Classical[g.Bit] = out // 覆盖同名 bit，只读最新值
					child.History = append(child.History, b.History...)
					child.History = append(child.History, HistoryEntry{Gate: g.ID, Outcome: out})
					children = append(children, child)
				}
			}
			next = children

		case "FORGET":
			for i := range next {
				if _, ok := next[i].Classical[g.Bit]; !ok {
					return nil, gateErr(g.ID, "FORGET references unknown or already forgotten classical bit %q", g.Bit)
				}
				delete(next[i].Classical, g.Bit) // 只删经典记录，不动量子态，不合并分支
			}

		default: // 酉门，按分支当前经典记录判断 if
			for i := range next {
				if g.If != nil {
					v, ok := next[i].Classical[g.If.Bit]
					if !ok {
						return nil, gateErr(g.ID, "if reads unknown or forgotten classical bit %q", g.If.Bit)
					}
					if v != *g.If.Equals {
						continue // 条件不满足：本分支此步不变，但快照仍生成
					}
				}
				applyUnitary(next[i].Amplitudes, g, n)
			}
		}

		after := g.ID
		branches = next
		checkpoints = append(checkpoints, makeCheckpoint(&after, branches, dim, discarded))
	}
	return &RunResult{Checkpoints: checkpoints}, nil
}

func makeCheckpoint(after *string, bs []Branch, dim int, discarded float64) Checkpoint {
	rho := make([][]C, dim)
	for i := range rho {
		rho[i] = make([]C, dim)
	}
	// rho[i][j] = sum_b weight_b * psi_b[i] * conj(psi_b[j])
	for _, b := range bs {
		for i := 0; i < dim; i++ {
			for j := 0; j < dim; j++ {
				z := cMul(b.Amplitudes[i], cConj(b.Amplitudes[j]))
				rho[i][j] = cAdd(rho[i][j], C{R: b.Weight * z.R, I: b.Weight * z.I})
			}
		}
	}
	return Checkpoint{After: after, Branches: bs, Density: rho, DiscardedMass: discarded}
}

package model

import (
	"fmt"
	"math"
	"strings"
)

// Issue is a human-readable validation problem.  Code is stable for tests.
type Issue struct {
	Code    string `json:"code"`
	Message string `json:"message"`
	Ref     string `json:"ref,omitempty"`
}

func (i Issue) Error() string { return i.Message }

func issue(code, ref, format string, args ...any) Issue {
	return Issue{Code: code, Ref: ref, Message: fmt.Sprintf(format, args...)}
}

// Normalise fills only cosmetic defaults.  It never invents a direction for a
// segment: that is a hard validation error.
func (c *Course) Normalise() {
	if c.SchemaVersion == 0 {
		c.SchemaVersion = 1
	}
	for i := range c.Legs {
		if c.Legs[i].Name == "" {
			c.Legs[i].Name = fmt.Sprintf("第%d棒", c.Legs[i].Number)
		}
	}
	for i := range c.Edges {
		if c.Edges[i].Length <= 0 {
			// Length may legitimately be zero for a coincident segment stub;
			// 0 is kept.  Negative lengths are clamped for display only and
			// flagged by Validate.
			c.Edges[i].Length = math.Max(0, c.Edges[i].Length)
		}
	}
}

// Validate checks every structural constraint the rest of the pipeline relies
// on.  A scenario that fails validation is never solved.
func (s *Scenario) Validate() []Issue {
	c := &s.Course
	var issues []Issue

	if c.Teams < 1 || c.Teams > MaxTeams {
		issues = append(issues, issue("teams-range", "", "队数必须为 1 到 %d，当前为 %d", MaxTeams, c.Teams))
	}
	if len(c.Legs) < 1 || len(c.Legs) > MaxLegs {
		issues = append(issues, issue("legs-range", "", "棒数必须为 1 到 %d，当前为 %d", MaxLegs, len(c.Legs)))
	}
	if len(c.Edges) < 1 || len(c.Edges) > MaxEdges {
		issues = append(issues, issue("edges-range", "", "训练段数必须为 1 到 %d，当前为 %d", MaxEdges, len(c.Edges)))
	}

	// Leg numbers must be unique and consecutive 1..n so the solver can use
	// the number as a leg index.
	seenLeg := map[int]bool{}
	for _, l := range c.Legs {
		if l.Number < 1 || l.Number > MaxLegs {
			issues = append(issues, issue("leg-number", fmt.Sprintf("leg:%d", l.Number), "棒次编号必须在 1..%d", MaxLegs))
			continue
		}
		if seenLeg[l.Number] {
			issues = append(issues, issue("leg-duplicate", fmt.Sprintf("leg:%d", l.Number), "棒次编号 %d 重复", l.Number))
		}
		seenLeg[l.Number] = true
	}
	for n := 1; n <= len(c.Legs); n++ {
		if !seenLeg[n] {
			issues = append(issues, issue("leg-gap", fmt.Sprintf("leg:%d", n), "棒次编号必须从 1 连续编号，缺少第 %d 棒", n))
		}
	}

	seenCP := map[string]bool{}
	for _, cp := range c.Checkpoints {
		if strings.TrimSpace(cp.ID) == "" {
			issues = append(issues, issue("checkpoint-id", "", "检查点编号不能为空"))
			continue
		}
		if seenCP[cp.ID] {
			issues = append(issues, issue("checkpoint-duplicate", cp.ID, "检查点编号 %q 重复", cp.ID))
		}
		seenCP[cp.ID] = true
	}
	for _, l := range c.Legs {
		if !seenCP[l.Start] {
			issues = append(issues, issue("leg-start", fmt.Sprintf("leg:%d", l.Number), "第 %d 棒起点 %q 不在检查点列表中", l.Number, l.Start))
		}
		if !seenCP[l.Finish] {
			issues = append(issues, issue("leg-finish", fmt.Sprintf("leg:%d", l.Number), "第 %d 棒终点 %q 不在检查点列表中", l.Number, l.Finish))
		}
		if l.Start != "" && l.Start == l.Finish {
			issues = append(issues, issue("leg-same-end", fmt.Sprintf("leg:%d", l.Number), "第 %d 棒起点与终点相同，无法构成路线", l.Number))
		}
	}

	seenEdge := map[string]bool{}
	for i, e := range c.Edges {
		ref := e.ID
		if ref == "" {
			ref = fmt.Sprintf("edge#%d", i+1)
			issues = append(issues, issue("edge-id", ref, "第 %d 条训练段缺少编号", i+1))
		} else if seenEdge[e.ID] {
			issues = append(issues, issue("edge-duplicate", ref, "训练段编号 %q 重复；几何重合的段必须使用不同编号", e.ID))
		}
		seenEdge[e.ID] = true

		if !seenCP[e.From] {
			issues = append(issues, issue("edge-from", ref, "训练段 %q 的起点检查点 %q 不存在", ref, e.From))
		}
		if !seenCP[e.To] {
			issues = append(issues, issue("edge-to", ref, "训练段 %q 的终点检查点 %q 不存在", ref, e.To))
		}
		if e.From != "" && e.From == e.To {
			issues = append(issues, issue("edge-loop", ref, "训练段 %q 起点与终点相同", ref))
		}
		if e.Length < 0 {
			issues = append(issues, issue("edge-length", ref, "训练段 %q 长度不能为负", ref))
		}
		if math.IsNaN(e.Length) || math.IsInf(e.Length, 0) {
			issues = append(issues, issue("edge-length-nonfinite", ref, "训练段 %q 长度必须是有限数值", ref))
		}
		if len(e.Directions) == 0 {
			issues = append(issues, issue("edge-directions", ref, "训练段 %q 未声明可用方向（必须明确写出 forward 和/或 reverse）", ref))
		}
		dirs := map[string]bool{}
		for _, d := range e.Directions {
			switch d {
			case "forward", "reverse":
			default:
				issues = append(issues, issue("edge-direction-value", ref, "训练段 %q 含未知方向 %q（只允许 forward / reverse）", ref, d))
			}
			if dirs[d] {
				issues = append(issues, issue("edge-direction-duplicate", ref, "训练段 %q 方向 %q 重复", ref, d))
			}
			dirs[d] = true
		}
	}

	seenPair := map[[2]string]bool{}
	for i, p := range c.ForbiddenPairs {
		ref := fmt.Sprintf("forbidden#%d", i+1)
		if !seenEdge[p.Before] {
			issues = append(issues, issue("forbidden-before", ref, "禁连规则 %d 的前段 %q 不是有效训练段", i+1, p.Before))
		}
		if !seenEdge[p.After] {
			issues = append(issues, issue("forbidden-after", ref, "禁连规则 %d 的后段 %q 不是有效训练段", i+1, p.After))
		}
		if p.Before == p.After {
			issues = append(issues, issue("forbidden-self", ref, "禁连规则 %d 的前后段相同，禁连二元组必须由两段不同边组成", i+1))
		}
		key := [2]string{p.Before, p.After}
		if seenPair[key] {
			issues = append(issues, issue("forbidden-duplicate", ref, "禁连规则 %d 重复", i+1))
		}
		seenPair[key] = true
	}

	seenLock := map[[2]int]bool{}
	for i, l := range s.Locks {
		ref := fmt.Sprintf("lock#%d", i+1)
		if l.Team < 1 || l.Team > c.Teams {
			issues = append(issues, issue("lock-team", ref, "锁定项 %d 的队号 %d 超出范围 1..%d", i+1, l.Team, c.Teams))
		}
		if !seenLeg[l.Leg] {
			issues = append(issues, issue("lock-leg", ref, "锁定项 %d 的棒次 %d 不存在", i+1, l.Leg))
		}
		key := [2]int{l.Team, l.Leg}
		if seenLock[key] {
			issues = append(issues, issue("lock-duplicate", ref, "队 %d 第 %d 棒被重复锁定", l.Team, l.Leg))
		}
		seenLock[key] = true
		if strings.TrimSpace(l.RouteID) == "" {
			issues = append(issues, issue("lock-empty", ref, "锁定项 %d 缺少路线编号", i+1))
		}
	}
	return issues
}

func (c *Course) DirectedEndpoints(e Segment, dir string) (from, to string, ok bool) {
	if dir == "forward" {
		return e.From, e.To, true
	}
	if dir == "reverse" {
		return e.To, e.From, true
	}
	return "", "", false
}

// DirectionSet returns the two booleans (forward, reverse) declared for an
// edge.  Validation guarantees an explicit declaration exists.
func DirectionSet(e Segment) (forward, reverse bool) {
	for _, d := range e.Directions {
		switch d {
		case "forward":
			forward = true
		case "reverse":
			reverse = true
		}
	}
	return
}

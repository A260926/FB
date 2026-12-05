// Package scenario replays the three required drill scripts through the
// engine with a deterministic clock and asserts both per-button feedback and
// the resulting transmission intervals.
package scenario

import (
	"fmt"
	"strings"

	"radiodrill/internal/radio"
)

// Step is one scripted request plus its expected button feedback.
type Step struct {
	At          int64  `json:"at"`
	Kind        string `json:"kind"`
	Station     int    `json:"station"`
	Session     int64  `json:"session"` // 0 means "use the station's current session"
	WantOutcome string `json:"wantOutcome"`
	Note        string `json:"note"`
}

// IntervalExpectation asserts a finished call's overlap window.
type IntervalExpectation struct {
	Station   int    `json:"station"`
	Kind      string `json:"kind"`
	Start     int64  `json:"start"`
	End       int64  `json:"end"`
	TailEnd   int64  `json:"tailEnd"`
	Reason    string `json:"reason"`
	AbortedBy int    `json:"abortedBy"`
}

// Script is a named, fully deterministic drill scenario.
type Script struct {
	Name   string                `json:"name"`
	Title  string                `json:"title"`
	TailMs int64                 `json:"tailMs"`
	Steps  []Step                `json:"steps"`
	Calls  []IntervalExpectation `json:"calls"`
}

// radio.StationConfig lives in server; keep a local type to avoid an import cycle.
func stationSpecs() []struct {
	id   int
	name string
} {
	return []struct {
		id   int
		name string
	}{
		{1, "一席"}, {2, "二席"}, {3, "三席"}, {4, "四席"},
	}
}

// All returns the three required scripts.
func All() []Script {
	return []Script{contention(), emergency(), disconnect()}
}

// ByName looks up a script.
func ByName(name string) (Script, bool) {
	for _, sc := range All() {
		if sc.Name == name {
			return sc, true
		}
	}
	return Script{}, false
}

func newEngine(tail int64) (*radio.ManualClock, *radio.Engine) {
	clock := radio.NewManualClock(0)
	engine := radio.NewEngine(clock, tail)
	for _, st := range stationSpecs() {
		engine.AddStation(st.id, st.name)
	}
	return clock, engine
}

// StepResult is one executed step for the printed timeline.
type StepResult struct {
	Step     Step          `json:"step"`
	Got      radio.Outcome `json:"got"`
	Pass     bool          `json:"pass"`
	Channels string        `json:"channel"` // channel state right after the step
}

// Report is the full scenario result.
type Report struct {
	Script  Script       `json:"script"`
	Results []StepResult `json:"results"`
	Calls   []radio.Call `json:"calls"`
	Pass    bool         `json:"pass"`
	Errors  []string     `json:"errors"`
}

// Run executes the script against a fresh engine.
func Run(sc Script) Report {
	clock, engine := newEngine(sc.TailMs)
	rep := Report{Script: sc, Pass: true}

	// Remember each seat's current session so steps can either pin an old
	// session (stale-event checks) or follow the live one.
	session := map[int]int64{}
	for _, st := range stationSpecs() {
		session[st.id] = 1
	}

	// Group steps sharing a logical instant into one batch so same-instant
	// collisions are arbitrated by seat id inside the engine rather than by
	// the order the script happens to list them.
	for i := 0; i < len(sc.Steps); {
		j := i + 1
		for j < len(sc.Steps) && sc.Steps[j].At == sc.Steps[i].At {
			j++
		}
		batch := sc.Steps[i:j]
		clock.Set(batch[0].At)
		reqs := make([]radio.Request, len(batch))
		for k, step := range batch {
			sess := step.Session
			if sess == 0 {
				sess = session[step.Station]
			}
			reqs[k] = radio.Request{At: step.At, Kind: step.Kind,
				Station: step.Station, Session: sess}
		}
		outs := engine.ApplyBatch(reqs)
		snap := engine.Snapshot()
		for k, step := range batch {
			out := outs[k]
			// Track session changes driven by disconnect/reconnect/reset.
			if out.Session != 0 {
				session[step.Station] = out.Session
			}
			pass := out.Kind == step.WantOutcome
			if !pass {
				rep.Pass = false
				rep.Errors = append(rep.Errors, fmt.Sprintf(
					"t=%d %s 席位%d: 期望反馈 %s, 实际 %s（%s）",
					step.At, step.Kind, step.Station, step.WantOutcome, out.Kind, out.Detail))
			}
			rep.Results = append(rep.Results, StepResult{
				Step: step, Got: out, Pass: pass,
				Channels: describeChannel(snap.Channel),
			})
		}
		i = j
	}

	rep.Calls = engine.Snapshot().Calls
	if len(rep.Calls) != len(sc.Calls) {
		rep.Pass = false
		rep.Errors = append(rep.Errors, fmt.Sprintf(
			"通话区间数期望 %d, 实际 %d", len(sc.Calls), len(rep.Calls)))
	}
	for i, want := range sc.Calls {
		if i >= len(rep.Calls) {
			break
		}
		got := rep.Calls[i]
		if got.Station != want.Station || got.Kind != want.Kind ||
			got.Start != want.Start || got.End != want.End ||
			got.TailEnd != want.TailEnd || got.EndReason != want.Reason ||
			got.AbortedBy != want.AbortedBy {
			rep.Pass = false
			rep.Errors = append(rep.Errors, fmt.Sprintf(
				"区间 %d 期望 席位%d/%s [%d,%d] 尾音至%d 原因%s 中止者%d; 实际 席位%d/%s [%d,%d] 尾音至%d 原因%s 中止者%d",
				i+1, want.Station, want.Kind, want.Start, want.End, want.TailEnd,
				want.Reason, want.AbortedBy,
				got.Station, got.Kind, got.Start, got.End, got.TailEnd,
				got.EndReason, got.AbortedBy))
		}
	}
	// No two transmission intervals may overlap, and a later call cannot
	// start before the previous tail window has fully closed.
	for i := 1; i < len(rep.Calls); i++ {
		if rep.Calls[i].Start < rep.Calls[i-1].TailEnd {
			rep.Pass = false
			rep.Errors = append(rep.Errors, fmt.Sprintf(
				"交叠违例: 第%d段在 %d 开始，但前段尾音至 %d",
				i+1, rep.Calls[i].Start, rep.Calls[i-1].TailEnd))
		}
	}
	return rep
}

func describeChannel(cv radio.ChannelView) string {
	switch cv.State {
	case "free":
		return "空闲"
	case "tx":
		kind := "普通"
		if cv.Kind == radio.CallEmergency {
			kind = "紧急"
		}
		return fmt.Sprintf("%s发射:%s", kind, cv.HolderName)
	case "tail":
		return fmt.Sprintf("尾音至%dms", cv.TailUntil)
	}
	return cv.State
}

// Print writes a human-readable timeline and returns false when the script failed.
func Print(rep Report) string {
	var b strings.Builder
	fmt.Fprintf(&b, "=== 场景：%s ===\n", rep.Script.Title)
	for _, r := range rep.Results {
		mark := "✓"
		if !r.Pass {
			mark = "✗"
		}
		fmt.Fprintf(&b, "%s t=%-4d 席位%d %-10s 反馈=%-16s 频道=%s %s\n",
			mark, r.Step.At, r.Step.Station, r.Step.Kind, r.Got.Kind,
			r.Channels, r.Step.Note)
	}
	b.WriteString("通话区间:\n")
	for _, c := range rep.Calls {
		fmt.Fprintf(&b, "  席位%d %-9s [%d,%d] 尾音至%-4d 结束=%s",
			c.Station, c.Kind, c.Start, c.End, c.TailEnd, c.EndReason)
		if c.AbortedBy != 0 {
			fmt.Fprintf(&b, " 中止者=席位%d", c.AbortedBy)
		}
		b.WriteByte('\n')
	}
	if rep.Pass {
		b.WriteString("结果: PASS — 按钮反馈与交叠区间全部一致\n")
	} else {
		b.WriteString("结果: FAIL\n")
		for _, msg := range rep.Errors {
			fmt.Fprintf(&b, "  - %s\n", msg)
		}
	}
	return b.String()
}

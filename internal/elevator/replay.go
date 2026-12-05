package elevator

import (
	"encoding/json"
	"fmt"
	"os"
	"strings"
)

// ReplayFormat 是回放文件格式标识。
const ReplayFormat = "elevator-replay/v1"

// Frame 是回放脚本中的一帧：要么执行一个 Action，要么执行一个内联检查。
type Frame struct {
	Action *Action `json:"action,omitempty"`
	Check  *Check  `json:"check,omitempty"`
	Note   string  `json:"note,omitempty"`
}

// ReplayDoc 是可保存/加载的回放文档。
// 既支持 frames（场景脚本，可含内联检查），也支持 actions（会话保存的纯命令序列）。
type ReplayDoc struct {
	Format      string   `json:"format"`
	ID          string   `json:"id,omitempty"`
	Title       string   `json:"title,omitempty"`
	Description string   `json:"description,omitempty"`
	Floors      int      `json:"floors,omitempty"`
	Actions     []Action `json:"actions,omitempty"`
	Frames      []Frame  `json:"frames,omitempty"`
}

// Check 是对当前引擎状态的一条断言，前端 JS 与 Go 测试共用同一组类型。
type Check struct {
	Type      string `json:"type"` // request_owner|request_status|passenger_status|passenger_destination|car_committed|car_committed_stops|car_mode|car_faulted|car_rescue_stage|car_door|log_contains|all_requests_owned
	Request   string `json:"request,omitempty"`
	Passenger string `json:"passenger,omitempty"`
	Car       string `json:"car,omitempty"`
	Owner     string `json:"owner,omitempty"`
	Status    string `json:"status,omitempty"`
	Stage     string `json:"stage,omitempty"`
	Mode      string `json:"mode,omitempty"`
	Door      string `json:"door,omitempty"`
	Floor     int    `json:"floor,omitempty"`
	Faulted   *bool  `json:"faulted,omitempty"`
	Floors    []int  `json:"floors,omitempty"`
	Stops     []Stop `json:"stops,omitempty"`
	Text      string `json:"text,omitempty"`
}

// CheckResult 是一条检查的执行结果。
type CheckResult struct {
	FrameIndex int    `json:"frame_index"`
	Note       string `json:"note,omitempty"`
	Type       string `json:"type"`
	Pass       bool   `json:"pass"`
	Detail     string `json:"detail"`
}

// LoadReplayFile 读取并解析回放 JSON。
func LoadReplayFile(path string) (*ReplayDoc, error) {
	raw, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	var doc ReplayDoc
	if err := json.Unmarshal(raw, &doc); err != nil {
		return nil, fmt.Errorf("解析回放文件 %s: %w", path, err)
	}
	if doc.Format == "" {
		doc.Format = ReplayFormat
	}
	return &doc, nil
}

// RunDoc 在全新引擎上顺序执行回放文档，返回引擎、检查结果和致命错误。
// 每个 Action 都经过与在线服务完全相同的 Apply 路径，因此步序可重现。
func RunDoc(doc *ReplayDoc) (*Engine, []CheckResult, error) {
	floors := doc.Floors
	if floors == 0 {
		floors = 8
	}
	e := New(floors)
	var results []CheckResult

	frames := doc.Frames
	if len(frames) == 0 {
		frames = make([]Frame, 0, len(doc.Actions))
		for i := range doc.Actions {
			a := doc.Actions[i]
			frames = append(frames, Frame{Action: &a})
		}
	}
	for i, fr := range frames {
		if fr.Action != nil {
			if err := e.Apply(*fr.Action); err != nil {
				return e, results, fmt.Errorf("第 %d 帧动作 %s 失败: %w", i+1, fr.Action.Type, err)
			}
			continue
		}
		if fr.Check != nil {
			pass, detail := EvaluateCheck(e, *fr.Check)
			results = append(results, CheckResult{
				FrameIndex: i + 1,
				Note:       fr.Note,
				Type:       fr.Check.Type,
				Pass:       pass,
				Detail:     detail,
			})
		}
	}
	return e, results, nil
}

// EvaluateCheck 对引擎当前状态求值一条检查。
func EvaluateCheck(e *Engine, ch Check) (bool, string) {
	switch ch.Type {
	case "request_owner":
		r := e.request(ch.Request)
		if r == nil {
			return false, fmt.Sprintf("请求 %s 不存在", ch.Request)
		}
		return r.OwnerCar == ch.Owner, fmt.Sprintf("请求 %s 归属=%q，期望 %q（状态=%s）", ch.Request, r.OwnerCar, ch.Owner, r.Status)
	case "request_status":
		r := e.request(ch.Request)
		if r == nil {
			return false, fmt.Sprintf("请求 %s 不存在", ch.Request)
		}
		return string(r.Status) == ch.Status, fmt.Sprintf("请求 %s 状态=%s，期望 %s", ch.Request, r.Status, ch.Status)
	case "passenger_status":
		p := e.passenger(ch.Passenger)
		if p == nil {
			return false, fmt.Sprintf("乘客 %s 不存在", ch.Passenger)
		}
		return string(p.Status) == ch.Status, fmt.Sprintf("乘客 %s 状态=%s，期望 %s", ch.Passenger, p.Status, ch.Status)
	case "passenger_destination":
		p := e.passenger(ch.Passenger)
		if p == nil {
			return false, fmt.Sprintf("乘客 %s 不存在", ch.Passenger)
		}
		return p.Destination == expectedInt(ch.Floors), fmt.Sprintf("乘客 %s 目的层=%d，期望 %d", ch.Passenger, p.Destination, expectedInt(ch.Floors))
	case "car_committed":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		got := stopFloors(c.Committed)
		want := ch.Floors
		return intSliceEqual(got, want), fmt.Sprintf("轿厢 %s 承诺停站=%v，期望 %v", ch.Car, got, want)
	case "car_committed_stops":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		if len(ch.Stops) != len(c.Committed) {
			return false, fmt.Sprintf("轿厢 %s 承诺停站=%s，期望 %s", ch.Car, formatStops(c.Committed), formatStops(ch.Stops))
		}
		for i := range ch.Stops {
			if c.Committed[i].Floor != ch.Stops[i].Floor || c.Committed[i].Dir != ch.Stops[i].Dir {
				return false, fmt.Sprintf("轿厢 %s 承诺停站=%s，期望 %s", ch.Car, formatStops(c.Committed), formatStops(ch.Stops))
			}
		}
		return true, fmt.Sprintf("轿厢 %s 承诺停站序列符合期望 %s", ch.Car, formatStops(c.Committed))
	case "car_mode":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		return string(c.Mode) == ch.Mode, fmt.Sprintf("轿厢 %s 模式=%s，期望 %s", ch.Car, c.Mode, ch.Mode)
	case "car_floor":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		return c.Floor == ch.Floor, fmt.Sprintf("轿厢 %s 楼层=%d，期望 %d", ch.Car, c.Floor, ch.Floor)
	case "car_door":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		return string(c.Door) == ch.Door, fmt.Sprintf("轿厢 %s 门=%s，期望 %s", ch.Car, c.Door, ch.Door)
	case "car_faulted":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		want := true
		if ch.Faulted != nil {
			want = *ch.Faulted
		}
		return c.Faulted == want, fmt.Sprintf("轿厢 %s faulted=%v，期望 %v", ch.Car, c.Faulted, want)
	case "car_rescue_stage":
		c := e.car(ch.Car)
		if c == nil || c.Rescue == nil {
			return false, fmt.Sprintf("轿厢 %s 无救援状态", ch.Car)
		}
		return c.Rescue.Stage == ch.Stage, fmt.Sprintf("轿厢 %s 救援阶段=%s，期望 %s", ch.Car, c.Rescue.Stage, ch.Stage)
	case "car_frozen_committed":
		c := e.car(ch.Car)
		if c == nil {
			return false, fmt.Sprintf("轿厢 %s 不存在", ch.Car)
		}
		got := stopFloors(c.FrozenCommitted)
		return intSliceEqual(got, ch.Floors), fmt.Sprintf("轿厢 %s 冻结承诺=%v，期望 %v", ch.Car, got, ch.Floors)
	case "log_contains":
		for _, l := range e.Log {
			if strings.Contains(l.Text, ch.Text) {
				return true, fmt.Sprintf("解释日志包含 %q", ch.Text)
			}
		}
		return false, fmt.Sprintf("解释日志中未找到 %q", ch.Text)
	case "all_requests_owned":
		for _, r := range e.Requests {
			if r.Status == ReqWaiting && r.OwnerCar == "" {
				return false, fmt.Sprintf("请求 %s 仍无归属", r.ID)
			}
		}
		return true, "所有等待请求均有归属轿厢"
	default:
		return false, fmt.Sprintf("未知检查类型 %q", ch.Type)
	}
}

// Signature 返回引擎状态与日志的稳定指纹，用于回放确定性比对。
func (e *Engine) Signature() string {
	raw, _ := json.Marshal(struct {
		Seq        int            `json:"seq"`
		Cars       []*Car         `json:"cars"`
		Requests   []*HallRequest `json:"requests"`
		Passengers []*Passenger   `json:"passengers"`
		Log        []LogEntry     `json:"log"`
	}{e.Seq, e.Cars, e.Requests, e.Passengers, e.Log})
	return string(raw)
}

func stopFloors(stops []Stop) []int {
	out := make([]int, 0, len(stops))
	for _, s := range stops {
		out = append(out, s.Floor)
	}
	return out
}

func expectedInt(floors []int) int {
	if len(floors) > 0 {
		return floors[0]
	}
	return 0
}

func intSliceEqual(a, b []int) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

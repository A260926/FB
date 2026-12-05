package main

import (
	"sort"
	"strconv"
	"time"
)

// FloorID 是会场原声通道的固定标识。席位的输入源只能是 FloorID 或另一个席位 ID。
const FloorID = "floor"

// InitialRevision 是全新环境中“已生效方案”的初始版本号。
// 客户端提交方案时必须带回其草稿所基于的 revision（乐观并发控制）。
const InitialRevision int64 = 1

// MaxEvents 是状态中保留的最近消息条数（完整顺序另见 audit.jsonl）。
const MaxEvents = 160

// timeLayout 同时用于状态文件与事件时间戳。
const timeLayout = "2006-01-02T15:04:05.000Z07:00"

func nowStamp() string { return time.Now().Format(timeLayout) }

func nowMillis() int64 { return time.Now().UnixMilli() }

// Seat 是一个译员席位及其“频道提示音”参数。
// 六个席位对应六种目标语言；freq 是页面为该席位生成的独特提示音频率。
type Seat struct {
	ID     string  `json:"id"`
	Index  int     `json:"index"`
	Name   string  `json:"name"`
	Lang   string  `json:"lang"`
	Code   string  `json:"code"`
	Freq   float64 `json:"freq"`
	Wave   string  `json:"wave"`
	Online bool    `json:"online"`
}

// FloorChannel 描述会场原声提示音。
type FloorChannel struct {
	ID   string  `json:"id"`
	Name string  `json:"name"`
	Lang string  `json:"lang"`
	Freq float64 `json:"freq"`
	Wave string  `json:"wave"`
}

// RouteChange 是方案中对单个席位输入源的修改。
// Source 为 FloorID 或某个席位 ID。
type RouteChange struct {
	Seat   string `json:"seat"`
	Source string `json:"source"`
}

// PlanRequest 是一次“整个切换方案”的提交。
// 服务端在一个临界区内校验 CAS、环路并原子生效，不会出现半套方案。
type PlanRequest struct {
	Operator     string        `json:"operator"`
	BaseRevision int64         `json:"baseRevision"`
	Changes      []RouteChange `json:"changes"`
	Note         string        `json:"note,omitempty"`
}

// Event 是服务端消息顺序日志中的一条不可变记录。
type Event struct {
	Seq      int64          `json:"seq"`
	Time     string         `json:"time"`
	Type     string         `json:"type"`
	Operator string         `json:"operator,omitempty"`
	Detail   map[string]any `json:"detail,omitempty"`
}

// FallbackRewrite 记录下线级联把某个依赖席位从旧接力源切回原声的事实。
type FallbackRewrite struct {
	Seat   string `json:"seat"`
	From   string `json:"from"`
	To     string `json:"to"`
	Reason string `json:"reason"`
}

// FallbackRecord 是一次席位下线引发的整组自动回退，供页面展示与显式恢复。
type FallbackRecord struct {
	ID           string            `json:"id"`
	At           string            `json:"at"`
	OfflineSeats []string          `json:"offlineSeats"`
	Rewrites     []FallbackRewrite `json:"rewrites"`
}

// HostState 是主持人插话的临时覆盖状态。
// 与下线回退不同：插话结束后必须恢复各席位“当前配置通道”，
// 包括插话期间刚提交的换源。
type HostState struct {
	Active  bool   `json:"active"`
	SinceMs int64  `json:"sinceMs,omitempty"`
	By      string `json:"by,omitempty"`
	Seq     int64  `json:"seq"`
}

// ResolvedPath 是某个席位在当前运行时状态下的“实际通路”解析结果。
// Audible 是耳机实际听到的通道：floor 或直接上游席位 ID；
// 浏览器据此切换提示音，服务端测试据此断言行为。
type ResolvedPath struct {
	Seat       string  `json:"seat"`
	Audible    string  `json:"audibleSource"`
	Reason     string  `json:"reason"` // route | host-override | seat-offline | offline-fallback
	BlockedAt  string  `json:"blockedAt,omitempty"`
	HeardFreq  float64 `json:"heardFreq"`
	HeardWave  string  `json:"heardWave"`
	HeardLabel string  `json:"heardLabel"`
}

// State 是控制台的完整可序列化状态。
// Resolved 只在快照响应中填充，不写入 state.json。
type State struct {
	Revision   int64                   `json:"revision"`
	Seq        int64                   `json:"seq"`
	ServerTime string                  `json:"serverTime"`
	Floor      FloorChannel            `json:"floor"`
	Seats      []Seat                  `json:"seats"`
	Routes     map[string]string       `json:"routes"`
	Host       HostState               `json:"host"`
	Fallbacks  []FallbackRecord        `json:"fallbacks"`
	Events     []Event                 `json:"events"`
	Resolved   map[string]ResolvedPath `json:"resolved,omitempty"`
}

// DefaultFloor 是会场原声通道（G3，196Hz，与六个席位的 E4 以上频率明显拉开）。
var DefaultFloor = FloorChannel{
	ID: FloorID, Name: "会场原声", Lang: "发言原声（Floor）", Freq: 196.00, Wave: "sine",
}

// DefaultSeats 返回六个固定译员席位；频率按五声音阶上行，便于听辨。
func DefaultSeats() []Seat {
	return []Seat{
		{ID: "en", Index: 0, Name: "1号译席", Lang: "英语", Code: "EN", Freq: 329.63, Wave: "sine", Online: true},   // E4
		{ID: "ja", Index: 1, Name: "2号译席", Lang: "日语", Code: "JA", Freq: 392.00, Wave: "sine", Online: true},   // G4
		{ID: "fr", Index: 2, Name: "3号译席", Lang: "法语", Code: "FR", Freq: 440.00, Wave: "sine", Online: true},   // A4
		{ID: "de", Index: 3, Name: "4号译席", Lang: "德语", Code: "DE", Freq: 523.25, Wave: "sine", Online: true},   // C5
		{ID: "ru", Index: 4, Name: "5号译席", Lang: "俄语", Code: "RU", Freq: 587.33, Wave: "sine", Online: true},   // D5
		{ID: "es", Index: 5, Name: "6号译席", Lang: "西班牙语", Code: "ES", Freq: 659.25, Wave: "sine", Online: true}, // E5
	}
}

// NewDefaultState 构造全新环境：所有席位都直接听原声，无插话、无回退记录。
func NewDefaultState() *State {
	seats := DefaultSeats()
	routes := make(map[string]string, len(seats))
	for _, s := range seats {
		routes[s.ID] = FloorID
	}
	st := &State{
		Revision:  InitialRevision,
		Floor:     DefaultFloor,
		Seats:     seats,
		Routes:    routes,
		Host:      HostState{},
		Fallbacks: []FallbackRecord{},
		Events:    []Event{},
	}
	st.AddEvent("state.init", "system", map[string]any{
		"seats":    len(seats),
		"revision": st.Revision,
		"floorHz":  DefaultFloor.Freq,
	})
	return st
}

// AddEvent 追加一条带全局序号的消息并裁剪环形缓冲。
// 调用方必须持有 Store 的锁（或在构造期单线程调用）。
func (st *State) AddEvent(typ, operator string, detail map[string]any) Event {
	st.Seq++
	ev := Event{Seq: st.Seq, Time: nowStamp(), Type: typ, Operator: operator, Detail: detail}
	st.Events = append(st.Events, ev)
	if len(st.Events) > MaxEvents {
		st.Events = st.Events[len(st.Events)-MaxEvents:]
	}
	return ev
}

func seatOrder(seats []Seat) []string {
	order := make([]string, len(seats))
	for i, s := range seats {
		order[i] = s.ID
	}
	return order
}

func seatByID(st *State) map[string]Seat {
	m := make(map[string]Seat, len(st.Seats)+1)
	for _, s := range st.Seats {
		m[s.ID] = s
	}
	return m
}

func validSource(st *State, source string) bool {
	if source == FloorID {
		return true
	}
	_, ok := seatByID(st)[source]
	return ok
}

// FindCycles 枚举路由图中的全部简单环路。
// routes[seat] 表示该席位当前选择的输入源（边方向：席位 → 其输入源）。
// 每个环路以席位顺序中编号最小的节点为起点做规范化旋转，并在末尾重复起点，
// 例如 en→de→fr→en 输出 ["en","de","fr","en"]，与 fixtures/sample.json 的公开约定一致。
// 每个席位只有一条出边，因此沿指针行走即可找到所有环；这里仍做去重与确定性排序。
func FindCycles(routes map[string]string, order []string) [][]string {
	index := make(map[string]int, len(order))
	for i, id := range order {
		index[id] = i
	}

	reported := make(map[string]bool)
	var cycles [][]string

	for _, start := range order {
		trail := []string{}
		pos := make(map[string]int)
		cur := start
		for {
			src := routes[cur]
			if src == "" || src == FloorID {
				break
			}
			if p, ok := pos[cur]; ok {
				loop := append([]string(nil), trail[p:]...)
				// 规范化：以 order 中最靠前（编号最小）的节点作为环路起点。
				minIdx := 0
				for i := 1; i < len(loop); i++ {
					if index[loop[i]] < index[loop[minIdx]] {
						minIdx = i
					}
				}
				rotated := append(append([]string(nil), loop[minIdx:]...), loop[:minIdx]...)
				key := joinIDs(rotated, "|")
				if !reported[key] {
					reported[key] = true
					cycles = append(cycles, append(rotated, rotated[0]))
				}
				break
			}
			pos[cur] = len(trail)
			trail = append(trail, cur)
			cur = src
		}
	}

	sort.Slice(cycles, func(i, j int) bool {
		if index[cycles[i][0]] != index[cycles[j][0]] {
			return index[cycles[i][0]] < index[cycles[j][0]]
		}
		return joinIDs(cycles[i], ",") < joinIDs(cycles[j], ",")
	})
	return cycles
}

func joinIDs(ids []string, sep string) string {
	out := ""
	for i, id := range ids {
		if i > 0 {
			out += sep
		}
		out += id
	}
	return out
}

// DependentsOf 返回在 routes 图中沿“席位→输入源”链最终会到达 offlineID 的全部席位
// （直接与间接依赖者），按席位固定顺序返回，不含 offlineID 自身。
func DependentsOf(routes map[string]string, offlineID string, order []string) []string {
	var affected []string
	for _, x := range order {
		if x == offlineID {
			continue
		}
		cur := x
		seen := make(map[string]bool)
		for {
			src := routes[cur]
			if src == "" || src == FloorID {
				break
			}
			if src == offlineID {
				affected = append(affected, x)
				break
			}
			if seen[cur] {
				break // 遇到环（已生效方案不应有环），停止防止死循环
			}
			seen[cur] = true
			cur = src
		}
	}
	return affected
}

// ResolveSeat 计算单个席位在当前运行时的实际听到通道。
// 优先级：本席离线（无信号） > 主持人插话（全部临时原声） > 配置路由；
// 若配置链直接指向离线席位（防御性情况，正常下线已触发级联改写）则退回原声。
func ResolveSeat(target string, routes map[string]string, hostActive bool, online map[string]bool) ResolvedPath {
	r := ResolvedPath{Seat: target}
	if !online[target] {
		r.Audible = "offline"
		r.Reason = "seat-offline"
		return r
	}
	if hostActive {
		r.Audible = FloorID
		r.Reason = "host-override"
		return r
	}
	src := routes[target]
	if src == "" {
		src = FloorID
	}
	if src == FloorID {
		r.Audible = FloorID
		r.Reason = "route"
		return r
	}
	if !online[src] {
		r.Audible = FloorID
		r.Reason = "offline-fallback"
		r.BlockedAt = src
		return r
	}
	r.Audible = src
	r.Reason = "route"
	return r
}

// FillHeardChannel 用通道元数据补齐解析结果的频率/波形/标签。
func (r ResolvedPath) FillHeardChannel(st *State) ResolvedPath {
	if r.Audible == FloorID {
		r.HeardFreq = st.Floor.Freq
		r.HeardWave = st.Floor.Wave
		r.HeardLabel = st.Floor.Name + " " + formatHz(st.Floor.Freq)
		return r
	}
	if r.Audible == "offline" {
		r.HeardLabel = "席位离线 · 无信号"
		return r
	}
	for _, s := range st.Seats {
		if s.ID == r.Audible {
			r.HeardFreq = s.Freq
			r.HeardWave = s.Wave
			r.HeardLabel = s.Name + "·" + s.Lang + " " + formatHz(s.Freq)
			return r
		}
	}
	r.HeardLabel = r.Audible
	return r
}

func formatHz(f float64) string {
	return strconv.FormatFloat(f, 'f', -1, 64) + "Hz"
}

// cloneState 做深拷贝，保证锁内构造的快照与存储状态互不共享 map/slice。
func cloneState(in *State) *State {
	cp := *in
	cp.Seats = append([]Seat(nil), in.Seats...)
	cp.Routes = make(map[string]string, len(in.Routes))
	for k, v := range in.Routes {
		cp.Routes[k] = v
	}
	cp.Events = append([]Event(nil), in.Events...)
	cp.Fallbacks = append([]FallbackRecord(nil), in.Fallbacks...)
	for i := range cp.Fallbacks {
		cp.Fallbacks[i].OfflineSeats = append([]string(nil), in.Fallbacks[i].OfflineSeats...)
		cp.Fallbacks[i].Rewrites = append([]FallbackRewrite(nil), in.Fallbacks[i].Rewrites...)
	}
	if in.Resolved != nil {
		cp.Resolved = make(map[string]ResolvedPath, len(in.Resolved))
		for k, v := range in.Resolved {
			cp.Resolved[k] = v
		}
	}
	return &cp
}

func resolveAll(st *State) map[string]ResolvedPath {
	online := make(map[string]bool, len(st.Seats))
	for _, s := range st.Seats {
		online[s.ID] = s.Online
	}
	out := make(map[string]ResolvedPath, len(st.Seats))
	for _, s := range st.Seats {
		r := ResolveSeat(s.ID, st.Routes, st.Host.Active, online)
		out[s.ID] = r.FillHeardChannel(st)
	}
	return out
}

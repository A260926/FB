package radio

import (
	"fmt"
	"sort"
	"sync"
)

// Request kinds.
const (
	ReqPress      = "press"     // 普通发射（按住说话）
	ReqRelease    = "release"   // 松开
	ReqEmergency  = "emergency" // 紧急呼叫
	ReqDisconnect = "disconnect"
	ReqReconnect  = "reconnect"
)

// Outcome types returned to the button that generated a request.
const (
	OutGranted          = "granted"        // 普通发射获准
	OutBusyTx           = "busy-tx"        // 有人正在发射，频道忙
	OutBusyTail         = "busy-tail"      // 尾音窗口内，频道忙
	OutEmergencyGranted = "emergency"      // 紧急呼叫获准
	OutEmergencyBusy    = "emergency-busy" // 频道被另一路紧急呼叫占用
	OutAborted          = "aborted"        // 本席发射被紧急呼叫中止
	OutReleased         = "released"       // 正常松开，进入尾音
	OutOffline          = "offline"        // 断线状态下的请求被拒
	OutStale            = "stale"          // 旧会话的遗留事件，不能复活
	OutIgnored          = "ignored"        // 重复/无状态变化的请求
	OutDisconnected     = "disconnected"
	OutReconnected      = "reconnected"
)

// Call kinds.
const (
	CallNormal    = "normal"
	CallEmergency = "emergency"
)

// Request is one button or connection event at a logical millisecond instant.
type Request struct {
	At      int64  `json:"at"`
	Kind    string `json:"kind"`
	Station int    `json:"station"`
	Session int64  `json:"session"` // client generation; stale sessions are rejected
}

// Outcome is the authoritative feedback for a request.
type Outcome struct {
	At      int64  `json:"at"`
	Kind    string `json:"kind"`
	Station int    `json:"station"`
	Detail  string `json:"detail"`
	Session int64  `json:"session"`
}

// Event is one entry of the instructor call log.
type Event struct {
	At      int64  `json:"at"`
	Type    string `json:"type"`
	Station int    `json:"station"`
	Name    string `json:"name"`
	Detail  string `json:"detail"`
}

// Call is a finished or in-progress transmission interval, kept so tests can
// assert overlap windows directly.
type Call struct {
	ID        int    `json:"id"`
	Station   int    `json:"station"`
	Name      string `json:"name"`
	Kind      string `json:"kind"`
	Start     int64  `json:"start"`
	End       int64  `json:"end"`       // 0 while ongoing
	TailEnd   int64  `json:"tailEnd"`   // end + tail window; == End when preempted
	EndReason string `json:"endReason"` // release | disconnect | abort | ""
	AbortedBy int    `json:"abortedBy"` // seat that preempted this call
}

// StationView is the per-seat state sent to the pages.
type StationView struct {
	ID           int     `json:"id"`
	Name         string  `json:"name"`
	Connected    bool    `json:"connected"`
	Pressed      bool    `json:"pressed"`
	Transmitting bool    `json:"transmitting"`
	Aborted      bool    `json:"aborted"`
	Session      int64   `json:"session"`
	Last         Outcome `json:"last"`
}

// ChannelView is the channel state sent to the pages.
type ChannelView struct {
	State      string `json:"state"`  // free | tx | tail
	Holder     int    `json:"holder"` // 0 when nobody holds it
	HolderName string `json:"holderName"`
	Kind       string `json:"kind"`
	TailOwner  int    `json:"tailOwner"`
	TailUntil  int64  `json:"tailUntil"`
}

// Snapshot is the full serializable engine state.
type Snapshot struct {
	Now      int64         `json:"now"`
	TailMs   int64         `json:"tailMs"`
	Channel  ChannelView   `json:"channel"`
	Stations []StationView `json:"stations"`
	Events   []Event       `json:"events"`
	Calls    []Call        `json:"calls"`
}

type station struct {
	id           int
	name         string
	connected    bool
	pressed      bool
	transmitting bool
	aborted      bool
	session      int64
	last         Outcome
}

// Engine is the half-duplex channel state machine. It is safe for concurrent
// use; every mutation is serialized under one lock so requests sharing a
// logical instant are arbitrated deterministically.
type Engine struct {
	mu         sync.Mutex
	timer      Timer
	tailMs     int64
	seats      map[int]*station
	order      []int // seat ids in ascending order
	holder     int   // 0 == nobody
	holderKind string
	tailUntil  int64
	tailOwner  int
	events     []Event
	calls      []Call
	nextCall   int
	maxLog     int
}

// NewEngine builds an engine. tailMs is the post-release carrier-tail window.
func NewEngine(t Timer, tailMs int64) *Engine {
	if tailMs < 0 {
		tailMs = 0
	}
	return &Engine{timer: t, tailMs: tailMs, seats: map[int]*station{}, maxLog: 1000}
}

// AddStation registers a seat; lower ids win same-instant arbitration.
func (e *Engine) AddStation(id int, name string) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if _, ok := e.seats[id]; ok {
		return
	}
	e.seats[id] = &station{id: id, name: name, connected: true, session: 1,
		last: Outcome{At: e.now(), Kind: OutIgnored, Station: id, Session: 1}}
	e.order = append(e.order, id)
	sort.Ints(e.order)
}

func (e *Engine) now() int64 { return e.timer.NowMs() }

// ApplyBatch processes a set of requests, grouping those sharing a logical
// instant and arbitrating them by seat id, per the class rules. The returned
// outcomes stay aligned with the input requests, index for index.
func (e *Engine) ApplyBatch(reqs []Request) []Outcome {
	idx := make([]int, len(reqs))
	for i := range idx {
		idx[i] = i
	}
	sort.SliceStable(idx, func(a, b int) bool {
		x, y := reqs[idx[a]], reqs[idx[b]]
		if x.At != y.At {
			return x.At < y.At
		}
		return x.Station < y.Station
	})
	out := make([]Outcome, len(reqs))
	for _, i := range idx {
		out[i] = e.Apply(reqs[i])
	}
	return out
}

// Apply processes one request.
func (e *Engine) Apply(r Request) Outcome {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.advance(r.At)
	s, ok := e.seats[r.Station]
	if !ok {
		return Outcome{At: r.At, Kind: OutIgnored, Station: r.Station,
			Detail: "未知席位"}
	}
	var o Outcome
	switch r.Kind {
	case ReqPress:
		o = e.press(r.At, s, r.Session)
	case ReqEmergency:
		o = e.emergency(r.At, s, r.Session)
	case ReqRelease:
		o = e.release(r.At, s, r.Session)
	case ReqDisconnect:
		o = e.disconnect(r.At, s)
	case ReqReconnect:
		o = e.reconnect(r.At, s)
	default:
		o = Outcome{At: r.At, Kind: OutIgnored, Station: s.id, Session: s.session,
			Detail: "未知事件类型"}
	}
	s.last = o
	return o
}

func (e *Engine) stale(s *station, session int64) bool {
	return session != 0 && session != s.session
}

// advance expires a finished tail window. Called under lock.
func (e *Engine) advance(now int64) {
	if e.holder == 0 && e.tailUntil > 0 && now >= e.tailUntil {
		owner := e.tailOwner
		e.tailUntil = 0
		e.tailOwner = 0
		e.log(now, "tail-end", owner, "尾音结束，频道恢复空闲")
	}
}

func (e *Engine) press(now int64, s *station, session int64) Outcome {
	// 会话代次优先：旧会话遗留的按下事件在任何状态下都不能复活。
	if e.stale(s, session) {
		return e.reject(now, s, OutStale, "旧会话的按下事件已失效")
	}
	if !s.connected {
		return e.reject(now, s, OutOffline, "席位已断线，不能发射")
	}
	if s.transmitting {
		return Outcome{At: now, Kind: OutIgnored, Station: s.id, Session: s.session,
			Detail: "本席正在发射"}
	}
	// A re-press after an abort is the explicit recovery action.
	s.aborted = false
	s.pressed = true

	if e.holder != 0 {
		holder := e.seats[e.holder]
		return e.reject(now, s, OutBusyTx,
			fmt.Sprintf("频道由 %s 占用", holder.name))
	}
	if e.tailOwner != 0 && now < e.tailUntil {
		owner := e.seats[e.tailOwner]
		return e.reject(now, s, OutBusyTail,
			fmt.Sprintf("%s 的尾音窗口至 %dms", owner.name, e.tailUntil))
	}
	e.grant(now, s, CallNormal)
	return Outcome{At: now, Kind: OutGranted, Station: s.id, Session: s.session,
		Detail: "普通发射获准"}
}

func (e *Engine) emergency(now int64, s *station, session int64) Outcome {
	if e.stale(s, session) {
		return e.reject(now, s, OutStale, "旧会话的紧急事件已失效")
	}
	if !s.connected {
		return e.reject(now, s, OutOffline, "席位已断线，不能发起紧急呼叫")
	}
	// Another emergency already owns the channel: emergencies do not preempt
	// each other; same-instant collisions are seat-arbitrated by ApplyBatch.
	if e.holder != 0 && e.holderKind == CallEmergency && e.holder != s.id {
		holder := e.seats[e.holder]
		return e.reject(now, s, OutEmergencyBusy,
			fmt.Sprintf("频道由 %s 的紧急呼叫占用", holder.name))
	}
	if e.holder == s.id {
		// Upgrade the ongoing call to emergency.
		e.holderKind = CallEmergency
		if n := len(e.calls); n > 0 {
			e.calls[n-1].Kind = CallEmergency
		}
		s.pressed = true
		e.log(now, "emergency-upgrade", s.id, "本席呼叫升级为紧急呼叫")
		return Outcome{At: now, Kind: OutEmergencyGranted, Station: s.id,
			Session: s.session, Detail: "紧急呼叫获准（升级）"}
	}
	if e.holder != 0 {
		victim := e.seats[e.holder]
		e.stopCall(now, victim, "abort", s.id)
		victim.transmitting = false
		victim.pressed = false // 必须重新按下才能再次发射
		victim.aborted = true
		e.holder = 0
		e.log(now, "aborted", victim.id,
			fmt.Sprintf("被 %s 的紧急呼叫中止，需重新按下", s.name))
	}
	// Emergency overrides any tail window as well.
	e.tailUntil = 0
	e.tailOwner = 0
	s.aborted = false
	s.pressed = true
	e.grant(now, s, CallEmergency)
	return Outcome{At: now, Kind: OutEmergencyGranted, Station: s.id,
		Session: s.session, Detail: "紧急呼叫获准"}
}

func (e *Engine) release(now int64, s *station, session int64) Outcome {
	if e.stale(s, session) {
		return e.reject(now, s, OutStale, "旧会话的松起事件已失效")
	}
	wasAborted := s.aborted
	s.pressed = false
	s.aborted = false
	if s.transmitting {
		e.holder = 0
		e.holderKind = ""
		s.transmitting = false
		e.stopCall(now, s, "release", 0)
		e.tailUntil = now + e.tailMs
		e.tailOwner = s.id
		if n := len(e.calls); n > 0 {
			e.calls[n-1].TailEnd = e.tailUntil
		}
		e.log(now, "release", s.id,
			fmt.Sprintf("松开发射，尾音保持至 %dms", e.tailUntil))
		return Outcome{At: now, Kind: OutReleased, Station: s.id,
			Session: s.session, Detail: fmt.Sprintf("进入 %dms 尾音窗口", e.tailMs)}
	}
	if wasAborted {
		return Outcome{At: now, Kind: OutReleased, Station: s.id,
			Session: s.session, Detail: "中止状态已复位，可重新按下"}
	}
	return Outcome{At: now, Kind: OutIgnored, Station: s.id, Session: s.session,
		Detail: "本席未在发射"}
}

func (e *Engine) disconnect(now int64, s *station) Outcome {
	if !s.connected {
		return Outcome{At: now, Kind: OutIgnored, Station: s.id,
			Session: s.session, Detail: "席位本已断线"}
	}
	if s.transmitting {
		// 断线结束发射，但尾音照常走完，频道不会被永久占用。
		e.holder = 0
		e.holderKind = ""
		s.transmitting = false
		e.stopCall(now, s, "disconnect", 0)
		e.tailUntil = now + e.tailMs
		e.tailOwner = s.id
		if n := len(e.calls); n > 0 {
			e.calls[n-1].TailEnd = e.tailUntil
		}
		e.log(now, "release", s.id,
			fmt.Sprintf("断线结束发射，尾音保持至 %dms", e.tailUntil))
	}
	s.connected = false
	s.pressed = false
	s.aborted = false
	s.session++ // 旧会话事件全部作废，重连后不能复活旧按下
	e.log(now, "disconnect", s.id, "席位断线")
	return Outcome{At: now, Kind: OutDisconnected, Station: s.id,
		Session: s.session, Detail: "席位断线"}
}

func (e *Engine) reconnect(now int64, s *station) Outcome {
	if s.connected {
		return Outcome{At: now, Kind: OutIgnored, Station: s.id,
			Session: s.session, Detail: "席位本已在线"}
	}
	s.connected = true
	s.pressed = false
	s.transmitting = false
	s.aborted = false
	s.session++
	e.log(now, "reconnect", s.id,
		fmt.Sprintf("席位重连，新会话 %d", s.session))
	return Outcome{At: now, Kind: OutReconnected, Station: s.id,
		Session: s.session, Detail: "席位重连，旧按下事件不可复活"}
}

func (e *Engine) grant(now int64, s *station, kind string) {
	s.transmitting = true
	e.holder = s.id
	e.holderKind = kind
	e.nextCall++
	e.calls = append(e.calls, Call{
		ID: e.nextCall, Station: s.id, Name: s.name, Kind: kind, Start: now,
	})
	label := "普通发射"
	if kind == CallEmergency {
		label = "紧急呼叫"
	}
	e.log(now, "grant", s.id, label+"开始")
}

// stopCall closes the open call of s (the last one if it is still ongoing).
func (e *Engine) stopCall(now int64, s *station, reason string, abortedBy int) {
	for i := len(e.calls) - 1; i >= 0; i-- {
		if e.calls[i].Station == s.id && e.calls[i].End == 0 {
			e.calls[i].End = now
			e.calls[i].EndReason = reason
			e.calls[i].AbortedBy = abortedBy
			if reason == "abort" {
				e.calls[i].TailEnd = now // 被紧急中止时尾音被紧急呼叫接管
			}
			return
		}
	}
}

func (e *Engine) reject(now int64, s *station, kind, detail string) Outcome {
	s.pressed = false
	e.log(now, kind, s.id, detail)
	return Outcome{At: now, Kind: kind, Station: s.id, Session: s.session,
		Detail: detail}
}

func (e *Engine) log(now int64, typ string, seat int, detail string) {
	name := ""
	if s, ok := e.seats[seat]; ok {
		name = s.name
	}
	e.events = append(e.events, Event{At: now, Type: typ, Station: seat,
		Name: name, Detail: detail})
	if len(e.events) > e.maxLog {
		e.events = e.events[len(e.events)-e.maxLog:]
	}
}

// Snapshot returns the current state. now is advanced first so a freshly
// expired tail is reflected immediately.
func (e *Engine) Snapshot() Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()
	now := e.now()
	e.advance(now)
	stations := make([]StationView, 0, len(e.order))
	for _, id := range e.order {
		s := e.seats[id]
		stations = append(stations, StationView{
			ID: s.id, Name: s.name, Connected: s.connected, Pressed: s.pressed,
			Transmitting: s.transmitting, Aborted: s.aborted,
			Session: s.session, Last: s.last,
		})
	}
	cv := ChannelView{State: "free", TailUntil: e.tailUntil, TailOwner: e.tailOwner}
	if e.holder != 0 {
		s := e.seats[e.holder]
		cv.State = "tx"
		cv.Holder = s.id
		cv.HolderName = s.name
		cv.Kind = e.holderKind
	} else if e.tailOwner != 0 && now < e.tailUntil {
		cv.State = "tail"
	}
	events := make([]Event, len(e.events))
	copy(events, e.events)
	calls := make([]Call, len(e.calls))
	copy(calls, e.calls)
	return Snapshot{Now: now, TailMs: e.tailMs, Channel: cv,
		Stations: stations, Events: events, Calls: calls}
}

// Reset returns every seat to a fresh connected state and clears the channel.
func (e *Engine) Reset() {
	e.mu.Lock()
	defer e.mu.Unlock()
	now := e.now()
	for _, s := range e.seats {
		s.connected = true
		s.pressed = false
		s.transmitting = false
		s.aborted = false
		s.session++
		s.last = Outcome{At: now, Kind: OutIgnored, Station: s.id,
			Session: s.session}
	}
	e.holder = 0
	e.holderKind = ""
	e.tailUntil = 0
	e.tailOwner = 0
	e.events = nil
	e.calls = nil
	e.nextCall = 0
	e.log(now, "reset", 0, "演练重置")
}

// ManualClock is a deterministic clock for tests and scripted scenarios.
type ManualClock struct {
	mu sync.Mutex
	t  int64
}

func NewManualClock(start int64) *ManualClock { return &ManualClock{t: start} }
func (m *ManualClock) NowMs() int64 {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.t
}
func (m *ManualClock) Set(t int64) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.t = t
}
func (m *ManualClock) Add(delta int64) int64 {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.t += delta
	return m.t
}

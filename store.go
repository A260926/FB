package main

import (
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"strings"
	"sync"
)

// APIError 是可直接映射为 HTTP 响应的业务错误。
// Extra 中的字段会与 error/code 一起写入 JSON 响应（例如冲突时带回当前状态）。
type APIError struct {
	Status  int
	Code    string
	Message string
	Extra   map[string]any
}

func (e *APIError) Error() string { return e.Message }

// Store 持有控制台全部运行时状态，并用互斥锁串行化所有状态变更。
// 所有方案提交都在锁内完成“CAS 校验 → 环路检测 → 原子替换路由 → 持久化”，
// 因此并发的两个提交不可能产生半套方案或丢失更新。
type Store struct {
	mu        sync.Mutex
	statePath string
	auditPath string
	st        *State
}

// OpenStore 打开（或首次创建）数据目录中的 state.json 与 audit.jsonl。
// dataDir 为空时只使用内存状态（主要供测试与嵌入式场景）。
func OpenStore(dataDir string) (*Store, error) {
	s := &Store{}
	if dataDir != "" {
		if err := os.MkdirAll(dataDir, 0o755); err != nil {
			return nil, fmt.Errorf("创建数据目录 %s: %w", dataDir, err)
		}
		s.statePath = filepath.Join(dataDir, "state.json")
		s.auditPath = filepath.Join(dataDir, "audit.jsonl")
	}

	st, err := loadState(s.statePath)
	if err != nil {
		return nil, err
	}
	if st == nil {
		st = NewDefaultState()
	}
	reconcileState(st)
	s.st = st

	if s.statePath != "" {
		if err := s.saveLocked(); err != nil {
			return nil, err
		}
	}
	return s, nil
}

func loadState(path string) (*State, error) {
	if path == "" {
		return nil, nil
	}
	data, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	if err != nil {
		return nil, fmt.Errorf("读取状态文件: %w", err)
	}
	var st State
	if err := json.Unmarshal(data, &st); err != nil {
		return nil, fmt.Errorf("解析状态文件 %s: %w", path, err)
	}
	return &st, nil
}

// reconcileState 用代码中的固定席位元数据校准持久化状态，
// 同时保留各席位的在线标志与已生效路由；补齐缺失的 map/slice。
func reconcileState(st *State) {
	canonical := DefaultSeats()
	online := make(map[string]bool, len(canonical))
	for _, old := range st.Seats {
		online[old.ID] = old.Online
	}
	for i := range canonical {
		if v, ok := online[canonical[i].ID]; ok {
			canonical[i].Online = v
		}
	}
	st.Seats = canonical
	st.Floor = DefaultFloor
	if st.Routes == nil {
		st.Routes = map[string]string{}
	}
	for _, s := range canonical {
		if _, ok := st.Routes[s.ID]; !ok {
			st.Routes[s.ID] = FloorID
		}
	}
	if st.Fallbacks == nil {
		st.Fallbacks = []FallbackRecord{}
	}
	if st.Events == nil {
		st.Events = []Event{}
	}
	if st.Revision < InitialRevision {
		st.Revision = InitialRevision
	}
}

// Snapshot 返回当前状态的深拷贝快照（含实时解析的实际通路），可安全序列化。
func (s *Store) Snapshot() *State {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.snapshotLocked()
}

func (s *Store) snapshotLocked() *State {
	cp := cloneState(s.st)
	cp.ServerTime = nowStamp()
	cp.Resolved = resolveAll(cp)
	return cp
}

// saveLocked 把状态原子写入 state.json（临时文件 + rename）。
// 调用方必须持有 s.mu。
func (s *Store) saveLocked() error {
	if s.statePath == "" {
		return nil
	}
	cp := cloneState(s.st)
	cp.Resolved = nil // 解析结果是派生数据，不持久化
	data, err := json.MarshalIndent(cp, "", "  ")
	if err != nil {
		return fmt.Errorf("序列化状态: %w", err)
	}
	tmp := s.statePath + ".tmp"
	if err := os.WriteFile(tmp, data, 0o644); err != nil {
		return fmt.Errorf("写临时状态文件: %w", err)
	}
	if err := os.Rename(tmp, s.statePath); err != nil {
		return fmt.Errorf("替换状态文件: %w", err)
	}
	return nil
}

// appendAuditLocked 把一条事件追加到 audit.jsonl（只增日志，便于核查消息顺序）。
func (s *Store) appendAuditLocked(ev Event) {
	if s.auditPath == "" {
		return
	}
	line, err := json.Marshal(ev)
	if err != nil {
		log.Printf("audit marshal: %v", err)
		return
	}
	f, err := os.OpenFile(s.auditPath, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o644)
	if err != nil {
		log.Printf("audit open: %v", err)
		return
	}
	defer f.Close()
	if _, err := f.Write(append(line, '\n')); err != nil {
		log.Printf("audit write: %v", err)
	}
}

func operatorOr(req, fallback string) string {
	if v := strings.TrimSpace(req); v != "" {
		return v
	}
	return fallback
}

// SubmitPlan 处理整个切换方案的提交。
// 顺序固定为：输入校验 → 乐观版本 CAS → 候选图完整环路检测 → 原子提交 → 持久化。
// 任一前置步骤失败都不改变已生效通路，也不推进 revision。
func (s *Store) SubmitPlan(req PlanRequest) (*State, *APIError) {
	s.mu.Lock()
	defer s.mu.Unlock()

	op := operatorOr(req.Operator, "未署名操作员")
	if len(req.Changes) == 0 {
		return nil, &APIError{Status: 400, Code: "invalid-plan", Message: "切换方案至少需要包含一个席位变更"}
	}

	order := seatOrder(s.st.Seats)
	seen := make(map[string]bool, len(req.Changes))
	for _, ch := range req.Changes {
		if !seatExists(s.st, ch.Seat) {
			return nil, &APIError{Status: 400, Code: "unknown-seat", Message: fmt.Sprintf("未知席位: %q", ch.Seat)}
		}
		if !validSource(s.st, ch.Source) {
			return nil, &APIError{Status: 400, Code: "unknown-source", Message: fmt.Sprintf("席位 %s 的输入源无效: %q", ch.Seat, ch.Source)}
		}
		if seen[ch.Seat] {
			return nil, &APIError{Status: 400, Code: "duplicate-seat", Message: fmt.Sprintf("同一席位 %s 在一个方案中出现多次，请合并为一条修改", ch.Seat)}
		}
		seen[ch.Seat] = true
	}

	// 乐观并发：草稿基于的版本必须是服务端当前方案版本。
	if req.BaseRevision != s.st.Revision {
		cp := s.snapshotLocked()
		return nil, &APIError{
			Status: 409, Code: "revision-conflict",
			Message: fmt.Sprintf("方案已过期：草稿基于 revision %d，服务端当前为 revision %d；您的草稿已保留，请基于最新版本合并后再提交", req.BaseRevision, s.st.Revision),
			Extra:   map[string]any{"currentRevision": s.st.Revision, "baseRevision": req.BaseRevision, "state": cp},
		}
	}

	// 在“当前生效路由 + 本方案全部修改”的候选图上检测完整环路。
	candidate := make(map[string]string, len(s.st.Routes)+len(req.Changes))
	for k, v := range s.st.Routes {
		candidate[k] = v
	}
	for _, ch := range req.Changes {
		candidate[ch.Seat] = ch.Source
	}
	cycles := FindCycles(candidate, order)
	if len(cycles) > 0 {
		ev := s.st.AddEvent("plan.rejected_cycle", op, map[string]any{
			"baseRevision": req.BaseRevision,
			"changes":      req.Changes,
			"cycles":       cycles,
		})
		s.appendAuditLocked(ev)
		if err := s.saveLocked(); err != nil {
			log.Printf("persist rejected-cycle event: %v", err)
		}
		cp := s.snapshotLocked()
		return nil, &APIError{
			Status: 422, Code: "cycle-detected",
			Message: fmt.Sprintf("整单拒绝：候选切换方案形成 %d 个完整环路，已标出全部环路；原通路继续工作，未做任何切换", len(cycles)),
			Extra:   map[string]any{"cycles": cycles, "state": cp},
		}
	}

	// 原子生效：整批替换路由并推进方案版本。
	for _, ch := range req.Changes {
		s.st.Routes[ch.Seat] = ch.Source
	}
	s.st.Revision++
	ev := s.st.AddEvent("plan.committed", op, map[string]any{
		"baseRevision": req.BaseRevision,
		"revision":     s.st.Revision,
		"changes":      req.Changes,
		"note":         req.Note,
	})
	s.appendAuditLocked(ev)
	if err := s.saveLocked(); err != nil {
		return nil, &APIError{Status: 500, Code: "persist-failed", Message: "方案已在内存生效但持久化失败: " + err.Error()}
	}
	return s.snapshotLocked(), nil
}

func seatExists(st *State, id string) bool {
	for _, s := range st.Seats {
		if s.ID == id {
			return true
		}
	}
	return false
}

// SetPresence 模拟席位上/下线。
// 下线：先记录事件，再把所有直接/间接依赖者的生效路由整组切回原声，
// 生成一条 FallbackRecord（保留旧接力边，供显式恢复），并推进方案版本。
// 上线：只恢复在线标志，绝不改写路由、不自动恢复旧接力。
func (s *Store) SetPresence(seatID string, online bool, operator string) (*State, *APIError) {
	s.mu.Lock()
	defer s.mu.Unlock()

	var seat *Seat
	for i := range s.st.Seats {
		if s.st.Seats[i].ID == seatID {
			seat = &s.st.Seats[i]
			break
		}
	}
	if seat == nil {
		return nil, &APIError{Status: 400, Code: "unknown-seat", Message: fmt.Sprintf("未知席位: %q", seatID)}
	}
	op := operatorOr(operator, "控制台")
	if seat.Online == online {
		return s.snapshotLocked(), nil
	}
	seat.Online = online

	order := seatOrder(s.st.Seats)
	if online {
		ev := s.st.AddEvent("presence.online", op, map[string]any{"seat": seatID, "online": true})
		s.appendAuditLocked(ev)
		if err := s.saveLocked(); err != nil {
			return nil, &APIError{Status: 500, Code: "persist-failed", Message: err.Error()}
		}
		return s.snapshotLocked(), nil
	}

	// 下线事件先入日志，保证消息顺序可核查。
	offEv := s.st.AddEvent("presence.offline", op, map[string]any{"seat": seatID, "online": false})
	s.appendAuditLocked(offEv)

	affected := DependentsOf(s.st.Routes, seatID, order)
	rewrites := make([]FallbackRewrite, 0, len(affected))
	for _, x := range affected {
		from := s.st.Routes[x]
		rewrites = append(rewrites, FallbackRewrite{Seat: x, From: from, To: FloorID, Reason: "offline-cascade"})
		s.st.Routes[x] = FloorID
	}

	if len(rewrites) > 0 {
		s.st.Revision++
		rec := FallbackRecord{
			ID:           fmt.Sprintf("fb-%d", s.st.Seq+1),
			At:           nowStamp(),
			OfflineSeats: []string{seatID},
			Rewrites:     rewrites,
		}
		s.st.Fallbacks = append([]FallbackRecord{rec}, s.st.Fallbacks...)
		if len(s.st.Fallbacks) > 20 {
			s.st.Fallbacks = s.st.Fallbacks[:20]
		}
		ev := s.st.AddEvent("plan.committed", "system:offline-fallback", map[string]any{
			"reason":        "offline-cascade",
			"offlineSeats":  []string{seatID},
			"revision":      s.st.Revision,
			"fallbackId":    rec.ID,
			"rewrites":      rewrites,
			"affectedCount": len(rewrites),
		})
		s.appendAuditLocked(ev)
	}
	if err := s.saveLocked(); err != nil {
		return nil, &APIError{Status: 500, Code: "persist-failed", Message: err.Error()}
	}
	return s.snapshotLocked(), nil
}

// SetHost 开始/结束主持人插话。该状态是临时覆盖，不修改路由与方案版本；
// 结束后解析结果自然回到各席位当前配置通道（含插话期间已提交的换源）。
func (s *Store) SetHost(active bool, operator string) (*State, *APIError) {
	s.mu.Lock()
	defer s.mu.Unlock()

	h := &s.st.Host
	if h.Active == active {
		return s.snapshotLocked(), nil
	}
	h.Active = active
	h.Seq++
	op := operatorOr(operator, "主持人")
	if active {
		h.SinceMs = nowMillis()
		h.By = op
		ev := s.st.AddEvent("host.start", op, map[string]any{"seq": h.Seq})
		s.appendAuditLocked(ev)
	} else {
		duration := int64(0)
		if h.SinceMs > 0 {
			duration = nowMillis() - h.SinceMs
		}
		h.SinceMs = 0
		h.By = ""
		ev := s.st.AddEvent("host.end", op, map[string]any{"seq": h.Seq, "durationMs": duration})
		s.appendAuditLocked(ev)
	}
	if err := s.saveLocked(); err != nil {
		return nil, &APIError{Status: 500, Code: "persist-failed", Message: err.Error()}
	}
	return s.snapshotLocked(), nil
}

// Reset 恢复全新演示环境（演示剧本使用）。
func (s *Store) Reset(operator string) *State {
	s.mu.Lock()
	defer s.mu.Unlock()

	fresh := NewDefaultState()
	op := operatorOr(operator, "演示剧本")
	ev := fresh.AddEvent("state.reset", op, map[string]any{"revision": fresh.Revision})
	s.st = fresh
	s.appendAuditLocked(ev)
	if err := s.saveLocked(); err != nil {
		log.Printf("reset persist: %v", err)
	}
	return s.snapshotLocked()
}

// EventsAfter 返回序号大于 after 的事件（供消息顺序轮询/核查）。
func (s *Store) EventsAfter(after int64) []Event {
	s.mu.Lock()
	defer s.mu.Unlock()
	out := []Event{}
	for _, ev := range s.st.Events {
		if ev.Seq > after {
			out = append(out, ev)
		}
	}
	return out
}

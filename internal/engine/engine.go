// Package engine 实现训练用排球轮转板的领域规则。
// 它不依赖任何正式赛事系统，也不接入外部服务，只执行页面上写明的简化训练规则：
//
//	获得发球权时顺时针轮转；
//	普通换人同一局只能原搭档互换；
//	自由人仅替换后排队员且不能发球。
package engine

import (
	"errors"
	"fmt"
)

// 主客队标识。
const (
	Home = "home"
	Away = "away"
)

// 六个轮转位置（号位），0..5 对应 1..6 号位。
// 前排：2/3/4 号位（索引 2、3、4），后排：1/6/5 号位（索引 0、5、1）。
const PositionCount = 6

// IsFront 判断轮转位置是否为前排。
func IsFront(pos int) bool {
	return pos >= 2 && pos <= 4
}

// PositionLabel 返回号位的中文名称。
func PositionLabel(pos int) string {
	return fmt.Sprintf("%d号位", pos+1)
}

// RotateCW 返回顺时针轮转后的轮转序号表。
// 轮转会把 6 号位的队员推到 1 号位发球，例如 [a b c d e f] -> [f a b c d e]。
func RotateCW(rot []string) []string {
	if len(rot) != PositionCount {
		return append([]string(nil), rot...)
	}
	out := make([]string, PositionCount)
	out[0] = rot[PositionCount-1]
	copy(out[1:], rot[:PositionCount-1])
	return out
}

// Player 是队员名册中的一员。
type Player struct {
	ID     string `json:"id"`
	Name   string `json:"name"`
	Libero bool   `json:"libero"`
}

// Sub 记录一次仍在生效的替换。
// 普通换人挂在固定换人组合（PairKey）上；自由人替换保留被替队员身份（CourtID）。
type Sub struct {
	Kind     string `json:"kind"` // "normal" 普通换人 | "libero" 自由人替换
	PairKey  string `json:"pairKey,omitempty"`
	Position int    `json:"position"` // 当前所在轮转位置（随轮转一起 +1）
	BenchID  string `json:"benchId"`  // 上场者（替补队员或自由人）
	CourtID  string `json:"courtId"`  // 被替下的原场上队员
	Turn     int    `json:"turn"`     // 发生替换时的回合号
}

// Pairing 是本局已登记的普通换人组合：同一局里该组合只能这两个人互换。
type Pairing struct {
	Key     string `json:"key"`
	BenchID string `json:"benchId"`
	CourtID string `json:"courtId"`
}

// Turn 是一个回合结束时的完整队形快照，撤销与回放都以它为准。
type Turn struct {
	No        int               `json:"no"`
	Set       int               `json:"set"`
	Server    string            `json:"server"`
	ScoreHome int               `json:"scoreHome"`
	ScoreAway int               `json:"scoreAway"`
	Rotation  []string          `json:"rotation"`
	RotCount  int               `json:"rotCount"`
	Subs      []Sub             `json:"subs"`
	Placement map[string]string `json:"placement"`
	Warnings  []string          `json:"warnings"`
	Note      string            `json:"note"`
}

// SetRecord 是一局结束后归档的完整记录，归档后本局替换资格清空，但记录仍可回放。
type SetRecord struct {
	Number    int    `json:"number"`
	ScoreHome int    `json:"scoreHome"`
	ScoreAway int    `json:"scoreAway"`
	EndedAt   string `json:"endedAt"`
	Turns     []Turn `json:"turns"`
}

// Match 是一块训练轮转板的全部状态。
type Match struct {
	ID              string            `json:"id"`
	Players         []Player          `json:"players"`
	LiberoID        string            `json:"liberoId"`
	InitialRotation []string          `json:"initialRotation"`
	InitialServer   string            `json:"initialServer"`
	CurrentSet      int               `json:"currentSet"`
	Server          string            `json:"server"`
	ScoreHome       int               `json:"scoreHome"`
	ScoreAway       int               `json:"scoreAway"`
	Rotation        []string          `json:"rotation"`
	RotCount        int               `json:"rotCount"`
	Subs            []Sub             `json:"subs"`
	Pairings        []Pairing         `json:"pairings"`
	Placement       map[string]string `json:"placement"`
	Warnings        []string          `json:"warnings"`
	Note            string            `json:"note"`
	Turns           []Turn            `json:"turns"`
	Sets            []SetRecord       `json:"sets"`
}

// 领域错误，HTTP 层据此返回 409。
var (
	ErrBadPosition   = errors.New("轮转位置必须在 1~6 号位之间")
	ErrLiberoMissing = errors.New("名册中没有自由人")
	ErrLiberoFront   = errors.New("自由人只能替换后排队员")
	ErrLiberoServe   = errors.New("自由人不能发球")
	ErrLiberoOnCourt = errors.New("自由人已经在场上，需先在原位置换回")
	ErrChainBlocked  = errors.New("该位置存在自由人替换链，必须先让自由人换回，不能用普通换人洗掉替换链")
	ErrPairMismatch  = errors.New("本局该换人组合已登记固定搭档，只能原搭档互换")
	ErrBenchOccupied = errors.New("该替补队员已在场上")
	ErrNoUndo        = errors.New("已是本局第一个回合，无法继续撤销")
	ErrFrontRotation = errors.New("自由人轮转到前排前必须先换回")
)

// NewMatch 用名册与初始轮转创建一块新板，并落下第 0 回合快照。
func NewMatch(id string, players []Player, liberoID string, rotation []string, firstServer string) (*Match, error) {
	if len(rotation) != PositionCount {
		return nil, fmt.Errorf("初始轮转必须包含 %d 名队员", PositionCount)
	}
	byID := map[string]Player{}
	for _, p := range players {
		byID[p.ID] = p
	}
	for _, pid := range rotation {
		p, ok := byID[pid]
		if !ok {
			return nil, fmt.Errorf("初始轮转包含未知队员 %q", pid)
		}
		if p.Libero {
			return nil, fmt.Errorf("自由人 %s 不能进入初始轮转", p.Name)
		}
	}
	if liberoID != "" {
		p, ok := byID[liberoID]
		if !ok || !p.Libero {
			return nil, ErrLiberoMissing
		}
	}
	if firstServer != Home && firstServer != Away {
		firstServer = Home
	}
	m := &Match{
		ID:              id,
		Players:         append([]Player(nil), players...),
		LiberoID:        liberoID,
		InitialRotation: append([]string(nil), rotation...),
		InitialServer:   firstServer,
		CurrentSet:      1,
		Server:          firstServer,
		Rotation:        append([]string(nil), rotation...),
		Pairings:        []Pairing{},
		Subs:            []Sub{},
		Placement:       defaultPlacement(rotation),
		Warnings:        []string{},
		Turns:           []Turn{},
		Sets:            []SetRecord{},
	}
	m.Warnings = m.computeWarnings()
	m.Turns = append(m.Turns, m.snapshot(0, "开局站位"))
	return m, nil
}

func defaultPlacement(rotation []string) map[string]string {
	pm := make(map[string]string, PositionCount)
	for i, pid := range rotation {
		pm[PlacementSlot(i)] = pid
	}
	return pm
}

// PlacementSlot 返回接发站位槽位编号（与轮转位置一一对应的默认槽位）。
func PlacementSlot(pos int) string {
	return fmt.Sprintf("s%d", pos)
}

// Player 按 ID 查名册。
func (m *Match) Player(id string) (Player, bool) {
	for _, p := range m.Players {
		if p.ID == id {
			return p, true
		}
	}
	return Player{}, false
}

func (m *Match) playerName(id string) string {
	if p, ok := m.Player(id); ok {
		return p.Name
	}
	return id
}

// Occupant 返回某轮转位置上当前实际站着的队员 ID（考虑所有生效中的替换）。
func (m *Match) Occupant(pos int) string {
	if pos < 0 || pos >= PositionCount {
		return ""
	}
	for i := len(m.Subs) - 1; i >= 0; i-- {
		if m.Subs[i].Position == pos {
			return m.Subs[i].BenchID
		}
	}
	return m.Rotation[pos]
}

// ActiveLibero 返回场上自由人替换（没有则 nil）。
func (m *Match) ActiveLibero() *Sub {
	for i := range m.Subs {
		if m.Subs[i].Kind == "libero" {
			return &m.Subs[i]
		}
	}
	return nil
}

func (m *Match) subAt(pos int) *Sub {
	for i := range m.Subs {
		if m.Subs[i].Position == pos {
			return &m.Subs[i]
		}
	}
	return nil
}

func (m *Match) normalSubAt(pos int) *Sub {
	for i := range m.Subs {
		if m.Subs[i].Position == pos && m.Subs[i].Kind == "normal" {
			return &m.Subs[i]
		}
	}
	return nil
}

func (m *Match) benchActive(benchID string) bool {
	for _, s := range m.Subs {
		if s.BenchID == benchID {
			return true
		}
	}
	return false
}

// LiberoSwap 在指定后排位置让自由人上场；再次调用同一位置即换回。
func (m *Match) LiberoSwap(pos int) error {
	if pos < 0 || pos >= PositionCount {
		return ErrBadPosition
	}
	if m.LiberoID == "" {
		return ErrLiberoMissing
	}
	active := m.ActiveLibero()
	if active != nil {
		if active.Position == pos {
			// 换回：自由人替换链到此结束，被替队员身份原样恢复。
			m.removeSubAt(pos, "libero")
			m.translatePlacement(m.LiberoID, active.CourtID)
			m.Note = fmt.Sprintf("自由人在%s换回，%s 回到场上", PositionLabel(pos), m.playerName(active.CourtID))
			m.Warnings = m.computeWarnings()
			return nil
		}
		return ErrLiberoOnCourt
	}
	if IsFront(pos) {
		return fmt.Errorf("%w：%s 是前排", ErrLiberoFront, PositionLabel(pos))
	}
	if pos == 0 {
		return fmt.Errorf("%w：%s 是发球位", ErrLiberoServe, PositionLabel(pos))
	}
	courtID := m.Occupant(pos)
	if courtID == m.LiberoID {
		return ErrLiberoOnCourt
	}
	m.Subs = append(m.Subs, Sub{
		Kind:     "libero",
		Position: pos,
		BenchID:  m.LiberoID,
		CourtID:  courtID, // 保留被替队员身份，轮转与回放都靠它找回原队员
		Turn:     m.turnNo(),
	})
	m.translatePlacement(m.LiberoID, courtID)
	m.Note = fmt.Sprintf("自由人 %s 在%s替换 %s 上场", m.playerName(m.LiberoID), PositionLabel(pos), m.playerName(courtID))
	m.Warnings = m.computeWarnings()
	return nil
}

// NormalSub 执行普通换人（同一局固定搭档）。同组合在原位再次调用即换回。
func (m *Match) NormalSub(pairKey, benchID string, pos int) error {
	if pos < 0 || pos >= PositionCount {
		return ErrBadPosition
	}
	courtID := m.Rotation[pos] // 组合绑定的是轮转序号上的原场上队员
	bench, ok := m.Player(benchID)
	if !ok {
		return fmt.Errorf("未知替补队员 %q", benchID)
	}
	if bench.Libero {
		return fmt.Errorf("自由人替换请使用自由人操作，不能走普通换人")
	}
	if _, ok := m.Player(courtID); !ok {
		return fmt.Errorf("该轮转位置没有在册队员")
	}
	// 自由人尚未换回时，普通换人不能介入该位置，防止洗掉替换链。
	if s := m.subAt(pos); s != nil && s.Kind == "libero" {
		return ErrChainBlocked
	}
	// 同一局换人组合只能原搭档互换。
	if existing := m.findPairing(pairKey); existing != nil {
		if existing.BenchID != benchID || existing.CourtID != courtID {
			return fmt.Errorf("%w：组合 %s 本局固定为 %s ↔ %s",
				ErrPairMismatch, pairKey, m.playerName(existing.BenchID), m.playerName(existing.CourtID))
		}
	} else {
		m.Pairings = append(m.Pairings, Pairing{Key: pairKey, BenchID: benchID, CourtID: courtID})
	}
	if cur := m.normalSubAt(pos); cur != nil {
		if cur.PairKey == pairKey {
			m.removeSubAt(pos, "normal") // 原搭档换回
			m.translatePlacement(benchID, courtID)
			m.Note = fmt.Sprintf("换人组合 %s 换回：%s 下，%s 上", pairKey, m.playerName(benchID), m.playerName(courtID))
			m.Warnings = m.computeWarnings()
			return nil
		}
		return fmt.Errorf("%s 已被换人组合 %s 占用，需先由原搭档换回", PositionLabel(pos), cur.PairKey)
	}
	if m.benchActive(benchID) {
		return fmt.Errorf("%w：%s", ErrBenchOccupied, m.playerName(benchID))
	}
	m.Subs = append(m.Subs, Sub{
		Kind:     "normal",
		PairKey:  pairKey,
		Position: pos,
		BenchID:  benchID,
		CourtID:  courtID,
		Turn:     m.turnNo(),
	})
	m.translatePlacement(benchID, courtID)
	m.Note = fmt.Sprintf("普通换人组合 %s：%s 替换 %s 上场（%s）", pairKey, m.playerName(benchID), m.playerName(courtID), PositionLabel(pos))
	m.Warnings = m.computeWarnings()
	return nil
}

func (m *Match) findPairing(key string) *Pairing {
	for i := range m.Pairings {
		if m.Pairings[i].Key == key {
			return &m.Pairings[i]
		}
	}
	return nil
}

func (m *Match) removeSubAt(pos int, kind string) {
	out := m.Subs[:0]
	for _, s := range m.Subs {
		if s.Position == pos && s.Kind == kind {
			continue
		}
		out = append(out, s)
	}
	m.Subs = out
}

// translatePlacement 在接发站位层互换两名队员，保证上下场时实际站位中
// 不会残留已经下场的人，同时保留教练手动拖开的槽位布局。
func (m *Match) translatePlacement(a, b string) {
	for slot, id := range m.Placement {
		switch id {
		case a:
			m.Placement[slot] = b
		case b:
			m.Placement[slot] = a
		}
	}
}

// ScorePoint 记录一次得分。winner 继续发球时不轮转；夺得发球权时全队顺时针轮转。
func (m *Match) ScorePoint(winner string) error {
	if winner != Home && winner != Away {
		return fmt.Errorf("得分方必须是 home 或 away")
	}
	gainedServe := winner != m.Server
	if gainedServe {
		// 轮转先做合法性检查：自由人不能被轮转到发球位或前排。
		for _, s := range m.Subs {
			if s.Kind != "libero" {
				continue
			}
			next := (s.Position + 1) % PositionCount
			switch {
			case next == 0:
				return fmt.Errorf("%w：轮转后自由人将到达%s发球，自由人不能发球，请先在%s换回",
					ErrLiberoServe, PositionLabel(next), PositionLabel(s.Position))
			case IsFront(next):
				return fmt.Errorf("%w：轮转后自由人将到达%s，请先在%s换回",
					ErrFrontRotation, PositionLabel(next), PositionLabel(s.Position))
			}
		}
		m.rotate()
		m.Server = winner
		m.Note = fmt.Sprintf("%s得分并夺得发球权，全队顺时针轮转一次", teamName(winner))
	} else {
		m.Note = fmt.Sprintf("%s得分，继续发球，不轮转", teamName(winner))
	}
	if winner == Home {
		m.ScoreHome++
	} else {
		m.ScoreAway++
	}
	// 轮转后接发站位回到与轮换位对应的默认排列，教练可再次手动拖开。
	if gainedServe {
		m.Placement = m.defaultPlacementNow()
	}
	m.Warnings = m.computeWarnings()
	m.Turns = append(m.Turns, m.snapshot(m.turnNo()+1, m.Note))
	return nil
}

func (m *Match) rotate() {
	m.Rotation = RotateCW(m.Rotation)
	m.RotCount++
	for i := range m.Subs {
		m.Subs[i].Position = (m.Subs[i].Position + 1) % PositionCount
	}
}

func (m *Match) defaultPlacementNow() map[string]string {
	pm := make(map[string]string, PositionCount)
	for pos := 0; pos < PositionCount; pos++ {
		pm[PlacementSlot(pos)] = m.Occupant(pos)
	}
	return pm
}

// Undo 撤销上一次得分：发球方、轮转、接发站位与合法性提示一起恢复。
func (m *Match) Undo() error {
	if len(m.Turns) <= 1 {
		return ErrNoUndo
	}
	m.Turns = m.Turns[:len(m.Turns)-1]
	prev := m.Turns[len(m.Turns)-1]
	m.restore(prev)
	m.Note = fmt.Sprintf("已撤销第 %d 回合，恢复到第 %d 回合队形", prev.No+1, prev.No)
	return nil
}

// EndSet 结束本局：归档回放并清空本局替换资格，开启新一局。
func (m *Match) EndSet(endedAt string) error {
	if len(m.Sets) > 0 && m.Sets[len(m.Sets)-1].Number == m.CurrentSet {
		return fmt.Errorf("第 %d 局已经归档", m.CurrentSet)
	}
	record := SetRecord{
		Number:    m.CurrentSet,
		ScoreHome: m.ScoreHome,
		ScoreAway: m.ScoreAway,
		EndedAt:   endedAt,
		Turns:     deepCopyTurns(m.Turns),
	}
	m.Sets = append(m.Sets, record)
	// 新一局：替换资格（换人组合与生效替换）全部清空，轮转与比分复位。
	m.CurrentSet++
	m.ScoreHome, m.ScoreAway = 0, 0
	m.Rotation = append([]string(nil), m.InitialRotation...)
	m.RotCount = 0
	m.Server = m.InitialServer
	m.Subs = []Sub{}
	m.Pairings = []Pairing{}
	m.Placement = defaultPlacement(m.InitialRotation)
	m.Warnings = m.computeWarnings()
	m.Turns = []Turn{m.snapshot(0, fmt.Sprintf("第 %d 局开局站位", m.CurrentSet))}
	m.Note = fmt.Sprintf("第 %d 局已归档，本局换人资格已清空，开始第 %d 局", record.Number, m.CurrentSet)
	return nil
}

// MovePlacement 拖动接发站位：只交换实际站位槽位中的队员，绝不改变轮转序号。
func (m *Match) MovePlacement(fromSlot, toSlot string) error {
	from, ok := m.Placement[fromSlot]
	if !ok {
		return fmt.Errorf("未知接发站位槽位 %q", fromSlot)
	}
	to, ok := m.Placement[toSlot]
	if !ok {
		return fmt.Errorf("未知接发站位槽位 %q", toSlot)
	}
	if fromSlot == toSlot {
		return nil
	}
	m.Placement[fromSlot] = to
	m.Placement[toSlot] = from
	m.Note = fmt.Sprintf("接发站位调整：%s 与 %s 互换实际站位（轮转序号不变）", m.playerName(from), m.playerName(to))
	return nil
}

func (m *Match) turnNo() int {
	if len(m.Turns) == 0 {
		return 0
	}
	return m.Turns[len(m.Turns)-1].No
}

func teamName(team string) string {
	if team == Away {
		return "客队"
	}
	return "主队"
}

// computeWarnings 根据当前轮转与替换链推导合法性提示。
// 提示完全由当前状态派生，撤销得分时随快照整体恢复。
func (m *Match) computeWarnings() []string {
	out := []string{}
	if lib := m.ActiveLibero(); lib != nil {
		name := m.playerName(m.LiberoID)
		replaced := m.playerName(lib.CourtID)
		switch {
		case lib.Position == 0:
			out = append(out, fmt.Sprintf("⚠ %s 正处于1号位发球区，自由人不能发球，必须立即换回 %s", name, replaced))
		case IsFront(lib.Position):
			out = append(out, fmt.Sprintf("⚠ %s 已随轮转到达前排%s，自由人只能打后排，必须立即换回 %s", name, PositionLabel(lib.Position), replaced))
		default:
			next := (lib.Position + 1) % PositionCount
			switch {
			case next == 0:
				out = append(out, fmt.Sprintf("提示：%s 在%s，下一次轮转将到1号位发球（自由人不能发球），夺得发球权前请先换回 %s",
					name, PositionLabel(lib.Position), replaced))
			case IsFront(next):
				out = append(out, fmt.Sprintf("提示：%s 在%s，下一次轮转将到前排%s，轮转到前排前必须换回 %s",
					name, PositionLabel(lib.Position), PositionLabel(next), replaced))
			}
		}
	}
	for _, s := range m.Subs {
		if s.Kind == "normal" {
			out = append(out, fmt.Sprintf("换人组合 %s 生效中：%s 顶替 %s（%s），本局只能这对搭档互换",
				s.PairKey, m.playerName(s.BenchID), m.playerName(s.CourtID), PositionLabel(s.Position)))
		}
	}
	return out
}

func (m *Match) snapshot(no int, note string) Turn {
	return Turn{
		No:        no,
		Set:       m.CurrentSet,
		Server:    m.Server,
		ScoreHome: m.ScoreHome,
		ScoreAway: m.ScoreAway,
		Rotation:  append([]string(nil), m.Rotation...),
		RotCount:  m.RotCount,
		Subs:      deepCopySubs(m.Subs),
		Placement: deepCopyPlacement(m.Placement),
		Warnings:  append([]string(nil), m.Warnings...),
		Note:      note,
	}
}

func (m *Match) restore(t Turn) {
	m.Server = t.Server
	m.ScoreHome = t.ScoreHome
	m.ScoreAway = t.ScoreAway
	m.Rotation = append([]string(nil), t.Rotation...)
	m.RotCount = t.RotCount
	m.Subs = deepCopySubs(t.Subs)
	m.Placement = deepCopyPlacement(t.Placement)
	m.Warnings = append([]string(nil), t.Warnings...)
}

func deepCopySubs(in []Sub) []Sub {
	out := make([]Sub, len(in))
	copy(out, in)
	return out
}

func deepCopyTurns(in []Turn) []Turn {
	out := make([]Turn, len(in))
	for i, t := range in {
		t.Rotation = append([]string(nil), t.Rotation...)
		t.Subs = deepCopySubs(t.Subs)
		t.Placement = deepCopyPlacement(t.Placement)
		t.Warnings = append([]string(nil), t.Warnings...)
		out[i] = t
	}
	return out
}

func deepCopyPlacement(in map[string]string) map[string]string {
	out := make(map[string]string, len(in))
	for k, v := range in {
		out[k] = v
	}
	return out
}

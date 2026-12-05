package drill

import (
	"sync"
	"time"
)

// RuleError 是规则明确的业务错误，会以 JSON 返回给页面。
type RuleError struct {
	Code    string `json:"code"`
	Message string `json:"message"`
}

func (e *RuleError) Error() string { return e.Message }

// LogEntry 是演练事件日志。
type LogEntry struct {
	Seq   int       `json:"seq"`
	Round int       `json:"round"`
	At    time.Time `json:"at"`
	Actor string    `json:"actor"`
	Kind  string    `json:"kind"` // system|move|mark|undo|door|reset
	Text  string    `json:"text"`
}

// Mark 是一条房间搜索完成记录。
// 身份由 (轮次 Round, 房间 RoomID, 小队 TeamID) 三元组确定：
// 完成状态绑定队伍与当前演练轮次，撤回误标只删除该队自己的来源。
type Mark struct {
	Round  int       `json:"round"`
	RoomID string    `json:"roomId"`
	TeamID string    `json:"teamId"`
	At     time.Time `json:"at"`
}

// RopeSegment 是小队沿一条边铺设的一段安全绳（移动台账）。
type RopeSegment struct {
	Seq    int    `json:"seq"`
	EdgeID string `json:"edgeId"`
	From   string `json:"from"`
	To     string `json:"to"`
}

// Team 是一支虚拟小队及其绳链台账。
type Team struct {
	ID      string        `json:"id"`
	Name    string        `json:"name"`
	Short   string        `json:"short"`
	Color   string        `json:"color"`
	Current string        `json:"current"` // 当前所在节点
	Anchor  string        `json:"anchor"`  // 绳锚出口节点
	Rope    []RopeSegment `json:"rope"`    // 按铺设顺序记录的绳段
}

// RoundInfo 描述当前演练轮次。
type RoundInfo struct {
	Number    int       `json:"number"`
	StartedAt time.Time `json:"startedAt"`
}

// TeamView 是给页面的小队快照（附加展示字段）。
type TeamView struct {
	Team
	CurrentLabel string   `json:"currentLabel"`
	AnchorLabel  string   `json:"anchorLabel"`
	RopeEdgeIDs  []string `json:"ropeEdgeIds"` // 绳链涉及的边（首次出现顺序去重）
	SearchCount  int      `json:"searchCount"` // 本队在当前轮次的标记数
}

// View 是 /api/state 与所有动作响应的统一快照。
type View struct {
	Notice    string          `json:"notice"`
	Scenario  Scenario        `json:"scenario"`
	Round     RoundInfo       `json:"round"`
	Doors     map[string]bool `json:"doors"` // edgeID -> 是否关闭
	Teams     []TeamView      `json:"teams"`
	Marks     []Mark          `json:"marks"`
	Escapes   []TeamEscape    `json:"escapes"`
	Crossings []Crossing      `json:"crossings"`
	Log       []LogEntry      `json:"log"`
}

const noticeText = "仅作规则明确的桌面训练：不连接传感器，不替代真实救援指挥。撤离判定只承认各队已铺设的绳链。"

type storeState struct {
	scenario Scenario
	round    RoundInfo
	doors    map[string]bool
	teams    []*Team
	marks    []Mark
	log      []LogEntry
	seq      int
}

// Store 是并发安全的演练状态机。
type Store struct {
	mu sync.Mutex
	st storeState
}

// NewStore 用给定场景初始化第 1 轮演练。
func NewStore(sc Scenario) (*Store, error) {
	if err := sc.Validate(); err != nil {
		return nil, err
	}
	st := storeState{
		scenario: sc,
		round:    RoundInfo{Number: 1, StartedAt: time.Now()},
		doors:    map[string]bool{},
	}
	for _, e := range sc.Edges {
		if e.Kind == EdgeDoor {
			st.doors[e.ID] = false
		}
	}
	for _, seed := range sc.Teams {
		st.teams = append(st.teams, &Team{
			ID:      seed.ID,
			Name:    seed.Name,
			Short:   seed.Short,
			Color:   seed.Color,
			Current: seed.StartNode,
			Anchor:  seed.AnchorExit,
			Rope:    []RopeSegment{},
		})
	}
	s := &Store{st: st}
	s.addLogLocked("system", "教员", "第 1 轮演练开始：场景《"+sc.Title+"》已布置，全部门初始开启，"+
		"各小队在各自锚定出口待命，绳链与搜索标记为空。")
	return s, nil
}

// MustNewDefaultStore 返回默认双出口回路场景的存储，场景常量正确时不会失败。
func MustNewDefaultStore() *Store {
	s, err := NewStore(DefaultScenario())
	if err != nil {
		panic(err)
	}
	return s
}

func (s *Store) addLogLocked(kind, actor, text string) {
	s.st.seq++
	s.st.log = append(s.st.log, LogEntry{
		Seq:   s.st.seq,
		Round: s.st.round.Number,
		At:    time.Now(),
		Actor: actor,
		Kind:  kind,
		Text:  text,
	})
	if len(s.st.log) > 120 {
		s.st.log = s.st.log[len(s.st.log)-120:]
	}
}

func (s *Store) findTeamLocked(id string) *Team {
	for _, t := range s.st.teams {
		if t.ID == id {
			return t
		}
	}
	return nil
}

// Snapshot 返回当前完整视图。
func (s *Store) Snapshot() View {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.buildViewLocked()
}

func (s *Store) buildViewLocked() View {
	sc := s.st.scenario
	views := make([]TeamView, 0, len(s.st.teams))
	escapes := make([]TeamEscape, 0, len(s.st.teams))
	for _, t := range s.st.teams {
		edgeOrder := []string{}
		seen := map[string]bool{}
		for _, seg := range t.Rope {
			if !seen[seg.EdgeID] {
				seen[seg.EdgeID] = true
				edgeOrder = append(edgeOrder, seg.EdgeID)
			}
		}
		count := 0
		for _, m := range s.st.marks {
			if m.Round == s.st.round.Number && m.TeamID == t.ID {
				count++
			}
		}
		tv := TeamView{
			Team:         *t, // 值拷贝，避免调用方持有可变指针
			CurrentLabel: sc.NodeLabel(t.Current),
			AnchorLabel:  sc.NodeLabel(t.Anchor),
			RopeEdgeIDs:  edgeOrder,
			SearchCount:  count,
		}
		// Team.Rope 是切片，拷贝结构体时共享底层数组；视图只读，可接受。
		views = append(views, tv)
		escapes = append(escapes, AnalyzeEscape(sc, s.st.doors, t))
	}
	return View{
		Notice:    noticeText,
		Scenario:  sc,
		Round:     s.st.round,
		Doors:     copyDoors(s.st.doors),
		Teams:     views,
		Marks:     append([]Mark(nil), s.st.marks...),
		Escapes:   escapes,
		Crossings: BuildCrossings(sc, s.st.teams),
		Log:       append([]LogEntry(nil), s.st.log...),
	}
}

func copyDoors(in map[string]bool) map[string]bool {
	out := make(map[string]bool, len(in))
	for k, v := range in {
		out[k] = v
	}
	return out
}

// Move 令指定小队沿一条相邻边移动到目标节点；移动即沿该边铺设一段本队绳。
// 关闭的门不可通过；非法移动不改变任何状态。
func (s *Store) Move(teamID, nodeID string) (View, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	t := s.findTeamLocked(teamID)
	if t == nil {
		return View{}, &RuleError{Code: "unknown_team", Message: "没有编号为 " + teamID + " 的小队"}
	}
	if _, ok := s.st.scenario.NodeByID(nodeID); !ok {
		return View{}, &RuleError{Code: "unknown_node", Message: "地图上不存在节点 " + nodeID}
	}
	if nodeID == t.Current {
		return View{}, &RuleError{Code: "same_node", Message: t.Name + " 已经在「" + s.st.scenario.NodeLabel(nodeID) + "」"}
	}
	e := s.st.scenario.FindEdgeBetween(t.Current, nodeID)
	if e == nil {
		return View{}, &RuleError{Code: "no_edge", Message: t.Name + " 不能从「" + s.st.scenario.NodeLabel(t.Current) + "」直接到达「" + s.st.scenario.NodeLabel(nodeID) + "」：两者不相邻"}
	}
	if e.Kind == EdgeDoor && s.st.doors[e.ID] {
		return View{}, &RuleError{Code: "door_closed", Message: "「" + s.st.scenario.EdgeLabel(*e) + "」当前被教员关闭，" + t.Name + " 不能通过；请教员先开门或改沿绳链回撤"}
	}
	seg := RopeSegment{Seq: len(t.Rope) + 1, EdgeID: e.ID, From: t.Current, To: nodeID}
	t.Rope = append(t.Rope, seg)
	t.Current = nodeID
	doorNote := ""
	if e.Kind == EdgeDoor {
		doorNote = "（穿过 " + s.st.scenario.EdgeLabel(*e) + "）"
	}
	s.addLogLocked("move", t.Name, t.Name+" 进入「"+s.st.scenario.NodeLabel(nodeID)+"」"+doorNote+
		"，沿 "+s.st.scenario.EdgeLabel(*e)+" 铺设第 "+itoa(seg.Seq)+" 段安全绳。")
	return s.buildViewLocked(), nil
}

// MarkSearch 为小队在当前所在房间登记一条“搜索完成”来源记录（轮次+房间+队伍唯一）。
func (s *Store) MarkSearch(teamID, roomID string) (View, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	t := s.findTeamLocked(teamID)
	if t == nil {
		return View{}, &RuleError{Code: "unknown_team", Message: "没有编号为 " + teamID + " 的小队"}
	}
	room, ok := s.st.scenario.NodeByID(roomID)
	if !ok || room.Kind != NodeRoom {
		return View{}, &RuleError{Code: "unknown_room", Message: roomID + " 不是可搜索房间"}
	}
	if t.Current != roomID {
		return View{}, &RuleError{Code: "not_in_room", Message: t.Name + " 当前在「" + s.st.scenario.NodeLabel(t.Current) + "」，必须进入「" + room.Label +
			"」后才能标记该房间搜索完成"}
	}
	for _, m := range s.st.marks {
		if m.Round == s.st.round.Number && m.RoomID == roomID && m.TeamID == teamID {
			// 幂等：同一来源重复标记不产生新记录。
			return s.buildViewLocked(), nil
		}
	}
	s.st.marks = append(s.st.marks, Mark{
		Round:  s.st.round.Number,
		RoomID: roomID,
		TeamID: teamID,
		At:     time.Now(),
	})
	s.addLogLocked("mark", t.Name, "第 "+itoa(s.st.round.Number)+" 轮："+t.Name+" 完成搜索并标记「"+room.Label+
		"」（记录来源："+t.Name+"）。")
	return s.buildViewLocked(), nil
}

// UndoMark 撤回指定小队对指定房间的误标。
// 只删除 (当前轮次, 房间, 该队) 这一条来源；其他小队的记录、绳链与位置均不受影响。
func (s *Store) UndoMark(teamID, roomID string) (View, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	t := s.findTeamLocked(teamID)
	if t == nil {
		return View{}, &RuleError{Code: "unknown_team", Message: "没有编号为 " + teamID + " 的小队"}
	}
	if _, ok := s.st.scenario.NodeByID(roomID); !ok {
		return View{}, &RuleError{Code: "unknown_room", Message: roomID + " 不是地图上的房间"}
	}
	idx := -1
	for i, m := range s.st.marks {
		if m.Round == s.st.round.Number && m.RoomID == roomID && m.TeamID == teamID {
			idx = i
			break
		}
	}
	if idx < 0 {
		return View{}, &RuleError{Code: "mark_not_found", Message: t.Name + " 在第 " + itoa(s.st.round.Number) + " 轮没有对「" + s.st.scenario.RoomName(roomID) + "」的搜索标记，无需撤回"}
	}
	s.st.marks = append(s.st.marks[:idx], s.st.marks[idx+1:]...)
	s.addLogLocked("undo", t.Name, "撤回 "+t.Name+" 对「"+s.st.scenario.RoomName(roomID)+
		"」的误标：仅删除该队在本轮的来源记录，其他小队的完成记录保持不变。")
	return s.buildViewLocked(), nil
}

// SetDoor 由教员关闭/开启一樘门；状态变化后所有撤离判定在下次快照时即时重算。
func (s *Store) SetDoor(edgeID string, closed bool) (View, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	e, ok := s.st.scenario.EdgeByID(edgeID)
	if !ok || e.Kind != EdgeDoor {
		return View{}, &RuleError{Code: "unknown_door", Message: edgeID + " 不是教员可控制的门"}
	}
	s.st.doors[edgeID] = closed
	verb := "开启了"
	if closed {
		verb = "关闭了"
	}
	s.addLogLocked("door", "教员", "教员"+verb+"门「"+s.st.scenario.EdgeLabel(e)+"」（"+
		s.st.scenario.NodeLabel(e.From)+" ↔ "+s.st.scenario.NodeLabel(e.To)+"）；系统已按当前绳链重新判定各队撤离可达性。")
	return s.buildViewLocked(), nil
}

// ResetRound 开始新一轮：轮次 +1，门恢复初始开启，小队回到锚定出口，
// 绳链台账与全部搜索标记清空——上一轮的任何标记都不会带入新轮次。
func (s *Store) ResetRound() View {
	s.mu.Lock()
	defer s.mu.Unlock()
	n := s.st.round.Number + 1
	s.st.round = RoundInfo{Number: n, StartedAt: time.Now()}
	s.st.doors = map[string]bool{}
	for _, e := range s.st.scenario.Edges {
		if e.Kind == EdgeDoor {
			s.st.doors[e.ID] = false
		}
	}
	for _, seed := range s.st.scenario.Teams {
		for _, t := range s.st.teams {
			if t.ID == seed.ID {
				t.Current = seed.StartNode
				t.Anchor = seed.AnchorExit
				t.Rope = []RopeSegment{}
			}
		}
	}
	s.st.marks = nil
	s.st.log = nil
	s.st.seq = 0
	s.addLogLocked("reset", "教员", "第 "+itoa(n)+" 轮演练开始：场景重新布置，所有门恢复开启，"+
		"小队回到各自锚定出口；上一轮绳链与搜索完成标记已全部清空，不跨轮次携带。")
	return s.buildViewLocked()
}

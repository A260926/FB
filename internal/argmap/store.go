package argmap

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"sync"
	"time"
)

// ErrNotFound 表示会话或轮次不存在，服务端据此返回 404。
var ErrNotFound = errors.New("资源不存在")

// ActionKind 枚举学生/教员在一轮中可以执行的图操作。
const (
	ActionAddNode      = "add_node"
	ActionUpdateNode   = "update_node"
	ActionDeleteNode   = "delete_node"
	ActionWithdrawNode = "withdraw_node"
	ActionRestoreNode  = "restore_node"
	ActionAddEdge      = "add_edge"
	ActionDeleteEdge   = "delete_edge"
	ActionNote         = "note"
)

// Action 是一轮里的一次操作；服务端据此改图并生成新一轮快照。
type Action struct {
	Kind   string `json:"kind"`
	Note   string `json:"note"`
	Node   *Node  `json:"node,omitempty"`
	Edge   *Edge  `json:"edge,omitempty"`
	NodeID string `json:"nodeId,omitempty"`
	EdgeID string `json:"edgeId,omitempty"`
}

// Store 是会话与逐轮快照的存储。内存索引 + 每会话一个 JSON 文件，
// 全部使用标准库；保存后重开服务仍能回看每一轮变化。
type Store struct {
	mu       sync.Mutex
	dir      string
	sessions map[string]*Session
	seq      int
}

// NewStore 打开（必要时创建）数据目录并载入已有会话。
func NewStore(dir string) (*Store, error) {
	if dir == "" {
		dir = "data"
	}
	if err := os.MkdirAll(filepath.Join(dir, "sessions"), 0o755); err != nil {
		return nil, err
	}
	s := &Store{dir: dir, sessions: map[string]*Session{}}
	entries, err := os.ReadDir(filepath.Join(dir, "sessions"))
	if err != nil {
		return nil, err
	}
	for _, ent := range entries {
		if ent.IsDir() || filepath.Ext(ent.Name()) != ".json" {
			continue
		}
		raw, err := os.ReadFile(filepath.Join(dir, "sessions", ent.Name()))
		if err != nil {
			return nil, err
		}
		var sess Session
		if err := json.Unmarshal(raw, &sess); err != nil {
			return nil, fmt.Errorf("会话文件 %s 损坏: %w", ent.Name(), err)
		}
		s.sessions[sess.ID] = &sess
		if sess.Seq > s.seq {
			s.seq = sess.Seq
		}
	}
	return s, nil
}

func nowTS() string { return time.Now().UTC().Format(time.RFC3339) }

func deepCopy[T any](v *T) (*T, error) {
	raw, err := json.Marshal(v)
	if err != nil {
		return nil, err
	}
	var out T
	if err := json.Unmarshal(raw, &out); err != nil {
		return nil, err
	}
	return &out, nil
}

// CreateSession 从模板案例创建练习会话，并保存第 0 轮（初始图）快照。
func (s *Store) CreateSession(template *Case, title, templateID string) (*Session, error) {
	s.mu.Lock()
	defer s.mu.Unlock()

	if err := ValidateCase(template); err != nil {
		return nil, err
	}
	s.seq++
	base, err := deepCopy(template)
	if err != nil {
		return nil, err
	}
	base.ID = ""
	sess := &Session{
		ID:         fmt.Sprintf("sess_%d", s.seq),
		Title:      title,
		TemplateID: templateID,
		CreatedAt:  nowTS(),
		UpdatedAt:  nowTS(),
		Case:       base,
		Rounds:     []*Snapshot{},
	}
	if err := s.snapshotLocked(sess, "第 0 轮：教员下发的初始论证图", ActionNote, nil); err != nil {
		return nil, err
	}
	s.sessions[sess.ID] = sess
	return sess, s.persistLocked(sess)
}

// ListSessions 按更新时间倒序返回会话摘要。
func (s *Store) ListSessions() []*Session {
	s.mu.Lock()
	defer s.mu.Unlock()
	out := make([]*Session, 0, len(s.sessions))
	for _, sess := range s.sessions {
		cp, _ := deepCopy(sess)
		out = append(out, cp)
	}
	sort.Slice(out, func(i, j int) bool { return out[i].UpdatedAt > out[j].UpdatedAt })
	return out
}

// GetSession 返回会话的深拷贝，避免调用方改动内存状态。
func (s *Store) GetSession(id string) (*Session, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	sess, ok := s.sessions[id]
	if !ok {
		return nil, fmt.Errorf("%w: 会话 %s", ErrNotFound, id)
	}
	return deepCopy(sess)
}

// GetRound 只取某一轮快照，用于逐轮回看。
func (s *Store) GetRound(id string, round int) (*Snapshot, error) {
	sess, err := s.GetSession(id)
	if err != nil {
		return nil, err
	}
	if round < 0 || round >= len(sess.Rounds) {
		return nil, fmt.Errorf("%w: 轮次 %d（共 %d 轮）", ErrNotFound, round, len(sess.Rounds))
	}
	return deepCopy(sess.Rounds[round])
}

// Apply 在会话上执行一个动作，推演并保存新一轮快照。
func (s *Store) Apply(id string, act Action) (*Snapshot, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	sess, ok := s.sessions[id]
	if !ok {
		return nil, fmt.Errorf("%w: 会话 %s", ErrNotFound, id)
	}
	changes, err := s.mutateLocked(sess, act)
	if err != nil {
		return nil, err
	}
	note := act.Note
	if note == "" {
		note = "第 " + fmt.Sprint(len(sess.Rounds)) + " 轮操作"
	}
	if err := s.snapshotLocked(sess, note, act.Kind, changes); err != nil {
		return nil, err
	}
	sess.UpdatedAt = nowTS()
	if err := s.persistLocked(sess); err != nil {
		return nil, err
	}
	return deepCopy(sess.Rounds[len(sess.Rounds)-1])
}

// mutateLocked 在当前图上执行动作，返回面向学生的变更说明。
func (s *Store) mutateLocked(sess *Session, act Action) ([]Change, error) {
	c := sess.Case
	var changes []Change
	addChange := func(kind, text string) { changes = append(changes, Change{Kind: kind, Text: text}) }

	findNode := func(id string) *Node {
		for i := range c.Nodes {
			if c.Nodes[i].ID == id {
				return &c.Nodes[i]
			}
		}
		return nil
	}
	switch act.Kind {
	case ActionAddNode:
		if act.Node == nil || act.Node.ID == "" {
			return nil, fmt.Errorf("add_node 需要带完整节点且包含 ID")
		}
		if findNode(act.Node.ID) != nil {
			return nil, fmt.Errorf("节点 ID 已存在: %s", act.Node.ID)
		}
		n := *act.Node
		n.Withdrawn = false
		c.Nodes = append(c.Nodes, n)
		addChange("add_node", fmt.Sprintf("新增%s节点「%s」。", typeText(n.Type), n.Label))
	case ActionUpdateNode:
		if act.Node == nil {
			return nil, fmt.Errorf("update_node 需要带完整节点")
		}
		n := findNode(act.Node.ID)
		if n == nil {
			return nil, fmt.Errorf("节点不存在: %s", act.Node.ID)
		}
		// 类型与 ID 不可变，撤回状态走专门动作。
		n.Label, n.Text, n.X, n.Y = act.Node.Label, act.Node.Text, act.Node.X, act.Node.Y
		addChange("update_node", fmt.Sprintf("更新节点「%s」的内容或位置。", n.Label))
	case ActionDeleteNode:
		idx := -1
		for i := range c.Nodes {
			if c.Nodes[i].ID == act.NodeID {
				idx = i
				break
			}
		}
		if idx < 0 {
			return nil, fmt.Errorf("节点不存在: %s", act.NodeID)
		}
		label := c.Nodes[idx].Label
		// 连带删除相关关系线，并逐条记录，回看上能看到图为什么变了。
		kept := c.Edges[:0]
		for _, ed := range c.Edges {
			if ed.From == act.NodeID || ed.To == act.NodeID {
				addChange("delete_edge", fmt.Sprintf("随节点删除一并移除关系线 %s→%s。", ed.From, ed.To))
				continue
			}
			kept = append(kept, ed)
		}
		c.Edges = kept
		c.Nodes = append(c.Nodes[:idx], c.Nodes[idx+1:]...)
		if c.MainClaim == act.NodeID {
			c.MainClaim = ""
		}
		addChange("delete_node", fmt.Sprintf("删除节点「%s」及其全部关系线。", label))
	case ActionWithdrawNode:
		n := findNode(act.NodeID)
		if n == nil {
			return nil, fmt.Errorf("节点不存在: %s", act.NodeID)
		}
		if n.Withdrawn {
			return nil, fmt.Errorf("节点已处于撤回状态: %s", act.NodeID)
		}
		n.Withdrawn = true
		addChange("withdraw_node", fmt.Sprintf("撤回%s「%s」：所有依赖它的论证本轮同时失效。", typeText(n.Type), n.Label))
	case ActionRestoreNode:
		n := findNode(act.NodeID)
		if n == nil {
			return nil, fmt.Errorf("节点不存在: %s", act.NodeID)
		}
		if !n.Withdrawn {
			return nil, fmt.Errorf("节点并未撤回: %s", act.NodeID)
		}
		n.Withdrawn = false
		addChange("restore_node", fmt.Sprintf("恢复%s「%s」：相关支撑链重新参与推演。", typeText(n.Type), n.Label))
	case ActionAddEdge:
		if act.Edge == nil || act.Edge.From == "" || act.Edge.To == "" {
			return nil, fmt.Errorf("add_edge 需要带完整关系线")
		}
		if findNode(act.Edge.From) == nil || findNode(act.Edge.To) == nil {
			return nil, fmt.Errorf("关系线端点不存在")
		}
		for _, ed := range c.Edges {
			if ed.From == act.Edge.From && ed.To == act.Edge.To && ed.Type == act.Edge.Type {
				return nil, fmt.Errorf("同类关系线已存在: %s→%s", ed.From, ed.To)
			}
		}
		ed := *act.Edge
		if ed.ID == "" {
			ed.ID = fmt.Sprintf("edge_%d_%d", len(sess.Rounds), len(c.Edges)+1)
		}
		c.Edges = append(c.Edges, ed)
		rel := "支撑"
		if ed.Type == Attack {
			rel = "反驳"
		}
		addChange("add_edge", fmt.Sprintf("添加%s关系：%s → %s。", rel, ed.From, ed.To))
	case ActionDeleteEdge:
		idx := -1
		for i := range c.Edges {
			if c.Edges[i].ID == act.EdgeID {
				idx = i
				break
			}
		}
		if idx < 0 {
			return nil, fmt.Errorf("关系线不存在: %s", act.EdgeID)
		}
		ed := c.Edges[idx]
		c.Edges = append(c.Edges[:idx], c.Edges[idx+1:]...)
		addChange("delete_edge", fmt.Sprintf("删除关系线 %s→%s。", ed.From, ed.To))
	case ActionNote:
		addChange("note", "本轮只记录说明，未改动论证图。")
	default:
		return nil, fmt.Errorf("未知动作类型: %s", act.Kind)
	}
	if err := ValidateCase(c); err != nil {
		return nil, fmt.Errorf("改动后图不合法: %w", err)
	}
	return changes, nil
}

// snapshotLocked 推演当前图并追加一轮完整快照。
func (s *Store) snapshotLocked(sess *Session, note, actionKind string, changes []Change) error {
	results, err := Evaluate(sess.Case)
	if err != nil {
		return err
	}
	caseCopy, err := deepCopy(sess.Case)
	if err != nil {
		return err
	}
	snap := &Snapshot{
		Round:      len(sess.Rounds),
		Note:       note,
		ActionKind: actionKind,
		Changes:    changes,
		Case:       *caseCopy,
		Results:    results,
		MainClaim:  sess.Case.MainClaim,
	}
	if sess.Case.MainClaim != "" {
		if r, ok := results[sess.Case.MainClaim]; ok {
			snap.MainStatus = r.Status
			snap.Summary = fmt.Sprintf("主主张「%s」本轮状态：%s；举证责任：%s。",
				nodeLabel(sess.Case, sess.Case.MainClaim), StatusText(r.Status), BurdenText(r.Burden))
		}
	} else {
		snap.Summary = "本图未指定主主张。"
	}
	snap.CreatedAt = nowTS()
	if changes == nil {
		changes = []Change{}
	}
	sess.Rounds = append(sess.Rounds, snap)
	return nil
}

func (s *Store) persistLocked(sess *Session) error {
	raw, err := json.MarshalIndent(sess, "", "  ")
	if err != nil {
		return err
	}
	tmp := filepath.Join(s.dir, "sessions", sess.ID+".json.tmp")
	final := filepath.Join(s.dir, "sessions", sess.ID+".json")
	if err := os.WriteFile(tmp, raw, 0o644); err != nil {
		return err
	}
	return os.Rename(tmp, final)
}

func nodeLabel(c *Case, id string) string {
	for _, n := range c.Nodes {
		if n.ID == id {
			return n.Label
		}
	}
	return id
}

func typeText(t NodeType) string {
	switch t {
	case Evidence:
		return "证据"
	case Claim:
		return "主张"
	case Rule:
		return "推理规则"
	case Exception:
		return "例外"
	default:
		return string(t)
	}
}

// Package drill 实现消防社团桌面搜索演练的领域规则：
// 楼层地图（双出口 + 回路走廊 + 房间 + 可关闭的门）、
// 按轮次/队伍/房间绑定的搜索来源记录，以及“只承认已铺设安全绳链”的撤离可达性判定。
//
// 本包只包含规则明确的桌面训练逻辑：不连接任何传感器，也不提供真实救援指导。
package drill

// NodeKind 表示平面图节点类型。
type NodeKind string

const (
	// NodeExit 安全出口节点（绳链的锚点）。
	NodeExit NodeKind = "exit"
	// NodeCorridor 走廊/回路走廊上的 Junction 节点。
	NodeCorridor NodeKind = "corridor"
	// NodeRoom 房间内部节点，也是搜索标记的目标。
	NodeRoom NodeKind = "room"
)

// EdgeKind 表示边（通道）类型。
type EdgeKind string

const (
	// EdgeCorridor 走廊通道，没有门，始终可通行。
	EdgeCorridor EdgeKind = "corridor"
	// EdgeDoor 门，由教员控制开启/关闭；关闭后不可通行，
	// 且会切断经过该门的既有绳链的“有效”状态。
	EdgeDoor EdgeKind = "door"
)

// Rect 是房间在 SVG 坐标系中的矩形几何。
type Rect struct {
	X float64 `json:"x"`
	Y float64 `json:"y"`
	W float64 `json:"w"`
	H float64 `json:"h"`
}

// Node 是图上的一个地点：出口、走廊节点或房间内部。
type Node struct {
	ID    string   `json:"id"`
	Label string   `json:"label"`
	Kind  NodeKind `json:"kind"`
	X     float64  `json:"x"`
	Y     float64  `json:"y"`
	Rect  *Rect    `json:"rect,omitempty"`
}

// DoorGeom 描述门上符号在 SVG 中的位置与标注。
type DoorGeom struct {
	X     float64 `json:"x"`
	Y     float64 `json:"y"`
	Label string  `json:"label"`
}

// Edge 是两个节点之间的通道。
type Edge struct {
	ID   string    `json:"id"`
	From string    `json:"from"`
	To   string    `json:"to"`
	Kind EdgeKind  `json:"kind"`
	Door *DoorGeom `json:"door,omitempty"`
}

// RoomInfo 是可搜索房间的清单条目（ID 对应 kind=room 的节点）。
type RoomInfo struct {
	ID   string `json:"id"`
	Name string `json:"name"`
}

// TeamSeed 是一轮开始时小队的编组与出发位置。
type TeamSeed struct {
	ID         string `json:"id"`
	Name       string `json:"name"`
	Short      string `json:"short"` // SVG 队标上的短字
	Color      string `json:"color"`
	StartNode  string `json:"startNode"`
	AnchorExit string `json:"anchorExit"` // 安全绳在出口的锚点
}

// Scenario 是教员划分好的楼层平面图材料。
type Scenario struct {
	ID       string     `json:"id"`
	Title    string     `json:"title"`
	Subtitle string     `json:"subtitle"`
	ViewBox  string     `json:"viewBox"`
	Nodes    []Node     `json:"nodes"`
	Edges    []Edge     `json:"edges"`
	Rooms    []RoomInfo `json:"rooms"`
	Teams    []TeamSeed `json:"teams"`
}

// NodeByID 建立节点索引。
func (sc Scenario) NodeByID(id string) (Node, bool) {
	for _, n := range sc.Nodes {
		if n.ID == id {
			return n, true
		}
	}
	return Node{}, false
}

// EdgeByID 建立边索引。
func (sc Scenario) EdgeByID(id string) (Edge, bool) {
	for _, e := range sc.Edges {
		if e.ID == id {
			return e, true
		}
	}
	return Edge{}, false
}

// RoomName 返回房间名称。
func (sc Scenario) RoomName(id string) string {
	for _, r := range sc.Rooms {
		if r.ID == id {
			return r.Name
		}
	}
	if n, ok := sc.NodeByID(id); ok {
		return n.Label
	}
	return id
}

// NodeLabel 返回节点中文名。
func (sc Scenario) NodeLabel(id string) string {
	if n, ok := sc.NodeByID(id); ok {
		return n.Label
	}
	return id
}

// EdgeLabel 返回边的可读名称：门用门编号，走廊用“走廊通道”。
func (sc Scenario) EdgeLabel(e Edge) string {
	if e.Kind == EdgeDoor && e.Door != nil && e.Door.Label != "" {
		return e.Door.Label
	}
	return "走廊通道"
}

// FindEdgeBetween 返回连接 a、b 的边（无向），不存在返回 nil。
func (sc Scenario) FindEdgeBetween(a, b string) *Edge {
	for i := range sc.Edges {
		e := &sc.Edges[i]
		if (e.From == a && e.To == b) || (e.From == b && e.To == a) {
			return e
		}
	}
	return nil
}

// ExitNodes 返回全部出口节点（按地图顺序）。
func (sc Scenario) ExitNodes() []Node {
	var out []Node
	for _, n := range sc.Nodes {
		if n.Kind == NodeExit {
			out = append(out, n)
		}
	}
	return out
}

// Validate 检查场景材料的结构完整性。
func (sc Scenario) Validate() error {
	seenNode := map[string]bool{}
	for _, n := range sc.Nodes {
		if n.ID == "" {
			return &RuleError{Code: "bad_scenario", Message: "地图存在缺少 ID 的节点"}
		}
		if seenNode[n.ID] {
			return &RuleError{Code: "bad_scenario", Message: "节点 ID 重复：" + n.ID}
		}
		seenNode[n.ID] = true
	}
	seenEdge := map[string]bool{}
	for _, e := range sc.Edges {
		if e.ID == "" {
			return &RuleError{Code: "bad_scenario", Message: "地图存在缺少 ID 的边"}
		}
		if seenEdge[e.ID] {
			return &RuleError{Code: "bad_scenario", Message: "边 ID 重复：" + e.ID}
		}
		seenEdge[e.ID] = true
		if !seenNode[e.From] || !seenNode[e.To] {
			return &RuleError{Code: "bad_scenario", Message: "边 " + e.ID + " 引用了不存在的节点"}
		}
		if e.Kind == EdgeDoor && e.Door == nil {
			return &RuleError{Code: "bad_scenario", Message: "门边 " + e.ID + " 缺少门几何标注"}
		}
	}
	for _, r := range sc.Rooms {
		n, ok := sc.NodeByID(r.ID)
		if !ok {
			return &RuleError{Code: "bad_scenario", Message: "房间 " + r.ID + " 没有对应节点"}
		}
		if n.Kind != NodeRoom {
			return &RuleError{Code: "bad_scenario", Message: "房间 " + r.ID + " 对应节点不是 room 类型"}
		}
		if n.Rect == nil {
			return &RuleError{Code: "bad_scenario", Message: "房间 " + r.ID + " 缺少矩形几何"}
		}
	}
	exits := sc.ExitNodes()
	if len(exits) < 1 {
		return &RuleError{Code: "bad_scenario", Message: "演练材料至少需要一个出口节点"}
	}
	for _, t := range sc.Teams {
		if _, ok := sc.NodeByID(t.StartNode); !ok {
			return &RuleError{Code: "bad_scenario", Message: "小队 " + t.ID + " 出发节点不存在"}
		}
		a, ok := sc.NodeByID(t.AnchorExit)
		if !ok || a.Kind != NodeExit {
			return &RuleError{Code: "bad_scenario", Message: "小队 " + t.ID + " 的绳锚点必须是出口节点"}
		}
	}
	return nil
}

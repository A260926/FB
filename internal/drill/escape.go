package drill

import (
	"sort"
	"strings"
)

// 撤离判定状态。
const (
	EscapeOK      = "ok"      // 存在沿本队已铺设绳链、且链上各门当前开启的回出口路线
	EscapeBlocked = "blocked" // 绳链拓扑上连着出口，但被教员关闭的门切断
	EscapeNoRope  = "no_rope" // 本队没有连接到出口的绳链（只有进入记录）
)

// Route 是一条完全由本队绳段构成的回出口路线。
type Route struct {
	ExitID    string   `json:"exitId"`
	ExitLabel string   `json:"exitLabel"`
	NodeIDs   []string `json:"nodeIds"`
	EdgeIDs   []string `json:"edgeIds"`
	Text      string   `json:"text"`
}

// BlockedDoor 描述切断绳链的关闭门。
type BlockedDoor struct {
	EdgeID    string `json:"edgeId"`
	Label     string `json:"label"`
	FromID    string `json:"fromId"`
	FromLabel string `json:"fromLabel"`
	ToID      string `json:"toId"`
	ToLabel   string `json:"toLabel"`
}

// RetreatHint 给出受影响小队应沿绳退回的集结节点。
type RetreatHint struct {
	NodeID string `json:"nodeId"`
	Label  string `json:"label"`
	Text   string `json:"text"`
}

// TeamEscape 是某支小队在当前轮次、当前门状态下的撤离判定与中文解释。
type TeamEscape struct {
	TeamID       string        `json:"teamId"`
	Status       string        `json:"status"`
	StatusText   string        `json:"statusText"`
	NeedRetreat  bool          `json:"needRetreat"`
	Routes       []Route       `json:"routes"`
	BlockedDoors []BlockedDoor `json:"blockedDoors"`
	Retreat      *RetreatHint  `json:"retreat,omitempty"`
	Reasons      []string      `json:"reasons"`
}

// SharedSegment 是两队绳链共用/交叉的边段。
type SharedSegment struct {
	EdgeID    string `json:"edgeId"`
	Label     string `json:"label"`
	FromID    string `json:"fromId"`
	FromLabel string `json:"fromLabel"`
	ToID      string `json:"toId"`
	ToLabel   string `json:"toLabel"`
}

// Crossing 描述两支小队绳链在回路走廊中的交叉/共用情况。
type Crossing struct {
	TeamA       string          `json:"teamA"`
	TeamB       string          `json:"teamB"`
	SharedEdges []SharedSegment `json:"sharedEdges"`
	SharedNodes []string        `json:"sharedNodes"`
}

// ropeTrail 是一次限制在绳段集合内的 BFS 结果。
type ropeTrail struct {
	parent     map[string]string
	parentEdge map[string]string
	reach      map[string]bool
}

func buildAdj(sc Scenario) map[string][]Edge {
	adj := make(map[string][]Edge, len(sc.Nodes))
	for _, e := range sc.Edges {
		adj[e.From] = append(adj[e.From], e)
		adj[e.To] = append(adj[e.To], e)
	}
	return adj
}

func edgeOther(e Edge, node string) string {
	if e.From == node {
		return e.To
	}
	return e.From
}

// ropeBFS 只沿“本队已经铺设的绳边”搜索。
// liveOnly=true 时，当前关闭的门边视为不可通过；
// liveOnly=false 时忽略门状态，用于判断绳链拓扑本身是否连着出口。
func ropeBFS(sc Scenario, ropeSet map[string]bool, doors map[string]bool, start string, liveOnly bool) ropeTrail {
	adj := buildAdj(sc)
	tr := ropeTrail{
		parent:     map[string]string{},
		parentEdge: map[string]string{},
		reach:      map[string]bool{start: true},
	}
	queue := []string{start}
	for len(queue) > 0 {
		cur := queue[0]
		queue = queue[1:]
		for _, e := range adj[cur] {
			if !ropeSet[e.ID] {
				continue // 关键纪律：地图上未铺绳的边一律不是现成绳链
			}
			if liveOnly && e.Kind == EdgeDoor && doors[e.ID] {
				continue
			}
			nxt := edgeOther(e, cur)
			if tr.reach[nxt] {
				continue
			}
			tr.reach[nxt] = true
			tr.parent[nxt] = cur
			tr.parentEdge[nxt] = e.ID
			queue = append(queue, nxt)
		}
	}
	return tr
}

// reconstructPath 按 BFS 父指针还原 start→target 的节点与边序列。
func reconstructPath(tr ropeTrail, start, target string) ([]string, []string, bool) {
	if target == start {
		return []string{start}, []string{}, true
	}
	if !tr.reach[target] {
		return nil, nil, false
	}
	nodes := []string{target}
	edges := []string{}
	cur := target
	for cur != start {
		p := tr.parent[cur]
		edges = append(edges, tr.parentEdge[cur])
		nodes = append(nodes, p)
		cur = p
	}
	// 反转成 start→target
	for i, j := 0, len(nodes)-1; i < j; i, j = i+1, j-1 {
		nodes[i], nodes[j] = nodes[j], nodes[i]
	}
	for i, j := 0, len(edges)-1; i < j; i, j = i+1, j-1 {
		edges[i], edges[j] = edges[j], edges[i]
	}
	return nodes, edges, true
}

func ropeEdgeSet(t *Team) map[string]bool {
	set := make(map[string]bool, len(t.Rope))
	for _, seg := range t.Rope {
		set[seg.EdgeID] = true
	}
	return set
}

// PlainGraphEscapeExists 是“对照算法”：在整张地图上按当前门状态做普通可达性搜索，
// 完全不看绳链。它用于在测试与解释中证明“地图上存在其他路线”不等于“绳链可撤离”。
func PlainGraphEscapeExists(sc Scenario, doors map[string]bool, start string) bool {
	adj := buildAdj(sc)
	reach := map[string]bool{start: true}
	queue := []string{start}
	exits := map[string]bool{}
	for _, n := range sc.ExitNodes() {
		exits[n.ID] = true
	}
	for len(queue) > 0 {
		cur := queue[0]
		queue = queue[1:]
		if exits[cur] {
			return true
		}
		for _, e := range adj[cur] {
			if e.Kind == EdgeDoor && doors[e.ID] {
				continue
			}
			nxt := edgeOther(e, cur)
			if !reach[nxt] {
				reach[nxt] = true
				queue = append(queue, nxt)
			}
		}
	}
	return false
}

// AnalyzeEscape 对单支小队做撤离可达性判定并生成屏幕解释。
func AnalyzeEscape(sc Scenario, doors map[string]bool, t *Team) TeamEscape {
	res := TeamEscape{TeamID: t.ID, Routes: []Route{}, BlockedDoors: []BlockedDoor{}, Reasons: []string{}}
	ropeSet := ropeEdgeSet(t)
	curLabel := sc.NodeLabel(t.Current)

	live := ropeBFS(sc, ropeSet, doors, t.Current, true)
	topo := ropeBFS(sc, ropeSet, doors, t.Current, false)
	exits := sc.ExitNodes()

	// 1) 有效绳链（绳边 + 链上各门开启）能否到达出口。
	for _, ex := range exits {
		if !live.reach[ex.ID] {
			continue
		}
		nodes, edgeIDs, ok := reconstructPath(live, t.Current, ex.ID)
		if !ok {
			continue
		}
		labels := make([]string, 0, len(nodes))
		for _, id := range nodes {
			labels = append(labels, sc.NodeLabel(id))
		}
		res.Routes = append(res.Routes, Route{
			ExitID:    ex.ID,
			ExitLabel: ex.Label,
			NodeIDs:   nodes,
			EdgeIDs:   edgeIDs,
			Text:      strings.Join(labels, " → "),
		})
	}

	if len(res.Routes) > 0 {
		res.Status = EscapeOK
		res.StatusText = "可沿有效绳链撤回出口"
		r := res.Routes[0]
		if t.Current == r.ExitID {
			res.Reasons = append(res.Reasons,
				t.Name+" 当前已位于"+r.ExitLabel+"，绳链无需再经门段，撤离判定为可达。")
			return res
		}
		doorNote := ""
		if len(r.EdgeIDs) > 0 {
			dl := []string{}
			for _, eid := range r.EdgeIDs {
				if e, ok := sc.EdgeByID(eid); ok && e.Kind == EdgeDoor {
					dl = append(dl, sc.EdgeLabel(e))
				}
			}
			if len(dl) > 0 {
				doorNote = "；绳链经过的门（" + strings.Join(dl, "、") + "）当前均开启"
			}
		}
		res.Reasons = append(res.Reasons,
			t.Name+" 的已铺设绳链共 "+itoa(len(t.Rope))+" 段，从当前位置「"+curLabel+
				"」沿绳可回到「"+r.ExitLabel+"」："+r.Text+doorNote+"。")
		if len(res.Routes) > 1 {
			others := []string{}
			for _, rr := range res.Routes[1:] {
				others = append(others, rr.ExitLabel)
			}
			res.Reasons = append(res.Reasons, "同时还有绳链通向："+strings.Join(others, "、")+"，可按教员指令选择。")
		}
		return res
	}

	// 2) 绳链拓扑上连着出口，但当前门状态把链切断 → 关门阻断，需要退回。
	var topoExits []Node
	for _, ex := range exits {
		if topo.reach[ex.ID] {
			topoExits = append(topoExits, ex)
		}
	}
	if len(topoExits) > 0 {
		res.Status = EscapeBlocked
		res.StatusText = "绳链被关闭的门切断 · 需退回"
		res.NeedRetreat = true

		// 收集所有“绳链→出口”候选路径上的关闭门。
		blockedSet := map[string]BlockedDoor{}
		shortestNodes := 0
		var shortestPath []string
		var shortestEdges []string
		for _, ex := range topoExits {
			nodes, edgeIDs, ok := reconstructPath(topo, t.Current, ex.ID)
			if !ok {
				continue
			}
			if shortestPath == nil || len(nodes) < shortestNodes {
				shortestNodes = len(nodes)
				shortestPath = nodes
				shortestEdges = edgeIDs
			}
			for _, eid := range edgeIDs {
				e, ok := sc.EdgeByID(eid)
				if !ok || e.Kind != EdgeDoor || !doors[eid] {
					continue
				}
				bd := BlockedDoor{
					EdgeID: e.ID, Label: sc.EdgeLabel(e),
					FromID: e.From, FromLabel: sc.NodeLabel(e.From),
					ToID: e.To, ToLabel: sc.NodeLabel(e.To),
				}
				blockedSet[e.ID] = bd
			}
		}
		for _, bd := range blockedSet {
			res.BlockedDoors = append(res.BlockedDoors, bd)
		}
		sort.Slice(res.BlockedDoors, func(i, j int) bool { return res.BlockedDoors[i].EdgeID < res.BlockedDoors[j].EdgeID })

		for _, bd := range res.BlockedDoors {
			res.Reasons = append(res.Reasons,
				"关门阻断：教员关闭了「"+bd.Label+"」（"+bd.FromLabel+" ↔ "+bd.ToLabel+
					"），而该门正在"+t.Name+"已铺设的安全绳链上；门关闭后绳链无法通过此处。")
		}
		res.Reasons = append(res.Reasons,
			"路径纪律：地图上可能仍存在通往出口的其他通路（例如回路走廊的另一侧），但那些路段没有"+
				t.Name+"铺设的绳链，属于未走路线，不能冒充现成绳链。")

		// 沿最短绳链路径找到第一道关闭门，其靠本队一侧的端点即退回集结点。
		if hintNode, doorLabel, ok := firstClosedOnPath(sc, doors, shortestPath, shortestEdges); ok {
			hintLabel := sc.NodeLabel(hintNode)
			res.Retreat = &RetreatHint{
				NodeID: hintNode,
				Label:  hintLabel,
				Text: t.Name + " 需沿绳退回「" + hintLabel + "」（" + doorLabel +
					"靠本队一侧的绳链节点）集结，向教员报告并等待重新开门或确认新的有效绳链；不得自行改走未铺绳路线。",
			}
			res.Reasons = append(res.Reasons, res.Retreat.Text)
		}
		return res
	}

	// 3) 绳链本身就不连出口（例如只有进入记录、没有绳链）。
	res.Status = EscapeNoRope
	res.StatusText = "缺少连接出口的绳链 · 需退回"
	res.NeedRetreat = true
	res.Reasons = append(res.Reasons,
		t.Name+" 当前位于「"+curLabel+"」，但本队已铺设绳链没有连通任何出口；进入记录不等于可撤离路径，"+
			"不能沿地图上任意未走路线撤离。")
	res.Reasons = append(res.Reasons,
		"处置建议：沿原绳链退回有绳锚的出口方向，或报告教员在有效绳链保护下重新组织退路。")
	return res
}

// firstClosedOnPath 在 current→exit 的绳链路径上找第一道关闭门，
// 返回该门靠起点（本队当前位置）一侧的节点。
func firstClosedOnPath(sc Scenario, doors map[string]bool, nodes, edgeIDs []string) (string, string, bool) {
	for i, eid := range edgeIDs {
		e, ok := sc.EdgeByID(eid)
		if !ok || e.Kind != EdgeDoor || !doors[eid] {
			continue
		}
		// 路径节点 nodes[i] → nodes[i+1] 对应 edgeIDs[i]。
		return nodes[i], sc.EdgeLabel(e), true
	}
	return "", "", false
}

// BuildCrossings 检测两两小队绳链的共用边段与交汇节点（交叉小队材料）。
func BuildCrossings(sc Scenario, teams []*Team) []Crossing {
	edgeSets := make([]map[string]bool, len(teams))
	nodeSets := make([]map[string]bool, len(teams))
	for i, t := range teams {
		edgeSets[i] = ropeEdgeSet(t)
		nodeSets[i] = map[string]bool{}
		for _, seg := range t.Rope {
			nodeSets[i][seg.From] = true
			nodeSets[i][seg.To] = true
		}
	}
	var out []Crossing
	for i := 0; i < len(teams); i++ {
		for j := i + 1; j < len(teams); j++ {
			cr := Crossing{TeamA: teams[i].ID, TeamB: teams[j].ID, SharedEdges: []SharedSegment{}, SharedNodes: []string{}}
			for eid := range edgeSets[i] {
				if !edgeSets[j][eid] {
					continue
				}
				e, ok := sc.EdgeByID(eid)
				if !ok {
					continue
				}
				cr.SharedEdges = append(cr.SharedEdges, SharedSegment{
					EdgeID: e.ID, Label: sc.EdgeLabel(e),
					FromID: e.From, FromLabel: sc.NodeLabel(e.From),
					ToID: e.To, ToLabel: sc.NodeLabel(e.To),
				})
			}
			sort.Slice(cr.SharedEdges, func(a, b int) bool { return cr.SharedEdges[a].EdgeID < cr.SharedEdges[b].EdgeID })
			for nid := range nodeSets[i] {
				if nodeSets[j][nid] {
					cr.SharedNodes = append(cr.SharedNodes, nid)
				}
			}
			sort.Slice(cr.SharedNodes, func(a, b int) bool { return cr.SharedNodes[a] < cr.SharedNodes[b] })
			if len(cr.SharedEdges) > 0 || len(cr.SharedNodes) > 0 {
				out = append(out, cr)
			}
		}
	}
	return out
}

func itoa(n int) string {
	if n == 0 {
		return "0"
	}
	neg := n < 0
	if neg {
		n = -n
	}
	var b [20]byte
	i := len(b)
	for n > 0 {
		i--
		b[i] = byte('0' + n%10)
		n /= 10
	}
	if neg {
		i--
		b[i] = '-'
	}
	return string(b[i:])
}

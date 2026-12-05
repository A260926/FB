package drill

// DefaultScenario 返回任务配套的合成教室平面图材料：
//
//   - 双出口：EX_A（西，出口门 DA）与 EX_B（东，出口门 DB）；
//   - 回路走廊：C_NW→C_T1→C_T2→C_NE→C_R3→C_E→C_SE→C_B2→C_B1→C_SW→C_L6→C_W→C_NW 构成闭合环；
//   - 6 个房间：教室1/2/3/4、会议室、器材室，各经一樘门 D1–D6 接入回路；
//   - 3 支虚拟小队：T1/T3 锚定出口 A，T2 锚定出口 B。
//
// 所有坐标位于 viewBox 0 0 1060 700 的 SVG 坐标系中。
func DefaultScenario() Scenario {
	return Scenario{
		ID:       "classroom-loop-dual-exit-v1",
		Title:    "消防社团 · 教室楼层搜索演练（双出口 + 回路走廊）",
		Subtitle: "规则明确的桌面训练材料：房间 / 门 / 出口由教员划分，不连接传感器，不作为真实救援指导",
		ViewBox:  "0 0 1060 700",
		Nodes: []Node{
			// 双出口（出口节点本身在门外，出口门 DA/DB 是可关闭的门）
			{ID: "EX_A", Label: "安全出口 A（西）", Kind: NodeExit, X: 110, Y: 350},
			{ID: "EX_B", Label: "安全出口 B（东）", Kind: NodeExit, X: 950, Y: 350},

			// 回路走廊节点（顺时针：西北→北→东北→东→东南→南→西南→西）
			{ID: "C_NW", Label: "走廊西北角", Kind: NodeCorridor, X: 380, Y: 200},
			{ID: "C_T1", Label: "北廊·教室1 门口", Kind: NodeCorridor, X: 470, Y: 200},
			{ID: "C_T2", Label: "北廊·教室2 门口", Kind: NodeCorridor, X: 620, Y: 200},
			{ID: "C_NE", Label: "走廊东北角", Kind: NodeCorridor, X: 700, Y: 200},
			{ID: "C_R3", Label: "东廊·教室3 门口", Kind: NodeCorridor, X: 700, Y: 270},
			{ID: "C_E", Label: "东廊中点（出口B 内侧）", Kind: NodeCorridor, X: 700, Y: 350},
			{ID: "C_SE", Label: "走廊东南角", Kind: NodeCorridor, X: 700, Y: 500},
			{ID: "C_B2", Label: "南廊·会议室 门口", Kind: NodeCorridor, X: 620, Y: 500},
			{ID: "C_B1", Label: "南廊·教室4 门口", Kind: NodeCorridor, X: 470, Y: 500},
			{ID: "C_SW", Label: "走廊西南角", Kind: NodeCorridor, X: 380, Y: 500},
			{ID: "C_L6", Label: "西廊·器材室 门口", Kind: NodeCorridor, X: 380, Y: 440},
			{ID: "C_W", Label: "西廊中点（出口A 内侧）", Kind: NodeCorridor, X: 380, Y: 350},

			// 房间内部节点（同时是房间矩形的中心）
			{ID: "R1", Label: "教室1", Kind: NodeRoom, X: 470, Y: 100, Rect: &Rect{X: 392, Y: 44, W: 156, H: 112}},
			{ID: "R2", Label: "教室2", Kind: NodeRoom, X: 620, Y: 100, Rect: &Rect{X: 556, Y: 44, W: 128, H: 112}},
			{ID: "R3", Label: "教室3", Kind: NodeRoom, X: 845, Y: 270, Rect: &Rect{X: 760, Y: 214, W: 170, H: 112}},
			{ID: "R4", Label: "教室4", Kind: NodeRoom, X: 470, Y: 600, Rect: &Rect{X: 392, Y: 544, W: 156, H: 112}},
			{ID: "R5", Label: "会议室", Kind: NodeRoom, X: 620, Y: 600, Rect: &Rect{X: 556, Y: 544, W: 128, H: 112}},
			{ID: "R6", Label: "器材室", Kind: NodeRoom, X: 195, Y: 440, Rect: &Rect{X: 110, Y: 384, W: 170, H: 112}},
		},
		Edges: []Edge{
			// —— 回路走廊材料（无门、始终通行）——
			{ID: "E_T1", From: "C_NW", To: "C_T1", Kind: EdgeCorridor},
			{ID: "E_T2", From: "C_T1", To: "C_T2", Kind: EdgeCorridor},
			{ID: "E_T3", From: "C_T2", To: "C_NE", Kind: EdgeCorridor},
			{ID: "E_R1", From: "C_NE", To: "C_R3", Kind: EdgeCorridor},
			{ID: "E_R2", From: "C_R3", To: "C_E", Kind: EdgeCorridor},
			{ID: "E_R3", From: "C_E", To: "C_SE", Kind: EdgeCorridor},
			{ID: "E_B1", From: "C_SE", To: "C_B2", Kind: EdgeCorridor},
			{ID: "E_B2", From: "C_B2", To: "C_B1", Kind: EdgeCorridor}, // 回路南廊段：交叉小队常用共段
			{ID: "E_B3", From: "C_B1", To: "C_SW", Kind: EdgeCorridor},
			{ID: "E_L1", From: "C_SW", To: "C_L6", Kind: EdgeCorridor},
			{ID: "E_L2", From: "C_L6", To: "C_W", Kind: EdgeCorridor},
			{ID: "E_L3", From: "C_W", To: "C_NW", Kind: EdgeCorridor},

			// —— 出口门（教员可关闭；关闭后锚定该出口的绳链可能被切断）——
			{ID: "DA", From: "EX_A", To: "C_W", Kind: EdgeDoor, Door: &DoorGeom{X: 180, Y: 350, Label: "出口门 A"}},
			{ID: "DB", From: "C_E", To: "EX_B", Kind: EdgeDoor, Door: &DoorGeom{X: 880, Y: 350, Label: "出口门 B"}},

			// —— 房间门 D1–D6 ——
			{ID: "D1", From: "C_T1", To: "R1", Kind: EdgeDoor, Door: &DoorGeom{X: 470, Y: 156, Label: "D1"}},
			{ID: "D2", From: "C_T2", To: "R2", Kind: EdgeDoor, Door: &DoorGeom{X: 620, Y: 156, Label: "D2"}},
			{ID: "D3", From: "C_R3", To: "R3", Kind: EdgeDoor, Door: &DoorGeom{X: 760, Y: 270, Label: "D3"}},
			{ID: "D4", From: "C_B1", To: "R4", Kind: EdgeDoor, Door: &DoorGeom{X: 470, Y: 544, Label: "D4"}},
			{ID: "D5", From: "C_B2", To: "R5", Kind: EdgeDoor, Door: &DoorGeom{X: 620, Y: 544, Label: "D5"}},
			{ID: "D6", From: "C_L6", To: "R6", Kind: EdgeDoor, Door: &DoorGeom{X: 280, Y: 440, Label: "D6"}},
		},
		Rooms: []RoomInfo{
			{ID: "R1", Name: "教室1"},
			{ID: "R2", Name: "教室2"},
			{ID: "R3", Name: "教室3"},
			{ID: "R4", Name: "教室4"},
			{ID: "R5", Name: "会议室"},
			{ID: "R6", Name: "器材室"},
		},
		Teams: []TeamSeed{
			{ID: "team-1", Name: "第一小队（红队）", Short: "1", Color: "#e5484d", StartNode: "EX_A", AnchorExit: "EX_A"},
			{ID: "team-2", Name: "第二小队（蓝队）", Short: "2", Color: "#2f6fed", StartNode: "EX_B", AnchorExit: "EX_B"},
			{ID: "team-3", Name: "第三小队（绿队）", Short: "3", Color: "#2f9e44", StartNode: "EX_A", AnchorExit: "EX_A"},
		},
	}
}

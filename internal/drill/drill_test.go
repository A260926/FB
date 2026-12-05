package drill

import (
	"encoding/json"
	"os"
	"testing"
)

// mustMovePath 按给定目标节点顺序驱动小队移动，任何一步失败都让测试终止。
func mustMovePath(t *testing.T, s *Store, teamID string, targets ...string) {
	t.Helper()
	for _, node := range targets {
		if _, err := s.Move(teamID, node); err != nil {
			t.Fatalf("Move(%s -> %s) 意外失败：%v", teamID, node, err)
		}
	}
}

func escapeByTeam(v View, teamID string) TeamEscape {
	for _, e := range v.Escapes {
		if e.TeamID == teamID {
			return e
		}
	}
	return TeamEscape{}
}

// TestDefaultScenarioStructure 校验双出口、回路、房间门与编组材料完整且连通、含环。
func TestDefaultScenarioStructure(t *testing.T) {
	sc := DefaultScenario()
	if err := sc.Validate(); err != nil {
		t.Fatalf("默认场景校验失败：%v", err)
	}
	exits := sc.ExitNodes()
	if len(exits) != 2 {
		t.Fatalf("需要双出口，实际 %d", len(exits))
	}

	// 全部门默认开启时，整张图应当连通（所有房间经门接入回路）。
	doors := map[string]bool{}
	for _, e := range sc.Edges {
		if e.Kind == EdgeDoor {
			doors[e.ID] = false
		}
	}
	if !PlainGraphEscapeExists(sc, doors, "R6") {
		t.Fatal("器材室 R6 在所有门开启时应当能到达出口")
	}
	for _, r := range sc.Rooms {
		if !PlainGraphEscapeExists(sc, doors, r.ID) {
			t.Errorf("房间 %s 无法在默认门态下到达任一出口", r.ID)
		}
	}

	// 并查集统计环：回路走廊材料必须至少形成一个环。
	parent := map[string]string{}
	var find func(string) string
	find = func(x string) string {
		if parent[x] != x {
			parent[x] = find(parent[x])
		}
		return parent[x]
	}
	cycles := 0
	for _, n := range sc.Nodes {
		parent[n.ID] = n.ID
	}
	for _, e := range sc.Edges {
		a, b := find(e.From), find(e.To)
		if a == b {
			cycles++
		} else {
			parent[a] = b
		}
	}
	if cycles < 1 {
		t.Fatalf("地图缺少回路（环边数=%d），任务要求回路走廊材料", cycles)
	}

	// 8 樘可控制门：2 出口门 + 6 房间门。
	doorsCount := 0
	for _, e := range sc.Edges {
		if e.Kind == EdgeDoor {
			doorsCount++
			if e.Door == nil {
				t.Errorf("门 %s 缺少几何标注", e.ID)
			}
		}
	}
	if doorsCount != 8 {
		t.Fatalf("门数量应为 8（DA/DB + D1..D6），实际 %d", doorsCount)
	}
}

// TestPublicSampleFixtureRopeRule 直接落实 fixtures/sample.json 的公开参考值：
// 绳链 exit→hall→room，关闭 exit–hall 上的门后，即使存在另一条地图路线，
// 绳链撤离仍必须判定为 false。
func TestPublicSampleFixtureRopeRule(t *testing.T) {
	raw, err := os.ReadFile("../../fixtures/sample.json")
	if err != nil {
		t.Skipf("跳过公开 fixture 对照（读取失败）：%v", err)
	}
	var sample struct {
		RopeChain           []string `json:"ropeChain"`
		CloseDoor           []string `json:"closeDoor"`
		OtherMapRouteExists bool     `json:"otherMapRouteExists"`
		ExpectedRopeEscape  bool     `json:"expectedRopeEscape"`
	}
	if err := json.Unmarshal(raw, &sample); err != nil {
		t.Fatalf("sample.json 解析失败：%v", err)
	}
	if len(sample.RopeChain) != 3 || len(sample.CloseDoor) != 2 {
		t.Fatalf("fixture 字段约定变化：%+v", sample)
	}

	// 按 fixture 的抽象角色构造最小图：
	//   ropeChain: exit --门X-- hall --门Y-- room（小队实际铺设的绳链）
	//   另存在 exit --alt-- hall 的未铺绳地图路线。
	sc := Scenario{
		ID: "fixture-abstraction", Title: "fixture", ViewBox: "0 0 100 100",
		Nodes: []Node{
			{ID: "exit", Label: "出口", Kind: NodeExit, X: 0, Y: 0},
			{ID: "hall", Label: "大厅", Kind: NodeCorridor, X: 40, Y: 0},
			{ID: "room", Label: "房间", Kind: NodeRoom, X: 80, Y: 0, Rect: &Rect{X: 70, Y: -10, W: 20, H: 20}},
			{ID: "alt", Label: "备用走廊", Kind: NodeCorridor, X: 20, Y: 40},
		},
		Edges: []Edge{
			{ID: "close_door", From: sample.CloseDoor[0], To: sample.CloseDoor[1], Kind: EdgeDoor,
				Door: &DoorGeom{X: 20, Y: 0, Label: "被关闭的门"}},
			{ID: "room_door", From: "hall", To: "room", Kind: EdgeDoor, Door: &DoorGeom{X: 60, Y: 0, Label: "房门"}},
			{ID: "alt_exit", From: "exit", To: "alt", Kind: EdgeCorridor},
			{ID: "alt_hall", From: "alt", To: "hall", Kind: EdgeCorridor},
		},
		Rooms: []RoomInfo{{ID: "room", Name: "房间"}},
		Teams: []TeamSeed{{ID: "t", Name: "小队", Short: "1", Color: "#000", StartNode: "exit", AnchorExit: "exit"}},
	}
	s, err := NewStore(sc)
	if err != nil {
		t.Fatalf("构造 fixture 场景失败：%v", err)
	}
	mustMovePath(t, s, "t", "hall", "room") // 沿 ropeChain 铺设两段绳
	if _, err := s.SetDoor("close_door", true); err != nil {
		t.Fatalf("关门失败：%v", err)
	}

	v := s.Snapshot()
	esc := escapeByTeam(v, "t")
	ropeEscapeOK := esc.Status == EscapeOK
	if ropeEscapeOK != sample.ExpectedRopeEscape {
		t.Fatalf("绳链判定=%v 与公开参考值 expectedRopeEscape=%v 不一致",
			ropeEscapeOK, sample.ExpectedRopeEscape)
	}
	if ropeEscapeOK {
		t.Fatalf("关门切断绳链后不应判定可撤离；status=%s reasons=%v", esc.Status, esc.Reasons)
	}
	if esc.Status != EscapeBlocked || !esc.NeedRetreat {
		t.Fatalf("期望 blocked+NeedRetreat，实际 status=%s need=%v", esc.Status, esc.NeedRetreat)
	}
	if len(esc.BlockedDoors) != 1 || esc.BlockedDoors[0].EdgeID != "close_door" {
		t.Fatalf("应只识别 close_door 为阻断门，实际 %+v", esc.BlockedDoors)
	}
	if esc.Retreat == nil || esc.Retreat.NodeID != "hall" {
		t.Fatalf("退回集结点应为门靠本队一侧的 hall，实际 %+v", esc.Retreat)
	}

	// 对照：普通地图可达性走 alt 路线仍然成立——这正是“进入记录/地图路线 ≠ 绳链”。
	doors := map[string]bool{"close_door": true, "room_door": false}
	if !PlainGraphEscapeExists(sc, doors, "room") {
		t.Fatal("fixture 声明 otherMapRouteExists=true：普通图应能经备用路线到出口")
	}
	if !sample.OtherMapRouteExists {
		t.Fatal("fixture 的 otherMapRouteExists 约定应为 true")
	}

	// 重新开门后绳链恢复有效。
	if _, err := s.SetDoor("close_door", false); err != nil {
		t.Fatalf("开门失败：%v", err)
	}
	esc = escapeByTeam(s.Snapshot(), "t")
	if esc.Status != EscapeOK || len(esc.Routes) != 1 {
		t.Fatalf("重新开门后应恢复 ok 且有一条绳链路线，实际 %+v", esc)
	}
}

// TestDoorClosureRecomputesRopeEscape 覆盖最基础的关门重算与开关恢复。
func TestDoorClosureRecomputesRopeEscape(t *testing.T) {
	s := MustNewDefaultStore()
	mustMovePath(t, s, "team-1", "C_W") // EX_A --DA--> C_W，绳链含 DA

	esc := escapeByTeam(s.Snapshot(), "team-1")
	if esc.Status != EscapeOK || len(esc.Routes) != 1 {
		t.Fatalf("DA 开启时 T1 应可沿绳回 EX_A，实际 %+v", esc)
	}
	if len(esc.Routes[0].NodeIDs) != 2 || esc.Routes[0].NodeIDs[1] != "EX_A" {
		t.Fatalf("回出口路线应为 C_W→EX_A，实际 %v", esc.Routes[0].NodeIDs)
	}

	if _, err := s.SetDoor("DA", true); err != nil {
		t.Fatal(err)
	}
	esc = escapeByTeam(s.Snapshot(), "team-1")
	if esc.Status != EscapeBlocked || !esc.NeedRetreat {
		t.Fatalf("关闭 DA 后 T1 应 blocked/需退回，实际 %s", esc.Status)
	}
	if len(esc.BlockedDoors) != 1 || esc.BlockedDoors[0].EdgeID != "DA" {
		t.Fatalf("阻断门应为 DA，实际 %+v", esc.BlockedDoors)
	}
	if esc.Retreat == nil || esc.Retreat.NodeID != "C_W" {
		t.Fatalf("T1 当前就在 C_W，退回点应为 C_W，实际 %+v", esc.Retreat)
	}
	if len(esc.Reasons) < 2 {
		t.Fatalf("屏幕解释应包含关门原因与路径纪律，实际 %v", esc.Reasons)
	}

	if _, err := s.SetDoor("DA", false); err != nil {
		t.Fatal(err)
	}
	if esc := escapeByTeam(s.Snapshot(), "team-1"); esc.Status != EscapeOK {
		t.Fatalf("DA 重开后应恢复 ok，实际 %s", esc.Status)
	}
}

// TestClosedDoorBlocksMovement 关闭的门不能作为移动通道，且失败不改变绳台账。
func TestClosedDoorBlocksMovement(t *testing.T) {
	s := MustNewDefaultStore()
	mustMovePath(t, s, "team-1", "C_W", "C_NW", "C_T1")
	before := len(s.Snapshot().Teams[0].Rope)

	if _, err := s.SetDoor("D1", true); err != nil {
		t.Fatal(err)
	}
	_, err := s.Move("team-1", "R1")
	if err == nil {
		t.Fatal("D1 关闭时移动进 R1 应被拒绝")
	}
	re, ok := err.(*RuleError)
	if !ok || re.Code != "door_closed" {
		t.Fatalf("期望 door_closed 规则错误，实际 %T %v", err, err)
	}
	v := s.Snapshot()
	t1 := v.Teams[0]
	if t1.Current != "C_T1" || len(t1.Rope) != before {
		t.Fatalf("被拒移动不得改变位置/绳段：current=%s rope=%d before=%d", t1.Current, len(t1.Rope), before)
	}
}

// TestMoveValidation 覆盖非法移动输入。
func TestMoveValidation(t *testing.T) {
	s := MustNewDefaultStore()
	if _, err := s.Move("ghost", "C_W"); err == nil {
		t.Fatal("未知小队应报错")
	}
	if _, err := s.Move("team-1", "NOWHERE"); err == nil {
		t.Fatal("未知节点应报错")
	}
	if _, err := s.Move("team-1", "EX_A"); err == nil {
		t.Fatal("原地移动应报错")
	}
	if _, err := s.Move("team-1", "R1"); err == nil {
		t.Fatal("从 EX_A 直接到 R1（不相邻）应报错")
	}
}

// TestNoRopeStatus 覆盖“只有进入记录、没有绳链”的判定分支。
func TestNoRopeStatus(t *testing.T) {
	sc := DefaultScenario()
	team := &Team{ID: "team-1", Name: "T1", Current: "R1", Anchor: "EX_A", Rope: nil}
	esc := AnalyzeEscape(sc, map[string]bool{}, team)
	if esc.Status != EscapeNoRope || !esc.NeedRetreat {
		t.Fatalf("空绳链且不在出口应判定 no_rope/需退回，实际 %+v", esc)
	}
}

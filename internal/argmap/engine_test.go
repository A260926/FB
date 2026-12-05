package argmap

import "testing"

// 构造模板一的图（与 materials/classroom.json 保持同构）。
func burdenCase() *Case {
	return &Case{
		ID:        "case_burden_withdrawal",
		Title:     "举证责任与撤回",
		MainClaim: "c",
		Nodes: []Node{
			{ID: "c", Type: Claim, Label: "主主张"},
			{ID: "e1", Type: Evidence, Label: "门禁记录"},
			{ID: "e0", Type: Evidence, Label: "管理规定"},
			{ID: "sp", Type: Claim, Label: "共享前提"},
			{ID: "r1", Type: Rule, Label: "规则R1", RequireAll: true},
			{ID: "e2", Type: Evidence, Label: "证言"},
			{ID: "x1", Type: Exception, Label: "盗刷例外"},
		},
		Edges: []Edge{
			{ID: "a", Type: Support, From: "e0", To: "sp"},
			{ID: "b", Type: Support, From: "e1", To: "r1"},
			{ID: "d", Type: Support, From: "sp", To: "r1"},
			{ID: "f", Type: Support, From: "r1", To: "c"},
			{ID: "g", Type: Support, From: "e2", To: "c"},
		},
	}
}

func TestInitialEvaluation(t *testing.T) {
	res, err := Evaluate(burdenCase())
	if err != nil {
		t.Fatal(err)
	}
	if res["c"].Status != StatusEstablished {
		t.Fatalf("初始主主张应为成立，实际 %s", res["c"].Status)
	}
	if !res["r1"].Grounded || !res["sp"].Grounded {
		t.Fatalf("r1 与共享前提均应接地")
	}
	if res["x1"].Burden != BurdenProponent {
		t.Fatalf("未提出的例外其举证责任应在提出方，实际 %s", res["x1"].Burden)
	}
}

// R3：裸例外只画反驳线，不转移举证责任、不推翻主张；补上证据后才转移。
func TestBareAndEvidencedException(t *testing.T) {
	c := burdenCase()
	c.Edges = append(c.Edges, Edge{ID: "atk", Type: Attack, From: "x1", To: "c"})
	res, err := Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["c"].Status != StatusEstablished {
		t.Fatalf("裸例外不应推翻主张，c 实际 %s", res["c"].Status)
	}
	if len(res["c"].BareExceptions) != 1 || res["c"].BareExceptions[0].NodeID != "x1" {
		t.Fatalf("x1 应被登记为未证例外，得到 %+v", res["c"].BareExceptions)
	}
	if len(res["c"].EffectiveAttacks) != 0 {
		t.Fatalf("裸例外不应成为有效反驳")
	}
	if res["x1"].Burden != BurdenProponent {
		t.Fatalf("未证例外的举证责任应留在提出方")
	}

	// 拿出支持例外的证据并接地。
	c.Nodes = append(c.Nodes, Node{ID: "e3", Type: Evidence, Label: "监控画面"})
	c.Edges = append(c.Edges, Edge{ID: "sup_x", Type: Support, From: "e3", To: "x1"})
	res, err = Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["c"].Status != StatusDisputed {
		t.Fatalf("例外获证后应与原支撑并存为有争议，实际 %s", res["c"].Status)
	}
	if len(res["c"].EvidencedExceptions) != 1 {
		t.Fatalf("x1 应被登记为已证例外")
	}
	if res["c"].Burden != BurdenProponent {
		t.Fatalf("例外获证后举证责任应转移回主张方，实际 %s", res["c"].Burden)
	}
	if res["x1"].Burden != BurdenNone {
		t.Fatalf("已接地例外的提出方责任应解除，实际 %s", res["x1"].Burden)
	}
}

// R4：撤回共享前提沿合取规则传播，但独立支撑仍维持结论；恢复后还原。
func TestWithdrawalPropagationAndIndependentSupport(t *testing.T) {
	c := burdenCase()
	for i := range c.Nodes {
		if c.Nodes[i].ID == "sp" {
			c.Nodes[i].Withdrawn = true
		}
	}
	res, err := Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["sp"].Status != StatusWithdrawn {
		t.Fatalf("sp 应为已撤回")
	}
	if res["r1"].Grounded {
		t.Fatalf("缺少合取前提后 r1 不应接地")
	}
	if res["r1"].Status != StatusUndetermined {
		t.Fatalf("r1 应为未确定，实际 %s", res["r1"].Status)
	}
	if res["c"].Status != StatusEstablished {
		t.Fatalf("独立支撑 e2 应维持 c 成立，实际 %s", res["c"].Status)
	}
	if len(res["c"].EffectiveSupports) != 1 || res["c"].EffectiveSupports[0].NodeID != "e2" {
		t.Fatalf("c 的唯一有效支撑应是 e2，得到 %+v", res["c"].EffectiveSupports)
	}

	// 恢复后 r1 重新接地。
	for i := range c.Nodes {
		if c.Nodes[i].ID == "sp" {
			c.Nodes[i].Withdrawn = false
		}
	}
	res, _ = Evaluate(c)
	if !res["r1"].Grounded || res["c"].Status != StatusEstablished {
		t.Fatalf("恢复共享前提后 r1 应重新接地、c 成立")
	}
}

// R2 + R5：循环不生证；外部证据入口可让循环接地；互攻双方保留争议。
func TestCycleAndMutualAttack(t *testing.T) {
	c := &Case{
		ID:        "case_cycle",
		MainClaim: "w1",
		Nodes: []Node{
			{ID: "p", Type: Claim, Label: "P"},
			{ID: "q", Type: Claim, Label: "Q"},
			{ID: "w1", Type: Claim, Label: "W1"},
			{ID: "w2", Type: Claim, Label: "W2"},
			{ID: "ew1", Type: Evidence, Label: "证据W1"},
			{ID: "ew2", Type: Evidence, Label: "证据W2"},
		},
		Edges: []Edge{
			{ID: "pq", Type: Support, From: "p", To: "q"},
			{ID: "qp", Type: Support, From: "q", To: "p"},
			{ID: "s1", Type: Support, From: "ew1", To: "w1"},
			{ID: "s2", Type: Support, From: "ew2", To: "w2"},
			{ID: "a1", Type: Attack, From: "w1", To: "w2"},
			{ID: "a2", Type: Attack, From: "w2", To: "w1"},
		},
	}
	res, err := Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["p"].Grounded || res["q"].Grounded {
		t.Fatalf("纯循环不应自行接地")
	}
	if !res["p"].InCycle || !res["q"].InCycle {
		t.Fatalf("p、q 应被标记为循环成员")
	}
	if res["p"].Status != StatusUndetermined || res["q"].Status != StatusUndetermined {
		t.Fatalf("无外部入口的循环节点应为未确定")
	}
	if res["w1"].Status != StatusDisputed || res["w2"].Status != StatusDisputed {
		t.Fatalf("互攻双方都应有争议，w1=%s w2=%s", res["w1"].Status, res["w2"].Status)
	}
	if len(res["w1"].EffectiveSupports) == 0 || len(res["w1"].EffectiveAttacks) == 0 {
		t.Fatalf("争议节点须同时展示支撑与反驳依据")
	}

	// 外部证据进入循环：p 先接地，q 经由循环内支撑链接地。
	c.Nodes = append(c.Nodes, Node{ID: "e6", Type: Evidence, Label: "预约单"})
	c.Edges = append(c.Edges, Edge{ID: "ext", Type: Support, From: "e6", To: "p"})
	res, _ = Evaluate(c)
	if !res["p"].Grounded || !res["q"].Grounded {
		t.Fatalf("外部证据入口应让 p、q 接地")
	}
	if !res["q"].InCycle {
		t.Fatalf("即使接地，q 仍应被标记为循环成员")
	}

	// 撤回外部证据，循环回到未接地。
	for i := range c.Nodes {
		if c.Nodes[i].ID == "e6" {
			c.Nodes[i].Withdrawn = true
		}
	}
	res, _ = Evaluate(c)
	if res["p"].Grounded || res["q"].Grounded {
		t.Fatalf("撤回外部证据后循环应重新失去接地")
	}
	if res["w1"].Status != StatusDisputed {
		t.Fatalf("循环变动不应影响互攻争议状态")
	}
}

// 未接地来源发起的反驳是惰性攻击，不计入。
func TestInertAttack(t *testing.T) {
	c := &Case{
		ID: "inert",
		Nodes: []Node{
			{ID: "c", Type: Claim, Label: "C"},
			{ID: "e", Type: Evidence, Label: "E"},
			{ID: "u", Type: Claim, Label: "无据主张U"},
		},
		Edges: []Edge{
			{ID: "s", Type: Support, From: "e", To: "c"},
			{ID: "a", Type: Attack, From: "u", To: "c"},
		},
	}
	res, err := Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["c"].Status != StatusEstablished {
		t.Fatalf("未接地攻击应无效，c 实际 %s", res["c"].Status)
	}
	if len(res["c"].InertAttacks) != 1 {
		t.Fatalf("应登记一条惰性攻击")
	}
}

// 公开参考值 fixtures/sample.json：撤回 e1 后 e2 仍支撑 c。
func TestSampleFixtureSemantics(t *testing.T) {
	c := &Case{
		ID:        "case_99821838",
		MainClaim: "c",
		Nodes: []Node{
			{ID: "c", Type: Claim, Label: "C"},
			{ID: "e1", Type: Evidence, Label: "E1", Withdrawn: true},
			{ID: "e2", Type: Evidence, Label: "E2"},
		},
		Edges: []Edge{
			{ID: "s1", Type: Support, From: "e1", To: "c"},
			{ID: "s2", Type: Support, From: "e2", To: "c"},
		},
	}
	res, err := Evaluate(c)
	if err != nil {
		t.Fatal(err)
	}
	if res["c"].Status != StatusEstablished {
		t.Fatalf("参考期望 supported（成立），实际 %s", res["c"].Status)
	}
}

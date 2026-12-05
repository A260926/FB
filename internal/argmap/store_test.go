package argmap

import "testing"

// 完整演练模板一：每一轮都应留下可回看的独立快照。
func TestStoreRoundByRoundAndReopen(t *testing.T) {
	store, err := NewStore(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	sess, err := store.CreateSession(burdenCase(), "课堂练习一", "tpl_burden_withdrawal")
	if err != nil {
		t.Fatal(err)
	}
	id := sess.ID
	if got := len(sess.Rounds); got != 1 {
		t.Fatalf("创建后应有第 0 轮快照，实际 %d 轮", got)
	}
	if sess.Rounds[0].MainStatus != StatusEstablished {
		t.Fatalf("第 0 轮主主张应成立，实际 %s", sess.Rounds[0].MainStatus)
	}

	// 第 1 轮：裸例外反驳线。
	snap, err := store.Apply(id, Action{Kind: ActionAddEdge, Note: "画出未证例外", Edge: &Edge{ID: "atk", Type: Attack, From: "x1", To: "c"}})
	if err != nil {
		t.Fatal(err)
	}
	if snap.Results["c"].Status != StatusEstablished || len(snap.Results["c"].BareExceptions) != 1 {
		t.Fatalf("第 1 轮应仍是成立且登记未证例外")
	}

	// 第 2-3 轮：拿出证据并支撑例外。
	if _, err := store.Apply(id, Action{Kind: ActionAddNode, Node: &Node{ID: "e3", Type: Evidence, Label: "监控画面"}}); err != nil {
		t.Fatal(err)
	}
	snap, err = store.Apply(id, Action{Kind: ActionAddEdge, Edge: &Edge{ID: "sup_x", Type: Support, From: "e3", To: "x1"}})
	if err != nil {
		t.Fatal(err)
	}
	if snap.Results["c"].Status != StatusDisputed || snap.Results["c"].Burden != BurdenProponent {
		t.Fatalf("例外获证后应有争议且责任转给主张方，status=%s burden=%s", snap.Results["c"].Status, snap.Results["c"].Burden)
	}

	// 第 4 轮：撤回例外证据，责任回移。
	snap, err = store.Apply(id, Action{Kind: ActionWithdrawNode, NodeID: "e3"})
	if err != nil {
		t.Fatal(err)
	}
	if snap.Results["c"].Status != StatusEstablished {
		t.Fatalf("撤回例外证据后应恢复成立，实际 %s", snap.Results["c"].Status)
	}
	if snap.Results["x1"].Burden != BurdenProponent {
		t.Fatalf("未证例外责任应回到提出方")
	}

	// 第 5 轮：撤回共享前提，合取规则停摆但独立支撑维持结论。
	snap, err = store.Apply(id, Action{Kind: ActionWithdrawNode, NodeID: "sp"})
	if err != nil {
		t.Fatal(err)
	}
	if snap.Results["r1"].Grounded || snap.Results["r1"].Status != StatusUndetermined {
		t.Fatalf("r1 应失去接地并变为未确定，grounded=%v status=%s", snap.Results["r1"].Grounded, snap.Results["r1"].Status)
	}
	if snap.Results["c"].Status != StatusEstablished {
		t.Fatalf("独立支撑 e2 应维持 c 成立，实际 %s", snap.Results["c"].Status)
	}

	// 第 6 轮：恢复共享前提。
	snap, err = store.Apply(id, Action{Kind: ActionRestoreNode, NodeID: "sp"})
	if err != nil {
		t.Fatal(err)
	}
	if !snap.Results["r1"].Grounded || snap.Results["c"].Status != StatusEstablished {
		t.Fatalf("恢复后 r1 应重新接地、c 成立")
	}

	// 历史轮次必须原样可回看，而不是只留下最终图。
	got, err := store.GetSession(id)
	if err != nil {
		t.Fatal(err)
	}
	if len(got.Rounds) != 7 {
		t.Fatalf("应保存 7 个轮次快照（0-6），实际 %d", len(got.Rounds))
	}
	r1, err := store.GetRound(id, 1)
	if err != nil {
		t.Fatal(err)
	}
	if len(r1.Results["c"].BareExceptions) != 1 {
		t.Fatalf("第 1 轮快照应保留当时的未证例外记录")
	}
	if r1.Case.Nodes == nil || len(r1.Results) == 0 {
		t.Fatalf("每轮快照必须自带完整图与推演结果")
	}
	// 第 1 轮的图里不应出现第 2 轮才新增的 e3。
	for _, n := range r1.Case.Nodes {
		if n.ID == "e3" {
			t.Fatalf("历史快照被最终图污染：第 1 轮出现了 e3")
		}
	}

	// 重新打开存储，轮次记录仍在。
	reopened, err := NewStore(store.dir)
	if err != nil {
		t.Fatal(err)
	}
	again, err := reopened.GetSession(id)
	if err != nil {
		t.Fatal(err)
	}
	if len(again.Rounds) != 7 || again.Rounds[5].Results["r1"].Grounded {
		t.Fatalf("重开后历史应完整，且第 5 轮 r1 确实未接地")
	}
}

func TestStoreRejectsBadActions(t *testing.T) {
	store, _ := NewStore(t.TempDir())
	sess, err := store.CreateSession(burdenCase(), "x", "t")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := store.Apply(sess.ID, Action{Kind: ActionAddNode, Node: &Node{ID: "c", Type: Claim, Label: "重复"}}); err == nil {
		t.Fatalf("重复节点 ID 应被拒绝")
	}
	if _, err := store.Apply(sess.ID, Action{Kind: ActionWithdrawNode, NodeID: "sp"}); err != nil {
		t.Fatal(err)
	}
	if _, err := store.Apply(sess.ID, Action{Kind: ActionWithdrawNode, NodeID: "sp"}); err == nil {
		t.Fatalf("重复撤回应被拒绝")
	}
	if _, err := store.Apply("missing", Action{Kind: ActionNote}); err == nil {
		t.Fatalf("不存在的会话应报错")
	}
}

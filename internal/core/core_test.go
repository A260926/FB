package core

import (
	"slices"
	"testing"
)

// confirmAll 把一张卡片当前轮的三项确认补齐。
func confirmAll(t *testing.T, s *State, cardID string) {
	t.Helper()
	msgs := []Msg{
		{Type: MsgConfirm, Card: cardID, Role: "a", By: "actor-a"},
		{Type: MsgConfirm, Card: cardID, Role: "b", By: "actor-b"},
		{Type: MsgConfirmZone, Card: cardID, By: "stage-crew"},
	}
	for _, m := range msgs {
		if out := Reduce(s, m); !out.Accepted {
			t.Fatalf("confirm %s for %s rejected: %s (%s)", m.Role, cardID, out.Reason, out.Code)
		}
	}
}

func TestSeedHasThreeOperableCards(t *testing.T) {
	s := SeedState()
	if len(s.Cards) != 3 {
		t.Fatalf("期望 3 张卡片，实际 %d", len(s.Cards))
	}
	ids := map[string]bool{}
	for _, c := range s.Cards {
		ids[c.ID] = true
		if len(c.Chain) < 2 {
			t.Errorf("卡片 %s 动作链少于 2 个动作", c.ID)
		}
		if c.Round == nil || c.Round.Generation != 1 || c.Round.Status != "open" {
			t.Errorf("卡片 %s 初始轮不正确: %+v", c.ID, c.Round)
		}
		if c.CanCue || len(c.Blockers) != 3 {
			t.Errorf("卡片 %s 初始应恰好缺三项确认且不可发令，CanCue=%v blockers=%+v", c.ID, c.CanCue, c.Blockers)
		}
	}
	for _, id := range []string{"c1", "c2", "c3"} {
		if !ids[id] {
			t.Errorf("缺少卡片 %s", id)
		}
	}
	// 青锋剑被 c1 与 c3 同时需要，是冲突与交接场景的基础。
	sword := s.FindProp("p-sword")
	if sword == nil {
		t.Fatal("缺少道具 p-sword")
	}
	if !slices.Contains(s.Cards[0].PropIDs, "p-sword") || !slices.Contains(s.Cards[2].PropIDs, "p-sword") {
		t.Fatal("c1/c3 应共用 p-sword")
	}
}

func TestCueGateRequiresEveryConfirmation(t *testing.T) {
	s := SeedState()

	out := Reduce(s, Msg{Type: MsgCue, Card: "c1"})
	if out.Accepted || out.Code != CodeNeedA {
		t.Fatalf("零确认发令应被 need_partner_a 拒绝，实际 accepted=%v code=%s", out.Accepted, out.Code)
	}

	Reduce(s, Msg{Type: MsgConfirm, Card: "c1", Role: "a"})
	out = Reduce(s, Msg{Type: MsgCue, Card: "c1"})
	if out.Accepted || out.Code != CodeNeedB {
		t.Fatalf("仅 A 确认后应缺 B，实际 code=%s", out.Code)
	}

	Reduce(s, Msg{Type: MsgConfirm, Card: "c1", Role: "b"})
	out = Reduce(s, Msg{Type: MsgCue, Card: "c1"})
	if out.Accepted || out.Code != CodeNeedZone {
		t.Fatalf("缺场务确认应被 need_zone 拒绝，实际 code=%s", out.Code)
	}

	Reduce(s, Msg{Type: MsgConfirmZone, Card: "c1"})
	out = Reduce(s, Msg{Type: MsgCue, Card: "c1", By: "舞监"})
	if !out.Accepted {
		t.Fatalf("三项齐备后口令应接受：%s", out.Reason)
	}
	c1 := s.FindCard("c1")
	if c1.Round.Status != "cue" || c1.Round.CueBy != "舞监" {
		t.Fatalf("轮次状态错误: %+v", c1.Round)
	}
	if p := s.FindProp("p-sword"); p.HolderCard != "c1" || p.Phase != "active" {
		t.Fatalf("口令后道具应被 c1 以 active 占用: %+v", p)
	}
}

func TestStopLocksChainAndResumeBumpsGeneration(t *testing.T) {
	s := SeedState()
	confirmAll(t, s, "c1")

	// 停演发生在发令之前。
	if out := Reduce(s, Msg{Type: MsgStop, By: "任何人员"}); !out.Accepted {
		t.Fatalf("停演应接受: %s", out.Reason)
	}
	if !s.Locked || s.LockEpoch != 1 {
		t.Fatalf("锁定状态错误 locked=%v epoch=%d", s.Locked, s.LockEpoch)
	}
	c1 := s.FindCard("c1")
	if c1.Round.Status != "stopped" {
		t.Fatalf("停演后当前轮应为 stopped，实际 %s", c1.Round.Status)
	}

	// 锁定期口令（即便带当前代次）被 locked 拒绝。
	out := Reduce(s, Msg{Type: MsgCue, Card: "c1", Generation: 1})
	if out.Accepted || out.Code != CodeLocked {
		t.Fatalf("锁定期口令应被 locked 拒绝，实际 code=%s accepted=%v", out.Code, out.Accepted)
	}

	// 恢复：开启第 2 代轮。
	if out := Reduce(s, Msg{Type: MsgResume, By: "舞监"}); !out.Accepted {
		t.Fatalf("恢复应接受: %s", out.Reason)
	}
	if s.Locked {
		t.Fatal("恢复后不应锁定")
	}
	c1 = s.FindCard("c1")
	if c1.Round.Generation != 2 || c1.Round.Status != "open" {
		t.Fatalf("恢复后应为第2代 open 轮，实际 gen=%d status=%s", c1.Round.Generation, c1.Round.Status)
	}

	// 旧轮次迟到确认不能解除锁/不能计入新轮。
	out = Reduce(s, Msg{Type: MsgConfirm, Card: "c1", Role: "a", Generation: 1, By: "旧搭档"})
	if out.Accepted || out.Code != CodeStaleGeneration {
		t.Fatalf("旧代迟到确认应 stale_generation 拒绝，实际 code=%s", out.Code)
	}
	if c1.Round.A.Done {
		t.Fatal("旧代确认不得写入新轮")
	}

	// 新一代重新确认后才能发令。
	confirmAll(t, s, "c1")
	if out := Reduce(s, Msg{Type: MsgCue, Card: "c1"}); !out.Accepted {
		t.Fatalf("新轮确认后口令应接受: %s", out.Reason)
	}

	// 口令已发、动作进行中再次停演：当前动作中断，排队动作位置不变。
	Reduce(s, Msg{Type: MsgStop, By: "演员"})
	c1 = s.FindCard("c1")
	if c1.Round.Status != "stopped" || c1.Round.CloseReason != "stop-lock" {
		t.Fatalf("运行中停演应中断轮次: %+v", c1.Round)
	}
	if c1.Step != 0 || len(c1.Done) != 0 {
		t.Fatalf("停演不得推进动作链 step=%d done=%d", c1.Step, len(c1.Done))
	}
}

func TestCompleteAdvancesChainAndRequiresFreshConfirm(t *testing.T) {
	s := SeedState()
	confirmAll(t, s, "c2")
	Reduce(s, Msg{Type: MsgCue, Card: "c2"})
	if out := Reduce(s, Msg{Type: MsgComplete, Card: "c2"}); !out.Accepted {
		t.Fatalf("完成应接受: %s", out.Reason)
	}
	c2 := s.FindCard("c2")
	if c2.Step != 1 || len(c2.Done) != 1 || c2.Status != "active" {
		t.Fatalf("第一动作完成后应进入第二动作: step=%d done=%d status=%s", c2.Step, len(c2.Done), c2.Status)
	}
	if c2.Round.Generation != 2 || c2.Round.A.Done || c2.Round.B.Done || c2.Round.Zone.Done {
		t.Fatalf("下一动作必须开启全新确认轮: %+v", c2.Round)
	}
	// 未重新确认不能发第二动作口令。
	if out := Reduce(s, Msg{Type: MsgCue, Card: "c2"}); out.Accepted || out.Code != CodeNeedA {
		t.Fatalf("第二动作口令应缺 A 确认，实际 code=%s", out.Code)
	}
	confirmAll(t, s, "c2")
	Reduce(s, Msg{Type: MsgCue, Card: "c2"})
	Reduce(s, Msg{Type: MsgComplete, Card: "c2"})
	if c2.Status != "finished" || c2.Round != nil || len(c2.Done) != 2 {
		t.Fatalf("整链应结束: status=%s round=%v done=%d", c2.Status, c2.Round, len(c2.Done))
	}
}

func TestReplacePartnerInvalidatesOnlyTargetCard(t *testing.T) {
	s := SeedState()

	// 卡片二整链先结束。
	for i := 0; i < 2; i++ {
		confirmAll(t, s, "c2")
		Reduce(s, Msg{Type: MsgCue, Card: "c2"})
		if out := Reduce(s, Msg{Type: MsgComplete, Card: "c2"}); !out.Accepted {
			t.Fatalf("c2 第 %d 个动作完成失败: %s", i+1, out.Reason)
		}
	}
	c2 := s.FindCard("c2")
	if c2.Status != "finished" || len(c2.Done) != 2 {
		t.Fatal("c2 应已结束")
	}
	snapshotA, snapshotB := c2.Done[0].PartnerA, c2.Done[0].PartnerB

	// 卡片一收集第 1 代确认后替换搭档 B。
	confirmAll(t, s, "c1")
	out := Reduce(s, Msg{Type: MsgReplacePartner, Card: "c1", Slot: "b", Name: "高翔", By: "舞监"})
	if !out.Accepted || out.Generation != 2 {
		t.Fatalf("替换应接受并换代: accepted=%v gen=%d reason=%s", out.Accepted, out.Generation, out.Reason)
	}
	c1 := s.FindCard("c1")
	if c1.PartnerB != "高翔" || c1.PairVersion != 2 || c1.Round.Generation != 2 {
		t.Fatalf("c1 替换状态错误: %+v", c1)
	}
	if c1.Round.A.Done || c1.Round.B.Done || c1.Round.Zone.Done {
		t.Fatal("替换后新轮确认必须全空")
	}

	// 旧搭档的迟到确认被拒。
	out = Reduce(s, Msg{Type: MsgConfirm, Card: "c1", Role: "b", Generation: 1, By: "赵崎"})
	if out.Accepted || out.Code != CodeStaleGeneration {
		t.Fatalf("旧搭档迟到确认应被拒: code=%s", out.Code)
	}

	// 卡片二完全不受影响。
	c2 = s.FindCard("c2")
	if c2.Status != "finished" || c2.PartnerB != "陈默" || c2.PairVersion != 1 {
		t.Fatalf("c2 被替换操作波及: %+v", c2)
	}
	if c2.Done[0].PartnerA != snapshotA || c2.Done[0].PartnerB != snapshotB {
		t.Fatal("c2 历史姓名快照被改写")
	}
}

func TestPropConflictAndHandoff(t *testing.T) {
	s := SeedState()

	// c1 走完整链并持有剑。
	for i := 0; i < 2; i++ {
		confirmAll(t, s, "c1")
		Reduce(s, Msg{Type: MsgCue, Card: "c1"})
		Reduce(s, Msg{Type: MsgComplete, Card: "c1"})
	}
	if p := s.FindProp("p-sword"); p.HolderCard != "c1" || p.Phase != "held" {
		t.Fatalf("c1 结束后应持有剑(held): %+v", p)
	}

	// c3 三项齐备但冲突。
	confirmAll(t, s, "c3")
	out := Reduce(s, Msg{Type: MsgCue, Card: "c3"})
	if out.Accepted || out.Code != CodePropConflict || len(out.Conflicts) != 1 {
		t.Fatalf("c3 应遇道具冲突: accepted=%v code=%s conflicts=%+v", out.Accepted, out.Code, out.Conflicts)
	}
	if out.Conflicts[0].PropID != "p-sword" || out.Conflicts[0].HolderCardID != "c1" {
		t.Fatalf("冲突详情错误: %+v", out.Conflicts[0])
	}

	// 错误交接被拒。
	out = Reduce(s, Msg{Type: MsgPropHandoff, Prop: "p-sword", From: "c2", To: "c3"})
	if out.Accepted || out.Code != CodeHandoffMismatch {
		t.Fatalf("交出方不符应拒绝: code=%s", out.Code)
	}
	// 空闲道具交接被拒。
	out = Reduce(s, Msg{Type: MsgPropHandoff, Prop: "p-cane", From: "c1", To: "c3"})
	if out.Accepted || out.Code != CodeHandoffNoOccupancy {
		t.Fatalf("空闲道具交接应拒绝: code=%s", out.Code)
	}
	// 正式交接。
	out = Reduce(s, Msg{Type: MsgPropHandoff, Prop: "p-sword", From: "c1", To: "c3"})
	if !out.Accepted {
		t.Fatalf("正式交接应接受: %s", out.Reason)
	}
	if p := s.FindProp("p-sword"); p.HolderCard != "c3" || p.Handoffs != 1 {
		t.Fatalf("交接后占用应转移 c3: %+v", p)
	}
	// c3 发令成功。
	out = Reduce(s, Msg{Type: MsgCue, Card: "c3"})
	if !out.Accepted {
		t.Fatalf("交接后 c3 应能发令: %s", out.Reason)
	}
}

func TestEngineSerializesConcurrentStopAndCue(t *testing.T) {
	for iter := 0; iter < 30; iter++ {
		e := NewEngine()
		e.Submit(Msg{Type: MsgConfirm, Card: "c1", Role: "a"})
		e.Submit(Msg{Type: MsgConfirm, Card: "c1", Role: "b"})
		e.Submit(Msg{Type: MsgConfirmZone, Card: "c1"})

		type result struct {
			kind string
			out  Outcome
		}
		ch := make(chan result, 2)
		go func() { ch <- result{"stop", e.Submit(Msg{Type: MsgStop, By: "并发停演"})} }()
		go func() { ch <- result{"cue", e.Submit(Msg{Type: MsgCue, Card: "c1"})} }()

		var stopOut, cueOut Outcome
		for i := 0; i < 2; i++ {
			r := <-ch
			if r.kind == "stop" {
				stopOut = r.out
			} else {
				cueOut = r.out
			}
		}

		snap := e.Snapshot()
		if !snap.Locked {
			t.Fatalf("iter %d: 并发批次后必须锁定", iter)
		}
		if !stopOut.Accepted {
			t.Fatalf("iter %d: 停演应被接受", iter)
		}
		c1 := snap.FindCard("c1")
		if cueOut.Accepted {
			// 口令线性化在先：停演必须已把运行轮中断。
			if c1.Round.Status != "stopped" {
				t.Fatalf("iter %d: cue 先成功后停演应中断轮次，实际 %s", iter, c1.Round.Status)
			}
		} else {
			if cueOut.Code != CodeLocked {
				t.Fatalf("iter %d: cue 后于停演应得 locked，实际 %s (%s)", iter, cueOut.Code, cueOut.Reason)
			}
		}
	}
}

func TestResetRestoresSeed(t *testing.T) {
	e := NewEngine()
	e.Submit(Msg{Type: MsgStop})
	e.Submit(Msg{Type: MsgConfirm, Card: "c1", Role: "a"})
	st := e.Reset()
	if st.Locked || st.Version != 1 {
		t.Fatalf("重置后应为初始状态 locked=%v version=%d", st.Locked, st.Version)
	}
	if c := st.FindCard("c1"); c.Round.Generation != 1 || c.Round.A.Done {
		t.Fatalf("重置后轮次应回到第1代且无确认: %+v", c.Round)
	}
}

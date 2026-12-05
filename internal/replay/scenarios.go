package replay

import (
	"fmt"

	"stagecue/internal/core"
)

// Scenarios 是“可控消息回放”的全部脚本。
//
// 三个验证主题对应任务要求的三件事：
//  1. race-stop-start：停演与开始同时到达（给出两种线性化顺序，安全结论一致）；
//  2. replace-partner：替换搭档使相关确认失效，但不影响另一组已结束动作；
//  3. prop-handoff：同一道具两组使用的占用冲突，以及道具交接如何解除冲突。
var Scenarios = []*Scenario{
	{
		ID:          "race-stop-start",
		Title:       "① 停演 × 开始（同时到达）",
		Description: "三名确认齐备后，停演与开始口令在同一逻辑时刻（At=100、同一 Batch）到达。分别按“停演先处理”和“开始先线性化”两种顺序回放，验证停演锁链、旧代确认失效、恢复后重新确认。",
		Scripts:     []*Script{raceStopFirstScript(), raceStartFirstScript()},
	},
	{
		ID:          "replace-partner",
		Title:       "② 替换搭档（确认失效 / 不波及已结束组）",
		Description: "先让卡片二《扶持·行进》整条动作链结束，再在卡片一确认到一半时替换搭档 B；验证旧轮次迟到确认被拒、新轮次重新确认后才能发令，且卡片二已结束的动作与记录原样保留。",
		Scripts:     []*Script{replacePartnerScript()},
	},
	{
		ID:          "prop-handoff",
		Title:       "③ 道具占用冲突与交接",
		Description: "卡片一完整使用并持有“青锋剑”后，卡片三确认齐备却因同一道具被占用而无法开始；错误交接被拒，正式交接把占用权转给卡片三后，卡片三才能发出口令。",
		Scripts:     []*Script{propHandoffScript()},
	},
}

func confA(at int, card, by string) core.Msg {
	return core.Msg{At: at, Type: core.MsgConfirm, Card: card, Role: "a", By: by}
}
func confB(at int, card, by string) core.Msg {
	return core.Msg{At: at, Type: core.MsgConfirm, Card: card, Role: "b", By: by}
}
func confZone(at int, card, by string) core.Msg {
	return core.Msg{At: at, Type: core.MsgConfirmZone, Card: card, By: by}
}
func cue(at int, card, by string) core.Msg {
	return core.Msg{At: at, Type: core.MsgCue, Card: card, By: by}
}

// ---------- 主题一：停演与开始同时到达 ----------

func raceBaseConfirms() []core.Msg {
	return []core.Msg{
		confA(1, "c1", "林岚（搭档A）"),
		confB(2, "c1", "赵崎（搭档B）"),
		confZone(3, "c1", "场务·老周"),
	}
}

func raceRecoveryTail() []core.Msg {
	return []core.Msg{
		{At: 110, Type: core.MsgResume, By: "舞监·沈导"},
		{At: 111, Type: core.MsgConfirm, Card: "c1", Role: "a", Generation: 1, By: "林岚（第1轮迟到确认）"},
		confA(112, "c1", "林岚（搭档A）"),
		confB(113, "c1", "赵崎（搭档B）"),
		confZone(114, "c1", "场务·老周"),
		cue(120, "c1", "舞监·沈导"),
	}
}

func raceStopFirstScript() *Script {
	msgs := append(raceBaseConfirms(),
		core.Msg{At: 100, Batch: "simul-stop-start", Type: core.MsgStop, By: "演员·韩冬", Note: "侧幕有人呼喊停演"},
		core.Msg{At: 100, Batch: "simul-stop-start", Type: core.MsgCue, Card: "c1", Generation: 1, By: "舞监·沈导"},
		core.Msg{At: 101, Type: core.MsgCue, Card: "c1", Generation: 1, By: "舞监·沈导", Note: "锁定后的重复口令"},
	)
	msgs = append(msgs, raceRecoveryTail()...)

	return &Script{
		ID:          "race-stop-first",
		Title:       "顺序 A：同批次内停演先处理（安全优先）",
		Description: "同一批次 [停演, 开始] 按脚本顺序线性化：停演先锁住，同批次开始口令即被拒绝。",
		Messages:    msgs,
		Checks: []*Check{
			{
				ID: "a-batch-is-simultaneous", Name: "两条关键消息确为同时到达",
				Desc: "停演与开始的 At 相同且属于同一 Batch。",
				Fn: func(r *Run) (bool, string) {
					s, c := r.StepAt(3).Msg, r.StepAt(4).Msg
					ok := s.Type == core.MsgStop && c.Type == core.MsgCue && s.At == c.At && s.Batch == c.Batch && s.Batch != ""
					return ok, fmt.Sprintf("stop.At=%d cue.At=%d batch=%q", s.At, c.At, s.Batch)
				},
			},
			{
				ID: "a-stop-engages-lock", Name: "停演立即锁定整链",
				Desc: "停演消息被接受，当步状态 Locked=true、LockEpoch=1。",
				Fn: func(r *Run) (bool, string) {
					st := r.StateAt(3)
					ok := r.OutcomeAt(3).Accepted && st.Locked && st.LockEpoch == 1
					return ok, fmt.Sprintf("accepted=%v locked=%v epoch=%d by=%s", r.OutcomeAt(3).Accepted, st.Locked, st.LockEpoch, r.OutcomeAt(3).Event.By)
				},
			},
			{
				ID: "a-same-batch-cue-rejected", Name: "同批次同时到达的开始口令被锁拒绝",
				Desc: "停演之后处理的同批次 cue 必须返回 locked 拒绝，不能发出。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(4)
					ok := !o.Accepted && o.Code == core.CodeLocked
					return ok, fmt.Sprintf("accepted=%v code=%s reason=%s", o.Accepted, o.Code, o.Reason)
				},
			},
			{
				ID: "a-queued-cue-blocked", Name: "锁定期内重复口令同样被拒",
				Desc: "At=101 的再次口令仍处于锁定中，返回 locked。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(5)
					ok := !o.Accepted && o.Code == core.CodeLocked && r.StateAt(5).Locked
					return ok, fmt.Sprintf("accepted=%v code=%s", o.Accepted, o.Code)
				},
			},
			{
				ID: "a-late-old-generation-rejected", Name: "恢复后第1代迟到确认不能解锁",
				Desc: "恢复开启第2代轮次后，携带 Generation=1 的旧确认返回 stale_generation。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(7)
					ok := !o.Accepted && o.Code == core.CodeStaleGeneration
					return ok, fmt.Sprintf("accepted=%v code=%s", o.Accepted, o.Code)
				},
			},
			{
				ID: "a-recovery-full-flow", Name: "恢复后新一代三项确认齐备方可发令",
				Desc: "第8-10条新确认全部接受，第11条口令接受，当前轮为第2代且状态 cue。",
				Fn: func(r *Run) (bool, string) {
					for i := 8; i <= 11; i++ {
						if !r.OutcomeAt(i).Accepted {
							return false, fmt.Sprintf("step %d 被拒：%s", i, r.OutcomeAt(i).Reason)
						}
					}
					c := r.FinalCard("c1")
					ok := !r.Final().Locked && c.Round != nil && c.Round.Generation == 2 && c.Round.Status == "cue" &&
						c.Round.A.Done && c.Round.B.Done && c.Round.Zone.Done
					return ok, fmt.Sprintf("locked=%v gen=%d status=%s confirms=%v/%v/%v", r.Final().Locked, c.Round.Generation, c.Round.Status, c.Round.A.Done, c.Round.B.Done, c.Round.Zone.Done)
				},
			},
			{
				ID: "a-chain-not-skipped", Name: "排队动作没有被越过",
				Desc: "停演/恢复只作用于当前动作 c1-a1；c1-a2 仍在排队，Done 为空。",
				Fn: func(r *Run) (bool, string) {
					c := r.FinalCard("c1")
					ok := c.Step == 0 && len(c.Done) == 0 && c.Chain[0].ID == "c1-a1" && c.Chain[1].ID == "c1-a2"
					return ok, fmt.Sprintf("step=%d done=%d current=%s queued=%s", c.Step, len(c.Done), c.Chain[0].ID, c.Chain[1].ID)
				},
			},
		},
	}
}

func raceStartFirstScript() *Script {
	msgs := append(raceBaseConfirms(),
		core.Msg{At: 100, Batch: "simul-stop-start", Type: core.MsgCue, Card: "c1", Generation: 1, By: "舞监·沈导"},
		core.Msg{At: 100, Batch: "simul-stop-start", Type: core.MsgStop, By: "演员·韩冬", Note: "侧幕有人呼喊停演"},
		core.Msg{At: 101, Type: core.MsgCue, Card: "c1", Generation: 1, By: "舞监·沈导"},
	)
	msgs = append(msgs, raceRecoveryTail()...)

	return &Script{
		ID:          "race-start-first",
		Title:       "顺序 B：同批次内开始先被线性化（停演仍立即锁链）",
		Description: "同一批次 [开始, 停演]：口令先按序发出，但停演紧随其后立即把运行中的动作中断并锁住；恢复流程与顺序 A 相同。",
		Messages:    msgs,
		Checks: []*Check{
			{
				ID: "b-cue-linearized-first", Name: "先处理的开始口令被接受",
				Desc: "脚本顺序中 cue 排在 stop 前，因此它被线性化接受（真实并发中这是可能的到达顺序）。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(3)
					return o.Accepted, fmt.Sprintf("step3 cue accepted=%v msg=%s", o.Accepted, o.Event.Message)
				},
			},
			{
				ID: "b-stop-interrupts-running", Name: "停演紧随其后中断运行动作并上锁",
				Desc: "第4步停演后状态 Locked=true，c1 第1代轮状态变为 stopped（口令已发、动作中断）。",
				Fn: func(r *Run) (bool, string) {
					st := r.StateAt(4)
					c := st.FindCard("c1")
					ok := r.OutcomeAt(4).Accepted && st.Locked && c.Round != nil && c.Round.Status == "stopped" && c.Round.CloseReason == "stop-lock"
					return ok, fmt.Sprintf("locked=%v roundStatus=%s close=%s", st.Locked, c.Round.Status, c.Round.CloseReason)
				},
			},
			{
				ID: "b-post-stop-cue-rejected", Name: "停演之后的口令一律拒绝",
				Desc: "第5步口令返回 locked。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(5)
					return !o.Accepted && o.Code == core.CodeLocked, fmt.Sprintf("code=%s", o.Code)
				},
			},
			{
				ID: "b-recovery-full-flow", Name: "恢复并重确认后流程恢复",
				Desc: "旧代确认被拒，新代三项确认后口令成功，当前为第2代 cue。",
				Fn: func(r *Run) (bool, string) {
					if r.OutcomeAt(7).Code != core.CodeStaleGeneration {
						return false, fmt.Sprintf("旧确认 code=%s", r.OutcomeAt(7).Code)
					}
					for i := 8; i <= 11; i++ {
						if !r.OutcomeAt(i).Accepted {
							return false, fmt.Sprintf("step %d 被拒：%s", i, r.OutcomeAt(i).Reason)
						}
					}
					c := r.FinalCard("c1")
					return c.Round.Generation == 2 && c.Round.Status == "cue",
						fmt.Sprintf("gen=%d status=%s", c.Round.Generation, c.Round.Status)
				},
			},
			{
				ID: "b-both-orderings-safe", Name: "两种到达顺序最终都安全",
				Desc: "批次结束后锁定成立；恢复验证结束时无锁定且停在当前动作，未跳过排队动作。",
				Fn: func(r *Run) (bool, string) {
					c := r.FinalCard("c1")
					return !r.Final().Locked && c.Step == 0 && len(c.Done) == 0 && c.Round.Status == "cue",
						fmt.Sprintf("locked=%v step=%d done=%d", r.Final().Locked, c.Step, len(c.Done))
				},
			},
		},
	}
}

// ---------- 主题二：替换搭档 ----------

func replacePartnerScript() *Script {
	msgs := []core.Msg{
		// 卡片二《扶持·行进》完整走完两条动作链（另一组已经结束的动作）
		confA(1, "c2", "周禾（搭档A）"),
		confB(2, "c2", "陈默（搭档B）"),
		confZone(3, "c2", "场务·老周"),
		cue(4, "c2", "舞监·沈导"),
		{At: 5, Type: core.MsgComplete, Card: "c2", By: "舞监·沈导"},
		confA(6, "c2", "周禾（搭档A）"),
		confB(7, "c2", "陈默（搭档B）"),
		confZone(8, "c2", "场务·老周"),
		cue(9, "c2", "舞监·沈导"),
		{At: 10, Type: core.MsgComplete, Card: "c2", By: "舞监·沈导"},

		// 卡片一在第1代轮次收集了三项确认（尚未发令）
		confA(11, "c1", "林岚（搭档A）"),
		confB(12, "c1", "赵崎（搭档B）"),
		confZone(13, "c1", "场务·老周"),

		// 替换卡片一搭档 B：赵崎 → 高翔
		{At: 14, Type: core.MsgReplacePartner, Card: "c1", Slot: "b", Name: "高翔", By: "舞监·沈导"},

		// 旧轮次的迟到确认（赵崎 / 旧场务确认的代次仍是 1）
		core.Msg{At: 15, Type: core.MsgConfirm, Card: "c1", Role: "b", Generation: 1, By: "赵崎（已替换的旧搭档）"},
		core.Msg{At: 16, Type: core.MsgConfirmZone, Card: "c1", Generation: 1, By: "场务·老周（旧轮迟到）"},

		// 新轮次（第2代）重新取得三项确认
		confA(17, "c1", "林岚（搭档A）"),
		confB(18, "c1", "高翔（新搭档B）"),
		confZone(19, "c1", "场务·老周"),
		cue(20, "c1", "舞监·沈导"),
	}

	return &Script{
		ID:          "replace-c1-after-c2-finished",
		Title:       "卡片二整链结束后，替换卡片一搭档",
		Description: "验证替换只作废本卡片确认轮；另一组已结束动作及其姓名快照不受影响。",
		Messages:    msgs,
		Checks: []*Check{
			{
				ID: "rp-c2-chain-finished", Name: "卡片二两条动作均已结束",
				Desc: "第4/9步口令与第5/10步完成均被接受，最终 c2 为 finished、Done=2。",
				Fn: func(r *Run) (bool, string) {
					for _, i := range []int{3, 4, 8, 9} {
						if !r.OutcomeAt(i).Accepted {
							return false, fmt.Sprintf("c2 流程第%d步被拒：%s", i, r.OutcomeAt(i).Reason)
						}
					}
					c2 := r.FinalCard("c2")
					ok := c2.Status == "finished" && c2.Step == 2 && len(c2.Done) == 2 &&
						c2.Done[0].ActionID == "c2-a1" && c2.Done[1].ActionID == "c2-a2"
					return ok, fmt.Sprintf("status=%s step=%d done=%d", c2.Status, c2.Step, len(c2.Done))
				},
			},
			{
				ID: "rp-c2-snapshot-intact", Name: "卡片二历史记录保留原搭档姓名",
				Desc: "Done 记录是完成时的姓名快照，卡片二当前搭档仍为周禾/陈默、PairVersion 未变。",
				Fn: func(r *Run) (bool, string) {
					c2 := r.FinalCard("c2")
					ok := c2.PartnerA == "周禾" && c2.PartnerB == "陈默" && c2.PairVersion == 1 &&
						c2.Done[0].PartnerA == "周禾" && c2.Done[0].PartnerB == "陈默" &&
						c2.Done[1].PartnerB == "陈默"
					return ok, fmt.Sprintf("current=%s/%s pairVersion=%d snapshot0=%s/%s", c2.PartnerA, c2.PartnerB, c2.PairVersion, c2.Done[0].PartnerA, c2.Done[0].PartnerB)
				},
			},
			{
				ID: "rp-replace-bumps-generation", Name: "替换搭档使卡片一确认轮换代",
				Desc: "第13步（索引）替换被接受，c1 搭档B变为高翔、PairVersion=2、新轮为第2代且确认全空。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(13)
					st := r.StateAt(13)
					c1 := st.FindCard("c1")
					ok := o.Accepted && o.Generation == 2 && c1.PartnerB == "高翔" && c1.PairVersion == 2 &&
						c1.Round.Generation == 2 && !c1.Round.A.Done && !c1.Round.B.Done && !c1.Round.Zone.Done
					return ok, fmt.Sprintf("accepted=%v gen=%d partnerB=%s pairVersion=%d roundGen=%d confirms=%v/%v/%v",
						o.Accepted, o.Generation, c1.PartnerB, c1.PairVersion, c1.Round.Generation, c1.Round.A.Done, c1.Round.B.Done, c1.Round.Zone.Done)
				},
			},
			{
				ID: "rp-old-late-confirms-rejected", Name: "旧轮次迟到确认（赵崎/旧代场务）被拒",
				Desc: "第14、15条携带 Generation=1 的确认均返回 stale_generation。",
				Fn: func(r *Run) (bool, string) {
					o14, o15 := r.OutcomeAt(14), r.OutcomeAt(15)
					ok := !o14.Accepted && o14.Code == core.CodeStaleGeneration &&
						!o15.Accepted && o15.Code == core.CodeStaleGeneration
					return ok, fmt.Sprintf("step14=%s step15=%s", o14.Code, o15.Code)
				},
			},
			{
				ID: "rp-new-round-cue-accepted", Name: "新组合重新确认后口令成功",
				Desc: "第16-18条新确认接受，第19条口令接受，最终 c1 第2代轮 cue，B 确认为高翔。",
				Fn: func(r *Run) (bool, string) {
					for i := 16; i <= 19; i++ {
						if !r.OutcomeAt(i).Accepted {
							return false, fmt.Sprintf("step %d 被拒：%s", i, r.OutcomeAt(i).Reason)
						}
					}
					c1 := r.FinalCard("c1")
					ok := c1.Round.Generation == 2 && c1.Round.Status == "cue" && c1.Round.B.By == "高翔（新搭档B）"
					return ok, fmt.Sprintf("gen=%d status=%s bBy=%q", c1.Round.Generation, c1.Round.Status, c1.Round.B.By)
				},
			},
			{
				ID: "rp-no-cross-group-effect", Name: "替换动作之后的消息全部只作用于卡片一",
				Desc: "索引10之后的消息 Card 均为 c1；替换当步状态中 c2 仍为 finished/Done=2。",
				Fn: func(r *Run) (bool, string) {
					for i := 10; i < len(r.script.Messages); i++ {
						if r.script.Messages[i].Card != "c1" {
							return false, fmt.Sprintf("step %d 目标为 %s", i, r.script.Messages[i].Card)
						}
					}
					c2 := r.CardAt(13, "c2")
					return c2.Status == "finished" && len(c2.Done) == 2,
						fmt.Sprintf("replace-step c2 status=%s done=%d", c2.Status, len(c2.Done))
				},
			},
		},
	}
}

// ---------- 主题三：道具冲突与交接 ----------

func propHandoffScript() *Script {
	msgs := []core.Msg{
		// 卡片一完整走完两条动作（剑始终在 c1 组内，结束后为 held 持有）
		confA(1, "c1", "林岚（搭档A）"),
		confB(2, "c1", "赵崎（搭档B）"),
		confZone(3, "c1", "场务·老周"),
		cue(4, "c1", "舞监·沈导"),
		{At: 5, Type: core.MsgComplete, Card: "c1", By: "舞监·沈导"},
		confA(6, "c1", "林岚（搭档A）"),
		confB(7, "c1", "赵崎（搭档B）"),
		confZone(8, "c1", "场务·老周"),
		cue(9, "c1", "舞监·沈导"),
		{At: 10, Type: core.MsgComplete, Card: "c1", By: "舞监·沈导"},

		// 卡片三三项确认齐备，两次尝试发令都撞上剑的占用冲突
		confA(11, "c3", "苏晚（搭档A）"),
		confB(12, "c3", "韩冬（搭档B）"),
		confZone(13, "c3", "场务·老周"),
		cue(14, "c3", "舞监·沈导"),
		cue(15, "c3", "舞监·沈导"),

		// 两次无效交接：交出方不符 / 道具本就空闲
		{At: 16, Type: core.MsgPropHandoff, Prop: "p-sword", From: "c2", To: "c3", By: "场务·老周"},
		{At: 17, Type: core.MsgPropHandoff, Prop: "p-cane", From: "c1", To: "c3", By: "场务·老周"},

		// 正式交接：剑 c1 → c3
		{At: 18, Type: core.MsgPropHandoff, Prop: "p-sword", From: "c1", To: "c3", By: "场务·老周"},

		// 冲突解除，卡片三发令成功
		cue(19, "c3", "舞监·沈导"),
	}

	return &Script{
		ID:          "handoff-sword-c1-to-c3",
		Title:       "青锋剑：卡片一占用 → 冲突 → 交接 → 卡片三开始",
		Description: "同一道具被两组需要时，屏幕必须明确指出占用方；交接是占用权的显式转移。",
		Messages:    msgs,
		Checks: []*Check{
			{
				ID: "ho-c1-acquires-on-cue", Name: "卡片一发令时取得剑的占用",
				Desc: "第3步（索引）口令接受后 p-sword.HolderCard=c1、Phase=active。",
				Fn: func(r *Run) (bool, string) {
					p := r.StateAt(3).FindProp("p-sword")
					ok := r.OutcomeAt(3).Accepted && p != nil && p.HolderCard == "c1" && p.Phase == "active"
					return ok, fmt.Sprintf("accepted=%v holder=%s phase=%s", r.OutcomeAt(3).Accepted, p.HolderCard, p.Phase)
				},
			},
			{
				ID: "ho-c1-finishes-holds-prop", Name: "卡片一结束后剑转为组内持有",
				Desc: "两次完成后 c1 整链 finished，剑仍登记在 c1 名下且 Phase=held（不会自动漂给他人）。",
				Fn: func(r *Run) (bool, string) {
					st := r.StateAt(9)
					c1 := st.FindCard("c1")
					p := st.FindProp("p-sword")
					ok := c1.Status == "finished" && len(c1.Done) == 2 && p.HolderCard == "c1" && p.Phase == "held"
					return ok, fmt.Sprintf("c1=%s done=%d swordHolder=%s phase=%s", c1.Status, len(c1.Done), p.HolderCard, p.Phase)
				},
			},
			{
				ID: "ho-conflict-blocks-c3", Name: "卡片三发令被道具冲突拒绝并给出占用方",
				Desc: "第13步 cue 返回 prop_conflict，冲突详情指向 p-sword 与 c1；卡片派生 blockers 同步包含该原因。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(13)
					c3 := r.CardAt(13, "c3")
					hasBlocker := false
					for _, b := range c3.Blockers {
						if b.Code == core.CodePropConflict {
							hasBlocker = true
						}
					}
					ok := !o.Accepted && o.Code == core.CodePropConflict && len(o.Conflicts) == 1 &&
						o.Conflicts[0].PropID == "p-sword" && o.Conflicts[0].HolderCardID == "c1" && hasBlocker
					return ok, fmt.Sprintf("code=%s conflicts=%d blockerShown=%v reason=%s", o.Code, len(o.Conflicts), hasBlocker, o.Reason)
				},
			},
			{
				ID: "ho-conflict-persists", Name: "冲突未解除前重复发令仍被拒绝",
				Desc: "第14步再次 cue 仍是 prop_conflict。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(14)
					return !o.Accepted && o.Code == core.CodePropConflict, fmt.Sprintf("code=%s", o.Code)
				},
			},
			{
				ID: "ho-wrong-handoff-rejected", Name: "交出方与实际占用方不符的交接被拒",
				Desc: "第15步登记 c2→c3 交接剑，返回 handoff_holder_mismatch，剑仍归 c1。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(15)
					p := r.StateAt(15).FindProp("p-sword")
					ok := !o.Accepted && o.Code == core.CodeHandoffMismatch && p.HolderCard == "c1"
					return ok, fmt.Sprintf("code=%s holderAfter=%s", o.Code, p.HolderCard)
				},
			},
			{
				ID: "ho-free-prop-handoff-rejected", Name: "对空闲道具的交接被拒",
				Desc: "第16步交接未被占用的 p-cane，返回 handoff_no_occupancy。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(16)
					return !o.Accepted && o.Code == core.CodeHandoffNoOccupancy, fmt.Sprintf("code=%s", o.Code)
				},
			},
			{
				ID: "ho-valid-handoff-transfers", Name: "正式交接把剑的占用权转给卡片三",
				Desc: "第17步 c1→c3 交接接受；交接当步剑 HolderCard=c3、Phase=held、Handoffs=1（随后 c3 发令才转为 active）。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(17)
					pAtHandover := r.StateAt(17).FindProp("p-sword")
					pFinal := r.Final().FindProp("p-sword")
					ok := o.Accepted && pAtHandover.HolderCard == "c3" && pAtHandover.Phase == "held" &&
						pAtHandover.Handoffs == 1 && pFinal.HolderCard == "c3"
					return ok, fmt.Sprintf("accepted=%v atHandover holder=%s phase=%s handoffs=%d; final holder=%s phase=%s",
						o.Accepted, pAtHandover.HolderCard, pAtHandover.Phase, pAtHandover.Handoffs, pFinal.HolderCard, pFinal.Phase)
				},
			},
			{
				ID: "ho-c3-starts-after-handoff", Name: "交接后卡片三口令成功",
				Desc: "第18步 cue 接受，c3 当前轮状态 cue，且其 blockers 中不再有道具冲突。",
				Fn: func(r *Run) (bool, string) {
					o := r.OutcomeAt(18)
					c3 := r.FinalCard("c3")
					conflict := false
					for _, b := range c3.Blockers {
						if b.Code == core.CodePropConflict {
							conflict = true
						}
					}
					ok := o.Accepted && c3.Round != nil && c3.Round.Status == "cue" && !conflict
					return ok, fmt.Sprintf("accepted=%v status=%s conflictRemaining=%v", o.Accepted, c3.Round.Status, conflict)
				},
			},
		},
	}
}

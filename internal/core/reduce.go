package core

import (
	"fmt"
	"strings"
)

// Reduce 是唯一的状态转移入口：把一条消息应用到状态上，返回处理结果。
// 它不做加锁（由 Engine 或回放运行器负责串行化），也不调用时钟/网络，
// 因而同一段消息脚本的回放结果是确定的。
func Reduce(s *State, m Msg) Outcome {
	// 重置是整状态替换，单独处理。
	if m.Type == MsgReset {
		fresh := SeedState()
		*s = *fresh
		ev := Event{
			Seq: len(s.Log) + 1, Type: MsgReset, Accepted: true,
			Message: "排练状态已重置为初始的三张排练卡片", By: m.By,
		}
		s.Log = append(s.Log, ev)
		s.Version++
		RefreshViews(s)
		return Outcome{Accepted: true, Event: ev}
	}

	tick := m.At
	if tick <= 0 {
		s.Clock++
		tick = s.Clock
	} else if tick > s.Clock {
		s.Clock = tick
	}

	ev := Event{
		Seq:        len(s.Log) + 1,
		Tick:       tick,
		Time:       m.Time,
		Type:       m.Type,
		Card:       m.Card,
		Generation: m.Generation,
		Role:       m.Role,
		By:         m.By,
	}

	var out Outcome
	switch m.Type {
	case MsgStop:
		out = applyStop(s, m, ev)
	case MsgResume:
		out = applyResume(s, m, ev)
	case MsgConfirm, MsgConfirmZone:
		out = applyConfirm(s, m, ev)
	case MsgCue:
		out = applyCue(s, m, ev)
	case MsgComplete:
		out = applyComplete(s, m, ev)
	case MsgReplacePartner:
		out = applyReplace(s, m, ev)
	case MsgPropHandoff:
		out = applyHandoff(s, m, ev)
	default:
		out = rejected(ev, CodeUnknownType, "未知消息类型："+m.Type)
	}

	s.Log = append(s.Log, out.Event)
	s.Version++
	RefreshViews(s)
	return out
}

func accepted(ev Event, message string) Outcome {
	ev.Accepted = true
	ev.Message = message
	return Outcome{Accepted: true, Event: ev}
}

func rejected(ev Event, code, reason string) Outcome {
	ev.Accepted = false
	ev.Code = code
	ev.Reason = reason
	return Outcome{Accepted: false, Code: code, Reason: reason, Event: ev}
}

func rejectWithBlockers(ev Event, code, reason string, bs []Blocker) Outcome {
	ev.Accepted = false
	ev.Code = code
	ev.Reason = reason
	var confs []Conflict
	for _, b := range bs {
		confs = append(confs, b.Conflicts...)
	}
	ev.Conflicts = confs
	return Outcome{
		Accepted:  false,
		Code:      code,
		Reason:    reason,
		Event:     ev,
		Blockers:  bs,
		Conflicts: confs,
	}
}

func noteSuffix(note string) string {
	if strings.TrimSpace(note) == "" {
		return ""
	}
	return "；事由：" + note
}

func roleLabel(role string, c *Card) string {
	switch role {
	case "a":
		return "搭档 A（" + c.PartnerA + "）"
	case "b":
		return "搭档 B（" + c.PartnerB + "）"
	default:
		return "场务"
	}
}

func holderDesc(s *State, p *Prop) string {
	if h := s.FindCard(p.HolderCard); h != nil {
		phase := "动作进行中"
		if p.Phase == "held" {
			phase = "动作结束后持有待交接"
		}
		return fmt.Sprintf("%s《%s》（搭档 %s，%s）", h.Tag, h.Title, h.PartnersText(), phase)
	}
	return p.HolderCard
}

// ---------- stop / resume ----------

func applyStop(s *State, m Msg, ev Event) Outcome {
	by := strings.TrimSpace(m.By)
	if by == "" {
		by = "现场人员（未署名）"
	}
	ev.By = by

	if s.Locked {
		msg := fmt.Sprintf("停演信号（%s）再次到达：排练已处于第 %d 次锁定，整条动作链保持锁住，排队动作不能继续。", by, s.LockEpoch)
		return accepted(ev, msg)
	}

	s.Locked = true
	s.LockEpoch++
	s.Lock = &LockInfo{Epoch: s.LockEpoch, By: by, Note: m.Note, Tick: ev.Tick, Time: m.Time}

	var affected []string
	for _, c := range s.Cards {
		if c.Status != activeStatus || c.Round == nil {
			continue
		}
		if c.Round.Status == "open" || c.Round.Status == "cue" {
			what := c.Tag + "《" + c.Title + "》"
			if c.Round.Status == "cue" {
				what += "（开始口令已发出，当前动作被中断）"
				c.Round.Status = "stopped"
			} else {
				what += "（本轮确认作废）"
				c.Round.Status = "stopped"
			}
			c.Round.CloseReason = "stop-lock"
			affected = append(affected, what)
		}
	}

	msg := fmt.Sprintf("停演：%s%s 按下停演，第 %d 次锁定立即生效——整段动作链锁住，已排队但尚未开始的动作不能继续；受影响：%s",
		by, noteSuffix(m.Note), s.LockEpoch, strings.Join(affected, "；"))
	return accepted(ev, msg)
}

func applyResume(s *State, m Msg, ev Event) Outcome {
	if !s.Locked {
		return rejected(ev, CodeNotLocked, "当前没有停演锁定，无需恢复排练。")
	}
	by := strings.TrimSpace(m.By)
	if by == "" {
		by = "舞监"
	}
	ev.By = by
	epoch := s.LockEpoch

	s.Locked = false
	s.Lock = nil

	var reopened []string
	for _, c := range s.Cards {
		if c.Status != activeStatus || c.Step >= len(c.Chain) {
			continue
		}
		prevGen := 0
		if c.Round != nil {
			prevGen = c.Round.Generation
			c.Round.Status = "superseded"
			c.Round.CloseReason = "resume-new-round"
		}
		ng := prevGen + 1
		if prevGen == 0 {
			ng = 1
		}
		a := c.CurrentAction()
		openRound(s, c, ng, a.ID)
		reopened = append(reopened, fmt.Sprintf("%s《%s》当前动作「%s」→ 第 %d 代确认轮", c.Tag, c.Title, a.Title, ng))
	}

	msg := fmt.Sprintf("恢复排练：%s 解除第 %d 次停演锁定；所有在练卡片的当前动作均已开启新一代确认轮，必须重新取得两名搭档与场务的确认，旧轮次迟到确认一律无效。%s",
		by, epoch, strings.Join(reopened, "；"))
	out := accepted(ev, msg)
	return out
}

// ---------- confirm ----------

func applyConfirm(s *State, m Msg, ev Event) Outcome {
	role := m.Role
	if m.Type == MsgConfirmZone {
		role = "zone"
	}
	if role != "a" && role != "b" && role != "zone" {
		return rejected(ev, "invalid_role", "确认消息的 role 必须是 a、b 或 zone。")
	}

	c := s.FindCard(m.Card)
	if c == nil {
		return rejected(ev, CodeUnknownCard, "找不到卡片："+m.Card)
	}
	ev.Card = c.ID
	ev.Role = role

	if s.Locked {
		return rejected(ev, CodeLocked, "停演锁定中，确认不能生效；请在恢复排练后的新一轮重新确认。")
	}
	if c.Status == "finished" || c.Round == nil {
		return rejected(ev, CodeNoRound, c.Tag+"《"+c.Title+"》的动作链已全部结束，没有待确认的轮次。")
	}

	r := c.Round
	if m.Generation != 0 && m.Generation != r.Generation {
		return rejected(ev, CodeStaleGeneration, fmt.Sprintf(
			"旧轮次迟到的确认不能解除锁定：该确认属于第 %d 代（动作 %s），当前需要的是第 %d 代确认轮。",
			m.Generation, r.ActionID, r.Generation))
	}
	if r.PairVersion != c.PairVersion {
		return rejected(ev, CodePairChanged, "搭档已替换，本轮确认属于旧组合，已失效。")
	}

	who := strings.TrimSpace(m.By)
	switch role {
	case "a":
		if who == "" {
			who = "搭档A·" + c.PartnerA
		}
		r.A = Confirm{Done: true, By: who, Tick: ev.Tick, Time: m.Time}
	case "b":
		if who == "" {
			who = "搭档B·" + c.PartnerB
		}
		r.B = Confirm{Done: true, By: who, Tick: ev.Tick, Time: m.Time}
	case "zone":
		if who == "" {
			who = "场务·区域负责人"
		}
		r.Zone = Confirm{Done: true, By: who, Tick: ev.Tick, Time: m.Time}
	}

	ev.By = who
	ev.Generation = r.Generation
	msg := fmt.Sprintf("%s 确认就绪（%s）：%s《%s》第 %d 代轮次", roleLabel(role, c), who, c.Tag, c.Title, r.Generation)
	out := accepted(ev, msg)
	out.Generation = r.Generation
	return out
}

// ---------- cue ----------

func applyCue(s *State, m Msg, ev Event) Outcome {
	c := s.FindCard(m.Card)
	if c == nil {
		return rejected(ev, CodeUnknownCard, "找不到卡片："+m.Card)
	}
	ev.Card = c.ID

	// 停演具有最高优先级：锁定中任何开始口令都不得发出。
	if s.Locked {
		bs := CueBlockers(s, c)
		return rejectWithBlockers(ev, CodeLocked,
			"停演锁定中，开始口令被拒绝：整段动作链仍处于锁住状态，恢复并重新确认前不能开始。", bs)
	}
	if c.Status == "finished" || c.Round == nil {
		return rejected(ev, CodeFinished, c.Tag+"《"+c.Title+"》动作链已全部结束，不能再发口令。")
	}

	r := c.Round
	if m.Generation != 0 && m.Generation != r.Generation {
		return rejected(ev, CodeStaleGeneration, fmt.Sprintf(
			"开始口令针对旧轮次第 %d 代，当前为第 %d 代；请按当前轮重新确认后再发口令。",
			m.Generation, r.Generation))
	}

	bs := CueBlockers(s, c)
	if len(bs) > 0 {
		return rejectWithBlockers(ev, bs[0].Code, "开始口令被拒绝："+bs[0].Text, bs)
	}

	// 全部门控通过：发出口令并占用本卡片所需道具。
	r.Status = "cue"
	r.CueBy = strings.TrimSpace(m.By)
	if r.CueBy == "" {
		r.CueBy = "舞监"
	}
	r.CueTick = ev.Tick
	r.CueTime = m.Time

	for _, pid := range c.PropIDs {
		p := s.FindProp(pid)
		if p == nil {
			return rejected(ev, CodeUnknownProp, "卡片引用了不存在的道具："+pid)
		}
		if p.HolderCard == "" || p.HolderCard == c.ID {
			p.HolderCard = c.ID
			p.HolderGeneration = r.Generation
			p.Phase = "active"
		}
	}

	a := c.CurrentAction()
	ev.By = r.CueBy
	ev.Generation = r.Generation
	msg := fmt.Sprintf("开始口令已发出（%s）：%s《%s》当前动作「%s」——可以开始接触动作。", r.CueBy, c.Tag, c.Title, a.Title)
	out := accepted(ev, msg)
	out.Generation = r.Generation
	return out
}

// ---------- complete ----------

func applyComplete(s *State, m Msg, ev Event) Outcome {
	c := s.FindCard(m.Card)
	if c == nil {
		return rejected(ev, CodeUnknownCard, "找不到卡片："+m.Card)
	}
	ev.Card = c.ID

	if s.Locked {
		return rejected(ev, CodeLocked, "停演锁定中，当前动作已中断，不能标记完成或推进动作链。")
	}
	if c.Round == nil || c.Round.Status != "cue" {
		return rejected(ev, CodeNotRunning, "当前动作尚未发出开始口令，不能标记完成。")
	}

	r := c.Round
	a := c.CurrentAction()
	rec := DoneAction{
		ActionID:      a.ID,
		Title:         a.Title,
		Generation:    r.Generation,
		PartnerA:      c.PartnerA,
		PartnerB:      c.PartnerB,
		ZoneName:      s.ZoneName(c),
		CueBy:         r.CueBy,
		CompletedTick: ev.Tick,
		CompletedTime: m.Time,
	}
	c.Done = append(c.Done, rec)

	// 动作结束后道具不自动释放给他人：转为“组内持有（held）”，
	// 必须通过显式交接或归还才会改变占用，便于表达道具交接场景。
	for _, pid := range c.PropIDs {
		if p := s.FindProp(pid); p != nil && p.HolderCard == c.ID {
			p.Phase = "held"
		}
	}

	c.Step++
	if c.Step >= len(c.Chain) {
		c.Status = "finished"
		c.Round = nil
		msg := fmt.Sprintf("%s《%s》动作「%s」完成，整条动作链结束；所用道具转为该组持有，等待交接或归还。",
			c.Tag, c.Title, a.Title)
		ev.Generation = r.Generation
		return accepted(ev, msg)
	}

	ng := r.Generation + 1
	next := c.Chain[c.Step]
	openRound(s, c, ng, next.ID)
	msg := fmt.Sprintf("%s《%s》动作「%s」完成；排队中的下一动作「%s」成为当前动作，已开启第 %d 代确认轮，需重新取得三人确认。",
		c.Tag, c.Title, a.Title, next.Title, ng)
	ev.Generation = ng
	out := accepted(ev, msg)
	out.Generation = ng
	return out
}

// ---------- replace partner ----------

func applyReplace(s *State, m Msg, ev Event) Outcome {
	c := s.FindCard(m.Card)
	if c == nil {
		return rejected(ev, CodeUnknownCard, "找不到卡片："+m.Card)
	}
	ev.Card = c.ID

	slot := m.Slot
	if slot != "a" && slot != "b" {
		return rejected(ev, CodeInvalidSlot, "替换搭档必须指定 slot=a（搭档A）或 slot=b（搭档B）。")
	}
	name := strings.TrimSpace(m.Name)
	if name == "" {
		return rejected(ev, CodeEmptyName, "新搭档姓名不能为空。")
	}

	old := c.PartnerA
	slotText := "搭档 A"
	if slot == "b" {
		old = c.PartnerB
		slotText = "搭档 B"
	}
	ev.By = strings.TrimSpace(m.By)

	if name == old {
		msg := fmt.Sprintf("%s《%s》的%s仍为「%s」，人选未变化，确认轮保持有效。", c.Tag, c.Title, slotText, name)
		return accepted(ev, msg)
	}

	// 替换只影响本卡片：版本号 +1，并立即作废当前轮、开启新一代。
	c.PairVersion++
	if slot == "a" {
		c.PartnerA = name
	} else {
		c.PartnerB = name
	}

	if c.Status == activeStatus && c.Round != nil {
		oldGen := c.Round.Generation
		c.Round.Status = "superseded"
		c.Round.CloseReason = "partner-replaced"
		newGen := oldGen + 1
		a := c.CurrentAction()
		openRound(s, c, newGen, a.ID)
		msg := fmt.Sprintf("替换搭档：%s《%s》%s由「%s」换为「%s」；该卡片第 %d 代确认（含已收集的就绪确认与迟到确认）全部失效，已为当前动作「%s」开启第 %d 代新确认轮。其他卡片的已结束动作不受影响。",
			c.Tag, c.Title, slotText, old, name, oldGen, a.Title, newGen)
		ev.Generation = newGen
		out := accepted(ev, msg)
		out.Generation = newGen
		return out
	}

	msg := fmt.Sprintf("替换搭档：%s《%s》%s由「%s」换为「%s」；该卡片动作链已结束，历史动作记录中的搭档姓名作为快照保留，不受影响。",
		c.Tag, c.Title, slotText, old, name)
	return accepted(ev, msg)
}

// ---------- prop handoff ----------

func applyHandoff(s *State, m Msg, ev Event) Outcome {
	p := s.FindProp(m.Prop)
	if p == nil {
		return rejected(ev, CodeUnknownProp, "找不到道具："+m.Prop)
	}
	from := s.FindCard(m.From)
	to := s.FindCard(m.To)
	if from == nil || to == nil {
		return rejected(ev, CodeUnknownCard, "交接双方必须是已存在的排练卡片。")
	}

	if m.From == m.To {
		return rejected(ev, CodeHandoffSameCard, "道具交接的交出方与接收方不能是同一张卡片。")
	}
	if p.HolderCard == "" {
		return rejected(ev, CodeHandoffNoOccupancy,
			fmt.Sprintf("道具「%s」当前未被任何组占用（空闲），无需登记交接；接收方发口令时会自动占用。", p.Name))
	}
	if p.HolderCard != m.From {
		return rejected(ev, CodeHandoffMismatch,
			fmt.Sprintf("道具「%s」当前由 %s 占用，不是交出方 %s《%s》；交接登记被拒绝，占用冲突仍需按实际持有方处理。",
				p.Name, holderDesc(s, p), from.Tag, from.Title))
	}

	p.HolderCard = to.ID
	p.Phase = "held"
	p.Handoffs++
	msg := fmt.Sprintf("道具交接：「%s」已由 %s《%s》（搭档 %s）交给 %s《%s》（搭档 %s）；占用权转移到接收组，接收方在其余确认齐备后即可发口令。",
		p.Name, from.Tag, from.Title, from.PartnersText(), to.Tag, to.Title, to.PartnersText())
	return accepted(ev, msg)
}

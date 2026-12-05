package core

import "encoding/json"

// openRound 为卡片当前动作开启新一代确认轮。
func openRound(s *State, c *Card, generation int, actionID string) *Round {
	r := &Round{
		Generation:  generation,
		ActionID:    actionID,
		PairVersion: c.PairVersion,
		Status:      "open",
	}
	c.Round = r
	return r
}

// CueBlockers 返回阻止该卡片发出开始口令的全部原因（按优先级排列）。
// 页面与回放断言共用这一份判定，避免前端另写一套规则。
func CueBlockers(s *State, c *Card) []Blocker {
	var bs []Blocker

	if s.Locked {
		bs = append(bs, Blocker{
			Code: CodeLocked,
			Text: "停演锁定中：整段动作链已立即锁住，排队动作也不能继续；请先恢复排练并重新完成本轮三项确认。",
		})
	}

	if c.Status == "finished" || c.Round == nil {
		bs = append(bs, Blocker{
			Code: CodeFinished,
			Text: "这张卡片的动作链已经全部结束，没有待开始的动作。",
		})
		return bs
	}

	r := c.Round
	if r.PairVersion != c.PairVersion {
		bs = append(bs, Blocker{
			Code: CodePairChanged,
			Text: "搭档已替换，当前确认轮属于旧搭档组合，已失效；系统应已开启新一轮，请重新确认。",
		})
	}

	if !r.A.Done {
		bs = append(bs, Blocker{
			Code: CodeNeedA,
			Text: "搭档 A（" + c.PartnerA + "）尚未确认就绪。",
		})
	}
	if !r.B.Done {
		bs = append(bs, Blocker{
			Code: CodeNeedB,
			Text: "搭档 B（" + c.PartnerB + "）尚未确认就绪。",
		})
	}
	if !r.Zone.Done {
		bs = append(bs, Blocker{
			Code: CodeNeedZone,
			Text: "场务尚未确认安全区「" + s.ZoneName(c) + "」已清空。",
		})
	}

	var conflicts []Conflict
	for _, pid := range c.PropIDs {
		p := s.FindProp(pid)
		if p == nil {
			conflicts = append(conflicts, Conflict{PropID: pid, PropName: pid})
			continue
		}
		if p.HolderCard != "" && p.HolderCard != c.ID {
			h := s.FindCard(p.HolderCard)
			conf := Conflict{
				PropID:       p.ID,
				PropName:     p.Name,
				HolderCardID: p.HolderCard,
				Phase:        p.Phase,
			}
			if h != nil {
				conf.HolderCardTitle = h.Tag + "《" + h.Title + "》"
				conf.HolderPartners = h.PartnersText()
			}
			conflicts = append(conflicts, conf)
		}
	}
	if len(conflicts) > 0 {
		text := "道具占用冲突："
		for i, cf := range conflicts {
			if i > 0 {
				text += "；"
			}
			text += "「" + cf.PropName + "」正被 " + cf.HolderCardTitle +
				"（搭档 " + cf.HolderPartners + "）占用"
			if cf.Phase == "active" {
				text += "，该组动作正在进行"
			} else {
				text += "，该组动作结束后尚未交接"
			}
		}
		text += "。请先完成道具交接，当前不能开始。"
		bs = append(bs, Blocker{Code: CodePropConflict, Text: text, Conflicts: conflicts})
	}

	return bs
}

// RefreshViews 把派生的 canCue/blockers 写到卡片上，供 JSON 直接渲染。
func RefreshViews(s *State) {
	for _, c := range s.Cards {
		bs := CueBlockers(s, c)
		c.Blockers = bs
		c.CanCue = len(bs) == 0
	}
}

// CloneState 通过 JSON 往返复制状态，供回放步进保存每一步快照。
func CloneState(s *State) *State {
	b, err := json.Marshal(s)
	if err != nil {
		panic(err)
	}
	var out State
	if err := json.Unmarshal(b, &out); err != nil {
		panic(err)
	}
	return &out
}

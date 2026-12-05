package core

// NewState 用给定的安全区、道具和卡片构造会话，并为每张在练卡片
// 开启第 1 代确认轮。回放测试与外部材料适配可以直接构造自定义状态。
func NewState(zones []*Zone, props []*Prop, cards []*Card) *State {
	s := &State{
		Version: 1,
		Zones:   zones,
		Props:   props,
		Cards:   cards,
		Log: []Event{
			{Seq: 1, Type: "session_seeded", Accepted: true, Message: "排练会话已建立"},
		},
	}
	for _, c := range s.Cards {
		if c.Status == "" {
			c.Status = activeStatus
		}
		if c.Status == activeStatus && c.Round == nil && c.Step >= 0 && c.Step < len(c.Chain) {
			openRound(s, c, 1, c.Chain[c.Step].ID)
		}
	}
	RefreshViews(s)
	return s
}

// SeedState 返回包含三段排练卡片的初始会话状态。
//
// 三张卡片刻意共享道具“青锋剑”（p-sword）：
//   - 卡片一《托举·转身》用剑完成剑舞托举；
//   - 卡片三《披风·剑交接旋转》同样需要这把剑。
//
// 因此卡片一先发出口令占用剑后，卡片三会出现明确的道具占用冲突，
// 直到通过“道具交接”把占用权转移给卡片三。
func SeedState() *State {
	zones := []*Zone{
		{ID: "z-a", Name: "A区 · 舞台左前软垫区", Detail: "铺双层防撞软垫，半径 2.5 米内无道具"},
		{ID: "z-b", Name: "B区 · 舞台中线防滑带", Detail: "防滑地胶，两侧各留 1 米扶位空间"},
		{ID: "z-c", Name: "C区 · 舞台右后圆弧区", Detail: "圆弧标记内清空，后方无景片"},
	}
	props := []*Prop{
		{ID: "p-sword", Name: "青锋剑（训练钝剑）"},
		{ID: "p-cane", Name: "红木手杖"},
		{ID: "p-cloak", Name: "星纹披风"},
	}
	cards := []*Card{
		{
			ID: "c1", Index: 1, Tag: "卡片一", Title: "托举·转身",
			Description: "搭档接触动作：握腕托举至肩高，轻落后借势转身收剑。必须在 A 区软垫完成。",
			PartnerA:    "林岚", PartnerB: "赵崎", PairVersion: 1,
			ZoneID: "z-a", PropIDs: []string{"p-sword"},
			Chain: []Action{
				{ID: "c1-a1", Title: "起势 · 握腕托举", Detail: "赵崎双手握林岚腕部合力托举至肩高，停顿两拍，确认重心稳定。"},
				{ID: "c1-a2", Title: "落势 · 转身收剑", Detail: "轻落于软垫，林岚借势转身，青锋剑收于腰侧，两人分开退步。"},
			},
			Status: activeStatus,
		},
		{
			ID: "c2", Index: 2, Tag: "卡片二", Title: "扶持·行进",
			Description: "搭档接触动作：搀扶同行三步并定点站稳，使用红木手杖探路。必须在 B 区防滑带完成。",
			PartnerA:    "周禾", PartnerB: "陈默", PairVersion: 1,
			ZoneID: "z-b", PropIDs: []string{"p-cane"},
			Chain: []Action{
				{ID: "c2-a1", Title: "并肩 · 扶持起步", Detail: "陈默扶周禾上臂，手杖点地，两人同步起步，步幅一致。"},
				{ID: "c2-a2", Title: "三步 · 定点站稳", Detail: "行进三步至中线标记，停步、对视、重心回稳后松手。"},
			},
			Status: activeStatus,
		},
		{
			ID: "c3", Index: 3, Tag: "卡片三", Title: "披风·剑交接旋转",
			Description: "搭档接触动作：披风交接后相拥旋转，再接剑入鞘。需要青锋剑与星纹披风，在 C 区圆弧完成。",
			PartnerA:    "苏晚", PartnerB: "韩冬", PairVersion: 1,
			ZoneID: "z-c", PropIDs: []string{"p-sword", "p-cloak"},
			Chain: []Action{
				{ID: "c3-a1", Title: "披风交接 · 相拥旋转", Detail: "苏晚将星纹披风交予韩冬，两人手臂相搭旋转一周，披风展开。"},
				{ID: "c3-a2", Title: "接剑 · 收势入鞘", Detail: "接过青锋剑完成半式剑花，收剑入鞘，两人面向观众定格。"},
			},
			Status: activeStatus,
		},
	}
	s := NewState(zones, props, cards)
	s.Log = []Event{
		{Seq: 1, Type: "session_seeded", Accepted: true, Message: "排练会话已建立：三张排练卡片、三个安全区、三件道具已载入（本地模拟，未连接舞台设备）"},
	}
	return s
}

const activeStatus = "active"

// Package core 实现舞台排练“开始口令门控”的纯领域状态机。
//
// 所有状态变更都通过 Reduce 处理一条可控消息（Msg）完成：
// 状态机不依赖网络、时钟或浏览器，因此同一份消息脚本可以在
// HTTP 服务、命令行回放和 go test 中得到完全一致的结果。
package core

// Msg 是一条进入排练状态机的可控消息（也即“消息回放”的最小单元）。
//
// At 是逻辑到达序号/时间戳：两条消息 At 相同且 Batch 相同表示
// “同时到达”的一个批次，批次内按切片顺序线性化处理。
// Generation 指向某张卡片当前动作的确认轮代次；为 0 表示针对当前轮。
type Msg struct {
	ID         string `json:"id,omitempty"`
	At         int    `json:"at,omitempty"`
	Time       string `json:"time,omitempty"`
	Batch      string `json:"batch,omitempty"`
	Type       string `json:"type"`
	Card       string `json:"card,omitempty"`
	Generation int    `json:"generation,omitempty"`
	Role       string `json:"role,omitempty"` // confirm 时：a | b | zone
	Slot       string `json:"slot,omitempty"` // replace_partner 时：a | b
	Name       string `json:"name,omitempty"`
	Prop       string `json:"prop,omitempty"`
	From       string `json:"from,omitempty"`
	To         string `json:"to,omitempty"`
	By         string `json:"by,omitempty"`
	Note       string `json:"note,omitempty"`
}

// State 是整个排练会话的内存状态。
type State struct {
	Version   int64     `json:"version"`
	Clock     int       `json:"clock"`
	Locked    bool      `json:"locked"`
	LockEpoch int       `json:"lockEpoch"`
	Lock      *LockInfo `json:"lock,omitempty"`
	Cards     []*Card   `json:"cards"`
	Props     []*Prop   `json:"props"`
	Zones     []*Zone   `json:"zones"`
	Log       []Event   `json:"log"`
}

// LockInfo 记录最近一次停演的来源（恢复后保留在 LockEpoch 中，详情清空）。
type LockInfo struct {
	Epoch int    `json:"epoch"`
	By    string `json:"by"`
	Note  string `json:"note,omitempty"`
	Tick  int    `json:"tick"`
	Time  string `json:"time,omitempty"`
}

// Zone 是场地安全区。
type Zone struct {
	ID     string `json:"id"`
	Name   string `json:"name"`
	Detail string `json:"detail,omitempty"`
}

// Prop 是所需道具及其当前占用情况。
// HolderCard 非空表示该道具正被某张卡片的排练组占用
// （active=动作进行中；held=动作已完成、道具留在组内等待交接/归还）。
type Prop struct {
	ID               string `json:"id"`
	Name             string `json:"name"`
	HolderCard       string `json:"holderCard,omitempty"`
	HolderGeneration int    `json:"holderGeneration,omitempty"`
	Phase            string `json:"phase,omitempty"`
	Handoffs         int    `json:"handoffs"`
}

// Action 是卡片动作链中的一个排队动作。
type Action struct {
	ID     string `json:"id"`
	Title  string `json:"title"`
	Detail string `json:"detail,omitempty"`
}

// Confirm 是一个角色在某一轮中的就绪确认。
type Confirm struct {
	Done bool   `json:"done"`
	By   string `json:"by,omitempty"`
	Tick int    `json:"tick,omitempty"`
	Time string `json:"time,omitempty"`
}

// Round 是“当前动作”的一轮确认上下文。
//
// 每一轮都有单调递增的 Generation（与 fixtures/sample.json 的
// generation 约定一致）。停演后恢复、替换搭档都会开启新一代轮次；
// 携带旧 Generation 的迟到确认一律拒绝。
type Round struct {
	Generation  int     `json:"generation"`
	ActionID    string  `json:"actionId"`
	PairVersion int     `json:"pairVersion"`
	Status      string  `json:"status"` // open | cue | stopped | superseded
	CloseReason string  `json:"closeReason,omitempty"`
	A           Confirm `json:"a"`
	B           Confirm `json:"b"`
	Zone        Confirm `json:"zone"`
	CueBy       string  `json:"cueBy,omitempty"`
	CueTick     int     `json:"cueTick,omitempty"`
	CueTime     string  `json:"cueTime,omitempty"`
}

// DoneAction 是已结束动作的不可变记录（含当时的搭档姓名快照）。
type DoneAction struct {
	ActionID      string `json:"actionId"`
	Title         string `json:"title"`
	Generation    int    `json:"generation"`
	PartnerA      string `json:"partnerA"`
	PartnerB      string `json:"partnerB"`
	ZoneName      string `json:"zoneName"`
	CueBy         string `json:"cueBy"`
	CompletedTick int    `json:"completedTick"`
	CompletedTime string `json:"completedTime,omitempty"`
}

// Card 是一张可操作的排练卡片：一组搭档、一个安全区、若干道具、一条动作链。
type Card struct {
	ID          string       `json:"id"`
	Index       int          `json:"index"`
	Tag         string       `json:"tag"`
	Title       string       `json:"title"`
	Description string       `json:"description,omitempty"`
	PartnerA    string       `json:"partnerA"`
	PartnerB    string       `json:"partnerB"`
	PairVersion int          `json:"pairVersion"`
	ZoneID      string       `json:"zoneId"`
	PropIDs     []string     `json:"propIds"`
	Chain       []Action     `json:"chain"`
	Step        int          `json:"step"`   // 当前动作在 Chain 中的下标；== len(Chain) 表示整链结束
	Status      string       `json:"status"` // active | finished
	Round       *Round       `json:"round,omitempty"`
	Done        []DoneAction `json:"done"`

	// 以下为派生视图字段，由 RefreshViews 填充，供页面直接渲染。
	CanCue   bool      `json:"canCue"`
	Blockers []Blocker `json:"blockers,omitempty"`
}

// Blocker 说明“当前为什么不能发开始口令”。
type Blocker struct {
	Code      string     `json:"code"`
	Text      string     `json:"text"`
	Conflicts []Conflict `json:"conflicts,omitempty"`
}

// Conflict 描述同一道具被另一组占用的冲突。
type Conflict struct {
	PropID          string `json:"propId"`
	PropName        string `json:"propName"`
	HolderCardID    string `json:"holderCardId"`
	HolderCardTitle string `json:"holderCardTitle"`
	HolderPartners  string `json:"holderPartners"`
	Phase           string `json:"phase"`
}

// Event 是一条消息处理后的审计记录（被拒绝的消息也会留痕）。
type Event struct {
	Seq        int        `json:"seq"`
	Tick       int        `json:"tick"`
	Time       string     `json:"time,omitempty"`
	Type       string     `json:"type"`
	Accepted   bool       `json:"accepted"`
	Code       string     `json:"code,omitempty"`
	Reason     string     `json:"reason,omitempty"`
	Message    string     `json:"message,omitempty"`
	Card       string     `json:"card,omitempty"`
	Generation int        `json:"generation,omitempty"`
	Role       string     `json:"role,omitempty"`
	By         string     `json:"by,omitempty"`
	Conflicts  []Conflict `json:"conflicts,omitempty"`
}

// Outcome 是单条消息的处理结果。
type Outcome struct {
	Accepted   bool       `json:"accepted"`
	Code       string     `json:"code,omitempty"`
	Reason     string     `json:"reason,omitempty"`
	Event      Event      `json:"event"`
	Blockers   []Blocker  `json:"blockers,omitempty"`
	Conflicts  []Conflict `json:"conflicts,omitempty"`
	Generation int        `json:"generation,omitempty"`
}

// 消息类型常量。
const (
	MsgConfirm        = "confirm"
	MsgConfirmZone    = "confirm_zone"
	MsgCue            = "cue"
	MsgComplete       = "complete"
	MsgStop           = "stop"
	MsgResume         = "resume"
	MsgReplacePartner = "replace_partner"
	MsgPropHandoff    = "prop_handoff"
	MsgReset          = "reset"
)

// 拒绝码常量（页面与回放断言共用）。
const (
	CodeUnknownCard        = "unknown_card"
	CodeUnknownProp        = "unknown_prop"
	CodeUnknownType        = "unknown_message_type"
	CodeLocked             = "locked"
	CodeNotLocked          = "not_locked"
	CodeFinished           = "finished"
	CodeNoRound            = "no_round"
	CodeStaleGeneration    = "stale_generation"
	CodePairChanged        = "pair_changed"
	CodeNeedA              = "need_partner_a"
	CodeNeedB              = "need_partner_b"
	CodeNeedZone           = "need_zone"
	CodePropConflict       = "prop_conflict"
	CodeNotRunning         = "not_running"
	CodeInvalidSlot        = "invalid_slot"
	CodeEmptyName          = "empty_name"
	CodeHandoffNoOccupancy = "handoff_no_occupancy"
	CodeHandoffMismatch    = "handoff_holder_mismatch"
	CodeHandoffSameCard    = "handoff_same_card"
)

// FindCard 按 ID 查找卡片。
func (s *State) FindCard(id string) *Card {
	for _, c := range s.Cards {
		if c.ID == id {
			return c
		}
	}
	return nil
}

// FindProp 按 ID 查找道具。
func (s *State) FindProp(id string) *Prop {
	for _, p := range s.Props {
		if p.ID == id {
			return p
		}
	}
	return nil
}

// FindZone 按 ID 查找安全区。
func (s *State) FindZone(id string) *Zone {
	for _, z := range s.Zones {
		if z.ID == id {
			return z
		}
	}
	return nil
}

// CurrentAction 返回卡片当前动作；整链结束时返回 nil。
func (c *Card) CurrentAction() *Action {
	if c == nil || c.Step < 0 || c.Step >= len(c.Chain) {
		return nil
	}
	return &c.Chain[c.Step]
}

// ZoneName 返回卡片安全区名称。
func (s *State) ZoneName(c *Card) string {
	if z := s.FindZone(c.ZoneID); z != nil {
		return z.Name
	}
	return c.ZoneID
}

// PartnersText 返回“甲 / 乙”形式的搭档文本。
func (c *Card) PartnersText() string {
	return c.PartnerA + " / " + c.PartnerB
}

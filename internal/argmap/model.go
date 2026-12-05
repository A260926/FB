// Package argmap 实现辩论训练用的论证图模型与逐轮推演引擎。
// 这里的规则是项目内明确约定的训练规则，不代表任何真实法律判断。
package argmap

// NodeType 是论证图节点的种类。
type NodeType string

const (
	// Evidence 证据：论证的起点，本身不需要再被支撑。
	Evidence NodeType = "evidence"
	// Claim 主张：需要依靠支撑链才能成立的结论。
	Claim NodeType = "claim"
	// Rule 推理规则：把前提与结论连接起来的规则节点。
	Rule NodeType = "rule"
	// Exception 例外：主张的特殊反驳情形，必须有证据支撑才发生举证责任转移。
	Exception NodeType = "exception"
)

// EdgeType 是关系线的种类。
type EdgeType string

const (
	// Support 支撑关系：来源节点支撑目标节点。
	Support EdgeType = "support"
	// Attack 反驳关系：来源节点攻击目标节点。
	Attack EdgeType = "attack"
)

// Node 是论证图中的节点。撤回（Withdrawn）的节点不参与推演。
type Node struct {
	ID        string   `json:"id"`
	Type      NodeType `json:"type"`
	Label     string   `json:"label"`
	Text      string   `json:"text"`
	X         float64  `json:"x"`
	Y         float64  `json:"y"`
	Withdrawn bool     `json:"withdrawn"`
	// RequireAll 为 true 时（通常是推理规则节点），所有在用的支撑前提都接地
	// 该节点才接地（合取前提）；为 false 时任一接地支撑即可（独立支撑析取）。
	RequireAll bool `json:"requireAll,omitempty"`
}

// Edge 是两个节点之间的支撑或反驳关系。
type Edge struct {
	ID   string   `json:"id"`
	Type EdgeType `json:"type"`
	From string   `json:"from"`
	To   string   `json:"to"`
	Note string   `json:"note,omitempty"`
}

// Case 是一张完整的论证图。
type Case struct {
	ID        string `json:"id"`
	Title     string `json:"title"`
	MainClaim string `json:"mainClaim"`
	Nodes     []Node `json:"nodes"`
	Edges     []Edge `json:"edges"`
}

// NodeStatus 是引擎给每个节点推演出的训练状态。
type NodeStatus string

const (
	// StatusEstablished 成立：有有效支撑且无有效反驳。
	StatusEstablished NodeStatus = "established"
	// StatusRefuted 被驳倒：无有效支撑且存在有效反驳。
	StatusRefuted NodeStatus = "refuted"
	// StatusDisputed 有争议：有效支撑与有效反驳同时存在。
	StatusDisputed NodeStatus = "disputed"
	// StatusUndetermined 未确定：既无有效支撑也无有效反驳。
	StatusUndetermined NodeStatus = "undetermined"
	// StatusWithdrawn 已撤回：节点被教员或学生撤回，不参与推演。
	StatusWithdrawn NodeStatus = "withdrawn"
)

// Burden 表示举证责任当前落在哪一方。
type Burden string

const (
	// BurdenProponent 提出该节点的一方（主张方/例外提出方）。
	BurdenProponent Burden = "proponent"
	// BurdenOpponent 反对方。
	BurdenOpponent Burden = "opponent"
	// BurdenNone 该节点种类不涉及举证责任，或责任已解除。
	BurdenNone Burden = "none"
)

// Basis 是一条有效支撑/反驳依据，并附带通向证据的节点路径。
type Basis struct {
	NodeID string   `json:"nodeId"`
	Label  string   `json:"label"`
	Type   NodeType `json:"type"`
	// Path 从某个可用证据出发、到达该依据节点的支撑链节点 ID 序列。
	Path []string `json:"path"`
}

// NodeResult 是单个节点在某一轮的推演结果。
type NodeResult struct {
	NodeID string `json:"nodeId"`

	Status    NodeStatus `json:"status"`
	Burden    Burden     `json:"burden"`
	Grounded  bool       `json:"grounded"`
	InCycle   bool       `json:"inCycle"`
	Withdrawn bool       `json:"withdrawn"`

	// EffectiveSupports 来自已接地节点的有效支撑。
	EffectiveSupports []Basis `json:"effectiveSupports"`
	// EffectiveAttacks 接地来源发起的有效反驳（含已获证据的例外攻击）。
	EffectiveAttacks []Basis `json:"effectiveAttacks"`
	// BareExceptions 已提出但没有证据支撑的例外，不产生反驳效力。
	BareExceptions []Basis `json:"bareExceptions"`
	// EvidencedExceptions 已获证据支撑、能够转移举证责任的例外。
	EvidencedExceptions []Basis `json:"evidencedExceptions"`
	// InertAttacks 来源自身未接地、因而无效的反驳。
	InertAttacks []Basis `json:"inertAttacks"`

	// Reasons 是面向学生的中文推演说明。
	Reasons []string `json:"reasons"`
}

// Change 记录一轮中发生的一项图变更。
type Change struct {
	Kind string `json:"kind"`
	Text string `json:"text"`
}

// Snapshot 是某一轮结束时的完整快照：图、推演结果与变更说明。
// 每一轮都保存完整快照，回放时不依赖最终图。
type Snapshot struct {
	Round      int                   `json:"round"`
	Note       string                `json:"note"`
	ActionKind string                `json:"actionKind"`
	Changes    []Change              `json:"changes"`
	Case       Case                  `json:"case"`
	Results    map[string]NodeResult `json:"results"`
	MainClaim  string                `json:"mainClaim"`
	MainStatus NodeStatus            `json:"mainStatus"`
	Summary    string                `json:"summary"`
	CreatedAt  string                `json:"createdAt"`
}

// Session 是一次课堂练习，包含从第 0 轮起的全部轮次快照。
type Session struct {
	ID         string      `json:"id"`
	Title      string      `json:"title"`
	TemplateID string      `json:"templateId"`
	CreatedAt  string      `json:"createdAt"`
	UpdatedAt  string      `json:"updatedAt"`
	Seq        int         `json:"seq"`
	Case       *Case       `json:"case"`
	Rounds     []*Snapshot `json:"rounds"`
}

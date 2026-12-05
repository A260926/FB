package argmap

import (
	"fmt"
	"sort"
)

// 训练规则（项目内约定，非法律规则）：
//
// R1 证据接地：证据节点是论证起点，只要未撤回即视为接地；其他节点必须存在一条
//    从未撤回证据出发、全部由支撑关系组成的路径才算接地。
// R2 循环不生证：互相支撑形成的循环不能自行产生证据；循环里的节点若没有来自循环
//    之外的接地支撑，一律视为未接地，但仍会标出循环成员与各自依据。
// R3 未证例外不转移责任：例外被提出后，只有被证据接地才成为有效反驳并转移举证责任；
//    仅画一条反驳线的“裸例外”不产生反驳效力，责任留在例外提出方。
// R4 状态传播：节点撤回后，所有经过它的支撑链同时失效，依赖它的论证逐跳转为未确定；
//    结论若另有独立的接地支撑，则仍可维持。
// R5 互攻保留争议：接地支撑与接地反驳同时存在时状态为“有争议”，并同时展示双方依据，
//    不由引擎替学生裁决胜负。

type engine struct {
	c *Case

	active     map[string]bool
	nodeByID   map[string]*Node
	support    map[string][]string // n -> 支撑 n 的在用节点（端点未撤回）
	allSupport map[string][]string // n -> 支撑 n 的全部节点（含已撤回，用于合取前提判定）
	attack     map[string][]string // n -> 攻击 n 的节点
	outSupp    map[string][]string // n -> n 支撑的节点（用于路径回溯）

	grounded map[string]bool
	inCycle  map[string]bool
	sccOf    map[string]int
	sccMem   map[int][]string
}

// Evaluate 按训练规则推演整张图，返回每个节点的逐节点结果。
func Evaluate(c *Case) (map[string]NodeResult, error) {
	if err := ValidateCase(c); err != nil {
		return nil, err
	}
	e := &engine{
		c:          c,
		active:     map[string]bool{},
		nodeByID:   map[string]*Node{},
		support:    map[string][]string{},
		allSupport: map[string][]string{},
		attack:     map[string][]string{},
		outSupp:    map[string][]string{},
		grounded:   map[string]bool{},
		inCycle:    map[string]bool{},
		sccOf:      map[string]int{},
		sccMem:     map[int][]string{},
	}
	for i := range c.Nodes {
		n := &c.Nodes[i]
		e.nodeByID[n.ID] = n
		if !n.Withdrawn {
			e.active[n.ID] = true
		}
	}
	for _, ed := range c.Edges {
		if ed.Type == Support {
			// 合取规则的前提集合保留全部节点：撤回的前提仍占位，规则不能把它悄悄忽略。
			e.allSupport[ed.To] = append(e.allSupport[ed.To], ed.From)
		}
		if !e.active[ed.From] || !e.active[ed.To] {
			continue // 任一端点撤回，关系线在本轮停用（R4）
		}
		switch ed.Type {
		case Support:
			e.support[ed.To] = append(e.support[ed.To], ed.From)
			e.outSupp[ed.From] = append(e.outSupp[ed.From], ed.To)
		case Attack:
			e.attack[ed.To] = append(e.attack[ed.To], ed.From)
		}
	}
	e.findCycles()
	e.computeGrounded()

	results := make(map[string]NodeResult, len(c.Nodes))
	for i := range c.Nodes {
		n := &c.Nodes[i]
		results[n.ID] = e.evalNode(n)
	}
	return results, nil
}

// ValidateCase 检查图的结构性约束。
func ValidateCase(c *Case) error {
	if c == nil {
		return fmt.Errorf("案例为空")
	}
	seen := map[string]bool{}
	for _, n := range c.Nodes {
		if n.ID == "" {
			return fmt.Errorf("存在没有 ID 的节点")
		}
		if seen[n.ID] {
			return fmt.Errorf("节点 ID 重复: %s", n.ID)
		}
		seen[n.ID] = true
		switch n.Type {
		case Evidence, Claim, Rule, Exception:
		default:
			return fmt.Errorf("节点 %s 的类型非法: %s", n.ID, n.Type)
		}
	}
	if c.MainClaim != "" && !seen[c.MainClaim] {
		return fmt.Errorf("主主张节点不存在: %s", c.MainClaim)
	}
	for _, ed := range c.Edges {
		if !seen[ed.From] || !seen[ed.To] {
			return fmt.Errorf("关系线 %s 的端点缺失", ed.ID)
		}
		if ed.From == ed.To {
			return fmt.Errorf("关系线 %s 不能连接节点自身", ed.ID)
		}
		switch ed.Type {
		case Support, Attack:
		default:
			return fmt.Errorf("关系线 %s 的类型非法: %s", ed.ID, ed.Type)
		}
	}
	return nil
}

// findCycles 用 Tarjan 算法在支撑图上找强连通分量；分量多于一个节点（或自环）
// 即构成互相支撑的循环（R2）。
func (e *engine) findCycles() {
	index := 0
	indices := map[string]int{}
	low := map[string]int{}
	onStack := map[string]bool{}
	var stack []string
	sccSeq := 0

	var strong func(v string)
	strong = func(v string) {
		indices[v] = index
		low[v] = index
		index++
		stack = append(stack, v)
		onStack[v] = true
		for _, w := range e.outSupp[v] {
			if _, ok := indices[w]; !ok {
				strong(w)
				if low[w] < low[v] {
					low[v] = low[w]
				}
			} else if onStack[w] && indices[w] < low[v] {
				low[v] = indices[w]
			}
		}
		if low[v] == indices[v] {
			var mem []string
			for {
				w := stack[len(stack)-1]
				stack = stack[:len(stack)-1]
				onStack[w] = false
				mem = append(mem, w)
				e.sccOf[w] = sccSeq
				if w == v {
					break
				}
			}
			e.sccMem[sccSeq] = mem
			sccSeq++
		}
	}
	// 固定遍历顺序，保证输出稳定。
	ids := make([]string, 0, len(e.active))
	for id := range e.active {
		ids = append(ids, id)
	}
	sort.Strings(ids)
	for _, id := range ids {
		if _, ok := indices[id]; !ok {
			strong(id)
		}
	}
	for scc, mem := range e.sccMem {
		if len(mem) > 1 {
			for _, id := range mem {
				e.inCycle[id] = true
			}
			continue
		}
		// 单点分量里的自环也算循环。
		v := mem[0]
		for _, w := range e.outSupp[v] {
			if w == v {
				e.inCycle[v] = true
				_ = scc
			}
		}
	}
}

// computeGrounded 求接地关系的最小不动点（R1、R2）。
// 纯循环没有外部证据入口时，其中节点永远不会在不动点中变为接地。
// 合取节点（RequireAll）要求全部支撑前提接地；其余节点任一接地支撑即可。
func (e *engine) computeGrounded() {
	for id, n := range e.nodeByID {
		if e.active[id] && n.Type == Evidence {
			e.grounded[id] = true
		}
	}
	for {
		changed := false
		for id := range e.active {
			if e.grounded[id] {
				continue
			}
			prems := e.support[id]
			if e.nodeByID[id].RequireAll {
				// 合取节点以全部前提为准；任一前提撤回或未接地，规则都不能启动。
				all := len(e.allSupport[id]) > 0
				for _, s := range e.allSupport[id] {
					if !e.active[s] || !e.grounded[s] {
						all = false
						break
					}
				}
				if all {
					e.grounded[id] = true
					changed = true
				}
				continue
			}
			if len(prems) == 0 {
				continue
			}
			for _, s := range prems {
				if e.grounded[s] {
					e.grounded[id] = true
					changed = true
					break
				}
			}
		}
		if !changed {
			return
		}
	}
}

// supportPath 从某个接地节点反向回溯一条通向证据的支撑链。
func (e *engine) supportPath(id string) []string {
	seen := map[string]bool{}
	var dfs func(string) []string
	dfs = func(v string) []string {
		n := e.nodeByID[v]
		if n != nil && n.Type == Evidence {
			return []string{v}
		}
		if seen[v] {
			return nil
		}
		seen[v] = true
		for _, s := range e.support[v] {
			if !e.grounded[s] {
				continue
			}
			if p := dfs(s); p != nil {
				return append(p, v)
			}
		}
		return nil
	}
	return dfs(id)
}

func (e *engine) basis(id string) Basis {
	n := e.nodeByID[id]
	b := Basis{NodeID: id, Label: n.Label, Type: n.Type}
	if e.grounded[id] {
		b.Path = e.supportPath(id)
	}
	return b
}

func (e *engine) evalNode(n *Node) NodeResult {
	r := NodeResult{
		NodeID:              n.ID,
		EffectiveSupports:   []Basis{},
		EffectiveAttacks:    []Basis{},
		BareExceptions:      []Basis{},
		EvidencedExceptions: []Basis{},
		InertAttacks:        []Basis{},
		Reasons:             []string{},
	}
	if n.Withdrawn {
		r.Status = StatusWithdrawn
		r.Burden = BurdenNone
		r.Withdrawn = true
		r.Reasons = append(r.Reasons, "节点已撤回，不参与本轮推演；所有经过它的支撑链与反驳线同时停用。")
		return r
	}
	r.Grounded = e.grounded[n.ID]
	r.InCycle = e.inCycle[n.ID]

	// 有效支撑：接地的支撑者（R1）。
	for _, s := range e.support[n.ID] {
		if e.grounded[s] {
			r.EffectiveSupports = append(r.EffectiveSupports, e.basis(s))
		}
	}
	// 反驳分型（R3）与无效反驳。
	for _, a := range e.attack[n.ID] {
		an := e.nodeByID[a]
		if an.Type == Exception {
			if e.grounded[a] {
				b := e.basis(a)
				r.EvidencedExceptions = append(r.EvidencedExceptions, b)
				r.EffectiveAttacks = append(r.EffectiveAttacks, b)
			} else {
				r.BareExceptions = append(r.BareExceptions, e.basis(a))
			}
			continue
		}
		if e.grounded[a] {
			r.EffectiveAttacks = append(r.EffectiveAttacks, e.basis(a))
		} else {
			r.InertAttacks = append(r.InertAttacks, e.basis(a))
		}
	}

	r.Status = e.deriveStatus(n, &r)
	r.Burden = e.deriveBurden(n, &r)
	r.Reasons = append(r.Reasons, e.buildReasons(n, &r)...)
	return r
}

func (e *engine) deriveStatus(n *Node, r *NodeResult) NodeStatus {
	hasAttack := len(r.EffectiveAttacks) > 0
	// 状态以接地为准：合取规则可能有个别接地前提但整体未接地，此时不能算成立。
	switch {
	case r.Grounded && hasAttack:
		return StatusDisputed
	case r.Grounded:
		return StatusEstablished
	case hasAttack:
		return StatusRefuted
	default:
		return StatusUndetermined
	}
}

// deriveBurden 按 R3 分配举证责任。
func (e *engine) deriveBurden(n *Node, r *NodeResult) Burden {
	switch n.Type {
	case Evidence:
		return BurdenNone
	case Exception:
		// 例外提出方必须先拿出证据；裸例外的责任留在提出方。
		if r.Grounded {
			return BurdenNone
		}
		return BurdenProponent
	default: // claim / rule
		if !r.Grounded {
			return BurdenProponent
		}
		if len(r.EvidencedExceptions) > 0 {
			// 例外获证，举证责任转移回主张方回应。
			return BurdenProponent
		}
		if len(r.EffectiveAttacks) > 0 {
			return BurdenOpponent
		}
		return BurdenNone
	}
}

func (e *engine) buildReasons(n *Node, r *NodeResult) []string {
	var out []string
	switch n.Type {
	case Evidence:
		out = append(out, fmt.Sprintf("证据「%s」是本轮被接受的论证起点，未撤回即接地。", n.Label))
	default:
		if r.Grounded {
			out = append(out, fmt.Sprintf("「%s」存在从未撤回证据出发的支撑链，接地成立。", n.Label))
		} else {
			out = append(out, fmt.Sprintf("「%s」没有通向未撤回证据的有效支撑链，处于未接地状态。", n.Label))
		}
	}
	if n.RequireAll && len(e.allSupport[n.ID]) > 0 && !r.Grounded {
		var missing []string
		for _, s := range e.allSupport[n.ID] {
			if !e.active[s] {
				missing = append(missing, "「"+e.nodeByID[s].Label+"」（已撤回）")
			} else if !e.grounded[s] {
				missing = append(missing, "「"+e.nodeByID[s].Label+"」")
			}
		}
		out = append(out, fmt.Sprintf("该规则要求全部前提同时成立，但 %s 尚未满足，规则因此不能启动。", joinCN(missing)))
	}
	if r.InCycle {
		members := e.sccMem[e.sccOf[n.ID]]
		names := make([]string, 0, len(members))
		for _, m := range members {
			if m != n.ID {
				names = append(names, "「"+e.nodeByID[m].Label+"」")
			}
		}
		if r.Grounded {
			out = append(out, fmt.Sprintf("它与 %s 同处互相支撑的循环；循环本身不产生证据，其接地仅来自循环外的证据入口。", joinCN(names)))
		} else {
			out = append(out, fmt.Sprintf("它与 %s 互相支撑形成循环，循环不能自行形成证据，且没有循环外的证据入口，故不能据此成立。", joinCN(names)))
		}
	}
	if len(r.EffectiveSupports) > 0 {
		out = append(out, "有效支撑来自："+basisNames(r.EffectiveSupports)+"。")
	}
	for _, b := range r.BareExceptions {
		out = append(out, fmt.Sprintf("例外「%s」已被提出但没有证据支撑，属于未证例外：不转移举证责任，也不能仅凭一条反驳线推翻本主张。", b.Label))
	}
	for _, b := range r.EvidencedExceptions {
		ev := e.evidenceOf(b)
		out = append(out, fmt.Sprintf("例外「%s」已由证据「%s」支撑，成为有效反驳，举证责任转移给本主张的主张方。", b.Label, ev))
	}
	for _, b := range r.InertAttacks {
		out = append(out, fmt.Sprintf("来自「%s」的反驳因其自身未接地而无效，本轮不计入。", b.Label))
	}
	for _, b := range r.EffectiveAttacks {
		if b.Type == Exception {
			continue // 已在例外段落说明
		}
		out = append(out, fmt.Sprintf("「%s」依据接地支撑链发起有效反驳。", b.Label))
	}
	out = append(out, "本轮状态："+statusText(r.Status)+"；举证责任："+burdenText(r.Burden)+"。")
	return out
}

func (e *engine) evidenceOf(b Basis) string {
	if len(b.Path) == 0 {
		return "（证据链缺失）"
	}
	ev := e.nodeByID[b.Path[0]]
	if ev == nil {
		return b.Path[0]
	}
	return ev.Label
}

func basisNames(bs []Basis) string {
	names := make([]string, len(bs))
	for i, b := range bs {
		names[i] = "「" + b.Label + "」"
	}
	return joinCN(names)
}

func joinCN(xs []string) string {
	out := ""
	for i, x := range xs {
		if i > 0 {
			out += "、"
		}
		out += x
	}
	return out
}

// statusText / burdenText 提供面向学生的中文措辞。
func statusText(s NodeStatus) string {
	switch s {
	case StatusEstablished:
		return "成立"
	case StatusRefuted:
		return "被驳倒"
	case StatusDisputed:
		return "有争议"
	case StatusUndetermined:
		return "未确定"
	case StatusWithdrawn:
		return "已撤回"
	default:
		return string(s)
	}
}

func burdenText(b Burden) string {
	switch b {
	case BurdenProponent:
		return "提出方"
	case BurdenOpponent:
		return "反对方"
	case BurdenNone:
		return "暂无（不涉及或已解除）"
	default:
		return string(b)
	}
}

// StatusText 与 BurdenText 导出供存储层/前端复用同一套措辞。
func StatusText(s NodeStatus) string { return statusText(s) }
func BurdenText(b Burden) string     { return burdenText(b) }

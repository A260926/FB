package app

import (
	"sort"
)

// Constraint labels used in unsatisfiable witnesses. The vocabulary is fixed
// by CONTRACT.md; the planner never invents additional electrical rules.
const (
	ConstraintDirection  = "方向"
	ConstraintVoltage    = "电压"
	ConstraintMutex      = "互斥"
	ConstraintSeparation = "双路分离"
)

// PhasePlan is the planned result for one phase. Open/Close are the sorted
// symmetric-difference sets between this phase's closed switch set and the
// previous phase's set (the virtual set before phase 1 is all-open).
type PhasePlan struct {
	ID    string   `json:"id"`
	Drive []string `json:"drive"`
	Sense []string `json:"sense"`
	Open  []string `json:"open"`
	Close []string `json:"close"`
}

// PlanResult is the successful POST /api/plan body.
type PlanResult struct {
	TotalSwitchToggles int         `json:"totalSwitchToggles"`
	Phases             []PhasePlan `json:"phases"`
}

// Witness is the concrete constraint evidence for an unsatisfiable phase.
type Witness struct {
	Constraint string   `json:"constraint"`
	Nodes      []string `json:"nodes"`
	Edges      []string `json:"edges"`
}

// Failure is the HTTP 200 unsatisfiable body. No partial phases are ever
// returned: a failed prefix invalidates the whole plan.
type Failure struct {
	Unsatisfiable bool    `json:"unsatisfiable"`
	Phase         string  `json:"phase"`
	Witness       Witness `json:"witness"`
}

type path struct {
	edgeIdx  []int
	nodes    []string
	ids      []string
	mask     uint64 // bit per edge index
	nodeMask uint64 // bit per node index
}

type config struct {
	drive *path
	sense *path
	mask  uint64 // union of both paths' edge bits
}

type indexedGraph struct {
	f           *Fixture
	nodeIndex   map[string]int
	edgeIndex   map[string]int
	out         [][]int // outgoing edge indices per node index
	und         [][]int // incident edge indices per node index
	groupMasks  []uint64
	channelSet  map[string]bool
	terminalSet map[string]bool
}

func newIndexedGraph(f *Fixture) *indexedGraph {
	g := &indexedGraph{
		f:           f,
		nodeIndex:   make(map[string]int, len(f.Nodes)),
		edgeIndex:   make(map[string]int, len(f.Edges)),
		out:         make([][]int, len(f.Nodes)),
		und:         make([][]int, len(f.Nodes)),
		channelSet:  map[string]bool{},
		terminalSet: map[string]bool{},
	}
	for i, n := range f.Nodes {
		g.nodeIndex[n.ID] = i
		switch n.Kind {
		case "drive", "sense":
			g.channelSet[n.ID] = true
		case "terminal":
			g.terminalSet[n.ID] = true
		}
	}
	for i, e := range f.Edges {
		g.edgeIndex[e.ID] = i
		ui := g.nodeIndex[e.From]
		vi := g.nodeIndex[e.To]
		g.out[ui] = append(g.out[ui], i)
		g.und[ui] = append(g.und[ui], i)
		g.und[vi] = append(g.und[vi], i)
	}
	for _, p := range f.Phases {
		g.channelSet[p.Drive] = true
		g.channelSet[p.Sense] = true
		g.terminalSet[p.Terminal] = true
	}
	for _, grp := range f.ExclusiveGroups {
		var m uint64
		for _, id := range grp {
			if ei, ok := g.edgeIndex[id]; ok {
				m |= 1 << uint(ei)
			}
		}
		g.groupMasks = append(g.groupMasks, m)
	}
	return g
}

// pathFilter controls which constraints are applied while enumerating paths.
type pathFilter struct {
	voltage      float64
	checkVoltage bool
	checkNodes   bool
	self         string // channel node this path starts at (allowed)
	target       string // terminal node this path ends at (allowed)
}

func (g *indexedGraph) forbiddenEntry(id, self, target string) bool {
	if id == target || id == self {
		return false
	}
	if g.terminalSet[id] || g.channelSet[id] {
		return true
	}
	return false
}

// enumeratePaths returns every directed simple path from src to opt.target
// that satisfies the filter, in deterministic DFS order.
func (g *indexedGraph) enumeratePaths(src string, opt pathFilter) []*path {
	si, ok := g.nodeIndex[src]
	if !ok {
		return nil
	}
	ti, ok := g.nodeIndex[opt.target]
	if !ok {
		return nil
	}
	var res []*path
	visited := map[int]bool{si: true}
	curNodes := []string{src}
	curEdges := []int{}
	curIDs := []string{}
	var emask uint64
	nmask := uint64(1) << uint(si)

	var dfs func(u int, nm uint64)
	dfs = func(u int, nm uint64) {
		if u == ti {
			res = append(res, &path{
				edgeIdx:  append([]int{}, curEdges...),
				nodes:    append([]string{}, curNodes...),
				ids:      append([]string{}, curIDs...),
				mask:     emask,
				nodeMask: nm,
			})
			return
		}
		for _, ei := range g.out[u] {
			e := g.f.Edges[ei]
			w := g.nodeIndex[e.To]
			if visited[w] {
				continue
			}
			if opt.checkVoltage && !voltageContains(e, opt.voltage) {
				continue
			}
			if opt.checkNodes && g.forbiddenEntry(e.To, opt.self, opt.target) {
				continue
			}
			visited[w] = true
			curNodes = append(curNodes, e.To)
			curEdges = append(curEdges, ei)
			curIDs = append(curIDs, e.ID)
			prevMask := emask
			emask |= uint64(1) << uint(ei)
			dfs(w, nm|(uint64(1)<<uint(w)))
			emask = prevMask
			curIDs = curIDs[:len(curIDs)-1]
			curEdges = curEdges[:len(curEdges)-1]
			curNodes = curNodes[:len(curNodes)-1]
			visited[w] = false
		}
	}
	dfs(si, nmask)
	return res
}

// pairSeparable reports whether the two paths share no edge and no
// intermediate node (the terminal endpoint is allowed to be shared).
func pairSeparable(d, s *path, targetIdx int) bool {
	if d.mask&s.mask != 0 {
		return false
	}
	sharedNodes := d.nodeMask & s.nodeMask &^ (uint64(1) << uint(targetIdx))
	return sharedNodes == 0
}

func mutexOK(mask uint64, groups []uint64) bool {
	for _, gm := range groups {
		if popcount64(mask&gm) > 1 {
			return false
		}
	}
	return true
}

func popcount64(x uint64) int {
	c := 0
	for x != 0 {
		c++
		x &= x - 1
	}
	return c
}

// lessStrings is lexicographic sequence order with byte-wise ID comparison;
// a proper prefix is the smaller sequence.
func lessStrings(a, b []string) bool {
	n := len(a)
	if len(b) < n {
		n = len(b)
	}
	for i := 0; i < n; i++ {
		if a[i] != b[i] {
			return a[i] < b[i]
		}
	}
	return len(a) < len(b)
}

// configLess implements the mandated tie-break within one phase: drive edge
// ID sequence first, then sense edge ID sequence.
func configLess(a, b *config) bool {
	if lessStrings(a.drive.ids, b.drive.ids) {
		return true
	}
	if lessStrings(b.drive.ids, a.drive.ids) {
		return false
	}
	return lessStrings(a.sense.ids, b.sense.ids)
}

func chainLess(a, b []*config) bool {
	n := len(a)
	if len(b) < n {
		n = len(b)
	}
	for i := 0; i < n; i++ {
		if configLess(a[i], b[i]) {
			return true
		}
		if configLess(b[i], a[i]) {
			return false
		}
	}
	return len(a) < len(b)
}

// phaseConfigs enumerates every feasible route pair for one phase and returns
// the lexicographically best configuration per closed-edge mask. Multiple
// route pairs can close the same switch set; only the sequence key differs,
// and for a fixed mask the transition cost to neighbouring phases is identical.
func (g *indexedGraph) phaseConfigs(p Phase) []*config {
	v := *g.f.effectiveVoltage(p)
	opt := pathFilter{voltage: v, checkVoltage: true, checkNodes: true, self: p.Drive, target: p.Terminal}
	drives := g.enumeratePaths(p.Drive, opt)
	senses := g.enumeratePaths(p.Sense, opt)
	targetIdx := g.nodeIndex[p.Terminal]

	byMask := map[uint64]*config{}
	for _, d := range drives {
		for _, s := range senses {
			if !pairSeparable(d, s, targetIdx) {
				continue
			}
			mask := d.mask | s.mask
			if !mutexOK(mask, g.groupMasks) {
				continue
			}
			c := &config{drive: d, sense: s, mask: mask}
			if old, ok := byMask[mask]; !ok || configLess(c, old) {
				byMask[mask] = c
			}
		}
	}
	out := make([]*config, 0, len(byMask))
	for _, c := range byMask {
		out = append(out, c)
	}
	sort.Slice(out, func(i, j int) bool { return out[i].mask < out[j].mask })
	return out
}

type dpState struct {
	cost  int
	chain []*config
}

// Solve plans the complete phase sequence jointly. It returns either the
// unique cost-optimal (then lexicographically tie-broken) plan or the
// earliest phase that has no extendable feasible prefix together with a
// concrete constraint witness.
func Solve(f *Fixture) (*PlanResult, *Failure) {
	g := newIndexedGraph(f)

	type phaseLayer struct {
		id      string
		configs []*config
		phase   Phase
	}
	layers := make([]phaseLayer, 0, len(f.Phases))
	for _, p := range f.Phases {
		cfgs := g.phaseConfigs(p)
		if len(cfgs) == 0 {
			w := g.diagnose(p)
			return nil, &Failure{Unsatisfiable: true, Phase: p.ID, Witness: w}
		}
		layers = append(layers, phaseLayer{id: p.ID, configs: cfgs, phase: p})
	}

	// DP over the current closed-edge mask. State 0 is the virtual
	// all-open set before phase 1.
	states := map[uint64]*dpState{0: {cost: 0, chain: nil}}
	for _, layer := range layers {
		next := map[uint64]*dpState{}
		for _, c := range layer.configs {
			for prevMask, st := range states {
				candCost := st.cost + popcount64(c.mask^prevMask)
				chain := make([]*config, 0, len(st.chain)+1)
				chain = append(chain, st.chain...)
				chain = append(chain, c)
				old := next[c.mask]
				if old == nil || candCost < old.cost ||
					(candCost == old.cost && chainLess(chain, old.chain)) {
					next[c.mask] = &dpState{cost: candCost, chain: chain}
				}
			}
		}
		states = next
		if len(states) == 0 {
			// Defensive: cannot happen because every layer had configs,
			// but keep the "no half result" guarantee explicit.
			p := layer.phase
			return nil, &Failure{Unsatisfiable: true, Phase: p.ID, Witness: g.diagnose(p)}
		}
	}

	var best *dpState
	for _, st := range states {
		if best == nil || st.cost < best.cost ||
			(st.cost == best.cost && chainLess(st.chain, best.chain)) {
			best = st
		}
	}

	plan := &PlanResult{TotalSwitchToggles: best.cost, Phases: make([]PhasePlan, 0, len(layers))}
	var prevMask uint64
	for i, c := range best.chain {
		pp := PhasePlan{
			ID:    layers[i].id,
			Drive: append([]string{}, c.drive.ids...),
			Sense: append([]string{}, c.sense.ids...),
			Open:  []string{},
			Close: []string{},
		}
		if pp.Drive == nil {
			pp.Drive = []string{}
		}
		if pp.Sense == nil {
			pp.Sense = []string{}
		}
		openMask := prevMask &^ c.mask
		closeMask := c.mask &^ prevMask
		for ei, e := range f.Edges {
			bit := uint64(1) << uint(ei)
			if openMask&bit != 0 {
				pp.Open = append(pp.Open, e.ID)
			}
			if closeMask&bit != 0 {
				pp.Close = append(pp.Close, e.ID)
			}
		}
		sort.Strings(pp.Open)
		sort.Strings(pp.Close)
		plan.Phases = append(plan.Phases, pp)
		prevMask = c.mask
	}
	return plan, nil
}

// ---------------------------------------------------------------------------
// Witness diagnosis
// ---------------------------------------------------------------------------

func sortedUniqueStrings(in map[string]bool) []string {
	out := make([]string, 0, len(in))
	for s := range in {
		out = append(out, s)
	}
	sort.Strings(out)
	return out
}

func endpointsOf(g *indexedGraph, edgeIDs []string) map[string]bool {
	nodes := map[string]bool{}
	for _, id := range edgeIDs {
		if ei, ok := g.edgeIndex[id]; ok {
			e := g.f.Edges[ei]
			nodes[e.From] = true
			nodes[e.To] = true
		}
	}
	return nodes
}

// directionWitness builds evidence for a source that has no directed simple
// path to the terminal. When an undirected route exists, edges oriented
// against that route are named.
func (g *indexedGraph) directionWitness(src, dst string) Witness {
	w := Witness{Constraint: ConstraintDirection, Nodes: []string{src, dst}, Edges: []string{}}
	si, ok := g.nodeIndex[src]
	if !ok {
		return w
	}
	ti, ok := g.nodeIndex[dst]
	if !ok {
		return w
	}
	parentNode := make([]int, len(g.f.Nodes))
	parentEdge := make([]int, len(g.f.Nodes))
	for i := range parentNode {
		parentNode[i] = -1
		parentEdge[i] = -1
	}
	parentNode[si] = si
	queue := []int{si}
	for len(queue) > 0 {
		u := queue[0]
		queue = queue[1:]
		if u == ti {
			break
		}
		for _, ei := range g.und[u] {
			e := g.f.Edges[ei]
			wi := g.nodeIndex[e.From]
			if wi == u {
				wi = g.nodeIndex[e.To]
			}
			if parentNode[wi] != -1 {
				continue
			}
			parentNode[wi] = u
			parentEdge[wi] = ei
			queue = append(queue, wi)
		}
	}
	if parentNode[ti] == -1 {
		return w // graph is disconnected even ignoring directions
	}
	badEdges := map[string]bool{}
	routeNodes := map[string]bool{src: true, dst: true}
	cur := ti
	for cur != si {
		pe := parentEdge[cur]
		pu := parentNode[cur]
		e := g.f.Edges[pe]
		routeNodes[e.From] = true
		routeNodes[e.To] = true
		// Traversal went pu -> cur. A usable directed edge must be
		// oriented From=pu, To=cur; otherwise it points the wrong way.
		if !(e.From == g.f.Nodes[pu].ID && e.To == g.f.Nodes[cur].ID) {
			badEdges[e.ID] = true
		}
		cur = pu
	}
	if len(badEdges) > 0 {
		w.Edges = sortedUniqueStrings(badEdges)
		w.Nodes = sortedUniqueStrings(endpointsOf(g, w.Edges))
	} else {
		w.Nodes = sortedUniqueStrings(routeNodes)
	}
	return w
}

func (g *indexedGraph) forbiddenNodeWitness(raw []*path, self, target string) Witness {
	bad := map[string]bool{}
	for _, p := range raw {
		for _, nid := range p.nodes {
			if g.forbiddenEntry(nid, self, target) {
				bad[nid] = true
			}
		}
	}
	return Witness{
		Constraint: ConstraintSeparation,
		Nodes:      sortedUniqueStrings(bad),
		Edges:      []string{},
	}
}

func (g *indexedGraph) voltageWitness(kindPaths []*path, v float64) Witness {
	badEdges := map[string]bool{}
	for _, p := range kindPaths {
		for _, ei := range p.edgeIdx {
			e := g.f.Edges[ei]
			if !voltageContains(e, v) {
				badEdges[e.ID] = true
			}
		}
	}
	ids := sortedUniqueStrings(badEdges)
	return Witness{
		Constraint: ConstraintVoltage,
		Nodes:      sortedUniqueStrings(endpointsOf(g, ids)),
		Edges:      ids,
	}
}

func (g *indexedGraph) sharedWitness(d, s *path, targetIdx int) Witness {
	sharedNodeBits := d.nodeMask & s.nodeMask &^ (uint64(1) << uint(targetIdx))
	sharedEdgeBits := d.mask & s.mask
	nodeSet := map[string]bool{}
	for ni, n := range g.f.Nodes {
		if sharedNodeBits&(uint64(1)<<uint(ni)) != 0 {
			nodeSet[n.ID] = true
		}
	}
	edgeSet := map[string]bool{}
	for ei, e := range g.f.Edges {
		if sharedEdgeBits&(uint64(1)<<uint(ei)) != 0 {
			edgeSet[e.ID] = true
		}
	}
	return Witness{
		Constraint: ConstraintSeparation,
		Nodes:      sortedUniqueStrings(nodeSet),
		Edges:      sortedUniqueStrings(edgeSet),
	}
}

func (g *indexedGraph) mutexWitness(d, s *path) Witness {
	used := d.mask | s.mask
	for _, gm := range g.groupMasks {
		hit := used & gm
		if popcount64(hit) >= 2 {
			ids := map[string]bool{}
			for ei, e := range g.f.Edges {
				if hit&(uint64(1)<<uint(ei)) != 0 {
					ids[e.ID] = true
				}
			}
			idList := sortedUniqueStrings(ids)
			return Witness{
				Constraint: ConstraintMutex,
				Nodes:      sortedUniqueStrings(endpointsOf(g, idList)),
				Edges:      idList,
			}
		}
	}
	return Witness{Constraint: ConstraintMutex, Nodes: []string{}, Edges: []string{}}
}

// diagnose attributes a phase with no feasible pair to the first violated
// necessary condition, in the order direction -> crossing restriction ->
// voltage -> dual separation -> mutual exclusion.
func (g *indexedGraph) diagnose(p Phase) Witness {
	v := *g.f.effectiveVoltage(p)
	targetIdx := g.nodeIndex[p.Terminal]

	rawOpt := pathFilter{checkVoltage: false, checkNodes: false, self: p.Drive, target: p.Terminal}
	dRaw := g.enumeratePaths(p.Drive, rawOpt)
	sRaw := g.enumeratePaths(p.Sense, rawOpt)
	if len(dRaw) == 0 {
		return g.directionWitness(p.Drive, p.Terminal)
	}
	if len(sRaw) == 0 {
		return g.directionWitness(p.Sense, p.Terminal)
	}

	kindOpt := pathFilter{checkVoltage: false, checkNodes: true, self: p.Drive, target: p.Terminal}
	dKind := g.enumeratePaths(p.Drive, kindOpt)
	sKind := g.enumeratePaths(p.Sense, kindOpt)
	if len(dKind) == 0 {
		return g.forbiddenNodeWitness(dRaw, p.Drive, p.Terminal)
	}
	if len(sKind) == 0 {
		return g.forbiddenNodeWitness(sRaw, p.Sense, p.Terminal)
	}

	fullOpt := pathFilter{voltage: v, checkVoltage: true, checkNodes: true, self: p.Drive, target: p.Terminal}
	dFull := g.enumeratePaths(p.Drive, fullOpt)
	sFull := g.enumeratePaths(p.Sense, fullOpt)
	if len(dFull) == 0 {
		return g.voltageWitness(dKind, v)
	}
	if len(sFull) == 0 {
		return g.voltageWitness(sKind, v)
	}

	var bestOverlap *Witness
	bestScore := -1
	for _, d := range dFull {
		for _, s := range sFull {
			if pairSeparable(d, s, targetIdx) {
				// A separable pair exists; if it also satisfied mutex the
				// phase would be feasible, so the obstruction here is mutex.
				if !mutexOK(d.mask|s.mask, g.groupMasks) {
					if w := g.mutexWitness(d, s); len(w.Edges) > 0 {
						return w
					}
				}
				continue
			}
			w := g.sharedWitness(d, s, targetIdx)
			score := len(w.Nodes) + len(w.Edges)
			if bestScore < 0 || score < bestScore {
				bestScore = score
				ww := w
				bestOverlap = &ww
			}
		}
	}
	if bestOverlap != nil && (len(bestOverlap.Nodes) > 0 || len(bestOverlap.Edges) > 0) {
		return *bestOverlap
	}
	// Last resort: a mutex obstruction on any pair.
	for _, d := range dFull {
		for _, s := range sFull {
			if w := g.mutexWitness(d, s); len(w.Edges) > 0 {
				return w
			}
		}
	}
	return Witness{Constraint: ConstraintSeparation, Nodes: []string{p.Drive, p.Sense, p.Terminal}, Edges: []string{}}
}

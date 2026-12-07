package gotaskflow

// eGraph is the immutable task graph definition. It only stores nodes and
// their dependency edges; every execution builds its own runtime state on top
// of it, so the same definition can be shared by overlapping runs.
type eGraph struct { // definition graph
	name  string
	nodes []*innerNode
}

func newGraph(name string) *eGraph {
	return &eGraph{
		name:  name,
		nodes: make([]*innerNode, 0),
	}
}

func (g *eGraph) push(n ...*innerNode) {
	g.nodes = append(g.nodes, n...)
}

// walk visits every node in the definition graph, recursing into subflows
// whose instantiate hook has already produced their definition.
func (g *eGraph) walk(fn func(*innerNode)) {
	for _, n := range g.nodes {
		fn(n)
		if sf, ok := n.ptr.(*Subflow); ok && sf.isInstantiated() {
			sf.g.walk(fn)
		}
	}
}

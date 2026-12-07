package app

import (
	"sort"
)

// scalarNode is a migratable leaf: an integer/pointer value, a bitfield or a
// flexible-tail element. Composite nodes are never scalar leaves.
func isScalarLeaf(n *layoutNode) bool {
	switch n.kind {
	case "scalar", "bitfield", "flexible":
		return true
	default:
		return false
	}
}

// scalarPaths returns all scalar leaf paths in stable (sorted) order.
func scalarPaths(res *layoutResult) []string {
	out := make([]string, 0, len(res.fields))
	for p, n := range res.fields {
		if isScalarLeaf(n) {
			out = append(out, p)
		}
	}
	sort.Strings(out)
	return out
}

func fieldLayout(n *layoutNode) flatField {
	f := flatField{Offset: n.offset, Size: n.size, Kind: n.kind, Type: n.typeName}
	if n.bitOff != nil {
		f.BitOffset = n.bitOff
		f.BitWidth = n.bitW
	}
	if n.stride != nil {
		f.Stride = n.stride
	}
	return f
}

// overlapGroups groups scalar field paths that physically share at least one
// byte (bitfields packed into one storage unit, or overlapping union members).
func overlapGroups(res *layoutResult) [][]string {
	paths := scalarPaths(res)
	// Zero-size flexible nodes can never overlap real bytes.
	type span struct {
		path string
		lo   int64
		hi   int64
	}
	var spans []span
	for _, p := range paths {
		n := res.fields[p]
		if n.size <= 0 {
			continue
		}
		spans = append(spans, span{p, n.offset, n.offset + n.size})
	}
	parent := map[string]string{}
	var find func(string) string
	find = func(x string) string {
		if parent[x] == "" || parent[x] == x {
			return x
		}
		parent[x] = find(parent[x])
		return parent[x]
	}
	union := func(a, b string) {
		ra, rb := find(a), find(b)
		if ra != rb {
			parent[ra] = rb
		}
	}
	for i := range spans {
		find(spans[i].path)
		for j := i + 1; j < len(spans); j++ {
			if spans[i].lo < spans[j].hi && spans[j].lo < spans[i].hi {
				union(spans[i].path, spans[j].path)
			}
		}
	}
	groups := map[string][]string{}
	for _, sp := range spans {
		root := find(sp.path)
		groups[root] = append(groups[root], sp.path)
	}
	var out [][]string
	roots := make([]string, 0, len(groups))
	for r := range groups {
		roots = append(roots, r)
	}
	sort.Strings(roots)
	for _, r := range roots {
		g := groups[r]
		if len(g) < 2 {
			continue
		}
		sort.Strings(g)
		out = append(out, g)
	}
	return out
}

type diffEntry struct {
	Old    *flatField `json:"old"`
	New    *flatField `json:"new"`
	Status string     `json:"status"`
}

// classify compares two layouts of the same stable path.
func classify(old, now *layoutNode) string {
	o, n := fieldLayout(old), fieldLayout(now)
	moved := o.Offset != n.Offset || (o.BitOffset == nil) != (n.BitOffset == nil) ||
		(o.BitOffset != nil && *o.BitOffset != *n.BitOffset)
	widened := n.Size > o.Size || (o.BitWidth != nil && n.BitWidth != nil && *n.BitWidth > *o.BitWidth)
	narrowed := n.Size < o.Size || (o.BitWidth != nil && n.BitWidth != nil && *n.BitWidth < *o.BitWidth)
	switch {
	case widened && moved:
		return "moved+widened"
	case narrowed && moved:
		return "moved+narrowed"
	case widened:
		return "widened"
	case narrowed:
		return "narrowed"
	case moved:
		return "moved"
	default:
		return "unchanged"
	}
}

type diffReport struct {
	Fields  map[string]diffEntry `json:"fields"`
	Overlap struct {
		Old [][]string `json:"old"`
		New [][]string `json:"new"`
	} `json:"overlap"`
}

// buildDiff compares two fully-built layouts along complete stable ID paths.
func buildDiff(oldRes, newRes *layoutResult) diffReport {
	var rep diffReport
	rep.Fields = map[string]diffEntry{}
	all := map[string]bool{}
	for _, p := range scalarPaths(oldRes) {
		all[p] = true
	}
	for _, p := range scalarPaths(newRes) {
		all[p] = true
	}
	paths := make([]string, 0, len(all))
	for p := range all {
		paths = append(paths, p)
	}
	sort.Strings(paths)
	for _, p := range paths {
		o := oldRes.fields[p]
		n := newRes.fields[p]
		switch {
		case o != nil && n != nil:
			of := fieldLayout(o)
			nf := fieldLayout(n)
			rep.Fields[p] = diffEntry{Old: &of, New: &nf, Status: classify(o, n)}
		case o != nil:
			of := fieldLayout(o)
			rep.Fields[p] = diffEntry{Old: &of, Status: "removed"}
		default:
			nf := fieldLayout(n)
			rep.Fields[p] = diffEntry{New: &nf, Status: "added"}
		}
	}
	rep.Overlap.Old = overlapGroups(oldRes)
	rep.Overlap.New = overlapGroups(newRes)
	return rep
}

package koanf

import (
	"errors"
	"fmt"
	"reflect"
	"sort"
	"strings"

	"github.com/knadh/koanf/maps"
	"github.com/mitchellh/copystructure"
)

// Source names used for writes that do not carry an explicit WithSource
// name or that originate from an untracked Koanf instance imported via
// Merge/MergeAt.
const (
	// originSourceLoad is the default source of Load writes without a
	// non-empty WithSource name.
	originSourceLoad = "<load>"

	// originSourceSet records writes performed through Set.
	originSourceSet = "<set>"

	// originSourceMerge records the single synthetic writer attached to
	// leaves imported from an instance that does not track origins.
	originSourceMerge = "<merge>"
)

// ErrUntraceableMerge is returned by Load on a Koanf instance with
// Conf.TrackOrigins enabled when a custom WithMergeFunc callback is passed.
//
// A custom merge function can mutate the destination map arbitrarily, so the
// resulting values cannot be attributed to the loaded source leaf by leaf.
// The error is returned before the callback is invoked and the instance
// state (values and origins) is left untouched. Use errors.Is to detect it.
// Untracked instances continue to support WithMergeFunc unchanged.
var ErrUntraceableMerge = errors.New("koanf: origin tracking cannot attribute a custom WithMergeFunc merge")

// Attribution describes the complete provenance chain of a single terminal
// configuration value.
type Attribution struct {
	// Path is the current location of the terminal value in the explained
	// instance, as the actual hierarchy fragments (never split by the
	// configured delimiter).
	Path []string

	// Value is a defensive copy of the current terminal value.
	Value any

	// Writers is the ordered provenance chain from the earliest write to the
	// latest. The last writer explains the current value.
	Writers []Origin
}

// Origin records one write that contributed to a terminal value.
type Origin struct {
	// Source is the name of the writing source, such as a WithSource name,
	// "<load>", "<set>" or "<merge>".
	Source string

	// Path is the original location of the value inside the writing source's
	// own structure. It is not rewritten when the tree is cut, copied or
	// placed under a MergeAt prefix.
	Path []string
}

// originNode is a node of the provenance tree mirrored alongside the
// configuration map.
//
// A node is a terminal when writers is non-nil. Terminal nodes correspond to
// scalar values, nil, slices and empty maps (all of which Explain lists).
// Otherwise children holds the nested fragments of a non-empty
// map[string]any container. A node is never both.
type originNode struct {
	writers  []Origin
	children map[string]*originNode
}

func newOriginRoot() *originNode {
	return &originNode{children: make(map[string]*originNode)}
}

func newOriginContainer() *originNode {
	return &originNode{children: make(map[string]*originNode)}
}

func newOriginTerminal(writers ...Origin) *originNode {
	return &originNode{writers: writers}
}

func originChild(n *originNode, key string) *originNode {
	if n == nil || n.children == nil {
		return nil
	}
	return n.children[key]
}

func cloneOriginPath(p []string) []string {
	if p == nil {
		return nil
	}
	out := make([]string, len(p))
	copy(out, p)
	return out
}

func cloneOriginWriters(in []Origin) []Origin {
	if in == nil {
		return nil
	}
	out := make([]Origin, len(in))
	for i, o := range in {
		out[i] = Origin{Source: o.Source, Path: cloneOriginPath(o.Path)}
	}
	return out
}

// cloneOriginNode returns a deep, independent copy of an origin tree node.
func cloneOriginNode(n *originNode) *originNode {
	if n == nil {
		return nil
	}
	out := &originNode{}
	if n.writers != nil {
		out.writers = cloneOriginWriters(n.writers)
	}
	if n.children != nil {
		out.children = make(map[string]*originNode, len(n.children))
		for k, ch := range n.children {
			out.children[k] = cloneOriginNode(ch)
		}
	}
	return out
}

// cloneOriginAt returns a deep copy of the node reached by fragments p.
func cloneOriginAt(root *originNode, p []string) *originNode {
	n := root
	for _, frag := range p {
		n = originChild(n, frag)
		if n == nil {
			return nil
		}
	}
	return cloneOriginNode(n)
}

// extendPath appends key to p without aliasing p's backing array.
func extendPath(p []string, key string) []string {
	out := make([]string, 0, len(p)+1)
	out = append(out, p...)
	out = append(out, key)
	return out
}

// splitFragments mirrors maps.Unflatten's key splitting: with an empty
// delimiter the whole path string is a single fragment.
func splitFragments(path, delim string) []string {
	if delim == "" {
		return []string{path}
	}
	return strings.Split(path, delim)
}

// buildWriteOriginTree builds the provenance tree for a fresh Load/Set write.
// Every terminal leaf receives exactly one writer describing this write,
// with Path relative to the incoming payload root.
func buildWriteOriginTree(src map[string]any, source string) *originNode {
	root := newOriginRoot()
	for key, val := range src {
		root.children[key] = buildWriteOriginNode(val, []string{key}, source)
	}
	return root
}

func buildWriteOriginNode(val any, path []string, source string) *originNode {
	// A non-empty map is a container and is recursed into. An empty map is
	// itself a terminal value.
	if m, ok := val.(map[string]any); ok && len(m) > 0 {
		n := newOriginContainer()
		for k, v := range m {
			n.children[k] = buildWriteOriginNode(v, extendPath(path, k), source)
		}
		return n
	}
	return newOriginTerminal(Origin{Source: source, Path: cloneOriginPath(path)})
}

// wrapMapPrefix nests m under the given fragments, mirroring the map built
// by maps.Unflatten for MergeAt's target path.
func wrapMapPrefix(m map[string]any, prefix []string) map[string]any {
	if len(prefix) == 0 {
		return m
	}
	root := make(map[string]any)
	cur := root
	for i, frag := range prefix {
		if i == len(prefix)-1 {
			cur[frag] = m
		} else {
			child := make(map[string]any)
			cur[frag] = child
			cur = child
		}
	}
	return root
}

// wrapOriginPrefix places an origin tree root under synthetic container
// nodes for the MergeAt target prefix. The grafted node's own writer paths
// are left untouched: they describe the source's original structure.
func wrapOriginPrefix(n *originNode, prefix []string) *originNode {
	if len(prefix) == 0 || n == nil {
		return n
	}
	root := newOriginRoot()
	cur := root
	for i, frag := range prefix {
		if i == len(prefix)-1 {
			cur.children[frag] = n
		} else {
			child := newOriginContainer()
			cur.children[frag] = child
			cur = child
		}
	}
	return root
}

// copyAttributionValue returns a defensive copy of a terminal value, using
// the same copying rules as Koanf.Get so returned slices and maps cannot
// alias internal state.
func copyAttributionValue(res any) any {
	switch v := res.(type) {
	case nil:
		return nil
	case int:
		return v
	case int8:
		return v
	case int16:
		return v
	case int32:
		return v
	case int64:
		return v
	case uint:
		return v
	case uint8:
		return v
	case uint16:
		return v
	case uint32:
		return v
	case uint64:
		return v
	case float32:
		return v
	case float64:
		return v
	case string:
		return v
	case bool:
		return v
	case map[string]any:
		return maps.Copy(v)
	}

	// Skip nil pointers before copying.
	if rv := reflect.ValueOf(res); rv.Kind() == reflect.Ptr && rv.IsNil() {
		return res
	}

	out, _ := copystructure.Copy(&res)
	if ptrOut, ok := out.(*any); ok {
		return *ptrOut
	}
	return out
}

// CompareFragments compares two fragment paths lexicographically, level by
// level. A shorter path that is a prefix of the longer one sorts first.
func compareFragments(a, b []string) int {
	for i := 0; i < len(a) && i < len(b); i++ {
		if a[i] < b[i] {
			return -1
		}
		if a[i] > b[i] {
			return 1
		}
	}
	switch {
	case len(a) < len(b):
		return -1
	case len(a) > len(b):
		return 1
	default:
		return 0
	}
}

// Explain returns the provenance attributions for the given hierarchy
// fragments. The arguments are literal path fragments and are never split
// by the configured delimiter. With no arguments the whole tree is
// explained. Only terminal values are returned; nil, slices and empty maps
// are terminals. Results are sorted by their fragment path.
//
// It returns an empty slice when tracking is disabled or when the given
// path does not exist. All returned values, paths and writer paths are
// independent copies and may be mutated freely.
func (ko *Koanf) Explain(path ...string) []Attribution {
	empty := make([]Attribution, 0)
	if !ko.conf.TrackOrigins || ko.origins == nil {
		return empty
	}

	ko.mu.RLock()
	defer ko.mu.RUnlock()

	found := make([]Attribution, 0)

	if len(path) == 0 {
		collectAttributions(ko.origins, nil, ko.confMap, &found)
		sortAttributions(found)
		return found
	}

	node := ko.origins
	cur := make([]string, 0, len(path))
	for _, frag := range path {
		cur = append(cur, frag)
		node = originChild(node, frag)
		if node == nil {
			return empty
		}
	}

	if node.writers != nil {
		found = append(found, newAttribution(cur, node, ko.confMap))
	} else {
		collectAttributions(node, cur, ko.confMap, &found)
	}
	sortAttributions(found)
	return found
}

func newAttribution(path []string, n *originNode, conf map[string]any) Attribution {
	return Attribution{
		Path:    cloneOriginPath(path),
		Value:   copyAttributionValue(maps.Search(conf, path)),
		Writers: cloneOriginWriters(n.writers),
	}
}

// collectAttributions appends every terminal attribution under n, carrying
// the full current fragment path.
func collectAttributions(n *originNode, path []string, conf map[string]any, out *[]Attribution) {
	if n == nil {
		return
	}
	if n.writers != nil {
		*out = append(*out, newAttribution(path, n, conf))
		return
	}

	keys := make([]string, 0, len(n.children))
	for k := range n.children {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		collectAttributions(n.children[k], extendPath(path, k), conf, out)
	}
}

func sortAttributions(a []Attribution) {
	sort.Slice(a, func(i, j int) bool {
		return compareFragments(a[i].Path, a[j].Path) < 0
	})
}

// mergePairRec merges an incoming value map src into the current value map
// dst and the corresponding provenance tree srcO into dstO.
//
// The value-shape rules are exactly those of maps.Merge: map[string]any
// merges recursively with map[string]any; every other value is a terminal
// overwrite. Origin maintenance follows the same traversal:
//   - terminal over terminal: the incoming writers are concatenated onto
//     the existing chain, including when the value is unchanged;
//   - map and terminal swapping: the replaced structure's chain is
//     discarded and the new node adopts the incoming writers;
//   - map into map: recursion continues, and untouched sibling leaves keep
//     their chains;
//   - an empty incoming map recurses over no keys and writes nothing.
//
// srcO terminal nodes carry the writers contributed by the incoming side:
// one fresh writer for Load/Set writes, or the source instance's complete
// chains for tracked Merge/MergeAt imports. srcO is treated as read-only;
// everything adopted into dstO is deep-copied.
func mergePairRec(src, dst map[string]any, srcO, dstO *originNode) {
	for key, val := range src {
		sNode := originChild(srcO, key)
		dNode := originChild(dstO, key)
		dv, exists := dst[key]

		if !exists {
			dst[key] = val
			dstO.children[key] = cloneOriginNode(sNode)
			continue
		}

		inMap, inIsMap := val.(map[string]any)
		dvMap, dvIsMap := dv.(map[string]any)

		switch {
		case inIsMap && dvIsMap:
			// An empty source map makes maps.Merge recurse over zero keys,
			// so no value or origin write happens.
			if len(inMap) == 0 {
				continue
			}

			if dNode == nil {
				dNode = newOriginContainer()
				dstO.children[key] = dNode
			}
			if dNode.writers != nil {
				// The destination was an empty-map terminal that is being
				// expanded into a non-empty map container. The terminal
				// chain describes the replaced empty-map value and is
				// discarded; the new leaves start from this write.
				dNode.writers = nil
				dNode.children = make(map[string]*originNode)
			} else if dNode.children == nil {
				dNode.children = make(map[string]*originNode)
			}
			mergePairRec(inMap, dvMap, sNode, dNode)

		case inIsMap && !dvIsMap:
			// Incoming map replaces a terminal destination: shape swap.
			dst[key] = val
			dstO.children[key] = cloneOriginNode(sNode)

		case !inIsMap && dvIsMap:
			// Incoming terminal replaces a map destination: shape swap.
			dst[key] = val
			dstO.children[key] = cloneOriginNode(sNode)

		default:
			// Terminal over terminal: chain the incoming writers (a single
			// new writer or a whole imported chain) onto the old chain.
			// No deduplication; equal values still append.
			dst[key] = val
			if dNode == nil || dNode.writers == nil || dNode.children != nil {
				dstO.children[key] = cloneOriginNode(sNode)
			} else {
				dNode.writers = append(dNode.writers, cloneOriginWriters(sNode.writers)...)
			}
		}
	}
}

// mergePairStrictRec is the strict-merge counterpart of mergePairRec. It
// mirrors maps.MergeStrict's type checks while maintaining origins.
// Targets are expected to be copies of the current state so a returned
// error leaves the live state untouched.
func mergePairStrictRec(src, dst map[string]any, srcO, dstO *originNode, fullKey string) error {
	for key, val := range src {
		sNode := originChild(srcO, key)
		dNode := originChild(dstO, key)
		dv, exists := dst[key]

		if !exists {
			dst[key] = val
			dstO.children[key] = cloneOriginNode(sNode)
			continue
		}

		newFullKey := key
		if fullKey != "" {
			newFullKey = fullKey + "." + key
		}

		inMap, inIsMap := val.(map[string]any)

		if !inIsMap {
			// Strict mode requires identical dynamic types for terminal
			// overwrites, matching maps.MergeStrict.
			if reflect.TypeOf(dv) != reflect.TypeOf(val) {
				return fmt.Errorf("incorrect types at key %v, type %T != %T", fullKey, dv, val)
			}
			dst[key] = val
			if dNode != nil && dNode.writers != nil {
				dNode.writers = append(dNode.writers, cloneOriginWriters(sNode.writers)...)
			} else {
				dstO.children[key] = cloneOriginNode(sNode)
			}
			continue
		}

		switch bv := dv.(type) {
		case map[string]any:
			if len(inMap) == 0 {
				continue
			}
			if dNode == nil {
				dNode = newOriginContainer()
				dstO.children[key] = dNode
			}
			if dNode.writers != nil {
				dNode.writers = nil
				dNode.children = make(map[string]*originNode)
			} else if dNode.children == nil {
				dNode.children = make(map[string]*originNode)
			}
			if err := mergePairStrictRec(inMap, bv, sNode, dNode, newFullKey); err != nil {
				return err
			}
		default:
			// A map incoming over a non-map destination replaces it
			// regardless of type in maps.MergeStrict.
			dst[key] = val
			dstO.children[key] = cloneOriginNode(sNode)
		}
	}
	return nil
}

// originDeletePath removes the node at p from the origin tree and prunes
// container nodes that become empty, mirroring maps.Delete's pruning of
// empty maps along the path.
func originDeletePath(n *originNode, p []string) {
	if n == nil || len(p) == 0 {
		return
	}
	key := p[0]
	child, ok := n.children[key]
	if !ok {
		return
	}
	if len(p) == 1 {
		delete(n.children, key)
		return
	}
	originDeletePath(child, p[1:])
	if child.writers == nil && len(child.children) == 0 {
		delete(n.children, key)
	}
}

// snapshotOriginImport takes a consistent, deep-copied snapshot of an
// instance's values and (when tracking is on) its origin tree under a
// single read lock, so importers never splice values from one moment and
// origins from another.
func (in *Koanf) snapshotOriginImport() (map[string]any, *originNode, bool) {
	in.mu.RLock()
	defer in.mu.RUnlock()

	vals := maps.Copy(in.confMap)
	tracked := in.conf.TrackOrigins && in.origins != nil
	var origins *originNode
	if tracked {
		origins = cloneOriginNode(in.origins)
	}
	return vals, origins, tracked
}

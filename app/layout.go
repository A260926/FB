package app

import (
	"fmt"
	"sort"
)

// layoutNode is one laid-out field or composite container. Child offsets are
// absolute relative to the root once the tree is built; pads stay local to the
// composite that produced them and are shifted during the final walk.
type layoutNode struct {
	id       string
	path     string
	kind     string // "scalar" | "bitfield" | "struct" | "union" | "array" | "flexible"
	typeName string
	offset   int64
	size     int64
	align    int64
	bitOff   *int
	bitW     *int
	stride   *int64
	storage  int64
	flexible bool
	children []*layoutNode
	pads     []padRange // local [start,end) padding inside this composite
}

// padRange is a local [start,end) padding interval inside one composite.
type padRange struct{ start, end int64 }

type engine struct {
	scen *Scenario
	abi  *ABI
	defs map[string]*TypeDef
	pack *int // pack of the type currently being laid out (nil = none)
}

func alignUp(v, a int64) int64 { return (v + a - 1) / a * a }

func (e *engine) effAlign(natural int64) int64 {
	if e.pack != nil && natural > int64(*e.pack) {
		return int64(*e.pack)
	}
	return natural
}

// measure returns the natural size and alignment of a field type.
func (e *engine) measure(name string) (size, align int64, kind string, err error) {
	if sz, ok := integerKinds[name]; ok {
		return sz, int64(e.abi.IntegerAlign[name]), "scalar", nil
	}
	if name == "pointer" {
		return int64(e.abi.PointerSize), int64(e.abi.PointerAlign), "scalar", nil
	}
	td, ok := e.scen.resolve(e.defs, name)
	if !ok {
		return 0, 0, "", fmt.Errorf("unknown type reference %q", name)
	}
	n, _, err := e.layoutType(td, name, false)
	if err != nil {
		return 0, 0, "", err
	}
	return n.size, n.align, td.Kind, nil
}

// layoutType lays a named struct/union out at relative origin 0.
func (e *engine) layoutType(td *TypeDef, typeName string, isRoot bool) (*layoutNode, []padRange, error) {
	prevPack := e.pack
	e.pack = td.Pack
	defer func() { e.pack = prevPack }()

	n := &layoutNode{kind: td.Kind, typeName: typeName}
	var err error
	if td.Kind == "struct" {
		err = e.layoutStruct(td, n, isRoot)
	} else {
		err = e.layoutUnion(td, n)
	}
	if err != nil {
		return nil, nil, err
	}
	return n, n.pads, nil
}

type bitUnit struct {
	base  int64
	typ   string
	size  int64
	used  int // lsb0: bits consumed from the low end; msb0: from the high end
	total int
}

func (u *bitUnit) remaining() int { return u.total - u.used }

// layoutStruct fills n with struct members; n.pads receives local padding.
func (e *engine) layoutStruct(td *TypeDef, n *layoutNode, isRoot bool) error {
	cursor := int64(0)
	maxAlign := int64(1)
	var unit *bitUnit

	for i, f := range td.Fields {
		storageSize, naturalAlign, _, err := e.measure(f.Type)
		if err != nil {
			return err
		}
		eff := e.effAlign(naturalAlign)

		if f.Bits != nil {
			width := *f.Bits
			if width == 0 {
				// Zero-width bitfield: terminate the open unit and align to
				// its own type boundary; it never becomes a readable field.
				unit = nil
				aligned := alignUp(cursor, eff)
				if aligned > cursor {
					n.pads = append(n.pads, padRange{cursor, aligned})
				}
				cursor = aligned
				continue
			}
			if _, ok := integerKinds[f.Type]; !ok {
				return fmt.Errorf("field %q: bitfield storage type must be an integer", f.ID)
			}
			if unit == nil || unit.typ != f.Type || unit.remaining() < width {
				unit = nil
				aligned := alignUp(cursor, eff)
				if aligned > cursor {
					n.pads = append(n.pads, padRange{cursor, aligned})
				}
				cursor = aligned
				unit = &bitUnit{base: cursor, typ: f.Type, size: storageSize, total: int(storageSize) * 8}
				cursor += storageSize
			}
			var off int
			if e.abi.BitOrder == "lsb0" {
				off = unit.used
				unit.used += width
			} else { // msb0: the first field is numbered from the high end
				unit.used += width
				off = unit.total - unit.used
			}
			bo, bw := off, width
			n.children = append(n.children, &layoutNode{
				id: f.ID, kind: "bitfield", typeName: f.Type,
				offset: unit.base, size: unit.size, align: eff,
				bitOff: &bo, bitW: &bw, storage: unit.size,
			})
			if eff > maxAlign {
				maxAlign = eff
			}
			continue
		}

		// An ordinary field always closes the open bitfield storage unit.
		unit = nil
		aligned := alignUp(cursor, eff)
		if aligned > cursor {
			n.pads = append(n.pads, padRange{cursor, aligned})
		}
		cursor = aligned

		if f.Flexible {
			if !isRoot || i != len(td.Fields)-1 {
				return fmt.Errorf("field %q: flexible arrays are only allowed as the last member of the top-level struct", f.ID)
			}
			elemSize, elemAlign, _, err := e.measure(f.Type)
			if err != nil {
				return err
			}
			stride := elemSize
			n.children = append(n.children, &layoutNode{
				id: f.ID, kind: "flexible", typeName: f.Type,
				offset: cursor, size: 0, align: elemAlign,
				stride: &stride, storage: elemSize, flexible: true,
			})
			if eff > maxAlign {
				maxAlign = eff
			}
			// sizeof excludes the flexible tail: cursor does not advance.
			continue
		}

		child, err := e.placeField(f, cursor)
		if err != nil {
			return err
		}
		n.children = append(n.children, child)
		cursor += child.size
		if eff > maxAlign {
			maxAlign = eff
		}
	}

	n.align = maxAlign
	n.size = alignUp(cursor, maxAlign)
	if n.size > cursor {
		n.pads = append(n.pads, padRange{cursor, n.size})
	}
	if n.size > maxLayoutBytes {
		return fmt.Errorf("layout of %s is %d bytes, exceeding the 16MiB limit", n.typeName, n.size)
	}
	return nil
}

// layoutUnion places every member at origin 0; each bitfield member owns a
// complete standalone storage unit. Size is the largest member rounded up to
// the union alignment.
func (e *engine) layoutUnion(td *TypeDef, n *layoutNode) error {
	var maxSize, maxAlign int64
	for _, f := range td.Fields {
		storageSize, naturalAlign, _, err := e.measure(f.Type)
		if err != nil {
			return err
		}
		eff := e.effAlign(naturalAlign)
		if eff > maxAlign {
			maxAlign = eff
		}
		if f.Bits != nil {
			width := *f.Bits
			if width == 0 {
				continue // zero-width members are not readable fields
			}
			total := int(storageSize) * 8
			off := 0
			if e.abi.BitOrder == "msb0" {
				off = total - width
			}
			bo, bw := off, width
			n.children = append(n.children, &layoutNode{
				id: f.ID, kind: "bitfield", typeName: f.Type,
				offset: 0, size: storageSize, align: eff,
				bitOff: &bo, bitW: &bw, storage: storageSize,
			})
			if storageSize > maxSize {
				maxSize = storageSize
			}
			continue
		}
		if f.Flexible {
			return fmt.Errorf("field %q: flexible members are forbidden in unions", f.ID)
		}
		child, err := e.placeField(f, 0)
		if err != nil {
			return err
		}
		n.children = append(n.children, child)
		if child.size > maxSize {
			maxSize = child.size
		}
	}
	n.align = maxAlign
	n.size = alignUp(maxSize, maxAlign)
	if n.size > maxSize {
		n.pads = append(n.pads, padRange{maxSize, n.size})
	}
	return nil
}

// placeField lays one non-bitfield member at the given absolute cursor.
func (e *engine) placeField(f *FieldDef, at int64) (*layoutNode, error) {
	if f.Count != nil {
		elemSize, elemAlign, kind, err := e.measure(f.Type)
		if err != nil {
			return nil, err
		}
		count := int64(*f.Count)
		stride := elemSize
		arr := &layoutNode{
			id: f.ID, kind: "array", typeName: f.Type,
			offset: at, size: count * elemSize, align: elemAlign, stride: &stride,
		}
		for i := int64(0); i < count; i++ {
			// The element id is just the array index; assignPaths builds the
			// full "field.0..." stable path from the tree hierarchy.
			elem, err := e.placeValue(f.Type, kind, fmt.Sprint(i), at+i*elemSize)
			if err != nil {
				return nil, err
			}
			arr.children = append(arr.children, elem)
		}
		if arr.size > maxLayoutBytes {
			return nil, fmt.Errorf("array %s exceeds the 16MiB layout limit", f.ID)
		}
		return arr, nil
	}
	_, align, kind, err := e.measure(f.Type)
	if err != nil {
		return nil, err
	}
	child, err := e.placeValue(f.Type, kind, f.ID, at)
	if err != nil {
		return nil, err
	}
	child.align = align
	return child, nil
}

// placeValue lays a scalar or named composite value at the given offset.
func (e *engine) placeValue(typeName, kind, path string, at int64) (*layoutNode, error) {
	if kind == "scalar" {
		size, _, _, err := e.measure(typeName)
		if err != nil {
			return nil, err
		}
		return &layoutNode{id: path, path: path, kind: "scalar", typeName: typeName, offset: at, size: size, storage: size}, nil
	}
	td, ok := e.scen.resolve(e.defs, typeName)
	if !ok {
		return nil, fmt.Errorf("unknown type reference %q", typeName)
	}
	inner, _, err := e.layoutType(td, typeName, false)
	if err != nil {
		return nil, err
	}
	inner.id = path
	inner.path = path
	applyOffset(inner, at) // shift the whole origin-0 subtree to at
	return inner, nil
}

func applyOffset(n *layoutNode, base int64) {
	n.offset += base
	for _, c := range n.children {
		applyOffset(c, base)
	}
}

// assignPaths fills stable dot-joined ID paths after the tree is built.
func assignPaths(n *layoutNode, parent string) {
	if n.id != "" {
		if parent == "" {
			n.path = n.id
		} else {
			n.path = parent + "." + n.id
		}
	} else {
		n.path = parent
	}
	for _, c := range n.children {
		assignPaths(c, n.path)
	}
}

type flatField struct {
	Offset    int64  `json:"offset"`
	Size      int64  `json:"size"`
	BitOffset *int   `json:"bitOffset,omitempty"`
	BitWidth  *int   `json:"bitWidth,omitempty"`
	Stride    *int64 `json:"stride,omitempty"`
	Kind      string `json:"kind"`
	Type      string `json:"type"`
}

type layoutResult struct {
	root   *layoutNode
	fields map[string]*layoutNode
	pads   [][2]int64
}

// buildLayout runs the full layout for one request; validation failures abort
// before any partial layout can be produced.
func (s *Scenario) buildLayout(abiName, version, typeName string) (*ABI, *layoutResult, error) {
	abi, ok := s.ABIs[abiName]
	if !ok {
		return nil, nil, fmt.Errorf("unknown ABI %q", abiName)
	}
	defs, ok := s.Versions[version]
	if !ok {
		return nil, nil, fmt.Errorf("unknown version %q", version)
	}
	td, ok := s.resolve(defs, typeName)
	if !ok {
		return nil, nil, fmt.Errorf("version %q has no type %q", version, typeName)
	}
	e := &engine{scen: s, abi: abi, defs: defs}
	root, _, err := e.layoutType(td, typeName, true)
	if err != nil {
		return nil, nil, err
	}
	// The root type itself must not contribute a path prefix: member paths
	// start at the first field id (e.g. "payload", "payload.lo").
	root.id = ""
	assignPaths(root, "")
	root.id = typeName

	res := &layoutResult{root: root, fields: map[string]*layoutNode{}}
	var walk func(n *layoutNode)
	walk = func(n *layoutNode) {
		if n.path != "" {
			res.fields[n.path] = n
		}
		for _, p := range n.pads {
			res.pads = append(res.pads, [2]int64{n.offset + p.start, n.offset + p.end})
		}
		for _, c := range n.children {
			walk(c)
		}
	}
	walk(root)
	sort.Slice(res.pads, func(i, j int) bool { return res.pads[i][0] < res.pads[j][0] })
	return abi, res, nil
}

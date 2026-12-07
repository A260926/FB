package app

import (
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"sort"
)

// decodeUint reads an unsigned integer of 1/2/4/8 bytes in the ABI order.
func decodeUint(b []byte, order string) (uint64, error) {
	switch len(b) {
	case 1:
		return uint64(b[0]), nil
	case 2:
		if order == "big" {
			return uint64(binary.BigEndian.Uint16(b)), nil
		}
		return uint64(binary.LittleEndian.Uint16(b)), nil
	case 4:
		if order == "big" {
			return uint64(binary.BigEndian.Uint32(b)), nil
		}
		return uint64(binary.LittleEndian.Uint32(b)), nil
	case 8:
		if order == "big" {
			return binary.BigEndian.Uint64(b), nil
		}
		return binary.LittleEndian.Uint64(b), nil
	default:
		return 0, fmt.Errorf("unsupported scalar width %d", len(b))
	}
}

func encodeUint(b []byte, v uint64, order string) error {
	switch len(b) {
	case 1:
		b[0] = byte(v)
	case 2:
		if order == "big" {
			binary.BigEndian.PutUint16(b, uint16(v))
		} else {
			binary.LittleEndian.PutUint16(b, uint16(v))
		}
	case 4:
		if order == "big" {
			binary.BigEndian.PutUint32(b, uint32(v))
		} else {
			binary.LittleEndian.PutUint32(b, uint32(v))
		}
	case 8:
		if order == "big" {
			binary.BigEndian.PutUint64(b, v)
		} else {
			binary.LittleEndian.PutUint64(b, v)
		}
	default:
		return fmt.Errorf("unsupported scalar width %d", len(b))
	}
	return nil
}

func bitMask(w int) uint64 {
	if w >= 64 {
		return ^uint64(0)
	}
	return (uint64(1) << w) - 1
}

// readScalar extracts the numeric value of one scalar or bitfield leaf from a
// byte sample. Bit numbering (lsb0/msb0) is already expressed as bitOffset
// from the storage unit's LSB; byte order only builds the unit integer.
func readScalar(n *layoutNode, buf []byte, order string) (uint64, error) {
	if n.offset < 0 || n.offset+n.size > int64(len(buf)) {
		return 0, fmt.Errorf("field %s at bytes [%d,%d) is outside the sample of %d bytes", n.path, n.offset, n.offset+n.size, len(buf))
	}
	unit, err := decodeUint(buf[n.offset:n.offset+n.size], order)
	if err != nil {
		return 0, err
	}
	if n.kind == "bitfield" {
		unit = (unit >> uint(*n.bitOff)) & bitMask(*n.bitW)
	}
	return unit, nil
}

// writeScalar places a value into a freshly zeroed target buffer.
func writeScalar(n *layoutNode, buf []byte, v uint64, order string) error {
	if n.kind == "bitfield" {
		unit, err := decodeUint(buf[n.offset:n.offset+n.size], order)
		if err != nil {
			return err
		}
		unit |= (v & bitMask(*n.bitW)) << uint(*n.bitOff)
		return encodeUint(buf[n.offset:n.offset+n.size], unit, order)
	}
	return encodeUint(buf[n.offset:n.offset+n.size], v, order)
}

// activeScalars walks a layout tree and keeps only scalar leaves reachable
// through the explicitly selected union members. Every union encountered must
// have an entry in selections keyed by the union's container path.
func activeScalars(root *layoutNode, selections map[string]string, extra []*layoutNode) (map[string]*layoutNode, error) {
	active := map[string]*layoutNode{}
	var unions []string

	var walk func(n *layoutNode) error
	walk = func(n *layoutNode) error {
		if n.kind == "union" {
			unions = append(unions, n.path)
			member, ok := selections[n.path]
			if !ok {
				return fmt.Errorf("union %q has no explicit active member selection", n.path)
			}
			var chosen *layoutNode
			for _, c := range n.children {
				if c.id == member || c.path == member {
					chosen = c
					break
				}
			}
			if chosen == nil {
				return fmt.Errorf("union %q has no member %q", n.path, member)
			}
			return walk(chosen)
		}
		if isScalarLeaf(n) && n.kind != "flexible" {
			active[n.path] = n
			return nil
		}
		for _, c := range n.children {
			if err := walk(c); err != nil {
				return err
			}
		}
		return nil
	}
	if err := walk(root); err != nil {
		return nil, err
	}
	for _, t := range extra {
		if err := walk(t); err != nil {
			return nil, err
		}
	}

	// Reject selections naming containers that are not unions in this layout.
	known := map[string]bool{}
	for _, u := range unions {
		known[u] = true
	}
	for _, t := range extra {
		collectUnionPaths(t, known)
	}
	var keys []string
	for k := range selections {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		if !known[k] {
			return nil, fmt.Errorf("active-member selection %q does not name a union in this layout", k)
		}
	}
	return active, nil
}

func collectUnionPaths(n *layoutNode, out map[string]bool) {
	if n.kind == "union" {
		out[n.path] = true
	}
	for _, c := range n.children {
		collectUnionPaths(c, out)
	}
}

// tailInfo describes the top-level flexible tail of a root layout.
type tailInfo struct {
	node  *layoutNode
	count int64
}

func findTail(root *layoutNode) *layoutNode {
	for _, c := range root.children {
		if c.flexible {
			return c
		}
	}
	return nil
}

// layoutTailElements materializes one virtual element tree per tail index.
func (s *Scenario) layoutTailElements(res *layoutResult, abiName, version string, count int64) ([]*layoutNode, error) {
	tail := findTail(res.root)
	if tail == nil {
		if count != 0 {
			return nil, fmt.Errorf("this type has no flexible tail; tailCount must be 0 or absent")
		}
		return nil, nil
	}
	defs := s.Versions[version]
	e := &engine{scen: s, abi: s.ABIs[abiName], defs: defs}
	stride := *tail.stride
	var out []*layoutNode
	for i := int64(0); i < count; i++ {
		elemPath := fmt.Sprintf("%s.%d", tail.id, i)
		_, _, kind, err := e.measure(tail.typeName)
		if err != nil {
			return nil, err
		}
		elem, err := e.placeValue(tail.typeName, kind, elemPath, tail.offset+i*stride)
		if err != nil {
			return nil, err
		}
		assignPaths(elem, "") // element id is already "tail.i"
		out = append(out, elem)
	}
	return out, nil
}

type migrateRequest struct {
	From      layoutRef         `json:"from"`
	To        layoutRef         `json:"to"`
	SourceHex string            `json:"sourceHex"`
	FromUnion map[string]string `json:"fromUnion"`
	ToUnion   map[string]string `json:"toUnion"`
	TailCount *int              `json:"tailCount"`
}

type layoutRef struct {
	ABI     string `json:"abi"`
	Version string `json:"version"`
	Type    string `json:"type"`
}

type migrateResponse struct {
	TargetHex string   `json:"targetHex"`
	Fields    []string `json:"fields"`
}

// runMigrate validates everything first and only then emits a target buffer;
// any single field failure rejects the whole migration with no half result.
func (s *Scenario) runMigrate(req *migrateRequest) (*migrateResponse, error) {
	srcABI, srcRes, err := s.buildLayout(req.From.ABI, req.From.Version, req.From.Type)
	if err != nil {
		return nil, err
	}
	dstABI, dstRes, err := s.buildLayout(req.To.ABI, req.To.Version, req.To.Type)
	if err != nil {
		return nil, err
	}

	sample, err := hex.DecodeString(stripHexPrefix(req.SourceHex))
	if err != nil {
		return nil, fmt.Errorf("sourceHex is not valid hexadecimal: %w", err)
	}

	srcTail := findTail(srcRes.root)
	var srcTailCount int64
	if srcTail != nil {
		extra := int64(len(sample)) - srcRes.root.size
		stride := *srcTail.stride
		if extra < 0 || extra%stride != 0 {
			return nil, fmt.Errorf("source sample is %d bytes but sizeof is %d with tail stride %d; length must be sizeof + k*stride", len(sample), srcRes.root.size, stride)
		}
		srcTailCount = extra / stride
		if srcTailCount > maxTailCount {
			return nil, fmt.Errorf("source tail holds %d elements, exceeding the %d limit", srcTailCount, maxTailCount)
		}
	} else if int64(len(sample)) != srcRes.root.size {
		return nil, fmt.Errorf("source sample is %d bytes but the source sizeof is %d", len(sample), srcRes.root.size)
	}

	var wantTail int64
	if req.TailCount != nil {
		wantTail = int64(*req.TailCount)
		if wantTail < 0 || wantTail > maxTailCount {
			return nil, fmt.Errorf("tailCount %d is outside 0..%d", wantTail, maxTailCount)
		}
	}
	dstTail := findTail(dstRes.root)
	if dstTail == nil && wantTail != 0 {
		return nil, fmt.Errorf("target type has no flexible tail; tailCount must be 0 or absent")
	}

	srcTailElems, err := s.layoutTailElements(srcRes, req.From.ABI, req.From.Version, srcTailCount)
	if err != nil {
		return nil, err
	}
	dstTailElems, err := s.layoutTailElements(dstRes, req.To.ABI, req.To.Version, wantTail)
	if err != nil {
		return nil, err
	}

	srcActive, err := activeScalars(srcRes.root, req.FromUnion, srcTailElems)
	if err != nil {
		return nil, fmt.Errorf("source union selection: %w", err)
	}
	dstActive, err := activeScalars(dstRes.root, req.ToUnion, dstTailElems)
	if err != nil {
		return nil, fmt.Errorf("target union selection: %w", err)
	}

	targetLen := dstRes.root.size
	if dstTail != nil {
		targetLen += wantTail * *dstTail.stride
	}
	if targetLen > maxLayoutBytes {
		return nil, fmt.Errorf("target buffer of %d bytes exceeds the 16MiB limit", targetLen)
	}
	target := make([]byte, targetLen) // padding and untouched bytes are zero

	// Validate every value before writing anything, so a late overflow can
	// never leave a partially applied target behind.
	type move struct {
		src, dst *layoutNode
	}
	var moves []move
	paths := make([]string, 0, len(srcActive))
	for p := range srcActive {
		paths = append(paths, p)
	}
	sort.Strings(paths)
	for _, p := range paths {
		dn, ok := dstActive[p]
		if !ok {
			continue // field removed in the target: deliberately discarded
		}
		sn := srcActive[p]
		v, err := readScalar(sn, sample, srcABI.ByteOrder)
		if err != nil {
			return nil, err
		}
		capBits := 64
		if dn.kind == "bitfield" {
			capBits = *dn.bitW
		} else {
			capBits = int(dn.size) * 8
		}
		if v > bitMask(capBits) {
			return nil, fmt.Errorf("field %s value %#x does not fit the narrowed target (%d bits); migration rejected", p, v, capBits)
		}
		moves = append(moves, move{sn, dn})
	}

	migrated := make([]string, 0, len(moves))
	for _, m := range moves {
		v, err := readScalar(m.src, sample, srcABI.ByteOrder)
		if err != nil {
			return nil, err
		}
		if err := writeScalar(m.dst, target, v, dstABI.ByteOrder); err != nil {
			return nil, err
		}
		migrated = append(migrated, m.dst.path)
	}
	sort.Strings(migrated)
	return &migrateResponse{TargetHex: hex.EncodeToString(target), Fields: migrated}, nil
}

func stripHexPrefix(h string) string {
	if len(h) >= 2 && (h[:2] == "0x" || h[:2] == "0X") {
		return h[2:]
	}
	return h
}

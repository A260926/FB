// Copyright 2021 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package obj

import (
	"debug/elf"
	"encoding/binary"
	"fmt"
	"math"
	"sort"
)

// A WriteAuditLimits bounds the work performed by AuditELFWrites.
type WriteAuditLimits struct {
	// MaxTableBytes bounds the total number of distinct physical
	// file bytes read as dynamic/relocation table evidence.
	MaxTableBytes uint64
	// MaxWrites bounds the number of normalized writes.
	MaxWrites uint64
}

// A WriteOrigin identifies one place in the dynamic table that
// referenced a relocation record.
type WriteOrigin struct {
	// Tag is the dynamic tag that pointed at the table.
	Tag int64
	// DynamicOffset is the file offset of the dynamic tag entry.
	DynamicOffset uint64
	// TableVA is the virtual address of the table the tag refers to.
	TableVA uint64
	// Entry is the index of the record within that table.
	Entry uint64
	// FileOffset is the file offset of the record's first byte.
	FileOffset uint64
	// Bit is the RELR bitmap bit that produced this write, or zero.
	Bit uint8
}

// A WritePiece is the intersection of a write interval with one
// PT_LOAD segment.
type WritePiece struct {
	Start, End uint64
	// Load is the program header index of the PT_LOAD segment.
	Load int
	// FileOffset is the file offset of the first byte of the piece, or
	// zero when Zero is true.
	FileOffset uint64
	// Zero indicates the piece comes from zero fill rather than file
	// bytes.
	Zero bool
	// Flags are the segment's permissions.
	Flags elf.ProgFlag
}

// A WriteRecord is one normalized dynamic write.
type WriteRecord struct {
	// ID is a dense index assigned after sorting.
	ID uint64
	// Target is the virtual address written by the record.
	Target uint64
	// Size is the width of the write in bytes. It is zero when the
	// width is unknown.
	Size uint64
	// Known reports whether the write width is known.
	Known bool
	// Type is the ELF relocation type.
	Type uint32
	// Origins lists every dynamic table reference to this record.
	Origins []WriteOrigin
	// Pieces describes how the target interval maps onto PT_LOAD
	// segments.
	Pieces []WritePiece
	// Issues lists stable, sorted audit findings.
	Issues []string
}

// A WriteConflict reports two distinct writes whose byte intervals
// overlap.
type WriteConflict struct {
	A, B       uint64
	Start, End uint64
}

// A WriteAudit is the result of AuditELFWrites.
type WriteAudit struct {
	Writes    []WriteRecord
	Conflicts []WriteConflict
}

// ELF dynamic tags used by the write audit.
const (
	waDTNull     = 0
	waDTRela     = 7
	waDTRelaSz   = 8
	waDTRelaEnt  = 9
	waDTRel      = 17
	waDTRelSz    = 18
	waDTPltRel   = 20
	waDTPltRelSz = 2
	waDTJmpRel   = 23
	waDTRelrSz   = 35
	waDTRelr     = 36
	waDTRelrEnt  = 37
)

// x86-64 relocation widths relevant to the audit. A missing entry
// means the width is unknown; in particular, COPY is deliberately not
// treated as a zero-width write.
var waWidths = map[uint32]uint64{
	0:  0, // R_X86_64_NONE, produces no write at all
	1:  8, // R_X86_64_64
	2:  4, // R_X86_64_PC32
	4:  4, // R_X86_64_PLT32
	6:  8, // R_X86_64_GLOB_DAT
	7:  8, // R_X86_64_JMP_SLOT
	8:  8, // R_X86_64_RELATIVE
	10: 4, // R_X86_64_32
	11: 4, // R_X86_64_32S
	12: 2, // R_X86_64_16
	13: 2, // R_X86_64_PC16
	14: 1, // R_X86_64_8
	15: 1, // R_X86_64_PC8
	37: 8, // R_X86_64_IRELATIVE
}

// AuditELFWrites performs a read-only audit of the dynamic relocations
// in a little-endian x86-64 ET_EXEC or ET_DYN file. It uses only
// PT_DYNAMIC and PT_LOAD program headers as evidence and never loads,
// executes, or modifies the image.
func AuditELFWrites(f File, limits WriteAuditLimits) (WriteAudit, error) {
	var empty WriteAudit
	if limits.MaxTableBytes == 0 || limits.MaxWrites == 0 {
		return empty, fmt.Errorf("write audit: MaxTableBytes and MaxWrites must be positive")
	}

	af, ok := f.(AsDebugElf)
	if !ok {
		return empty, fmt.Errorf("write audit: file does not expose ELF metadata")
	}
	raw := af.AsDebugElf()
	if raw == nil {
		return empty, fmt.Errorf("write audit: file does not expose ELF metadata")
	}
	if raw.Class != elf.ELFCLASS64 || raw.Data != elf.ELFDATA2LSB || raw.Machine != elf.EM_X86_64 {
		return empty, fmt.Errorf("write audit: unsupported ELF class, byte order, or machine")
	}
	if raw.Type != elf.ET_EXEC && raw.Type != elf.ET_DYN {
		return empty, fmt.Errorf("write audit: unsupported ELF type %v", raw.Type)
	}

	ctx := &auditCtx{raw: raw, maxTableBytes: limits.MaxTableBytes}

	// A file with no PT_DYNAMIC has no dynamic writes. Exactly one
	// PT_DYNAMIC is required to gather dynamic table evidence.
	var dynamics []*elf.Prog
	for _, p := range raw.Progs {
		if p.Type == elf.PT_DYNAMIC {
			dynamics = append(dynamics, p)
		}
	}
	if len(dynamics) == 0 {
		return empty, nil
	}
	if len(dynamics) > 1 {
		return empty, fmt.Errorf("write audit: found %d PT_DYNAMIC segments, want exactly one", len(dynamics))
	}
	dyn := dynamics[0]
	if dyn.Filesz%16 != 0 {
		return empty, fmt.Errorf("write audit: PT_DYNAMIC Filesz %#x is not a multiple of 16", dyn.Filesz)
	}

	// Collect and validate the PT_LOAD segments used for VA-to-file
	// mapping and for write coverage.
	for pi, p := range raw.Progs {
		if p.Type != elf.PT_LOAD {
			continue
		}
		if p.Filesz > p.Memsz {
			return empty, fmt.Errorf("write audit: PT_LOAD %d has Filesz %#x > Memsz %#x", pi, p.Filesz, p.Memsz)
		}
		if p.Vaddr+p.Filesz < p.Vaddr || p.Vaddr+p.Memsz < p.Vaddr || p.Off+p.Filesz < p.Off {
			return empty, fmt.Errorf("write audit: PT_LOAD %d field range overflows", pi)
		}
		ctx.loads = append(ctx.loads, &progSeg{
			index:  pi,
			prog:   p,
			va:     p.Vaddr,
			memsz:  p.Memsz,
			filesz: p.Filesz,
			off:    p.Off,
			flags:  p.Flags,
		})
	}

	ctx.computeMappingConflicts()
	ctx.cov = &waCoverage{}

	// Read and decode the dynamic table.
	dynTable, err := ctx.readTable(dyn.Vaddr, dyn.Filesz, waKindDynamic)
	if err != nil {
		return empty, err
	}
	tags := make(map[int64][]waDynEntry)
	for off := uint64(0); off+16 <= uint64(len(dynTable.b)); off += 16 {
		tag := int64(binary.LittleEndian.Uint64(dynTable.b[off:]))
		if tag == waDTNull {
			break
		}
		val := binary.LittleEndian.Uint64(dynTable.b[off+8:])
		p, err := dynTable.physAt(off)
		if err != nil {
			return empty, fmt.Errorf("write audit: dynamic entry at table offset %#x has no file source", off)
		}
		tags[tag] = append(tags[tag], waDynEntry{off: p, val: val})
	}

	// Duplicate known tags are acceptable only if their values agree.
	for _, tag := range []int64{
		waDTRela, waDTRelaSz, waDTRelaEnt, waDTRel, waDTRelSz,
		waDTJmpRel, waDTPltRelSz, waDTPltRel,
		waDTRelr, waDTRelrSz, waDTRelrEnt,
	} {
		ents := tags[tag]
		for i := 1; i < len(ents); i++ {
			if ents[i].val != ents[0].val {
				return empty, fmt.Errorf("write audit: duplicate dynamic tag %d has conflicting values %#x and %#x", tag, ents[0].val, ents[i].val)
			}
		}
	}

	b := newWriteBuilder(limits.MaxWrites)

	// DT_REL is not supported when non-empty.
	if ents, ok := tags[waDTRel]; ok {
		szEnts, ok := tags[waDTRelSz]
		if !ok {
			return empty, fmt.Errorf("write audit: DT_REL present without DT_RELSZ")
		}
		if szEnts[0].val > 0 {
			return empty, fmt.Errorf("write audit: DT_REL relocations are unsupported")
		}
		_ = ents
	} else if ents, ok := tags[waDTRelSz]; ok && ents[0].val > 0 {
		return empty, fmt.Errorf("write audit: DT_RELSZ is non-empty but DT_REL is missing")
	}

	// DT_RELA group.
	if present, err := waRequireGroup(tags, "DT_RELA", waDTRela, waDTRelaSz, waDTRelaEnt); err != nil {
		return empty, err
	} else if present {
		va := tags[waDTRela][0].val
		size := tags[waDTRelaSz][0].val
		if tags[waDTRelaEnt][0].val != 24 {
			return empty, fmt.Errorf("write audit: DT_RELAENT is %d, want 24", tags[waDTRelaEnt][0].val)
		}
		if size%24 != 0 {
			return empty, fmt.Errorf("write audit: DT_RELASZ %#x is not a multiple of 24", size)
		}
		td, err := ctx.readTable(va, size, waKindRela)
		if err != nil {
			return empty, err
		}
		if err := b.addRelaTable(td, waDTRela, va, tags[waDTRela]); err != nil {
			return empty, err
		}
	}

	// DT_JMPREL group.
	if present, err := waRequireGroup(tags, "DT_JMPREL", waDTJmpRel, waDTPltRelSz, waDTPltRel); err != nil {
		return empty, err
	} else if present {
		if tags[waDTPltRel][0].val != waDTRela {
			return empty, fmt.Errorf("write audit: DT_PLTREL is %d, want DT_RELA (%d)", tags[waDTPltRel][0].val, waDTRela)
		}
		va := tags[waDTJmpRel][0].val
		size := tags[waDTPltRelSz][0].val
		if size%24 != 0 {
			return empty, fmt.Errorf("write audit: DT_PLTRELSZ %#x is not a multiple of 24", size)
		}
		td, err := ctx.readTable(va, size, waKindRela)
		if err != nil {
			return empty, err
		}
		if err := b.addRelaTable(td, waDTJmpRel, va, tags[waDTJmpRel]); err != nil {
			return empty, err
		}
	}

	// DT_RELR group.
	if present, err := waRequireGroup(tags, "DT_RELR", waDTRelr, waDTRelrSz, waDTRelrEnt); err != nil {
		return empty, err
	} else if present {
		va := tags[waDTRelr][0].val
		size := tags[waDTRelrSz][0].val
		if tags[waDTRelrEnt][0].val != 8 {
			return empty, fmt.Errorf("write audit: DT_RELRENT is %d, want 8", tags[waDTRelrEnt][0].val)
		}
		if size%8 != 0 {
			return empty, fmt.Errorf("write audit: DT_RELRSZ %#x is not a multiple of 8", size)
		}
		td, err := ctx.readTable(va, size, waKindRelr)
		if err != nil {
			return empty, err
		}
		if err := b.addRelrTable(td, va, tags[waDTRelr]); err != nil {
			return empty, err
		}
	}

	return b.finish(ctx)
}

type waDynEntry struct {
	off uint64
	val uint64
}

func waRequireGroup(tags map[int64][]waDynEntry, name string, group ...int64) (bool, error) {
	present := false
	for _, tag := range group {
		if len(tags[tag]) != 0 {
			present = true
		}
	}
	if !present {
		return false, nil
	}
	for _, tag := range group {
		if len(tags[tag]) == 0 {
			return false, fmt.Errorf("write audit: %s group is missing required dynamic tag %d", name, tag)
		}
	}
	return true, nil
}

type progSeg struct {
	index  int
	prog   *elf.Prog
	va     uint64
	memsz  uint64
	filesz uint64
	off    uint64
	flags  elf.ProgFlag
}

func (s *progSeg) fileNameEnd() uint64 {
	return s.va + s.filesz
}

func (s *progSeg) memEnd() uint64 {
	return s.va + s.memsz
}

// readAt reads into buf from the segment's own program reader. relOff
// is relative to the start of the segment's file bytes.
func (s *progSeg) readAt(relOff uint64, buf []byte) error {
	if s.prog.ReaderAt == nil {
		return fmt.Errorf("write audit: PT_LOAD %d has no readable file data", s.index)
	}
	if relOff+uint64(len(buf)) < relOff || relOff+uint64(len(buf)) > s.filesz {
		return fmt.Errorf("write audit: read past PT_LOAD %d file bytes", s.index)
	}
	if relOff > math.MaxInt64 {
		return fmt.Errorf("write audit: PT_LOAD %d offset overflows int64", s.index)
	}
	n, err := s.prog.ReaderAt.ReadAt(buf, int64(relOff))
	if err != nil {
		return fmt.Errorf("write audit: reading PT_LOAD %d: %w", s.index, err)
	}
	if n != len(buf) {
		return fmt.Errorf("write audit: short read from PT_LOAD %d: got %d bytes, want %d", s.index, n, len(buf))
	}
	return nil
}

type waVARange struct{ lo, hi uint64 }

type auditCtx struct {
	raw           *elf.File
	loads         []*progSeg
	maxTableBytes uint64
	cov           *waCoverage

	// overrides holds VA ranges where two PT_LOAD file-backed mappings
	// disagree about the physical source byte.
	overrides []waVARange
}

// computeMappingConflicts finds VA ranges where two PT_LOAD segments
// are both file-backed but disagree about the physical file byte.
// A zero-fill overlap does not create a conflicting source for table
// bytes: only the file-backed segment contributes a byte.
func (a *auditCtx) computeMappingConflicts() {
	for i := 0; i < len(a.loads); i++ {
		si := a.loads[i]
		if si.filesz == 0 {
			continue
		}
		for j := i + 1; j < len(a.loads); j++ {
			sj := a.loads[j]
			if sj.filesz == 0 {
				continue
			}
			lo := si.va
			if sj.va > lo {
				lo = sj.va
			}
			hi := si.fileNameEnd()
			if sj.fileNameEnd() < hi {
				hi = sj.fileNameEnd()
			}
			if lo >= hi {
				continue
			}
			if si.off+(lo-si.va) != sj.off+(lo-sj.va) {
				a.overrides = append(a.overrides, waVARange{lo, hi})
			}
		}
	}
}

func (a *auditCtx) tableMappingOK(va, size uint64) error {
	for _, ov := range a.overrides {
		if va < ov.hi && ov.lo < va+size {
			return fmt.Errorf("write audit: table [%#x,%#x) spans conflicting PT_LOAD mappings", va, va+size)
		}
	}
	return nil
}

// frag finds the file-backed PT_LOAD source for virtual address query.
// It returns the segment, the segment-relative file offset, and the
// number of contiguous bytes available from that segment.
func (a *auditCtx) frag(query uint64) (*progSeg, uint64, uint64, error) {
	var chosen *progSeg
	for _, s := range a.loads {
		if query < s.va {
			continue
		}
		d := query - s.va
		if d < s.filesz {
			if chosen == nil {
				chosen = s
			}
		}
	}
	if chosen == nil {
		return nil, 0, 0, fmt.Errorf("write audit: table byte at %#x is not backed by PT_LOAD file bytes", query)
	}
	d := query - chosen.va
	return chosen, d, chosen.filesz - d, nil
}

type waTableFrag struct {
	logical uint64 // offset within the table
	phys    uint64 // physical file offset
	n       uint64
	seg     *progSeg
	segOff  uint64 // segment-relative file offset
}

type waTable struct {
	b     []byte
	frags []waTableFrag
}

func (t *waTable) physAt(off uint64) (uint64, error) {
	for _, f := range t.frags {
		if f.logical <= off && off < f.logical+f.n {
			return f.phys + (off - f.logical), nil
		}
	}
	return 0, fmt.Errorf("write audit: no file source for table offset %#x", off)
}

type waTableKind uint8

const (
	waKindDynamic waTableKind = iota
	waKindRela
	waKindRelr
)

func (k waTableKind) unit() uint64 {
	switch k {
	case waKindDynamic:
		return 16
	case waKindRela:
		return 24
	default:
		return 8
	}
}

// readTable maps [va, va+size) through PT_LOAD file bytes and returns
// the resulting bytes. Every byte must have a unique physical source
// (up to identical duplicate mappings). It never allocates memory
// based on Memsz.
func (a *auditCtx) readTable(va, size uint64, kind waTableKind) (*waTable, error) {
	if size == 0 {
		return &waTable{}, nil
	}
	if va+size < va {
		return nil, fmt.Errorf("write audit: table [%#x, +%#x) address overflows", va, size)
	}
	if size > math.MaxInt32 {
		return nil, fmt.Errorf("write audit: table size %#x is too large to audit", size)
	}
	if err := a.tableMappingOK(va, size); err != nil {
		return nil, err
	}

	// First pass: gather fragments and validate the physical byte union
	// against the limit before allocating anything.
	clone := a.cov.clone()
	var frags []waTableFrag
	for pos := uint64(0); pos < size; {
		seg, d, n, err := a.frag(va + pos)
		if err != nil {
			return nil, err
		}
		if n > size-pos {
			n = size - pos
		}
		phys := seg.off + d
		if err := clone.add(phys, phys+n, kind); err != nil {
			return nil, err
		}
		frags = append(frags, waTableFrag{logical: pos, phys: phys, n: n, seg: seg, segOff: d})
		pos += n
	}
	if clone.total > a.maxTableBytes {
		return nil, fmt.Errorf("write audit: table bytes exceed MaxTableBytes (%d > %d)", clone.total, a.maxTableBytes)
	}

	// Second pass: materialize the bytes and commit the coverage.
	td := &waTable{b: make([]byte, int(size)), frags: frags}
	for _, f := range frags {
		buf := td.b[f.logical : f.logical+f.n]
		if err := f.seg.readAt(f.segOff, buf); err != nil {
			return nil, err
		}
		f.phys = f.seg.off + f.segOff
		if err := a.cov.add(f.phys, f.phys+f.n, kind); err != nil {
			return nil, err
		}
	}
	if a.cov.total > a.maxTableBytes {
		return nil, fmt.Errorf("write audit: table bytes exceed MaxTableBytes (%d > %d)", a.cov.total, a.maxTableBytes)
	}
	return td, nil
}

type waCovInterval struct {
	lo, hi uint64
	kind   waTableKind
}

type waCoverage struct {
	ivs   []waCovInterval
	total uint64
}

func (c *waCoverage) clone() *waCoverage {
	n := &waCoverage{total: c.total}
	n.ivs = append(n.ivs, c.ivs...)
	return n
}

// add records that physical bytes [lo,hi) were used as table evidence
// of the given kind. Overlapping regions must be encoded the same way
// and share the same record boundaries.
func (c *waCoverage) add(lo, hi uint64, kind waTableKind) error {
	if lo >= hi {
		return nil
	}
	unit := kind.unit()
	for _, iv := range c.ivs {
		if iv.lo < hi && lo < iv.hi {
			if iv.kind != kind {
				return fmt.Errorf("write audit: physical bytes [%#x,%#x) are evidence for conflicting table encodings", lo, hi)
			}
			d := lo - iv.lo
			if lo < iv.lo {
				d = iv.lo - lo
			}
			if d%unit != 0 {
				return fmt.Errorf("write audit: physical bytes [%#x,%#x) have inconsistent record boundaries", lo, hi)
			}
		}
	}
	var overlap uint64
	for _, iv := range c.ivs {
		l, r := lo, hi
		if iv.lo > l {
			l = iv.lo
		}
		if iv.hi < r {
			r = iv.hi
		}
		if l < r {
			overlap += r - l
		}
	}
	add := (hi - lo) - overlap
	if c.total > math.MaxUint64-add {
		return fmt.Errorf("write audit: table byte accounting overflows")
	}
	c.total += add

	c.ivs = append(c.ivs, waCovInterval{lo: lo, hi: hi, kind: kind})
	sort.Slice(c.ivs, func(i, j int) bool {
		if c.ivs[i].lo != c.ivs[j].lo {
			return c.ivs[i].lo < c.ivs[j].lo
		}
		return c.ivs[i].hi < c.ivs[j].hi
	})
	merged := c.ivs[:0]
	for _, iv := range c.ivs {
		last := len(merged) - 1
		if last >= 0 && merged[last].kind == iv.kind && merged[last].hi >= iv.lo {
			if iv.hi > merged[last].hi {
				merged[last].hi = iv.hi
			}
			continue
		}
		merged = append(merged, iv)
	}
	c.ivs = merged
	return nil
}

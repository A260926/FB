// Copyright 2021 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package obj

import (
	"debug/elf"
	"encoding/binary"
	"fmt"
	"sort"
)

// writeBuilder normalizes dynamic relocation tables into physical
// write records. Records are keyed by their physical file identity, so
// one record referenced through multiple tables is merged while
// distinct physical records are never deduplicated.
type writeBuilder struct {
	maxWrites uint64
	records   map[waIdentity]*waRecord
	order     []waIdentity
}

type waIdentity struct {
	kind uint8 // 0 = RELA, 1 = RELR
	off  uint64
	bit  uint8
}

type waRecord struct {
	id      waIdentity
	target  uint64
	size    uint64
	known   bool
	typ     uint32
	origins []WriteOrigin
}

func newWriteBuilder(maxWrites uint64) *writeBuilder {
	return &writeBuilder{maxWrites: maxWrites, records: make(map[waIdentity]*waRecord)}
}

func (b *writeBuilder) origin(tableVA, fileOff, entry uint64, bit uint8, tag int64, dynamicOff uint64) WriteOrigin {
	return WriteOrigin{
		Tag:           tag,
		DynamicOffset: dynamicOff,
		TableVA:       tableVA,
		Entry:         entry,
		FileOffset:    fileOff,
		Bit:           bit,
	}
}

// addRelaTable normalizes every RELA record in td. The table is
// identified by its dynamic tag (waDTRela or waDTJmpRel) and start VA.
func (b *writeBuilder) addRelaTable(td *waTable, tag int64, tableVA uint64, decls []waDynEntry) error {
	if len(td.b)%24 != 0 {
		return fmt.Errorf("write audit: RELA table has a partial trailing record")
	}
	for off := uint64(0); off < uint64(len(td.b)); off += 24 {
		// The record must have a unique physical source for its first
		// byte; the whole 24 bytes were checked when the table was read.
		fileOff, err := td.physAt(off)
		if err != nil {
			return err
		}
		rOffset := binary.LittleEndian.Uint64(td.b[off:])
		rInfo := binary.LittleEndian.Uint64(td.b[off+8:])
		rType := uint32(rInfo)
		if rType == 0 {
			// R_X86_64_NONE produces no write.
			continue
		}
		id := waIdentity{kind: 0, off: fileOff}
		rec := b.records[id]
		if rec == nil {
			rec = &waRecord{id: id, target: rOffset, typ: rType, known: true}
			if width, ok := waWidths[rType]; ok {
				rec.size = width
			} else {
				rec.known = false
				rec.size = 0
			}
			b.records[id] = rec
			b.order = append(b.order, id)
			if uint64(len(b.order)) > b.maxWrites {
				return fmt.Errorf("write audit: writes exceed MaxWrites (%d)", b.maxWrites)
			}
		} else if rec.target != rOffset || rec.typ != rType {
			return fmt.Errorf("write audit: physical RELA record at file offset %#x is inconsistent between tables", fileOff)
		}
		entry := off / 24
		for _, d := range decls {
			rec.origins = append(rec.origins, b.origin(tableVA, fileOff, entry, 0, tag, d.off))
		}
	}
	return nil
}

// addRelrTable normalizes a RELR table, expanding its bitmaps. Each
// expanded target has its own identity: the physical table entry
// offset plus the bit number (zero for direct entries).
func (b *writeBuilder) addRelrTable(td *waTable, tableVA uint64, decls []waDynEntry) error {
	if len(td.b)%8 != 0 {
		return fmt.Errorf("write audit: RELR table has a partial trailing entry")
	}
	var cursor uint64
	var haveCursor bool
	add := func(entryOff, fileOff, target uint64, bit uint8) error {
		id := waIdentity{kind: 1, off: fileOff, bit: bit}
		rec := b.records[id]
		if rec == nil {
			rec = &waRecord{id: id, target: target, size: 8, known: true, typ: 8 /* R_X86_64_RELATIVE */}
			b.records[id] = rec
			b.order = append(b.order, id)
			if uint64(len(b.order)) > b.maxWrites {
				return fmt.Errorf("write audit: writes exceed MaxWrites (%d)", b.maxWrites)
			}
		} else if rec.target != target {
			// The same physical word expanded to different targets under
			// a different table interpretation.
			return fmt.Errorf("write audit: RELR entry at file offset %#x bit %d expands inconsistently", fileOff, bit)
		}
		entry := entryOff / 8
		for _, d := range decls {
			rec.origins = append(rec.origins, b.origin(tableVA, fileOff, entry, bit, waDTRelr, d.off))
		}
		return nil
	}

	for off := uint64(0); off < uint64(len(td.b)); off += 8 {
		fileOff, err := td.physAt(off)
		if err != nil {
			return err
		}
		v := binary.LittleEndian.Uint64(td.b[off:])
		if v&1 == 0 {
			// Direct address entry.
			if v%8 != 0 {
				return fmt.Errorf("write audit: RELR address entry at %#x is not 8-byte aligned", fileOff)
			}
			if v+8 < v {
				return fmt.Errorf("write audit: RELR cursor overflows")
			}
			if err := add(off, fileOff, v, 0); err != nil {
				return err
			}
			cursor = v + 8
			haveCursor = true
			continue
		}
		// Bitmap entry. It is only meaningful once an address entry has
		// established the cursor.
		if !haveCursor {
			return fmt.Errorf("write audit: RELR table begins with a bitmap entry at %#x", fileOff)
		}
		for bit := uint64(1); bit < 64; bit++ {
			if v&(1<<bit) == 0 {
				continue
			}
			target := cursor + (bit-1)*8
			if target < cursor || target+8 < target {
				return fmt.Errorf("write audit: RELR bitmap target overflows")
			}
			if err := add(off, fileOff, target, uint8(bit)); err != nil {
				return err
			}
		}
		if cursor > ^uint64(0)-63*8 {
			return fmt.Errorf("write audit: RELR cursor overflows")
		}
		cursor += 63 * 8
	}
	return nil
}

func sortOrigins(o []WriteOrigin) []WriteOrigin {
	sort.Slice(o, func(i, j int) bool {
		a, b := o[i], o[j]
		if a.DynamicOffset != b.DynamicOffset {
			return a.DynamicOffset < b.DynamicOffset
		}
		if a.TableVA != b.TableVA {
			return a.TableVA < b.TableVA
		}
		if a.Entry != b.Entry {
			return a.Entry < b.Entry
		}
		if a.Bit != b.Bit {
			return a.Bit < b.Bit
		}
		return a.Tag < b.Tag
	})
	// Drop only exact repeats: distinct sources are preserved.
	out := o[:0]
	for _, x := range o {
		if len(out) > 0 && out[len(out)-1] == x {
			continue
		}
		out = append(out, x)
	}
	return out
}

// finish sorts records, assigns IDs, computes conflicts and pieces, and
// builds the final audit.
func (b *writeBuilder) finish(ctx *auditCtx) (WriteAudit, error) {
	var empty WriteAudit
	if uint64(len(b.order)) > b.maxWrites {
		return empty, fmt.Errorf("write audit: %d writes exceed MaxWrites (%d)", len(b.order), b.maxWrites)
	}

	sort.Slice(b.order, func(i, j int) bool {
		a, c := b.order[i], b.order[j]
		if a.kind != c.kind {
			return a.kind < c.kind
		}
		if a.off != c.off {
			return a.off < c.off
		}
		return a.bit < c.bit
	})

	audit := WriteAudit{Writes: make([]WriteRecord, 0, len(b.order))}
	for i, id := range b.order {
		rec := b.records[id]
		rec.origins = sortOrigins(rec.origins)
		wr := WriteRecord{
			ID:      uint64(i),
			Target:  rec.target,
			Size:    rec.size,
			Known:   rec.known,
			Type:    rec.typ,
			Origins: rec.origins,
		}
		issues := make(map[string]bool)
		if !rec.known {
			issues["unknown-width"] = true
		}
		if rec.known {
			end := rec.target + rec.size
			if end < rec.target {
				issues["target-overflow"] = true
			} else {
				wr.Pieces = ctx.piecesFor(rec.target, end, issues)
			}
		}
		wr.Issues = sortedIssues(issues)
		audit.Writes = append(audit.Writes, wr)
	}

	audit.Conflicts = conflicts(audit.Writes)
	return audit, nil
}

func sortedIssues(m map[string]bool) []string {
	if len(m) == 0 {
		return nil
	}
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

// conflicts reports every pair of distinct known writes whose half-open
// intervals intersect.
func conflicts(writes []WriteRecord) []WriteConflict {
	var out []WriteConflict
	for i := 0; i < len(writes); i++ {
		a := writes[i]
		if !a.Known || a.Size == 0 {
			continue
		}
		aEnd := a.Target + a.Size
		if aEnd < a.Target {
			continue
		}
		for j := i + 1; j < len(writes); j++ {
			c := writes[j]
			if !c.Known || c.Size == 0 {
				continue
			}
			cEnd := c.Target + c.Size
			if cEnd < c.Target {
				continue
			}
			start, end := a.Target, aEnd
			if c.Target > start {
				start = c.Target
			}
			if cEnd < end {
				end = cEnd
			}
			if start < end {
				out = append(out, WriteConflict{A: a.ID, B: c.ID, Start: start, End: end})
			}
		}
	}
	return out
}

// piecesFor splits [start,end) at PT_LOAD boundaries and returns the
// candidate pieces, recording unmapped and ambiguous findings.
func (a *auditCtx) piecesFor(start, end uint64, issues map[string]bool) []WritePiece {
	bounds := []uint64{start, end}
	for _, s := range a.loads {
		for _, v := range []uint64{s.va, s.fileNameEnd(), s.memEnd()} {
			if v > start && v < end {
				bounds = append(bounds, v)
			}
		}
	}
	sort.Slice(bounds, func(i, j int) bool { return bounds[i] < bounds[j] })

	var pieces []WritePiece
	for i := 0; i+1 < len(bounds); i++ {
		lo, hi := bounds[i], bounds[i+1]
		if lo == hi {
			continue
		}
		var cands []WritePiece
		for _, s := range a.loads {
			if lo < s.va || hi > s.memEnd() {
				continue
			}
			p := WritePiece{Start: lo, End: hi, Load: s.index, Flags: s.flags}
			if hi <= s.fileNameEnd() {
				p.FileOffset = s.off + (lo - s.va)
			} else {
				p.Zero = true
				p.FileOffset = 0
			}
			cands = append(cands, p)
		}
		if len(cands) == 0 {
			issues["unmapped"] = true
			continue
		}
		for _, p := range cands {
			if p.Flags&elf.PF_W == 0 {
				issues["non-writable"] = true
			}
			if p.Flags&elf.PF_X != 0 {
				issues["executable"] = true
			}
		}
		// Ambiguity: any two candidates disagree about the physical
		// source (file offset or zero fill) or the permissions.
		for x := 0; x < len(cands) && !issues["ambiguous"]; x++ {
			for y := x + 1; y < len(cands); y++ {
				if cands[x].FileOffset != cands[y].FileOffset || cands[x].Zero != cands[y].Zero || cands[x].Flags != cands[y].Flags {
					issues["ambiguous"] = true
					break
				}
			}
		}
		pieces = append(pieces, cands...)
	}
	sort.Slice(pieces, func(i, j int) bool {
		if pieces[i].Start != pieces[j].Start {
			return pieces[i].Start < pieces[j].Start
		}
		if pieces[i].End != pieces[j].End {
			return pieces[i].End < pieces[j].End
		}
		return pieces[i].Load < pieces[j].Load
	})
	return pieces
}

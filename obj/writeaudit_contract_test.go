// Copyright 2021 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package obj

// This file builds benign ELF images in Go and checks the write audit
// against expectations that are written out independently: record
// identities, origins, overlap intervals, and covered pieces.

import (
	"bytes"
	"debug/elf"
	"encoding/binary"
	"reflect"
	"testing"

	"github.com/aclements/go-obj/task_support/taskcheck"
)

// Dynamic tags used when building images. These are spelled out here
// so the tests do not depend on the production constants.
const (
	tNull     = 0
	tRela     = 7
	tRelaSz   = 8
	tRelaEnt  = 9
	tRel      = 17
	tRelSz    = 18
	tPltRel   = 20
	tPltRelSz = 2
	tJmpRel   = 23
	tRelrSz   = 35
	tRelr     = 36
	tRelrEnt  = 37
)

const (
	flagsR  = elf.PF_R
	flagsW  = elf.PF_W
	flagsX  = elf.PF_X
	flagsRW = elf.PF_R | elf.PF_W
	flagsRX = elf.PF_R | elf.PF_X
)

// --- Image builder ---

type waSeg struct {
	typ           elf.ProgType
	flags         elf.ProgFlag
	off, vaddr    uint64
	filesz, memsz uint64
}

type waImage struct {
	typ     elf.Type
	machine uint16
	size    int
	data    []byte
	segs    []waSeg
}

func newWAImage(typ elf.Type, size int) *waImage {
	return &waImage{typ: typ, machine: uint16(elf.EM_X86_64), size: size, data: make([]byte, size)}
}

func (im *waImage) addLoad(flags elf.ProgFlag, off, vaddr, filesz, memsz uint64) {
	im.segs = append(im.segs, waSeg{typ: elf.PT_LOAD, flags: flags, off: off, vaddr: vaddr, filesz: filesz, memsz: memsz})
}

func (im *waImage) u64(off, v uint64) {
	binary.LittleEndian.PutUint64(im.data[off:], v)
}

func (im *waImage) addDynamic(off, va uint64, ents [][2]uint64) {
	for i, e := range ents {
		im.u64(off+uint64(16*i), e[0])
		im.u64(off+uint64(16*i)+8, e[1])
	}
	off2 := off + uint64(16*len(ents))
	im.u64(off2, 0) // DT_NULL
	size := uint64(16 * (len(ents) + 1))
	im.segs = append(im.segs, waSeg{typ: elf.PT_DYNAMIC, flags: flagsRW, off: off, vaddr: va, filesz: size, memsz: size})
}

// addDynamicRaw adds a PT_DYNAMIC whose declared filesz is given
// explicitly (used to build malformed tables).
func (im *waImage) addDynamicRaw(off, va, filesz uint64, ents [][2]uint64) {
	for i, e := range ents {
		if uint64(16*i)+16 > filesz {
			break
		}
		im.u64(off+uint64(16*i), e[0])
		im.u64(off+uint64(16*i)+8, e[1])
	}
	im.segs = append(im.segs, waSeg{typ: elf.PT_DYNAMIC, flags: flagsRW, off: off, vaddr: va, filesz: filesz, memsz: filesz})
}

func (im *waImage) addRela(off uint64, recs [][3]uint64) {
	for i, r := range recs {
		o := off + uint64(24*i)
		im.u64(o, r[0])   // r_offset
		im.u64(o+8, r[1]) // r_info (symbol<<32 | type)
		im.u64(o+16, r[2])
	}
}

func (im *waImage) addRelr(off uint64, words []uint64) {
	for i, w := range words {
		im.u64(off+uint64(8*i), w)
	}
}

func (im *waImage) build() []byte {
	b := make([]byte, im.size)
	copy(b, im.data)
	copy(b[0:4], []byte{0x7f, 'E', 'L', 'F'})
	b[4] = 2 // ELFCLASS64
	b[5] = 1 // ELFDATA2LSB
	b[6] = 1 // EV_CURRENT
	le := binary.LittleEndian
	le.PutUint16(b[16:], uint16(im.typ))
	le.PutUint16(b[18:], im.machine)
	le.PutUint32(b[20:], 1)
	le.PutUint64(b[32:], 64) // e_phoff
	le.PutUint16(b[52:], 64) // e_ehsize
	le.PutUint16(b[54:], 56) // e_phentsize
	le.PutUint16(b[56:], uint16(len(im.segs)))
	le.PutUint16(b[58:], 64) // e_shentsize
	for i, s := range im.segs {
		o := 64 + 56*i
		le.PutUint32(b[o:], uint32(s.typ))
		le.PutUint32(b[o+4:], uint32(s.flags))
		le.PutUint64(b[o+8:], s.off)
		le.PutUint64(b[o+16:], s.vaddr)
		le.PutUint64(b[o+24:], s.vaddr) // p_paddr
		le.PutUint64(b[o+32:], s.filesz)
		le.PutUint64(b[o+40:], s.memsz)
		le.PutUint64(b[o+48:], 0x1000)
	}
	return b
}

// stdBase returns the shared layout:
//
//	LOAD0 index0 file 0x000, va 0x400000, 0x800/0x800, RW
//	LOAD1 index1 file 0x800, va 0x401000, 0x400/0x500, RW (zero tail)
//	LOAD2 index2 file 0xC00, va 0x402000, 0x400/0x400, RX
//
// Dynamic tables live at file 0x200 (va 0x400200) and RELA at file
// 0x400 (va 0x400400); RELR at file 0x600 (va 0x400600). PT_DYNAMIC
// is appended last, so it is program header index 3.
func stdBase() *waImage {
	im := newWAImage(elf.ET_DYN, 0x4000)
	im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
	im.addLoad(flagsRW, 0x800, 0x401000, 0x400, 0x500)
	im.addLoad(flagsRX, 0xC00, 0x402000, 0x400, 0x400)
	return im
}

const (
	dynOff  = 0x200
	dynVA   = 0x400200
	relaOff = 0x400
	relaVA  = 0x400400
	relrOff = 0x600
	relrVA  = 0x400600
)

func stdLimits() WriteAuditLimits {
	return WriteAuditLimits{MaxTableBytes: 1 << 16, MaxWrites: 1 << 16}
}

func openWA(t *testing.T, b []byte) File {
	t.Helper()
	f, err := Open(bytes.NewReader(b))
	if err != nil {
		t.Fatalf("opening constructed ELF: %v", err)
	}
	t.Cleanup(f.Close)
	return f
}

func auditOK(t *testing.T, c *taskcheck.C, f File, limits WriteAuditLimits) WriteAudit {
	t.Helper()
	r, err := AuditELFWrites(f, limits)
	c.Check(err == nil, "AuditELFWrites error: %v", err)
	return r
}

// --- Expectation helpers ---

type wantWrite struct {
	target  uint64
	size    uint64
	known   bool
	typ     uint32
	origins []WriteOrigin
	pieces  []WritePiece
	issues  []string
}

func org(tag int64, dynOff, tableVA, entry, fileOff uint64) WriteOrigin {
	return WriteOrigin{Tag: tag, DynamicOffset: dynOff, TableVA: tableVA, Entry: entry, FileOffset: fileOff}
}

func orgBit(tag int64, dynOff, tableVA, entry, fileOff uint64, bit uint8) WriteOrigin {
	o := org(tag, dynOff, tableVA, entry, fileOff)
	o.Bit = bit
	return o
}

func piece(start, end uint64, load int, fileOff uint64, zero bool, flags elf.ProgFlag) WritePiece {
	return WritePiece{Start: start, End: end, Load: load, FileOffset: fileOff, Zero: zero, Flags: flags}
}

func checkWrites(c *taskcheck.C, got WriteAudit, want []wantWrite, wantConf []WriteConflict) {
	c.Check(len(got.Writes) == len(want), "write count = %d, want %d", len(got.Writes), len(want))
	for i := 0; i < len(want) && i < len(got.Writes); i++ {
		g, w := got.Writes[i], want[i]
		c.Check(g.ID == uint64(i), "write %d: ID = %d, want %d", i, g.ID, i)
		c.Check(g.Target == w.target, "write %d: target = %#x, want %#x", i, g.Target, w.target)
		c.Check(g.Size == w.size, "write %d: size = %d, want %d", i, g.Size, w.size)
		c.Check(g.Known == w.known, "write %d: known = %v, want %v", i, g.Known, w.known)
		c.Check(g.Type == w.typ, "write %d: type = %d, want %d", i, g.Type, w.typ)
		c.Check(reflect.DeepEqual(g.Origins, w.origins), "write %d: origins = %v, want %v", i, g.Origins, w.origins)
		c.Check(reflect.DeepEqual(g.Pieces, w.pieces), "write %d: pieces = %v, want %v", i, g.Pieces, w.pieces)
		c.Check(reflect.DeepEqual(g.Issues, w.issues), "write %d: issues = %v, want %v", i, g.Issues, w.issues)
	}
	c.Check(reflect.DeepEqual(got.Conflicts, wantConf), "conflicts = %v, want %v", got.Conflicts, wantConf)
}

func assertEmptyAudit(c *taskcheck.C, name string, r WriteAudit) {
	c.Check(len(r.Writes) == 0, "%s: writes = %d, want 0", name, len(r.Writes))
	c.Check(len(r.Conflicts) == 0, "%s: conflicts = %d, want 0", name, len(r.Conflicts))
}

func assertAuditError(c *taskcheck.C, name string, im *waImage, limits WriteAuditLimits) {
	f, err := Open(bytes.NewReader(im.build()))
	c.Check(err == nil, "%s: open: %v", name, err)
	if err != nil {
		return
	}
	defer f.Close()
	r, err := AuditELFWrites(f, limits)
	c.Check(err != nil, "%s: want error, got nil", name)
	c.Check(len(r.Writes) == 0 && len(r.Conflicts) == 0, "%s: error produced a partial report", name)
}

// TestWriteIdentity covers record identity and origin bookkeeping.
func TestWriteIdentity(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Plain, conflict-free control: two distinct RELA records.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 8, 0},
				{0x401110, 6, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 0, 0x400)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
				{
					target: 0x401110, size: 8, known: true, typ: 6,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 1, 0x418)},
					pieces:  []WritePiece{piece(0x401110, 0x401118, 1, 0x910, false, flagsRW)},
				},
			}, nil)
		}

		// DT_JMPREL alias of part of DT_RELA: one physical record is one
		// write, but every referring tag keeps an origin.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 8, 0},
				{0x401108, 8, 0},
				{0x401110, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 72}, {tRelaEnt, 24},
				{tJmpRel, relaVA + 24}, {tPltRelSz, 48}, {tPltRel, tRela},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 0, 0x400)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
				{
					target: 0x401108, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{
						org(tRela, 0x200, relaVA, 1, 0x418),
						org(tJmpRel, 0x230, relaVA+24, 0, 0x418),
					},
					pieces: []WritePiece{piece(0x401108, 0x401110, 1, 0x908, false, flagsRW)},
				},
				{
					target: 0x401110, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{
						org(tRela, 0x200, relaVA, 2, 0x430),
						org(tJmpRel, 0x230, relaVA+24, 1, 0x430),
					},
					pieces: []WritePiece{piece(0x401110, 0x401118, 1, 0x910, false, flagsRW)},
				},
			}, nil)
		}

		// Two physically distinct records with identical content are two
		// writes, and they conflict.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 8, 0},
				{0x401100, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 0, 0x400)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 1, 0x418)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
			}, []WriteConflict{{A: 0, B: 1, Start: 0x401100, End: 0x401108}})
		}

		// Duplicate dynamic tags each keep an origin.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24}, {tRela, relaVA},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x401100, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{
					org(tRela, 0x200, relaVA, 0, 0x400),
					org(tRela, 0x230, relaVA, 0, 0x400),
				},
				pieces: []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
			}}, nil)
		}

		// RELR expansion: direct entry plus bitmap bits, each with its own
		// identity (physical entry offset, bit).
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0x401100, 11}) // 11 = 1|2|8
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRelr, relrVA}, {tRelrSz, 16}, {tRelrEnt, 8},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{orgBit(tRelr, 0x200, relrVA, 0, 0x600, 0)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
				{
					target: 0x401108, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{orgBit(tRelr, 0x200, relrVA, 1, 0x608, 1)},
					pieces:  []WritePiece{piece(0x401108, 0x401110, 1, 0x908, false, flagsRW)},
				},
				{
					target: 0x401118, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{orgBit(tRelr, 0x200, relrVA, 1, 0x608, 3)},
					pieces:  []WritePiece{piece(0x401118, 0x401120, 1, 0x918, false, flagsRW)},
				},
			}, nil)
		}

		// The same RELR physical entry declared twice merges by identity
		// but keeps both declaration origins.
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0x401100})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 8}, {tRelr, relrVA},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x401100, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{
					orgBit(tRelr, 0x200, relrVA, 0, 0x600, 0),
					orgBit(tRelr, 0x230, relrVA, 0, 0x600, 0),
				},
				pieces: []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
			}}, nil)
		}

		// Repeated calls are stable and the result owns its data.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			f := openWA(t, im.build())
			r1, err := AuditELFWrites(f, stdLimits())
			c.Check(err == nil, "first audit: %v", err)
			r2, err := AuditELFWrites(f, stdLimits())
			c.Check(err == nil, "second audit: %v", err)
			c.Check(reflect.DeepEqual(r1, r2), "repeated audits differ")
			if len(r1.Writes) == 1 && len(r1.Writes[0].Origins) == 1 && len(r1.Writes[0].Pieces) == 1 {
				r1.Writes[0].Origins[0].Tag = -1
				r1.Writes[0].Pieces[0].Start = 0
			} else {
				c.Check(false, "repeated-call fixture shape is wrong")
			}
			c.Check(len(r2.Writes) == 1 && r2.Writes[0].Origins[0].Tag == tRela, "second result changed with first")
			c.Check(len(r2.Writes) == 1 && r2.Writes[0].Pieces[0].Start == 0x401100, "second pieces changed with first")
			f.Close()
			// The report must remain usable after Close.
			c.Check(len(r2.Writes) == 1 && len(r2.Writes[0].Pieces) == 1, "report unusable after Close")
		}
	})
}

// TestWriteIntervals covers overlap detection across normalized writes.
func TestWriteIntervals(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Partial overlap: intersection is reported, not merely equal
		// start addresses. Adjacent intervals are not conflicts.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 8, 0}, // 8 bytes
				{0x401104, 2, 0}, // 4 bytes, inside the first
				{0x401108, 8, 0}, // adjacent to both
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 72}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			c.Check(len(r.Writes) == 3, "partial-overlap write count = %d, want 3", len(r.Writes))
			c.Check(reflect.DeepEqual(r.Conflicts, []WriteConflict{{A: 0, B: 1, Start: 0x401104, End: 0x401108}}),
				"partial-overlap conflicts = %v", r.Conflicts)
			if len(r.Writes) == 3 {
				c.Check(r.Writes[1].Size == 4 && r.Writes[1].Type == 2, "partial-overlap record 1 = %+v", r.Writes[1])
			}
		}

		// R_X86_64_NONE produces no write and does not shift identities.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 0, 0},
				{0x401108, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x401108, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, relaVA, 1, 0x418)},
				pieces:  []WritePiece{piece(0x401108, 0x401110, 1, 0x908, false, flagsRW)},
			}}, nil)
		}

		// Unknown width: R_X86_64_COPY is not a zero-width write.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{0x401100, 5, 0}, // COPY
				{0x401100, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 0, known: false, typ: 5,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 0, 0x400)},
					pieces:  nil,
					issues:  []string{"unknown-width"},
				},
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 1, 0x418)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
			}, nil)
		}

		// Target widening overflow: the record survives with an issue but
		// produces no interval and no conflict.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{
				{^uint64(0) - 3, 8, 0},
				{0x401100, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: ^uint64(0) - 3, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 0, 0x400)},
					pieces:  nil,
					issues:  []string{"target-overflow"},
				},
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, relaVA, 1, 0x418)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
			}, nil)
		}

		// RELR-expanded target conflicts with a separate RELA write. The
		// RELA write is a 4-byte PC32 and the RELR write is a full
		// 8-byte direct target, so they overlap only partially.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401102, 2, 0}})
			im.addRelr(relrOff, []uint64{0x401100})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
				{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 8},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			c.Check(len(r.Writes) == 2, "relr-cross write count = %d, want 2", len(r.Writes))
			if len(r.Writes) == 2 {
				c.Check(r.Writes[0].Type == 2 && r.Writes[1].Type == 8, "relr-cross types = %d,%d", r.Writes[0].Type, r.Writes[1].Type)
				c.Check(r.Writes[0].Origins[0].Tag == tRela, "relr-cross first origin tag = %d", r.Writes[0].Origins[0].Tag)
				c.Check(r.Writes[1].Origins[0].Tag == tRelr, "relr-cross second origin tag = %d", r.Writes[1].Origins[0].Tag)
			}
			c.Check(reflect.DeepEqual(r.Conflicts, []WriteConflict{{A: 0, B: 1, Start: 0x401102, End: 0x401106}}),
				"relr-cross conflicts = %v", r.Conflicts)
		}

		// Ordering: RELA records come before RELR regardless of target,
		// then file offset, then bit. IDs are contiguous.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401200, 8, 0}})
			im.addRelr(relrOff, []uint64{0x401000})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
				{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 8},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			c.Check(len(r.Writes) == 2, "order write count = %d, want 2", len(r.Writes))
			if len(r.Writes) == 2 {
				c.Check(r.Writes[0].ID == 0 && r.Writes[0].Origins[0].Tag == tRela, "order id0 = %+v", r.Writes[0])
				c.Check(r.Writes[1].ID == 1 && r.Writes[1].Origins[0].Tag == tRelr, "order id1 = %+v", r.Writes[1])
			}
			c.Check(len(r.Conflicts) == 0, "order conflicts = %v", r.Conflicts)
		}

		// RELR cursor advances across an empty bitmap: a bitmap with only
		// its marker bit set still advances the cursor by 63*8, so the
		// next bitmap's first slot starts there.
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{
				0x401100, // direct; cursor becomes 0x401108
				1,        // empty bitmap; cursor becomes 0x401108 + 63*8
				3,        // bit 1 => cursor + 0
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRelr, relrVA}, {tRelrSz, 24}, {tRelrEnt, 8},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{orgBit(tRelr, 0x200, relrVA, 0, 0x600, 0)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsRW)},
				},
				{
					target: 0x401300, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{orgBit(tRelr, 0x200, relrVA, 2, 0x610, 1)},
					pieces:  []WritePiece{piece(0x401300, 0x401308, 1, 0xB00, false, flagsRW)},
				},
			}, nil)
		}
	})
}

// TestWriteMapping covers PT_LOAD coverage, file/zero provenance, and
// permissions.
func TestWriteMapping(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// A write ending in the zero-fill tail of a segment splits into a
		// file-backed piece and a zero piece.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x810)
			im.addRela(0x400, [][3]uint64{{0x4007FC, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400400}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x4007FC, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400400, 0, 0x400)},
				pieces: []WritePiece{
					piece(0x4007FC, 0x400800, 0, 0x7FC, false, flagsRW),
					piece(0x400800, 0x400804, 0, 0, true, flagsRW),
				},
			}}, nil)
		}

		// A contiguous write across two adjacent file-backed segments is
		// explained piece by piece.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsRW, 0x800, 0x400800, 0x400, 0x400)
			im.addRela(0x400, [][3]uint64{{0x4007FC, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400400}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x4007FC, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400400, 0, 0x400)},
				pieces: []WritePiece{
					piece(0x4007FC, 0x400800, 0, 0x7FC, false, flagsRW),
					piece(0x400800, 0x400804, 1, 0x800, false, flagsRW),
				},
			}}, nil)
		}

		// A coverage gap: the covered bytes are reported as a piece and
		// the rest is unmapped. A fully unmapped write has no pieces.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addRela(0x400, [][3]uint64{
				{0x4007FE, 8, 0},
				{0x500000, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400400}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x4007FE, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, 0x400400, 0, 0x400)},
					pieces:  []WritePiece{piece(0x4007FE, 0x400800, 0, 0x7FE, false, flagsRW)},
					issues:  []string{"unmapped"},
				},
				{
					target: 0x500000, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, 0x400400, 1, 0x418)},
					pieces:  nil,
					issues:  []string{"unmapped"},
				},
			}, nil)
		}

		// Overlapping PT_LOADs that disagree about the physical source
		// make the piece ambiguous.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsRW, 0x100, 0x400400, 0x400, 0x400)
			im.addRela(0x300, [][3]uint64{{0x400500, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400300}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x400500, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 0, 0x300)},
				pieces: []WritePiece{
					piece(0x400500, 0x400508, 0, 0x500, false, flagsRW),
					piece(0x400500, 0x400508, 1, 0x200, false, flagsRW),
				},
				issues: []string{"ambiguous"},
			}}, nil)
		}

		// Identical duplicate mappings keep both sources but are not
		// ambiguous.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addRela(0x300, [][3]uint64{{0x400300, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400300}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x400300, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 0, 0x300)},
				pieces: []WritePiece{
					piece(0x400300, 0x400308, 0, 0x300, false, flagsRW),
					piece(0x400300, 0x400308, 1, 0x300, false, flagsRW),
				},
			}}, nil)
		}

		// Non-writable and executable pieces are reported as risks, tied
		// to the record.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsR, 0x800, 0x401000, 0x400, 0x400)
			im.addLoad(flagsRX, 0xC00, 0x402000, 0x400, 0x400)
			im.addRela(0x300, [][3]uint64{
				{0x400100, 8, 0},
				{0x401100, 8, 0},
				{0x402100, 8, 0},
			})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400300}, {tRelaSz, 72}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{
				{
					target: 0x400100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 0, 0x300)},
					pieces:  []WritePiece{piece(0x400100, 0x400108, 0, 0x100, false, flagsRW)},
				},
				{
					target: 0x401100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 1, 0x318)},
					pieces:  []WritePiece{piece(0x401100, 0x401108, 1, 0x900, false, flagsR)},
					issues:  []string{"non-writable"},
				},
				{
					target: 0x402100, size: 8, known: true, typ: 8,
					origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 2, 0x330)},
					pieces:  []WritePiece{piece(0x402100, 0x402108, 2, 0xD00, false, flagsRX)},
					issues:  []string{"executable", "non-writable"},
				},
			}, nil)
		}

		// Same physical source, different permissions: ambiguous and a
		// writability risk.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsR, 0x000, 0x400000, 0x800, 0x800)
			im.addRela(0x300, [][3]uint64{{0x400300, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400300}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x400300, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 0, 0x300)},
				pieces: []WritePiece{
					piece(0x400300, 0x400308, 0, 0x300, false, flagsRW),
					piece(0x400300, 0x400308, 1, 0x300, false, flagsR),
				},
				issues: []string{"ambiguous", "non-writable"},
			}}, nil)
		}

		// A huge declared Memsz must not be allocated; only file-backed
		// regions matter here.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 1<<40)
			im.addRela(0x300, [][3]uint64{{0x400100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400300}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), stdLimits())
			checkWrites(c, r, []wantWrite{{
				target: 0x400100, size: 8, known: true, typ: 8,
				origins: []WriteOrigin{org(tRela, 0x200, 0x400300, 0, 0x300)},
				pieces:  []WritePiece{piece(0x400100, 0x400108, 0, 0x100, false, flagsRW)},
			}}, nil)
		}
	})
}

// TestWriteFailures covers structural errors, unreadable evidence, and
// resource limits.
func TestWriteFailures(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		lim := stdLimits()

		// Zero limits are rejected.
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "zero MaxTableBytes", im, WriteAuditLimits{MaxTableBytes: 0, MaxWrites: 16})
			assertAuditError(c, "zero MaxWrites", im, WriteAuditLimits{MaxTableBytes: 16, MaxWrites: 0})
		}

		// No PT_DYNAMIC is a valid empty report, not an error.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			f := openWA(t, im.build())
			r, err := AuditELFWrites(f, lim)
			c.Check(err == nil, "no PT_DYNAMIC: %v", err)
			assertEmptyAudit(c, "no PT_DYNAMIC", r)
		}

		// Multiple PT_DYNAMIC segments are ambiguous.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			im.addDynamic(0x300, 0x400300, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "two PT_DYNAMIC", im, lim)
		}

		// Malformed dynamic table size.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addDynamicRaw(dynOff, dynVA, 20, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "dynamic size not multiple of 16", im, lim)
		}

		// Missing required group tags.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRela, relaVA}, {tRelaEnt, 24}})
			assertAuditError(c, "missing DT_RELASZ", im, lim)
		}
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tJmpRel, relaVA}, {tPltRelSz, 24}})
			assertAuditError(c, "missing DT_PLTREL", im, lim)
		}

		// Table shape errors.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRela, relaVA}, {tRelaSz, 20}, {tRelaEnt, 24}})
			assertAuditError(c, "rela size not multiple of 24", im, lim)
		}
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 16}})
			assertAuditError(c, "rela ent not 24", im, lim)
		}
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
				{tJmpRel, relaVA}, {tPltRelSz, 24}, {tPltRel, tRel},
			})
			assertAuditError(c, "pltrel not DT_RELA", im, lim)
		}
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRel, relaVA}, {tRelSz, 24}})
			assertAuditError(c, "non-empty DT_REL", im, lim)
		}
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0x401100})
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 4}})
			assertAuditError(c, "relr ent not 8", im, lim)
		}
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRelr, relrVA}, {tRelrSz, 12}, {tRelrEnt, 8}})
			assertAuditError(c, "relr size not multiple of 8", im, lim)
		}

		// Conflicting duplicate tag values.
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24}, {tRelaSz, 48},
			})
			assertAuditError(c, "conflicting DT_RELASZ", im, lim)
		}

		// Unreadable evidence.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addDynamic(dynOff, 0x500000, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "dynamic VA unmapped", im, lim)
		}
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x500000}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			assertAuditError(c, "rela VA unmapped", im, lim)
		}
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x400, 0x800)
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400600}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			assertAuditError(c, "rela in zero fill", im, lim)
		}
		{
			im := stdBase()
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, ^uint64(0) - 15}, {tRelaSz, 32}, {tRelaEnt, 24},
			})
			assertAuditError(c, "table address overflow", im, lim)
		}
		{
			// Two different PT_LOADs map the table VA to different file
			// bytes.
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsRW, 0x100, 0x400400, 0x400, 0x400)
			im.addRela(0x500, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, 0x400500}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			assertAuditError(c, "conflicting table mapping", im, lim)
		}

		// RELR structural errors.
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{3}) // bitmap first
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 8}})
			assertAuditError(c, "relr starts with bitmap", im, lim)
		}
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0x401002})
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRelr, relrVA}, {tRelrSz, 8}, {tRelrEnt, 8}})
			assertAuditError(c, "relr unaligned address", im, lim)
		}
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0xFFFFFFFFFFFFFFF0, 1 | 1<<63})
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tRelr, relrVA}, {tRelrSz, 16}, {tRelrEnt, 8}})
			assertAuditError(c, "relr bitmap target overflow", im, lim)
		}

		// Structural PT_LOAD errors.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x400)
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "filesz > memsz", im, lim)
		}
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, ^uint64(0)-0xFFF, 0x2000, 0x2000)
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "load range overflow", im, lim)
		}

		// Unsupported inputs.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.machine = uint16(elf.EM_386)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "unsupported machine", im, lim)
		}
		{
			im := newWAImage(elf.ET_REL, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addDynamic(dynOff, dynVA, [][2]uint64{{tNull, 0}})
			assertAuditError(c, "unsupported type", im, lim)
		}

		// Resource limits.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			// Dynamic (64 bytes) plus RELA (24 bytes) exceeds 64.
			assertAuditError(c, "MaxTableBytes", im, WriteAuditLimits{MaxTableBytes: 64, MaxWrites: 16})
		}
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}, {0x401108, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
			})
			assertAuditError(c, "MaxWrites", im, WriteAuditLimits{MaxTableBytes: 1 << 16, MaxWrites: 1})
		}
		{
			im := stdBase()
			im.addRelr(relrOff, []uint64{0x401100, 11})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRelr, relrVA}, {tRelrSz, 16}, {tRelrEnt, 8},
			})
			// RELR expands to three writes; the limit must count them.
			assertAuditError(c, "MaxWrites RELR", im, WriteAuditLimits{MaxTableBytes: 1 << 16, MaxWrites: 2})
		}

		// Truncated backing file: short reads become errors.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			full := im.build()
			trunc := full[:0x410]
			f, err := Open(bytes.NewReader(trunc))
			c.Check(err == nil, "truncated: open: %v", err)
			if err == nil {
				r, err := AuditELFWrites(f, lim)
				c.Check(err != nil, "truncated: want error")
				c.Check(len(r.Writes) == 0 && len(r.Conflicts) == 0, "truncated: partial report")
				f.Close()
			}
		}

		// The same physical RELA bytes claimed as RELA and as RELR: the
		// overlapping encodings are structurally contradictory.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
				{tRelr, relaVA}, {tRelrSz, 24}, {tRelrEnt, 8},
			})
			assertAuditError(c, "rela/relr encoding conflict", im, lim)
		}

		// Relative JMPREL alias starting mid-record: record boundaries do
		// not line up, so the two interpretations contradict each other.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}, {0x401108, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 48}, {tRelaEnt, 24},
				{tJmpRel, relaVA + 8}, {tPltRelSz, 40}, {tPltRel, tRela},
			})
			assertAuditError(c, "misaligned jmprel alias", im, lim)
		}

		// A table may be read through duplicate identical mappings; that
		// is not a conflicting source.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x800, 0x800)
			im.addRela(relaOff, [][3]uint64{{0x400100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			r := auditOK(t, c, openWA(t, im.build()), lim)
			c.Check(len(r.Writes) == 1, "duplicate-mapping write count = %d, want 1", len(r.Writes))
			if len(r.Writes) == 1 {
				c.Check(len(r.Writes[0].Pieces) == 2, "duplicate-mapping pieces = %v", r.Writes[0].Pieces)
				c.Check(len(r.Writes[0].Issues) == 0, "duplicate-mapping issues = %v", r.Writes[0].Issues)
			}
		}

		// Zero fill never supplies table bytes: a RELR table pointing into
		// a segment's zero tail is unreadable evidence.
		{
			im := newWAImage(elf.ET_DYN, 0x1000)
			im.addLoad(flagsRW, 0x000, 0x400000, 0x400, 0x800)
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRelr, 0x400600}, {tRelrSz, 8}, {tRelrEnt, 8},
			})
			assertAuditError(c, "relr in zero fill", im, lim)
		}

		// Sanity: the same image without the defect succeeds, so the
		// failure cases above are not vacuous.
		{
			im := stdBase()
			im.addRela(relaOff, [][3]uint64{{0x401100, 8, 0}})
			im.addDynamic(dynOff, dynVA, [][2]uint64{
				{tRela, relaVA}, {tRelaSz, 24}, {tRelaEnt, 24},
			})
			f, err := Open(bytes.NewReader(im.build()))
			c.Check(err == nil, "control: open: %v", err)
			if err == nil {
				r, err := AuditELFWrites(f, lim)
				c.Check(err == nil, "control: audit: %v", err)
				c.Check(len(r.Writes) == 1, "control: writes = %d, want 1", len(r.Writes))
				f.Close()
			}
		}
	})
}

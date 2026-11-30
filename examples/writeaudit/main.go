// Command writeaudit builds a small sectionless ELF in memory and runs
// the dynamic write audit over it.
//
// The image declares DT_RELA and DT_JMPREL over the same physical RELA
// records. Alias references must not manufacture conflicts, while two
// distinct physical records that target the same bytes must report one.
package main

import (
	"bytes"
	"debug/elf"
	"encoding/binary"
	"fmt"
	"os"

	"github.com/aclements/go-obj/obj"
)

// image builds a little-endian x86-64 ET_DYN with three PT_LOAD
// segments, a PT_DYNAMIC table, and a four-record RELA table.
//
// Records 0 and 1 target different addresses. Records 2 and 3 are
// physically distinct but target the same 8 bytes, which is the one
// expected conflict. Both DT_RELA (all four records) and DT_JMPREL
// (records 0 and 1) point into the same RELA table.
func image() []byte {
	const size = 0x1000
	b := make([]byte, size)
	copy(b, []byte{0x7f, 'E', 'L', 'F', 2 /*ELFCLASS64*/, 1 /*ELFDATA2LSB*/, 1 /*EV_CURRENT*/})
	le := binary.LittleEndian
	le.PutUint16(b[16:], uint16(elf.ET_DYN))
	le.PutUint16(b[18:], uint16(elf.EM_X86_64))
	le.PutUint32(b[20:], 1)
	le.PutUint64(b[32:], 64) // e_phoff
	le.PutUint16(b[52:], 64)
	le.PutUint16(b[54:], 56)
	le.PutUint16(b[56:], 3) // one LOAD, dynamic, and RELA-carrier LOAD

	segs := [][6]uint64{
		// type, flags, off, vaddr, filesz, memsz. Index 0 is a
		// read/write LOAD covering the whole file body.
		{uint64(elf.PT_LOAD), uint64(elf.PF_R | elf.PF_W), 0, 0x400000, 0x800, 0x800},
		// Index 1 is PT_DYNAMIC inside that LOAD.
		{uint64(elf.PT_DYNAMIC), uint64(elf.PF_R | elf.PF_W), 0x200, 0x400200, 0x80, 0x80},
		// Index 2 is an executable LOAD that also receives a write.
		{uint64(elf.PT_LOAD), uint64(elf.PF_R | elf.PF_X), 0x800, 0x400800, 0x400, 0x400},
	}
	for i, s := range segs {
		o := 64 + 56*i
		le.PutUint32(b[o:], uint32(s[0]))
		le.PutUint32(b[o+4:], uint32(s[1]))
		le.PutUint64(b[o+8:], s[2])
		le.PutUint64(b[o+16:], s[3])
		le.PutUint64(b[o+24:], s[3])
		le.PutUint64(b[o+32:], s[4])
		le.PutUint64(b[o+40:], s[5])
		le.PutUint64(b[o+48:], 0x1000)
	}

	// RELA table at file 0x400 (VA 0x400400).
	relaVA := uint64(0x400400)
	relas := [][3]uint64{
		{0x400100, 8, 0}, // R_X86_64_RELATIVE at 0x400100
		{0x400808, 8, 0}, // R_X86_64_RELATIVE in the executable segment
		{0x400110, 6, 0}, // R_X86_64_GLOB_DAT at 0x400110
		{0x400110, 6, 0}, // same bytes, different physical record
	}
	for i, r := range relas {
		o := 0x400 + 24*i
		le.PutUint64(b[o:], r[0])
		le.PutUint64(b[o+8:], r[1])
		le.PutUint64(b[o+16:], r[2])
	}

	// Dynamic table at file 0x200 (VA 0x400200).
	dyn := [][2]uint64{
		{uint64(elf.DT_RELA), relaVA},
		{uint64(elf.DT_RELASZ), 96},
		{uint64(elf.DT_RELAENT), 24},
		{uint64(elf.DT_JMPREL), relaVA},
		{uint64(elf.DT_PLTRELSZ), 48},
		{uint64(elf.DT_PLTREL), uint64(elf.DT_RELA)},
		{0, 0}, // DT_NULL
	}
	for i, d := range dyn {
		o := 0x200 + 16*i
		le.PutUint64(b[o:], d[0])
		le.PutUint64(b[o+8:], d[1])
	}
	return b
}

func run() error {
	f, err := obj.Open(bytes.NewReader(image()))
	if err != nil {
		return fmt.Errorf("open: %w", err)
	}
	defer f.Close()

	audit, err := obj.AuditELFWrites(f, obj.WriteAuditLimits{MaxTableBytes: 4096, MaxWrites: 64})
	if err != nil {
		return fmt.Errorf("audit: %w", err)
	}

	// The four physical RELA records normalize to four writes. Records
	// 0 and 1 carry a DT_RELA origin and a DT_JMPREL origin; records 2
	// and 3 each carry only a DT_RELA origin.
	if len(audit.Writes) != 4 {
		return fmt.Errorf("writes = %d, want 4", len(audit.Writes))
	}
	for i := 0; i < 2; i++ {
		if got := len(audit.Writes[i].Origins); got != 2 {
			return fmt.Errorf("write %d origins = %d, want 2", i, got)
		}
	}
	for i := 2; i < 4; i++ {
		if got := len(audit.Writes[i].Origins); got != 1 {
			return fmt.Errorf("write %d origins = %d, want 1", i, got)
		}
	}
	// The alias references share physical records and must not create
	// conflicts among themselves.
	if len(audit.Conflicts) != 1 {
		return fmt.Errorf("conflicts = %d, want exactly 1", len(audit.Conflicts))
	}
	conf := audit.Conflicts[0]
	if conf.A != 2 || conf.B != 3 || conf.Start != 0x400110 || conf.End != 0x400118 {
		return fmt.Errorf("conflict = %+v, want records 2 and 3 at [0x400110,0x400118)", conf)
	}
	// The executable segment must be reported as a risk.
	risky := false
	for _, w := range audit.Writes {
		for _, issue := range w.Issues {
			if issue == "executable" {
				risky = true
			}
		}
	}
	if !risky {
		return fmt.Errorf("executable write was not reported")
	}
	return nil
}

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, "writeaudit demo:", err)
		os.Exit(1)
	}
	fmt.Println("WRITE_AUDIT_DEMO_OK")
}

package pe

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"testing"

	"github.com/Binject/debug/task_support/taskcheck"
)

// fixture.Image (two inert baseline images) is exercised by the API consumer
// and example; the tests below build richer, independent synthetic images so
// expected coordinates come from literals, never from a previous mutation.

func defaultPlan(n int) LayoutMutation {
	order := make([]int, n)
	for i := range order {
		order[i] = i
	}
	pad := make([]uint32, n)
	return LayoutMutation{
		FileOrder:    append([]int(nil), order...),
		VirtualOrder: append([]int(nil), order...),
		RawPad:       append([]uint32(nil), pad...),
		VirtualPad:   append([]uint32(nil), pad...),
		FaultIndex:   -1,
		MaxOutput:    1 << 20,
	}
}

// named 32-bit synthetic image: 5 sections with imports and two relocations.
func rich32() *synthImage {
	return buildSynth(synthOptions{
		imports:     true,
		importNames: []string{"Alpha", "Beta"},
		importOrds:  []uint16{7},
		relocs: []synthRelocSpec{
			{siteSection: 0, siteOff: 0x10, targetSec: 1, targetOff: 0x08},
			{siteSection: 3, siteOff: 0x18, targetSec: 2, targetOff: 0x20},
		},
	})
}

func rich64() *synthImage {
	return buildSynth(synthOptions{
		wide:        true,
		imports:     true,
		importNames: []string{"Alpha"},
		importOrds:  []uint16{3},
		relocs: []synthRelocSpec{
			{siteSection: 0, siteOff: 0x20, targetSec: 1, targetOff: 0x10},
			{siteSection: 3, siteOff: 0x28, targetSec: 2, targetOff: 0x30},
		},
	})
}

func findRef(t *testing.T, rep LayoutReport, kind string, oldOffset uint32) LayoutReference {
	t.Helper()
	for _, r := range rep.References {
		if r.Kind == kind && r.OldOffset == oldOffset {
			return r
		}
	}
	t.Fatalf("reference %s@%#x not in report (%d refs)", kind, oldOffset, len(rep.References))
	return LayoutReference{}
}

func sectionRef(rep LayoutReport, i int) LayoutSection {
	for _, s := range rep.Sections {
		if s.Section == i {
			return s
		}
	}
	return LayoutSection{Section: -1}
}

func TestLayoutReferences(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		checkReferences(t, c, rich32(), false)
		checkReferences(t, c, rich64(), true)
		// OFT zero means lookup falls back to the FT array.
		oftZero := buildSynth(synthOptions{
			imports:     true,
			importNames: []string{"Alpha"},
			oftZero:     true,
			relocs: []synthRelocSpec{
				{siteSection: 0, siteOff: 0x10, targetSec: 1, targetOff: 0x08},
			},
		})
		checkReferences(t, c, oftZero, false)
	})
}

func checkReferences(t *testing.T, c *taskcheck.C, s *synthImage, wide bool) {
	in := append([]byte(nil), s.image...)
	saved := append([]byte(nil), in...)

	// Different file and virtual orders, with nonzero padding, so a single
	// delta cannot repair references.
	plan := defaultPlan(len(s.names))
	n := len(s.names)
	plan.FileOrder = []int{2, 4, 0, 3, 1}
	plan.VirtualOrder = []int{4, 1, 3, 0, 2}
	plan.RawPad = make([]uint32, n)
	plan.VirtualPad = make([]uint32, n)
	plan.RawPad[2] = 1
	plan.VirtualPad[4] = 2

	out, rep, err := MutateLayout(in, plan)
	c.Check(err == nil, "mutate: %v", err)
	if err != nil {
		return
	}
	c.Check(bytes.Equal(in, saved), "input mutated by MutateLayout")
	c.Check(!bytes.Equal(in, out), "output identical to input")

	// Header placement: header length 0x1a0 -> aligned to 0x200.
	headerSize := align32(uint32(0x80)+4+20+uint32(binary.Size(OptionalHeader32{}))+uint32(n)*40, s.fileAlign)
	if wide {
		headerSize = align32(uint32(0x80)+4+20+uint32(binary.Size(OptionalHeader64{}))+uint32(n)*40, s.fileAlign)
	}
	// Recompute independent raw/virtual placement from the plan.
	raw := make([]uint32, n)
	cur := headerSize
	for _, idx := range plan.FileOrder {
		cur += plan.RawPad[idx] * s.fileAlign
		raw[idx] = cur
		cur += s.sizes[idx]
	}
	rva := make([]uint32, n)
	vcur := align32(headerSize, s.sectionAlign)
	for _, idx := range plan.VirtualOrder {
		vcur += plan.VirtualPad[idx] * s.sectionAlign
		rva[idx] = vcur
		vcur += align32(s.sizes[idx], s.sectionAlign)
	}

	c.Check(len(rep.Sections) == n, "section count %d", len(rep.Sections))
	c.Check(len(rep.References) > 0, "no references")
	c.Check(rep.Fault == nil, "unexpected fault")

	f, err := NewFile(bytes.NewReader(out))
	c.Check(err == nil, "reparse: %v", err)
	if err != nil {
		return
	}
	c.Check(len(f.Sections) == n, "parsed section count %d", len(f.Sections))
	for i := 0; i < n; i++ {
		rs := sectionRef(rep, i)
		c.Check(rs.NewRaw == raw[i], "section %d raw got %#x want %#x", i, rs.NewRaw, raw[i])
		c.Check(rs.NewRVA == rva[i], "section %d rva got %#x want %#x", i, rs.NewRVA, rva[i])
		c.Check(f.Sections[i].Offset == raw[i], "parsed section %d offset %#x want %#x", i, f.Sections[i].Offset, raw[i])
		c.Check(f.Sections[i].VirtualAddress == rva[i], "parsed section %d rva %#x want %#x", i, f.Sections[i].VirtualAddress, rva[i])
	}

	// Section header PointerToRawData references must equal new offsets.
	for i := 0; i < n; i++ {
		off := uint32(0x98) + uint32(binary.Size(OptionalHeader32{})) + uint32(i)*40 + 20
		if wide {
			off = uint32(0x98) + uint32(binary.Size(OptionalHeader64{})) + uint32(i)*40 + 20
		}
		ref := findRef(t, rep, "file", off)
		c.Check(ref.NewValue == uint64(raw[i]), "section %d raw ref new %#x want %#x", i, ref.NewValue, raw[i])
		c.Check(ref.OldValue == uint64(s.raw[i]), "section %d raw ref old %#x want %#x", i, ref.OldValue, s.raw[i])
	}

	// Import descriptor fields point into the moved .idata payload.
	// References are keyed by physical OldOffset in the original image.
	descIdx := s.importDescSec
	descPhys := s.raw[descIdx] + (s.importDescRVA - s.rva[descIdx])
	descFields := []struct {
		rel  uint32
		want uint64
		kind string
	}{
		{0, uint64(rva[descIdx] + (s.lookupRVA - s.rva[descIdx])), "oft"},
		{12, uint64(rva[s.dllNameSec] + (s.dllNameRVA - s.rva[s.dllNameSec])), "name"},
		{16, uint64(rva[descIdx] + (s.ftRVA - s.rva[descIdx])), "ft"},
	}
	if s.oftZero {
		descFields = descFields[1:]
	}
	for _, df := range descFields {
		ref := findRef(t, rep, "rva", descPhys+df.rel)
		c.Check(ref.NewValue == df.want, "descriptor %s new %#x want %#x", df.kind, ref.NewValue, df.want)
	}

	// Each named thunk points at the relocated hint/name object. With OFT zero
	// the lookup array is the FT array, so only one field per entry survives.
	entryWidth := uint32(4)
	if wide {
		entryWidth = 8
	}
	lkPhys := s.raw[descIdx] + (s.lookupRVA - s.rva[descIdx])
	ftPhys := s.raw[descIdx] + (s.ftRVA - s.rva[descIdx])
	if s.oftZero {
		lkPhys = ftPhys
	}
	for i, hnRVA := range s.hintNameRVAs {
		want := uint64(rva[s.hintNameSecs[i]] + (hnRVA - s.rva[s.hintNameSecs[i]]))
		if s.oftZero {
			// Only the FT entry exists in the file.
			ft := findRef(t, rep, "rva", ftPhys+uint32(i)*entryWidth)
			c.Check(ft.NewValue == want, "IAT thunk %d new %#x want %#x", i, ft.NewValue, want)
			c.Check(ft.Width == uint8(entryWidth), "IAT thunk %d width %d", i, ft.Width)
			continue
		}
		lk := findRef(t, rep, "rva", lkPhys+uint32(i)*entryWidth)
		c.Check(lk.NewValue == want, "lookup thunk %d new %#x want %#x", i, lk.NewValue, want)
		c.Check(lk.Width == uint8(entryWidth), "lookup thunk %d width %d", i, lk.Width)
		ft := findRef(t, rep, "rva", ftPhys+uint32(i)*entryWidth)
		c.Check(ft.NewValue == want, "IAT thunk %d new %#x want %#x", i, ft.NewValue, want)
	}
	// Ordinal entries must not be reported as address fields.
	for i := range s.importOrds {
		off := lkPhys + uint32(len(s.importNames)+i)*entryWidth
		for _, r := range rep.References {
			c.Check(r.OldOffset != off, "ordinal thunk %d reported as reference", i)
		}
	}

	// Entry point: resolve independently from the section containing it.
	if s.entryRVA != 0 {
		for i := 0; i < n; i++ {
			if s.entryRVA >= s.rva[i] && s.entryRVA < s.rva[i]+s.sizes[i] {
				want := rva[i] + (s.entryRVA - s.rva[i])
				var optOff uint32 = 0x98 + 16
				ref := findRef(t, rep, "rva", optOff)
				c.Check(ref.NewValue == uint64(want), "entry point new %#x want %#x", ref.NewValue, want)
			}
		}
	}

	// References are increasing and unique by physical field.
	for i := 1; i < len(rep.References); i++ {
		c.Check(rep.References[i].OldOffset > rep.References[i-1].OldOffset,
			"references not strictly increasing at %d", i)
	}

	// The variant serializes repeatedly to identical bytes.
	orig, err := NewFile(bytes.NewReader(in))
	c.Check(err == nil, "reparse original: %v", err)
	if err == nil {
		v, vr, err := orig.LayoutVariant(plan)
		c.Check(err == nil, "LayoutVariant: %v", err)
		c.Check(len(vr.Sections) == n, "variant report sections")
		if err == nil {
			b1, e1 := v.Bytes()
			c.Check(e1 == nil, "variant bytes: %v", e1)
			c.Check(bytes.Equal(b1, out), "variant bytes differ from MutateLayout")
			b2, e2 := v.Bytes()
			c.Check(e2 == nil, "variant bytes 2: %v", e2)
			c.Check(bytes.Equal(b1, b2), "repeated Bytes not identical")
			// Close the original and clobber its input; the variant must survive.
			_ = orig.Close()
			for i := range in {
				in[i] = 0
			}
			b3, e3 := v.Bytes()
			c.Check(e3 == nil, "variant bytes after close: %v", e3)
			c.Check(bytes.Equal(b1, b3), "variant depends on original input")
		}
	}
}

func TestLayoutRelocations(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		checkRelocations(t, c, rich32(), false)
		checkRelocations(t, c, rich64(), true)
	})
}

func checkRelocations(t *testing.T, c *taskcheck.C, s *synthImage, wide bool) {
	n := len(s.names)
	plan := defaultPlan(n)
	// The two relocation sites live in sections 0 and 3 and point into sections
	// 1 and 2. A large virtual pad before section 3 pushes its site onto a new
	// page, so the rebuilt table needs two blocks where the original had one.
	plan.FileOrder = []int{0, 2, 4, 1, 3}
	plan.VirtualOrder = []int{2, 0, 4, 1, 3}
	plan.VirtualPad = []uint32{0, 0, 0, 2, 0}
	plan.RawPad = make([]uint32, n)
	plan.RawPad[1] = 1

	in := append([]byte(nil), s.image...)
	out, rep, err := MutateLayout(in, plan)
	c.Check(err == nil, "mutate: %v", err)
	if err != nil {
		return
	}
	c.Check(len(rep.Relocations) == len(s.relocSites), "relocation count %d", len(rep.Relocations))
	if len(rep.Relocations) != len(s.relocSites) {
		return
	}

	// Recompute new site RVAs independently.
	headerSize := align32(uint32(0x80)+4+20+uint32(binary.Size(OptionalHeader32{}))+uint32(n)*40, s.fileAlign)
	if wide {
		headerSize = align32(uint32(0x80)+4+20+uint32(binary.Size(OptionalHeader64{}))+uint32(n)*40, s.fileAlign)
	}
	rva := make([]uint32, n)
	vcur := align32(headerSize, s.sectionAlign)
	for _, idx := range plan.VirtualOrder {
		vcur += plan.VirtualPad[idx] * s.sectionAlign
		rva[idx] = vcur
		vcur += align32(s.sizes[idx], s.sectionAlign)
	}
	raw := make([]uint32, n)
	cur := headerSize
	for _, idx := range plan.FileOrder {
		cur += plan.RawPad[idx] * s.fileAlign
		raw[idx] = cur
		cur += s.sizes[idx]
	}

	f, err := NewFile(bytes.NewReader(out))
	c.Check(err == nil, "reparse: %v", err)
	if err != nil {
		return
	}
	tbl := f.BaseRelocationTable
	c.Check(tbl != nil && len(*tbl) > 0, "no reparsed relocation table")
	if tbl == nil {
		return
	}
	// Collect reparsed entries grouped by page.
	type entry struct {
		page uint32
		off  uint16
	}
	var reparsed []entry
	for _, block := range *tbl {
		for _, it := range block.BlockItems {
			if it.Type == IMAGE_REL_BASED_ABSOLUTE {
				continue
			}
			reparsed = append(reparsed, entry{block.VirtualAddress, it.Offset})
		}
	}
	c.Check(len(reparsed) == len(s.relocSites), "reparsed entry count %d", len(reparsed))

	// Expected new site RVAs derived from the section of each site.
	newSite := func(site synthSite) uint32 {
		return rva[site.siteSection] + (site.siteRVA - s.rva[site.siteSection])
	}
	for i, site := range s.relocSites {
		want := newSite(site)
		found := false
		for _, rr := range rep.Relocations {
			if rr.OldSiteRVA == site.siteRVA {
				found = true
				c.Check(rr.NewSiteRVA == want, "site %d new %#x want %#x", i, rr.NewSiteRVA, want)
				c.Check(rr.OldEntryOffset == site.entryPhysical, "site %d old entry %#x want %#x", i, rr.OldEntryOffset, site.entryPhysical)
			}
		}
		c.Check(found, "old site %#x missing from report", site.siteRVA)
	}

	// Pointers store ImageBase plus the new RVA of their (independently moved)
	// targets, and each "va" reference records that new physical location.
	for i, site := range s.relocSites {
		phys := raw[site.siteSection] + (site.siteRVA - s.rva[site.siteSection])
		targetNewRVA := rva[site.targetSec] + site.targetOff
		wantVal := s.imageBase + uint64(targetNewRVA)
		var got uint64
		if wide {
			got = binary.LittleEndian.Uint64(out[phys:])
		} else {
			got = uint64(binary.LittleEndian.Uint32(out[phys:]))
		}
		c.Check(got == wantVal, "site %d pointer %#x want %#x", i, got, wantVal)
		var ref LayoutReference
		ok := false
		for _, r := range rep.References {
			if r.Kind == "va" && r.OldOffset == s.raw[site.siteSection]+(site.siteRVA-s.rva[site.siteSection]) {
				ref, ok = r, true
			}
		}
		c.Check(ok, "site %d va reference missing", i)
		if ok {
			c.Check(ref.NewValue == wantVal, "site %d va new %#x want %#x", i, ref.NewValue, wantVal)
			c.Check(ref.NewOffset == phys, "site %d va new offset %#x want %#x", i, ref.NewOffset, phys)
		}
	}

	// Fixture precondition: the two relocation targets originally land on one
	// page; the sites too. After the virtual reorder the two sites must land on
	// different new pages, giving two rebuilt blocks instead of one.
	oldTargetPages := map[uint32]bool{}
	for _, site := range s.relocSites {
		oldTargetPages[site.targetRVA&^0x0fff] = true
	}
	newSitePages := map[uint32]bool{}
	for _, site := range s.relocSites {
		newSitePages[newSite(site)&^0x0fff] = true
	}
	c.Check(len(oldTargetPages) == 1, "fixture precondition: targets shared a page (%d)", len(oldTargetPages))
	c.Check(len(newSitePages) == 2, "reordered sites share a page (%d)", len(newSitePages))

	// Reparsed table matches the report exactly and is grouped correctly.
	c.Check(len(*tbl) == len(newSitePages), "blocks %d want %d", len(*tbl), len(newSitePages))
	var pages []uint32
	for _, block := range *tbl {
		pages = append(pages, block.VirtualAddress)
		if block.SizeOfBlock < 8 || block.SizeOfBlock%2 != 0 {
			c.Check(false, "block size %d invalid", block.SizeOfBlock)
		}
	}
	for i := 1; i < len(pages); i++ {
		c.Check(pages[i] > pages[i-1], "blocks not page-ascending: %v", pages)
	}
	for _, rr := range rep.Relocations {
		wantPage := rr.NewSiteRVA &^ 0x0fff
		wantOff := uint16(rr.NewSiteRVA & 0x0fff)
		found := false
		for _, block := range *tbl {
			if block.VirtualAddress != wantPage {
				continue
			}
			for _, it := range block.BlockItems {
				if it.Type != IMAGE_REL_BASED_ABSOLUTE && it.Offset == wantOff {
					found = true
				}
			}
		}
		c.Check(found, "new site %#x not in reparsed block", rr.NewSiteRVA)
	}
	// Relocation report is strictly increasing by old entry offset.
	for i := 1; i < len(rep.Relocations); i++ {
		c.Check(rep.Relocations[i].OldEntryOffset > rep.Relocations[i-1].OldEntryOffset,
			"relocation report not ordered at %d", i)
	}
}

func TestLayoutFailures(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		base := rich32()
		good := defaultPlan(len(base.names))
		good.FileOrder = []int{1, 0, 2, 3, 4}

		// A valid baseline first, so later failures can be followed by success.
		_, _, err := MutateLayout(base.image, good)
		c.Check(err == nil, "baseline mutate: %v", err)

		assertFail := func(name string, in []byte, plan LayoutMutation) {
			t.Helper()
			out, rep, err := MutateLayout(in, plan)
			c.Check(err != nil, "%s: expected error", name)
			c.Check(out == nil, "%s: expected nil output", name)
			c.Check(rep.Sections == nil && rep.References == nil && rep.Relocations == nil && rep.Fault == nil,
				"%s: expected zero report", name)
		}

		// A failed parse must leave the caller's input untouched.
		failInput := append([]byte(nil), base.image...)
		failSaved := append([]byte(nil), failInput...)
		badLen := good
		badLen.FileOrder = nil
		assertFail("nil file order", failInput, badLen)
		c.Check(bytes.Equal(failInput, failSaved), "failed call modified input")

		// Bad permutations / sizes.
		bad := good
		bad.FileOrder = []int{0, 0, 2, 3, 4}
		assertFail("duplicate file order", base.image, bad)
		bad = good
		bad.VirtualOrder = []int{0, 1, 2, 3}
		assertFail("short virtual order", base.image, bad)
		bad = good
		bad.RawPad = []uint32{0, 0, 0}
		assertFail("short raw pad", base.image, bad)
		bad = good
		bad.RawPad = []uint32{0, 17, 0, 0, 0}
		assertFail("pad too large", base.image, bad)
		bad = good
		bad.MaxOutput = 0
		assertFail("zero max output", base.image, bad)
		bad = good
		bad.MaxOutput = 1
		assertFail("max output too small", base.image, bad)
		bad = good
		bad.FaultIndex = 99
		assertFail("fault index out of range", base.image, bad)

		// Input size limits.
		assertFail("empty input", nil, good)
		assertFail("too large input", make([]byte, layoutMaxInput+1), good)

		// Rejected features: unsupported directory, cert, checksum, symbols.
		withDir := append([]byte(nil), base.image...)
		// Export directory at index 0.
		writeDir32(withDir, IMAGE_DIRECTORY_ENTRY_EXPORT, 0x1000, 0x10)
		assertFail("unsupported directory", withDir, good)

		withCert := append([]byte(nil), base.image...)
		writeDir32(withCert, CERTIFICATE_TABLE, 0x200, 0x10)
		assertFail("certificate", withCert, good)

		withSum := append([]byte(nil), base.image...)
		binary.LittleEndian.PutUint32(withSum[0x98+64:], 0x1234) // CheckSum in PE32
		assertFail("checksum", withSum, good)

		// Truncated input.
		assertFail("truncated", base.image[:len(base.image)-100], good)

		// Nonzero overlay.
		overlay := append(append([]byte(nil), base.image...), 1, 2, 3)
		assertFail("nonzero overlay", overlay, good)

		// Overlapping sections: shift .idata's raw pointer into .data.
		overlap := append([]byte(nil), base.image...)
		secTable := 0x98 + int(binary.Size(OptionalHeader32{}))
		binary.LittleEndian.PutUint32(overlap[secTable+1*40+20:], base.raw[0]+0x10)
		assertFail("overlapping sections", overlap, good)

		// Virtual tail: VirtualSize > Size.
		vtail := append([]byte(nil), base.image...)
		binary.LittleEndian.PutUint32(vtail[secTable+0*40+8:], base.sizes[0]+0x100)
		assertFail("virtual tail", vtail, good)

		// Short relocation table: shrink directory size below one block.
		shortReloc := append([]byte(nil), base.image...)
		writeDir32Size(shortReloc, IMAGE_DIRECTORY_ENTRY_BASERELOC, 4)
		assertFail("short relocation table", shortReloc, good)

		// A relocation directory that points outside .reloc.
		badRelocPlace := append([]byte(nil), base.image...)
		writeDir32(badRelocPlace, IMAGE_DIRECTORY_ENTRY_BASERELOC, base.relocDirRVA+0x200, base.relocDirLen)
		assertFail("relocation directory off .reloc", badRelocPlace, good)

		// Invalid high bits in a 32-bit ordinal thunk.
		badOrd := append([]byte(nil), base.image...)
		lkPhys := base.raw[base.lookupSec] + (base.lookupRVA - base.rva[base.lookupSec])
		ordIdx := len(base.importNames)
		binary.LittleEndian.PutUint32(badOrd[lkPhys+uint32(ordIdx)*4:], 0x80010000)
		ftPhys := base.raw[base.ftsSec] + (base.ftRVA - base.rva[base.ftsSec])
		binary.LittleEndian.PutUint32(badOrd[ftPhys+uint32(ordIdx)*4:], 0x80010000)
		assertFail("ordinal high bits", badOrd, good)

		// A truncated relocation block inside the declared directory.
		truncReloc := append([]byte(nil), base.image...)
		binary.LittleEndian.PutUint32(truncReloc[base.raw[base.relocSec]+4:], 0x1000)
		assertFail("truncated relocation block", truncReloc, good)

		// Reference cycle: make the hint/name RVA self-reference the descriptor.
		cycle := append([]byte(nil), base.image...)
		descPhys := base.raw[base.importDescSec]
		binary.LittleEndian.PutUint32(cycle[descPhys+12:], base.importDescRVA)
		assertFail("reference cycle", cycle, good)

		// A later valid call still works after every failure.
		out, rep, err := MutateLayout(base.image, good)
		c.Check(err == nil, "post-failure mutate: %v", err)
		c.Check(len(out) > 0 && len(rep.Sections) == len(base.names), "post-failure result")

		// Memory-view variants are rejected clearly.
		mf, err := NewFileFromMemory(bytes.NewReader(base.image))
		c.Check(err == nil, "memory parse: %v", err)
		if err == nil {
			v, vr, verr := mf.LayoutVariant(good)
			c.Check(verr != nil, "memory view accepted")
			c.Check(v == nil, "memory view returned File")
			c.Check(len(vr.Sections) == 0, "memory view returned report")
		}

		// Edited file-view objects are rejected rather than guessed.
		ef, err := NewFile(bytes.NewReader(base.image))
		c.Check(err == nil, "edit parse: %v", err)
		if err == nil {
			ef.Sections[0].Offset += 0x200
			v, _, verr := ef.LayoutVariant(good)
			c.Check(verr != nil, "edited file accepted")
			c.Check(v == nil, "edited file returned File")
		}

		// Deliberate fault: exactly one field changed from the valid image.
		faultPlan := good
		faultPlan.FaultIndex = 0
		faultOut, faultRep, ferr := MutateLayout(base.image, faultPlan)
		c.Check(ferr == nil, "fault mutate: %v", ferr)
		if ferr == nil {
			validOut, _, _ := MutateLayout(base.image, good)
			c.Check(len(faultOut) == len(validOut), "fault output size %d vs %d", len(faultOut), len(validOut))
			diffs := 0
			for i := range validOut {
				if faultOut[i] != validOut[i] {
					diffs++
				}
			}
			c.Check(diffs > 0 && diffs <= 4, "fault changed %d bytes, want 1..4", diffs)
			c.Check(faultRep.Fault != nil, "fault not reported")
			if faultRep.Fault != nil {
				ft := faultRep.Fault
				c.Check(ft.Field == 0, "fault field %d", ft.Field)
				c.Check(int(ft.Offset)+int(ft.Width) <= len(faultOut), "fault offset outside output")
				var got uint64
				if ft.Width == 4 {
					got = uint64(binary.LittleEndian.Uint32(faultOut[ft.Offset:]))
				} else {
					got = binary.LittleEndian.Uint64(faultOut[ft.Offset:])
				}
				c.Check(got == ft.After, "fault after %#x want %#x", got, ft.After)
				c.Check(ft.Before != ft.After, "fault before equals after")
			}
		}
	})
}

func writeDir32(img []byte, index int, va, size uint32) {
	base := 0x98 + binary.Size(OptionalHeader32{}) - 16*8
	binary.LittleEndian.PutUint32(img[base+index*8:], va)
	binary.LittleEndian.PutUint32(img[base+index*8+4:], size)
}

func writeDir32Size(img []byte, index int, size uint32) {
	base := 0x98 + binary.Size(OptionalHeader32{}) - 16*8
	binary.LittleEndian.PutUint32(img[base+index*8+4:], size)
}

// FuzzLayoutMutation only transforms bounded synthetic images and checks
// invariants. The normal target run executes the deterministic seed corpus.
func FuzzLayoutMutation(f *testing.F) {
	f.Add(int8(0), uint8(0), uint16(2))
	f.Fuzz(func(t *testing.T, seed int8, mode uint8, pad uint16) {
		var s *synthImage
		switch mode % 3 {
		case 0:
			s = rich32()
		case 1:
			s = rich64()
		default:
			s = buildSynth(synthOptions{
				imports:     true,
				importNames: []string{"Only"},
				oftZero:     pad%2 == 0,
				relocs: []synthRelocSpec{
					{siteSection: 0, siteOff: 0x10, targetSec: 1, targetOff: 0x10},
				},
			})
		}
		n := len(s.names)
		plan := defaultPlan(n)
		p := int(pad % 3)
		plan.RawPad[p] = uint32(pad%4) * uint32(seed&1)
		if seed&2 != 0 {
			plan.FileOrder = rotateInts(plan.FileOrder, int(seed&7))
			plan.VirtualOrder = rotateInts(plan.VirtualOrder, int((seed>>2)&7))
		}
		plan.MaxOutput = 1 << 20

		out, rep, err := MutateLayout(s.image, plan)
		if err != nil {
			if out != nil {
				t.Fatalf("error with non-nil output")
			}
			if len(rep.Sections) != 0 {
				t.Fatalf("error with non-empty report")
			}
			return
		}
		if len(rep.Sections) != n {
			t.Fatalf("section count %d want %d", len(rep.Sections), n)
		}
		if _, err := NewFile(bytes.NewReader(out)); err != nil {
			t.Fatalf("reparse mutated image: %v", err)
		}
		again, rep2, err := MutateLayout(s.image, plan)
		if err != nil || !bytes.Equal(again, out) {
			t.Fatalf("mutation not deterministic: %v", err)
		}
		if len(rep2.References) != len(rep.References) {
			t.Fatalf("reference count unstable")
		}
	})
}

func rotateInts(in []int, by int) []int {
	n := len(in)
	if n == 0 {
		return in
	}
	by %= n
	by = (by + n) % n
	out := make([]int, 0, n)
	out = append(out, in[by:]...)
	out = append(out, in[:by]...)
	return out
}

var _ = fmt.Sprintf

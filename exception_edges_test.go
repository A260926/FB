package elf_reader

// Tests for the exception-edge reader. Every test builds a small ELF64 image
// with the Go standard library, parses it through ParseELF64File, and only
// then calls ReadExceptionEdges. Assertions go through taskcheck so the task
// harness can verify that each group actually checked something.

import (
	"encoding/binary"
	"testing"

	"github.com/yalue/elf_reader/task_support/taskcheck"
)

// lsdaSite is one call-site record to encode into a test LSDA.
type lsdaSite struct {
	start   uint64
	length  uint64
	landing uint64
	action  uint64
}

// actionRecord is one action-table record to encode.
type actionRecord struct {
	filter       int64
	displacement int64 // relative to the displacement field itself
}

// lsdaSpec describes an LSDA to encode.
type lsdaSpec struct {
	lpStartEncoding uint8
	lpStart         uint64
	hasLPStart      bool
	typeEncoding    uint8
	typeInfo        []uint64 // type table entries, index 1 first is last in file
	callEncoding    uint8
	sites           []lsdaSite
	actions         []actionRecord
}

// encodeLSDA lays out an LSDA at base. Layout order: header, call-site table,
// action table, optional padding, type table. The type table sits at the end
// of the region, with entry 1 closest to the end.
func encodeLSDA(order binary.ByteOrder, base int, spec lsdaSpec) []byte {
	var header []byte
	header = append(header, spec.lpStartEncoding)
	if spec.hasLPStart {
		header = append(header, encodeEncodedValue(order, spec.lpStart,
			spec.lpStartEncoding, base+1)...)
	}
	header = append(header, spec.typeEncoding)

	var siteBytes []byte
	for _, s := range spec.sites {
		format := spec.callEncoding & encFormatMask
		siteBytes = append(siteBytes, encodeUint(order, s.start, format)...)
		siteBytes = append(siteBytes, encodeUint(order, s.length, format)...)
		siteBytes = append(siteBytes, encodeUint(order, s.landing, format)...)
		siteBytes = append(siteBytes, encodeULEB(s.action)...)
	}
	var callBytes []byte
	callBytes = append(callBytes, spec.callEncoding)
	callBytes = append(callBytes, encodeULEB(uint64(len(siteBytes)))...)
	callBytes = append(callBytes, siteBytes...)

	var actionBytes []byte
	for _, a := range spec.actions {
		actionBytes = append(actionBytes, encodeSLEB(a.filter)...)
		actionBytes = append(actionBytes, encodeSLEB(a.displacement)...)
	}

	if spec.typeEncoding != encOmit {
		// The type table must end at the end of the LSDA. Its base is the end
		// of the area, and the ULEB is the distance from the byte after the
		// ULEB to that base. Solve for the ULEB size by iterating.
		width := fixedWidth(spec.typeEncoding & encFormatMask)
		if width <= 0 {
			panic("type table encoding must be fixed-width")
		}
		// Compute the padding that aligns the type table to entry width, as
		// the layout is header + call table + actions + pad + table.
		nonTableLen := len(header) + 1 + len(callBytes) + len(actionBytes)
		for {
			// Try candidate ULEB sizes.
			for ulebSize := 1; ulebSize <= 5; ulebSize++ {
				body := nonTableLen + ulebSize
				pad := (width - body%width) % width
				tableLen := width * len(spec.typeInfo)
				total := body + pad + tableLen
				offset := total - (len(header) + ulebSize)
				if offset < 0 {
					continue
				}
				uleb := encodeULEB(uint64(offset))
				if len(uleb) != ulebSize {
					continue
				}
				out := make([]byte, 0, total)
				out = append(out, header...)
				out = append(out, uleb...)
				out = append(out, callBytes...)
				out = append(out, actionBytes...)
				for len(out)%width != 0 {
					out = append(out, 0)
				}
				for i := len(spec.typeInfo) - 1; i >= 0; i-- {
					fieldPos := base + len(out)
					out = append(out, encodeEncodedValue(order,
						spec.typeInfo[i], spec.typeEncoding, fieldPos)...)
				}
				return out
			}
			panic("could not size the type-table offset ULEB")
		}
	}

	out := header
	out = append(out, callBytes...)
	out = append(out, actionBytes...)
	_ = base
	return out
}

// encodeUint encodes a call-site field in the given format. Signed formats are
// encoded as unsigned two's complement values, which is how the call-site
// table stores non-negative offsets.
func encodeUint(order binary.ByteOrder, value uint64, format uint8) []byte {
	switch format {
	case encULEB128, encSLEB128:
		return encodeULEB(value)
	}
	return encodeFixedValue(order, value, format)
}

// frameImage builds an ELF64 image holding .text, .eh_frame, an LSDA section,
// and a data section used as typeinfo storage. It returns the raw bytes.
func frameImage(order binary.ByteOrder, fileType uint16, frames *frameBlob,
	lsdaOffset, lsdaSize int, lsda []byte, extraSections func(*testELFImage)) []byte {
	image := newTestELFImage(order, fileType, testTextAddress)
	text := make([]byte, testTextSize)
	for i := range text {
		text[i] = 0x90
	}
	image.addSection(".text", BitsSection, 6, testTextAddress, testTextOffset,
		text)
	image.addSection(".eh_frame", 0x70000001, 2, testFrameAddress,
		testFrameOffset, frames.data)
	image.addSection(".gcc_except_table", BitsSection, 2, testLSDAAddress,
		lsdaOffset, lsda)
	typeData := make([]byte, 0x100)
	image.addSection(".data", BitsSection, 3, 0x400000+testTypeDataOffset,
		testTypeDataOffset, typeData)
	if extraSections != nil {
		extraSections(image)
	}
	raw, err := image.build()
	if err != nil {
		panic(err)
	}
	return raw
}

// TestExceptionFrames checks CIE/FDE framing: both endiannesses, CIE versions
// 1 and 3, zPLR and zR augmentations, shared CIEs, non-monotonic physical
// order, and LSDA address resolution for two FDEs with different LSDAs.
func TestExceptionFrames(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		for _, tc := range []struct {
			name   string
			order  binary.ByteOrder
			order2 byte
		}{
			{"little", binary.LittleEndian, 1},
			{"big", binary.BigEndian, 2},
		} {
			order := tc.order
			frames := newFrameBlob(order)
			// Deliberately emit the second FDE before the first to exercise
			// physical ordering that does not follow function addresses.
			cie1 := frames.addCIE(cieSpec{version: 1, augmentation: "zPLR",
				augmentationEncodings: map[byte]uint8{'P': encPcrel | encSdata4,
					'L': encPcrel | encSdata4, 'R': encPcrel | encSdata4},
				personality: 0x400000})
			cie3 := frames.addCIE(cieSpec{version: 3, augmentation: "zR",
				augmentationEncodings: map[byte]uint8{'R': encULEB128}})
			frames.addFDE(fdeSpec{cieIndex: cie1, functionStart: 0x401200,
				functionRange: 0x80, hasLSDA: true,
				lsdaAddress: testLSDAAddress + 0x40})
			frames.addFDE(fdeSpec{cieIndex: cie3, functionStart: 0x401300,
				functionRange: 0x40})
			frames.addFDE(fdeSpec{cieIndex: cie1, functionStart: 0x401000,
				functionRange: 0x100, hasLSDA: true,
				lsdaAddress: testLSDAAddress})

			lsdaA := encodeLSDA(order, testLSDAOffset, lsdaSpec{
				lpStartEncoding: encOmit,
				typeEncoding:    encOmit,
				callEncoding:    encULEB128,
				sites: []lsdaSite{{start: 0x10, length: 0x10, landing: 0x20,
					action: 0}},
			})
			lsdaB := encodeLSDA(order, testLSDAOffset+0x40, lsdaSpec{
				lpStartEncoding: encOmit,
				typeEncoding:    encOmit,
				callEncoding:    encULEB128,
				sites: []lsdaSite{{start: 0x8, length: 0x8, landing: 0x10,
					action: 0}},
			})
			lsda := make([]byte, 0x80)
			copy(lsda, lsdaA)
			copy(lsda[0x40:], lsdaB)

			raw := frameImage(order, ELFTypeExecutable, frames,
				testLSDAOffset, len(lsda), lsda, nil)
			if want := byte(1); order == binary.BigEndian {
				want = 2
			} else if want != tc.order2 {
				t.Fatalf("internal test setup error")
			}
			c.Check(raw[5] == tc.order2, "%s: endianness byte is %d", tc.name,
				raw[5])

			file, err := ParseELF64File(raw)
			c.Check(err == nil, "%s: parse failed: %v", tc.name, err)
			if err != nil {
				continue
			}
			index, err := ReadExceptionEdges(file)
			c.Check(err == nil, "%s: ReadExceptionEdges failed: %v", tc.name,
				err)
			if err != nil {
				continue
			}
			// Both FDEs sharing cie1 have an LSDA; the zR FDE does not.
			c.Check(len(index.Edges) == 2, "%s: got %d edges, want 2",
				tc.name, len(index.Edges))
			if len(index.Edges) != 2 {
				continue
			}
			// Edges must be in physical FDE order: 0x401200 then 0x401000.
			c.Check(index.Edges[0].FunctionStart == 0x401200,
				"%s: first edge function start %#x, want 0x401200", tc.name,
				index.Edges[0].FunctionStart)
			c.Check(index.Edges[1].FunctionStart == 0x401000,
				"%s: second edge function start %#x, want 0x401000", tc.name,
				index.Edges[1].FunctionStart)
			c.Check(index.Edges[0].LSDAOffset == uint64(testLSDAOffset+0x40),
				"%s: first LSDA offset %#x, want %#x", tc.name,
				index.Edges[0].LSDAOffset, testLSDAOffset+0x40)
			c.Check(index.Edges[1].LSDAOffset == uint64(testLSDAOffset),
				"%s: second LSDA offset %#x, want %#x", tc.name,
				index.Edges[1].LSDAOffset, testLSDAOffset)
			c.Check(index.Edges[1].FunctionEnd == 0x401100,
				"%s: function end %#x, want 0x401100", tc.name,
				index.Edges[1].FunctionEnd)
			// The zR-only FDE at 0x401300 contributes no edge.
			for _, edge := range index.Edges {
				c.Check(edge.FunctionStart != 0x401300,
					"%s: FDE without LSDA produced an edge", tc.name)
			}
		}
	})
}

// TestExceptionActions checks call-site protection intervals, landing pad
// bases, cleanup versus propagation, shared action tails, negative legal
// jumps, catch-all typeinfo, and the LPStart split-base case.
func TestExceptionActions(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		for _, order := range []binary.ByteOrder{binary.LittleEndian,
			binary.BigEndian} {
			// Function [0x1000,0x1100), LPStart 0x1080. Call site start is
			// relative to the function; landing pad is relative to LPStart.
			frames := newFrameBlob(order)
			cie := frames.addCIE(cieSpec{version: 1, augmentation: "zPLR",
				augmentationEncodings: map[byte]uint8{'P': encPcrel | encSdata4,
					'L': encPcrel | encSdata4, 'R': encPcrel | encSdata4},
				personality: 0x400000})
			frames.addFDE(fdeSpec{cieIndex: cie, functionStart: 0x401000,
				functionRange: 0x100, hasLSDA: true,
				lsdaAddress: testLSDAAddress})

			// LSDA layout: LPStart absptr, type table pcrel sdata4, call sites
			// uleb128. Actions:
			//   record 1 at actionTableStart+0: {+2, +0}    (links to 2)
			//   record 2 at actionTableStart+2: {+1, -2}    (links back to 1)
			//   record 3 at actionTableStart+4: {0, 0}     (cleanup, end)
			// A call site at action 3 walks 3 -> 1 -> 2 -> 1, which would be
			// a cycle; instead use action 1 -> 2 -> end for the shared-tail
			// site and a negative jump site that lands on record 1 directly.
			//
			// To exercise both a backward jump and a shared tail without a
			// cycle, record 2 links forward to record 3 (cleanup), and a
			// fourth record sits before record 1 and links backward to it.
			lsda := encodeLSDA(order, testLSDAOffset, lsdaSpec{
				lpStartEncoding: encAbsptr,
				lpStart:         0x401080,
				hasLPStart:      true,
				typeEncoding:    encPcrel | encSdata4,
				callEncoding:    encULEB128,
				sites: []lsdaSite{
					// [0x1010,0x1020) -> landing 0x10a0, action 1
					{start: 0x10, length: 0x10, landing: 0x20, action: 1},
					// [0x1020,0x1030) -> landing 0x10a4, action 3 (shared tail:
					// byte offset 2, i.e. record 2)
					{start: 0x20, length: 0x10, landing: 0x24, action: 3},
					// [0x1030,0x1040) -> landing 0x10a8, action 7 (backward jump:
					// byte offset 6, i.e. record 4)
					{start: 0x30, length: 0x10, landing: 0x28, action: 7},
					// [0x1040,0x1050) -> propagates (landing 0, action 0)
					{start: 0x40, length: 0x10, landing: 0, action: 0},
					// [0x1050,0x1060) -> landing 0x10ac, implicit cleanup
					{start: 0x50, length: 0x10, landing: 0x2c, action: 0},
				},
				actions: []actionRecord{
					// record 1 at offset 0 (fields: filter 0, disp 1).
					// The displacement is relative to its own field's
					// position, so +1 reaches record 2 at offset 2.
					{filter: 1, displacement: 1},
					// record 2 at offset 2 (fields: filter 2, disp 3); +1
					// reaches record 3 at offset 4.
					{filter: 2, displacement: 1},
					// record 3: catch-all (type index 0 -> null typeinfo)
					{filter: 3, displacement: 0},
					// record 4 at offset 6 (fields: filter 6, disp 7); -7
					// jumps from offset 7 back to record 1 at offset 0.
					{filter: 0, displacement: -7},
				},
				typeInfo: []uint64{0x401234, 0x401238, 0},
			})
			raw := frameImage(order, ELFTypeExecutable, frames,
				testLSDAOffset, len(lsda), lsda, nil)
			file, err := ParseELF64File(raw)
			c.Check(err == nil, "parse: %v", err)
			if err != nil {
				continue
			}
			index, err := ReadExceptionEdges(file)
			c.Check(err == nil, "ReadExceptionEdges: %v", err)
			if err != nil {
				continue
			}
			c.Check(len(index.Edges) == 5, "edge count %d, want 5",
				len(index.Edges))
			if len(index.Edges) != 5 {
				continue
			}
			first := index.Edges[0]
			c.Check(first.FunctionStart == 0x401000 &&
				first.FunctionEnd == 0x401100, "function range %#x-%#x",
				first.FunctionStart, first.FunctionEnd)
			c.Check(first.Start == 0x401010 && first.End == 0x401020,
				"split-base protected interval %#x-%#x", first.Start, first.End)
			c.Check(first.LandingPad == 0x4010a0, "split-base landing %#x",
				first.LandingPad)
			// Action 1: catch(type1) -> catch(type2) -> catch(type3=null)
			c.Check(len(first.Actions) == 3, "first action count %d",
				len(first.Actions))
			if len(first.Actions) == 3 {
				c.Check(first.Actions[0].Kind == "catch" &&
					first.Actions[0].Filter == 1, "action 0 kind/filter")
				c.Check(first.Actions[0].TypeInfo == 0x401234,
					"action 0 typeinfo %#x", first.Actions[0].TypeInfo)
				c.Check(first.Actions[1].Filter == 2 &&
					first.Actions[1].TypeInfo == 0x401238,
					"action 1 typeinfo %#x", first.Actions[1].TypeInfo)
				c.Check(first.Actions[2].Kind == "catch" &&
					first.Actions[2].Filter == 3 &&
					first.Actions[2].TypeInfo == 0,
					"action 2 should be catch-all with null typeinfo")
			}

			// Second site starts at record 2: catch(type2), then the shared
			// catch-all tail (record 3).
			shared := index.Edges[1]
			c.Check(shared.Start == 0x401020 && shared.End == 0x401030,
				"second interval %#x-%#x", shared.Start, shared.End)
			c.Check(len(shared.Actions) == 2, "shared chain length %d",
				len(shared.Actions))
			if len(shared.Actions) == 2 {
				c.Check(shared.Actions[0].Filter == 2 &&
					shared.Actions[0].TypeInfo == 0x401238,
					"shared first action")
				c.Check(shared.Actions[1].Filter == 3 &&
					shared.Actions[1].TypeInfo == 0, "shared catch-all tail")
				c.Check(shared.Actions[0].Offset != shared.Actions[1].Offset,
					"shared actions must be distinct records")
			}

			// Third site starts at record 4, a cleanup that jumps backwards to
			// record 1, so the chain is cleanup -> catch1 -> catch2 ->
			// catch3.
			backward := index.Edges[2]
			c.Check(len(backward.Actions) == 4,
				"backward-jump chain length %d", len(backward.Actions))
			if len(backward.Actions) == 4 {
				c.Check(backward.Actions[0].Kind == "cleanup",
					"backward chain should start with cleanup")
				c.Check(backward.Actions[1].Filter == 1 &&
					backward.Actions[3].Filter == 3,
					"backward chain order")
			}

			// Propagation: no landing pad, no actions.
			propagate := index.Edges[3]
			c.Check(propagate.LandingPad == 0,
				"propagating edge has landing %#x", propagate.LandingPad)
			c.Check(len(propagate.Actions) == 0,
				"propagating edge has %d actions", len(propagate.Actions))

			// Implicit cleanup: landing pad, action index zero.
			cleanup := index.Edges[4]
			c.Check(cleanup.LandingPad == 0x4010ac,
				"implicit cleanup landing %#x", cleanup.LandingPad)
			c.Check(len(cleanup.Actions) == 1,
				"implicit cleanup action count %d", len(cleanup.Actions))
			if len(cleanup.Actions) == 1 {
				c.Check(cleanup.Actions[0].Kind == "cleanup" &&
					cleanup.Actions[0].Offset == 0, "implicit cleanup shape")
			}
			c.Check(cleanup.ActionOffset == 0,
				"implicit cleanup action offset %#x", cleanup.ActionOffset)
		}
	})
}

// TestExceptionQueries checks Lookup for instruction and return addresses,
// gaps, exclusive tails, and error behavior.
func TestExceptionQueries(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		order := binary.LittleEndian
		frames := newFrameBlob(order)
		cie := frames.addCIE(cieSpec{version: 1, augmentation: "zLR",
			augmentationEncodings: map[byte]uint8{
				'L': encPcrel | encSdata4, 'R': encPcrel | encSdata4}})
		frames.addFDE(fdeSpec{cieIndex: cie, functionStart: 0x401000,
			functionRange: 0x100, hasLSDA: true,
			lsdaAddress: testLSDAAddress})
		lsda := encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit,
			typeEncoding:    encOmit,
			callEncoding:    encULEB128,
			sites: []lsdaSite{
				{start: 0x10, length: 0x10, landing: 0x20, action: 0},
			},
		})
		raw := frameImage(order, ELFTypeExecutable, frames, testLSDAOffset,
			0x80, lsda, nil)
		file, err := ParseELF64File(raw)
		c.Check(err == nil, "parse: %v", err)
		if err != nil {
			return
		}
		index, err := ReadExceptionEdges(file)
		c.Check(err == nil, "ReadExceptionEdges: %v", err)
		if err != nil {
			return
		}

		for _, q := range []struct {
			pc    uint64
			ra    bool
			hits  int
			label string
		}{
			{0x401010, false, 1, "first protected instruction"},
			{0x40101f, false, 1, "last protected instruction"},
			{0x401020, false, 0, "instruction at exclusive tail"},
			{0x401020, true, 1, "return address at exclusive tail"},
			{0x401010, true, 0, "return address at interval start"},
			{0x401009, false, 0, "instruction in gap before interval"},
			{0x401030, false, 0, "instruction in gap after interval"},
		} {
			edges, err := index.Lookup(q.pc, q.ra)
			c.Check(err == nil, "%s: lookup error: %v", q.label, err)
			c.Check(len(edges) == q.hits, "%s: got %d hits, want %d", q.label,
				len(edges), q.hits)
			if len(edges) > 0 {
				c.Check(edges[0].Start == 0x401010 &&
					edges[0].LandingPad == 0x401020,
					"%s: wrong edge returned", q.label)
			}
		}

		_, err = index.Lookup(0, true)
		c.Check(err != nil, "zero return address should be an error")

		edges, err := index.Lookup(0, false)
		c.Check(err == nil, "instruction address zero should not be an error")
		c.Check(len(edges) == 0, "instruction address zero should not match")
	})
}

// loadableImage builds an executable image whose typeinfo storage lives in a
// PT_LOAD segment, so that indirect type-table entries can be dereferenced
// through the segment. The typeinfo pointer table is at .data
// (testTypeDataOffset) and points at a second storage area beyond it.
func loadableImage(order binary.ByteOrder, frames *frameBlob, lsda []byte,
	pointerValue uint64) []byte {
	image := newTestELFImage(order, ELFTypeExecutable, testTextAddress)
	text := make([]byte, testTextSize)
	image.addSection(".text", BitsSection, 6, testTextAddress, testTextOffset,
		text)
	image.addSection(".eh_frame", 0x70000001, 2, testFrameAddress,
		testFrameOffset, frames.data)
	image.addSection(".gcc_except_table", BitsSection, 2, testLSDAAddress,
		testLSDAOffset, lsda)
	// A pointer slot holding pointerValue, plus a pointer slot that is null.
	data := make([]byte, 0x100)
	order.PutUint64(data[0:], pointerValue)
	order.PutUint64(data[8:], 0)
	image.addSection(".data", BitsSection, 3, 0x400000+testTypeDataOffset,
		testTypeDataOffset, data)
	// The whole file is covered by one read-only loadable segment mapping file
	// offset 0 to address 0x400000, which is enough for indirect reads.
	image.reserveAt(0, 0x5000)
	image.addSegment(testSegmentSpec{typ: LoadableSegment, flags: 4,
		fileOffset: 0, addr: 0x400000, fileSize: 0x5000, memSize: 0x5000,
		align: 0x1000})
	raw, err := image.build()
	if err != nil {
		panic(err)
	}
	return raw
}

// TestExceptionTypeInfoIndirect is folded into the actions group's coverage
// requirement for indirect typeinfo and cleanup/propagation distinctions.
func TestExceptionTypeInfoIndirect(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		order := binary.LittleEndian
		frames := newFrameBlob(order)
		cie := frames.addCIE(cieSpec{version: 1, augmentation: "zLR",
			augmentationEncodings: map[byte]uint8{
				'L': encPcrel | encSdata4, 'R': encPcrel | encSdata4}})
		frames.addFDE(fdeSpec{cieIndex: cie, functionStart: 0x401000,
			functionRange: 0x100, hasLSDA: true,
			lsdaAddress: testLSDAAddress})
		// Both type-table entries are indirect: index 1 points at a slot
		// holding 0x401800; index 2 points at a slot holding zero, which must
		// remain a null (catch-all) typeinfo.
		lsda := encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit,
			typeEncoding:    encIndirect | encPcrel | encSdata4,
			callEncoding:    encULEB128,
			sites: []lsdaSite{
				{start: 0x10, length: 0x10, landing: 0x20, action: 1},
				{start: 0x20, length: 0x10, landing: 0x24, action: 3},
			},
			actions: []actionRecord{
				{filter: 1, displacement: 0},
				{filter: 2, displacement: 0},
			},
			typeInfo: []uint64{0x400000 + testTypeDataOffset,
				0x400000 + testTypeDataOffset + 8},
		})
		// The indirect entry (index 1) pcrel-resolves to the pointer slot at
		// .data offset 0 (address 0x404000), which holds 0x401800; index 2
		// resolves to the adjacent zero slot.
		raw := loadableImage(order, frames, lsda, 0x401800)
		file, err := ParseELF64File(raw)
		c.Check(err == nil, "parse: %v", err)
		if err != nil {
			return
		}
		index, err := ReadExceptionEdges(file)
		c.Check(err == nil, "ReadExceptionEdges: %v", err)
		if err != nil {
			return
		}
		c.Check(len(index.Edges) == 2, "edge count %d", len(index.Edges))
		if len(index.Edges) != 2 {
			return
		}
		first := index.Edges[0]
		c.Check(len(first.Actions) == 1, "first action count %d",
			len(first.Actions))
		if len(first.Actions) == 1 {
			c.Check(first.Actions[0].Kind == "catch", "first kind")
			c.Check(first.Actions[0].TypeInfo == 0x401800,
				"indirect typeinfo resolved to %#x", first.Actions[0].TypeInfo)
		}
		second := index.Edges[1]
		if len(second.Actions) == 1 {
			c.Check(second.Actions[0].Kind == "catch", "second kind")
			c.Check(second.Actions[0].TypeInfo == 0,
				"zero pointer slot should stay a null catch-all, got %#x",
				second.Actions[0].TypeInfo)
		}
	})
}

// buildErrorImage builds an executable image for one LSDA with no PT_LOAD,
// which is enough for the header/action error cases.
func buildErrorImage(order binary.ByteOrder, frames *frameBlob,
	lsda []byte) []byte {
	return frameImage(order, ELFTypeExecutable, frames, testLSDAOffset,
		len(lsda), lsda, nil)
}

// simpleFrames returns a frame blob with one FDE at a given function start.
func simpleFrames(order binary.ByteOrder, start uint64) *frameBlob {
	frames := newFrameBlob(order)
	cie := frames.addCIE(cieSpec{version: 1, augmentation: "zLR",
		augmentationEncodings: map[byte]uint8{
			'L': encPcrel | encSdata4, 'R': encPcrel | encSdata4}})
	frames.addFDE(fdeSpec{cieIndex: cie, functionStart: start,
		functionRange: 0x100, hasLSDA: true, lsdaAddress: testLSDAAddress})
	return frames
}

// TestExceptionErrors checks that corruption is reported as an error with no
// partial result.
func TestExceptionErrors(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		order := binary.LittleEndian
		parseAndRead := func(raw []byte) (*ExceptionIndex, error) {
			file, err := ParseELF64File(raw)
			if err != nil {
				return nil, err
			}
			return ReadExceptionEdges(file)
		}
		baseActions := func() []actionRecord {
			return []actionRecord{{filter: 1, displacement: 0}}
		}
		typeInfo := []uint64{0x401234}

		// A negative type filter is an exception specification, which is
		// reported as unsupported rather than treated as a cleanup.
		lsda := encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit, typeEncoding: encPcrel | encSdata4,
			callEncoding: encULEB128,
			sites: []lsdaSite{{start: 0x10, length: 0x10, landing: 0x20,
				action: 1}},
			actions:  []actionRecord{{filter: -1, displacement: 0}},
			typeInfo: typeInfo,
		})
		idx, err := parseAndRead(buildErrorImage(order,
			simpleFrames(order, 0x401000), lsda))
		c.Check(err != nil, "negative filter should error")
		c.Check(idx == nil, "negative filter must not return a partial index")

		// An action index past the end of the action table.
		lsda = encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit, typeEncoding: encOmit,
			callEncoding: encULEB128,
			sites: []lsdaSite{{start: 0x10, length: 0x10, landing: 0x20,
				action: 200}},
			actions: baseActions(),
		})
		idx, err = parseAndRead(buildErrorImage(order,
			simpleFrames(order, 0x401000), lsda))
		c.Check(err != nil, "out-of-range action index should error")
		c.Check(idx == nil, "out-of-range action must not return a partial index")

		// A type index past the end of the type table.
		lsda = encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit, typeEncoding: encPcrel | encSdata4,
			callEncoding: encULEB128,
			sites: []lsdaSite{{start: 0x10, length: 0x10, landing: 0x20,
				action: 1}},
			actions:  []actionRecord{{filter: 99, displacement: 0}},
			typeInfo: typeInfo,
		})
		idx, err = parseAndRead(buildErrorImage(order,
			simpleFrames(order, 0x401000), lsda))
		c.Check(err != nil, "out-of-range type index should error")
		c.Check(idx == nil, "out-of-range type must not return a partial index")

		// A cyclic action chain (record links back to itself).
		lsda = encodeLSDA(order, testLSDAOffset, lsdaSpec{
			lpStartEncoding: encOmit, typeEncoding: encOmit,
			callEncoding: encULEB128,
			sites: []lsdaSite{{start: 0x10, length: 0x10, landing: 0x20,
				action: 1}},
			actions: []actionRecord{{filter: 0, displacement: -2}},
		})
		idx, err = parseAndRead(buildErrorImage(order,
			simpleFrames(order, 0x401000), lsda))
		c.Check(err != nil, "cyclic action chain should error")
		c.Check(idx == nil, "cycle must not return a partial index")

		// A bad CIE back-pointer: patch the FDE's CIE id to an absurd value.
		frames := simpleFrames(order, 0x401000)
		raw := frameImage(order, ELFTypeExecutable, frames, testLSDAOffset,
			0x20, encodeLSDA(order, testLSDAOffset, lsdaSpec{
				lpStartEncoding: encOmit, typeEncoding: encOmit,
				callEncoding: encULEB128,
			}), nil)
		// The FDE is the second record; its CIE id is 4 bytes into its
		// content, which follows the 4-byte length.
		fdeStart := findFDEContent(raw, frames)
		if fdeStart < 0 {
			c.Check(false, "could not locate FDE for back-pointer test")
		} else {
			order.PutUint32(raw[fdeStart:fdeStart+4], 0x7fffffff)
			idx, err = parseAndRead(raw)
			c.Check(err != nil, "bad CIE back-pointer should error")
			c.Check(idx == nil, "bad back-pointer must not return a partial index")
		}

		// A damaged augmentation length: a CIE whose z-length ULEB claims far
		// more data than the record holds.
		damaged := makeDamagedAugmentationImage(order)
		idx, err = parseAndRead(damaged)
		c.Check(err != nil, "damaged augmentation length should error")
		c.Check(idx == nil, "damaged augmentation must not return a partial index")

		// A LEB128 overflow in the augmentation length.
		overflow := makeOverflowAugmentationImage(order)
		idx, err = parseAndRead(overflow)
		c.Check(err != nil, "LEB128 overflow should error")
		c.Check(idx == nil, "LEB overflow must not return a partial index")
	})
}

// findFDEContent locates the start of the first FDE's content (its CIE-id
// field) within the raw image.
func findFDEContent(raw []byte, frames *frameBlob) int {
	// The first CIE begins at frames.cies[0].offset (already absolute); scan
	// forward for the first record after it, which is the first FDE.
	pos := frames.cies[0].offset
	length := int(binary.LittleEndian.Uint32(raw[pos : pos+4]))
	next := pos + 4 + length
	if next+4 > testFrameOffset+len(frames.data) {
		return -1
	}
	return next + 4
}

// makeDamagedAugmentationImage builds a CIE whose augmentation length does not
// fit in its record.
func makeDamagedAugmentationImage(order binary.ByteOrder) []byte {
	frames := newFrameBlob(order)
	// Hand-build a CIE with a bogus length: version 1, augmentation "zR",
	// z-length ULEB = 0x7f (127) but only a few bytes follow.
	var body []byte
	body = append(body, 0, 0, 0, 0)        // CIE id
	body = append(body, 1)                 // version
	body = append(body, 'z', 'R', 0)       // augmentation
	body = append(body, encodeULEB(1)...)  // code alignment
	body = append(body, encodeSLEB(-8)...) // data alignment
	body = append(body, 16)                // return address register
	body = append(body, 0x7f)              // bogus augmentation length
	body = append(body, 0x1b)              // only one byte of augmentation
	body = append(body, 0, 0)
	frames.data = append(frames.data, make([]byte, 4)...)
	order.PutUint32(frames.data[0:4], uint32(len(body)))
	frames.data = append(frames.data, body...)
	frames.cies = []cieLayout{{offset: testFrameOffset}}
	raw := frameImage(order, ELFTypeExecutable, frames, testLSDAOffset, 0x10,
		make([]byte, 0x10), nil)
	return raw
}

// makeOverflowAugmentationImage builds a CIE whose augmentation length ULEB
// overflows a 64-bit value.
func makeOverflowAugmentationImage(order binary.ByteOrder) []byte {
	frames := newFrameBlob(order)
	var body []byte
	body = append(body, 0, 0, 0, 0)
	body = append(body, 1)
	body = append(body, 'z', 'R', 0)
	body = append(body, encodeULEB(1)...)
	body = append(body, encodeSLEB(-8)...)
	body = append(body, 16)
	// Ten continuation bytes then a terminator: always overflows.
	for i := 0; i < 10; i++ {
		body = append(body, 0x80)
	}
	body = append(body, 0x01)
	body = append(body, 0, 0)
	frames.data = append(frames.data, make([]byte, 4)...)
	order.PutUint32(frames.data[0:4], uint32(len(body)))
	frames.data = append(frames.data, body...)
	frames.cies = []cieLayout{{offset: testFrameOffset}}
	return frameImage(order, ELFTypeExecutable, frames, testLSDAOffset, 0x10,
		make([]byte, 0x10), nil)
}

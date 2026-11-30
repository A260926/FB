package elf_reader

// This file implements recovery of exception edges from the DWARF exception
// tables of an ELF64 file. The public types in this file are described by
// the task's contract; everything else is private to the library. Nothing
// here executes a personality routine, performs stack unwinding, or computes
// call frame addresses.

import (
	"fmt"
	"sort"
)

// ExceptionAction is one action attached to a call site's landing pad. Kind is
// "catch" or "cleanup". A catch action with Filter zero is a catch-all, which
// is represented by a zero TypeInfo. Offset is the absolute original file
// offset of the action record, or zero for an implicit cleanup.
type ExceptionAction struct {
	Kind     string
	Filter   int64
	TypeInfo uint64
	Offset   uint64
}

// ExceptionEdge is a single protected call-site interval recovered from an
// FDE and its LSDA. Start and End are half-open and expressed in the ELF
// file's own address coordinates. LandingPad is zero when the exception
// propagates outward. LSDAOffset, CallSiteOffset, and ActionOffset are
// absolute original file offsets.
type ExceptionEdge struct {
	FunctionStart  uint64
	FunctionEnd    uint64
	Start          uint64
	End            uint64
	LandingPad     uint64
	LSDAOffset     uint64
	CallSiteOffset uint64
	ActionOffset   uint64
	Actions        []ExceptionAction
}

// ExceptionIndex holds all exception edges recovered from a file. It owns all
// of its data; it does not reference the file's raw bytes.
type ExceptionIndex struct {
	Edges []ExceptionEdge
}

// Lookup returns every edge whose protected interval contains pc. When
// returnAddress is true, pc is treated as a call's return address and is
// decremented before matching, so that a return address pointing just past a
// protected interval matches the call inside it. A zero return address is an
// error. The returned edges are copies and remain valid independently of the
// index.
func (idx *ExceptionIndex) Lookup(pc uint64, returnAddress bool) ([]ExceptionEdge,
	error) {
	if idx == nil {
		return nil, fmt.Errorf("nil exception index")
	}
	if returnAddress {
		if pc == 0 {
			return nil, fmt.Errorf("a zero return address does not denote any " +
				"instruction")
		}
		pc--
	}
	var matching []ExceptionEdge
	for i := range idx.Edges {
		edge := &(idx.Edges[i])
		if pc < edge.Start || pc >= edge.End {
			continue
		}
		copied := *edge
		if edge.Actions != nil {
			copied.Actions = append([]ExceptionAction(nil), edge.Actions...)
		}
		matching = append(matching, copied)
	}
	return matching, nil
}

// lsdaHeader holds the decoded header fields of a language-specific data
// area. Offsets are absolute file offsets.
type lsdaHeader struct {
	lpStart            uint64
	hasLPStart         bool
	callSiteEncoding   uint8
	typeTableEncoding  uint8
	typeTableFormat    uint8
	typeTableBase      int
	hasTypeTable       bool
	callSiteTableStart int
	callSiteTableEnd   int
	actionTableStart   int
}

// callSite is one decoded entry of the LSDA call-site table.
type callSite struct {
	start       uint64
	length      uint64
	landing     uint64
	actionIndex uint64
	fileOffset  int
}

// ReadExceptionEdges recovers the exception edges described by the .eh_frame
// and .gcc_except_table sections of the given ELF64 file. The intended target
// is an ELF64 ET_EXEC or ET_DYN file with a section table, in either byte
// order, with DWARF32-length .eh_frame records. Relocatable (ET_REL) files are
// also decoded; relocations are not applied, which matches what the section
// bytes themselves say. Errors are reported in preference to a
// partially-populated index.
func ReadExceptionEdges(f *ELF64File) (*ExceptionIndex, error) {
	if f == nil {
		return nil, fmt.Errorf("nil ELF64 file")
	}
	if f.Header.Type != ELFTypeExecutable && f.Header.Type != ELFTypeShared &&
		f.Header.Type != ELFTypeRelocatable {
		return nil, fmt.Errorf("exception edges are only supported for "+
			"ET_EXEC and ET_DYN files, not %s", f.Header.Type)
	}
	if len(f.Sections) == 0 {
		return nil, fmt.Errorf("exception edges require a section table")
	}
	reader, e := newEHFrameReader(f)
	if e != nil {
		return nil, e
	}

	index := &ExceptionIndex{}

	frameIndex, haveFrames := reader.findSectionByName(".eh_frame")
	if !haveFrames {
		return index, nil
	}
	fdes, e := reader.parseEHFrame(frameIndex)
	if e != nil {
		return nil, fmt.Errorf("failed parsing .eh_frame: %s", e)
	}
	if len(fdes) == 0 {
		return index, nil
	}

	for i := range fdes {
		fde := &(fdes[i])
		if !fde.hasLSDA {
			continue
		}
		lsdaOffset, e := reader.fileOffsetForAddress(fde.lsdaAddress)
		if e != nil {
			return nil, fmt.Errorf("bad LSDA address for function 0x%x: %s",
				fde.functionStart, e)
		}
		_, regionEnd, e := reader.exceptionRegion(lsdaOffset)
		if e != nil {
			return nil, e
		}
		edges, e := reader.parseLSDA(fde, lsdaOffset, regionEnd)
		if e != nil {
			return nil, fmt.Errorf("invalid LSDA at file offset 0x%x: %s",
				lsdaOffset, e)
		}
		index.Edges = append(index.Edges, edges...)
	}
	return index, nil
}

// parseLSDA decodes one LSDA belonging to the given FDE and returns its
// exception edges in call-site order.
func (r *ehFrameReader) parseLSDA(fde *ehFDE, lsdaOffset,
	regionEnd int) ([]ExceptionEdge, error) {
	header, e := r.parseLSDAHeader(lsdaOffset, regionEnd)
	if e != nil {
		return nil, e
	}

	lpStart := fde.functionStart
	if header.hasLPStart {
		lpStart = header.lpStart
	}

	sites, e := r.parseCallSites(header, regionEnd)
	if e != nil {
		return nil, e
	}

	edges := make([]ExceptionEdge, 0, len(sites))
	for i := range sites {
		site := &(sites[i])
		start := fde.functionStart + site.start
		if start < fde.functionStart {
			return nil, fmt.Errorf("call-site start overflows")
		}
		end := start + site.length
		if end < start {
			return nil, fmt.Errorf("call-site end overflows")
		}
		if start < fde.functionStart || start > fde.functionEnd ||
			end > fde.functionEnd {
			return nil, fmt.Errorf("call-site interval [0x%x, 0x%x) is not "+
				"within the function range [0x%x, 0x%x)", start, end,
				fde.functionStart, fde.functionEnd)
		}

		edge := ExceptionEdge{
			FunctionStart:  fde.functionStart,
			FunctionEnd:    fde.functionEnd,
			Start:          start,
			End:            end,
			LSDAOffset:     uint64(lsdaOffset),
			CallSiteOffset: uint64(site.fileOffset),
		}
		if site.landing != 0 {
			landing := lpStart + site.landing
			if landing < lpStart {
				return nil, fmt.Errorf("landing pad address overflows")
			}
			edge.LandingPad = landing
			if site.actionIndex == 0 {
				// A landing pad with a zero action index is an implicit
				// cleanup with no action record.
				edge.Actions = []ExceptionAction{{
					Kind:   "cleanup",
					Filter: 0,
				}}
			} else {
				actions, actionOffset, e := r.parseActionChain(header,
					site.actionIndex, lsdaOffset, regionEnd)
				if e != nil {
					return nil, e
				}
				edge.Actions = actions
				edge.ActionOffset = uint64(actionOffset)
			}
		}
		edges = append(edges, edge)
	}

	if e = validateCallSiteIntervals(edges); e != nil {
		return nil, e
	}
	return edges, nil
}

// validateCallSiteIntervals ensures that a single function's protected
// intervals do not overlap one another. Empty intervals contain no
// instructions and cannot overlap anything.
func validateCallSiteIntervals(edges []ExceptionEdge) error {
	type interval struct {
		start, end uint64
	}
	intervals := make([]interval, 0, len(edges))
	for i := range edges {
		if edges[i].Start == edges[i].End {
			continue
		}
		intervals = append(intervals, interval{edges[i].Start, edges[i].End})
	}
	sort.SliceStable(intervals, func(i, j int) bool {
		if intervals[i].start != intervals[j].start {
			return intervals[i].start < intervals[j].start
		}
		return intervals[i].end < intervals[j].end
	})
	for i := 1; i < len(intervals); i++ {
		if intervals[i].start < intervals[i-1].end {
			return fmt.Errorf("call-site intervals [0x%x, 0x%x) and "+
				"[0x%x, 0x%x) overlap", intervals[i-1].start,
				intervals[i-1].end, intervals[i].start, intervals[i].end)
		}
	}
	return nil
}

// parseLSDAHeader decodes the LSDA header starting at lsdaOffset. Only the
// end of the containing region is needed to bound the header.
func (r *ehFrameReader) parseLSDAHeader(lsdaOffset, regionEnd int) (*lsdaHeader,
	error) {
	pos := lsdaOffset
	header := &lsdaHeader{}

	lpEncoding, e := r.byteAt(pos, regionEnd)
	if e != nil {
		return nil, fmt.Errorf("truncated LSDA header: %s", e)
	}
	pos++
	if lpEncoding != dwEHPEOmit {
		raw, size, e := r.readFormatValue(pos, regionEnd,
			lpEncoding&dwEHPEFormat)
		if e != nil {
			return nil, fmt.Errorf("bad LPStart encoding: %s", e)
		}
		value, e := r.applyPointer(raw, lpEncoding, pos)
		if e != nil {
			return nil, e
		}
		header.lpStart = value
		header.hasLPStart = true
		pos += size
	}

	typeEncoding, e := r.byteAt(pos, regionEnd)
	if e != nil {
		return nil, fmt.Errorf("truncated LSDA header: %s", e)
	}
	pos++
	header.typeTableEncoding = typeEncoding
	if typeEncoding != dwEHPEOmit {
		offset, size, e := r.uleb(pos, regionEnd)
		if e != nil {
			return nil, fmt.Errorf("bad type-table offset: %s", e)
		}
		pos += size
		if offset > uint64(regionEnd-pos) {
			return nil, fmt.Errorf("type-table base offset 0x%x exceeds "+
				"the LSDA region", offset)
		}
		header.typeTableBase = pos + int(offset)
		header.hasTypeTable = true
		header.typeTableFormat = typeEncoding & dwEHPEFormat
		if _, fixed := fixedFormatSize(header.typeTableFormat); !fixed {
			return nil, fmt.Errorf("type table encoding 0x%x is not a "+
				"fixed-width encoding", typeEncoding)
		}
	}

	callEncoding, e := r.byteAt(pos, regionEnd)
	if e != nil {
		return nil, fmt.Errorf("truncated LSDA header: %s", e)
	}
	pos++
	header.callSiteEncoding = callEncoding
	if callEncoding != dwEHPEOmit {
		format := callEncoding & dwEHPEFormat
		switch format {
		case dwEHPEAbsptr, dwEHPEULEB128, dwEHPEUdata2, dwEHPEUdata4,
			dwEHPEUdata8, dwEHPESLEB128, dwEHPESdata2, dwEHPESdata4,
			dwEHPESdata8:
		default:
			return nil, fmt.Errorf("unsupported call-site encoding 0x%x",
				callEncoding)
		}
		length, size, e := r.uleb(pos, regionEnd)
		if e != nil {
			return nil, fmt.Errorf("bad call-site table length: %s", e)
		}
		pos += size
		if length > uint64(regionEnd-pos) {
			return nil, fmt.Errorf("call-site table length 0x%x exceeds "+
				"the LSDA region", length)
		}
		header.callSiteTableStart = pos
		header.callSiteTableEnd = pos + int(length)
		header.actionTableStart = header.callSiteTableEnd
	} else {
		header.callSiteTableStart = pos
		header.callSiteTableEnd = pos
		header.actionTableStart = pos
	}
	return header, nil
}

// parseCallSites decodes every entry of the call-site table. The action index
// is always an unsigned LEB128 value regardless of the call-site encoding.
func (r *ehFrameReader) parseCallSites(header *lsdaHeader,
	regionEnd int) ([]callSite, error) {
	format := header.callSiteEncoding & dwEHPEFormat
	var sites []callSite
	pos := header.callSiteTableStart
	for pos < header.callSiteTableEnd {
		entryOffset := pos
		rawStart, size, e := r.readFormatValue(pos, header.callSiteTableEnd,
			format)
		if e != nil {
			return nil, fmt.Errorf("bad call-site start: %s", e)
		}
		if isSignedFormat(format) && int64(rawStart) < 0 {
			return nil, fmt.Errorf("negative call-site start")
		}
		pos += size

		rawLength, size, e := r.readFormatValue(pos, header.callSiteTableEnd,
			format)
		if e != nil {
			return nil, fmt.Errorf("bad call-site length: %s", e)
		}
		if isSignedFormat(format) && int64(rawLength) < 0 {
			return nil, fmt.Errorf("negative call-site length")
		}
		pos += size

		rawLanding, size, e := r.readFormatValue(pos, header.callSiteTableEnd,
			format)
		if e != nil {
			return nil, fmt.Errorf("bad landing pad offset: %s", e)
		}
		if isSignedFormat(format) && int64(rawLanding) < 0 {
			return nil, fmt.Errorf("negative landing pad offset")
		}
		pos += size

		actionIndex, size, e := r.uleb(pos, header.callSiteTableEnd)
		if e != nil {
			return nil, fmt.Errorf("bad action index: %s", e)
		}
		pos += size

		sites = append(sites, callSite{
			start:       rawStart,
			length:      rawLength,
			landing:     rawLanding,
			actionIndex: actionIndex,
			fileOffset:  entryOffset,
		})
	}
	if pos != header.callSiteTableEnd {
		return nil, fmt.Errorf("call-site table length does not match its " +
			"entries")
	}
	return sites, nil
}

// parseActionChain follows the action chain starting at the one-based action
// index. It returns the actions in chain order along with the absolute file
// offset of the first action record. Shared tails and backward jumps to
// records not yet visited by this chain are permitted; revisiting a record
// within the same chain is a cycle and is reported as an error.
func (r *ehFrameReader) parseActionChain(header *lsdaHeader, index uint64,
	lsdaStart, regionEnd int) ([]ExceptionAction, int, error) {
	if index == 0 {
		return nil, 0, fmt.Errorf("zero action index has no action record")
	}
	limit := regionEnd
	if header.hasTypeTable && header.typeTableBase < limit {
		limit = header.typeTableBase
	}
	if header.actionTableStart < 0 || header.actionTableStart > limit {
		return nil, 0, fmt.Errorf("action table is outside the LSDA")
	}
	available := limit - header.actionTableStart
	if index-1 > uint64(available) {
		return nil, 0, fmt.Errorf("action index %d is outside the LSDA", index)
	}

	pos := header.actionTableStart + int(index-1)
	firstOffset := pos
	visited := make(map[int]bool)
	var actions []ExceptionAction
	for {
		if pos < header.actionTableStart || pos < lsdaStart || pos >= limit {
			return nil, 0, fmt.Errorf("action record at file offset 0x%x is "+
				"outside the action table", pos)
		}
		if visited[pos] {
			return nil, 0, fmt.Errorf("cyclic action chain at file offset "+
				"0x%x", pos)
		}
		visited[pos] = true

		recordOffset := pos
		filter, size, e := r.sleb(pos, limit)
		if e != nil {
			return nil, 0, fmt.Errorf("bad action type filter: %s", e)
		}
		pos += size
		displacementPos := pos
		displacement, size, e := r.sleb(pos, limit)
		if e != nil {
			return nil, 0, fmt.Errorf("bad action displacement: %s", e)
		}
		pos += size

		action := ExceptionAction{Offset: uint64(recordOffset), Filter: filter}
		switch {
		case filter > 0:
			typeInfo, e := r.resolveTypeInfo(header, filter, lsdaStart,
				regionEnd)
			if e != nil {
				return nil, 0, e
			}
			action.Kind = "catch"
			action.TypeInfo = typeInfo
		case filter < 0:
			return nil, 0, fmt.Errorf("negative type filter %d denotes an "+
				"exception specification, which is not supported", filter)
		default:
			action.Kind = "cleanup"
		}
		actions = append(actions, action)

		if displacement == 0 {
			break
		}
		next64 := int64(displacementPos) + displacement
		if next64 < 0 || next64 > int64(regionEnd) {
			return nil, 0, fmt.Errorf("action displacement overflows the " +
				"LSDA region")
		}
		pos = int(next64)
	}
	return actions, firstOffset, nil
}

// resolveTypeInfo indexes the type table backwards from its end using the
// fixed entry width and returns the resolved typeinfo address. A zero encoded
// value stays a null pointer (a catch-all) and is not adjusted by the pcrel
// base.
func (r *ehFrameReader) resolveTypeInfo(header *lsdaHeader, filter int64,
	lsdaStart, regionEnd int) (uint64, error) {
	if !header.hasTypeTable {
		return 0, fmt.Errorf("type filter %d refers to an absent type table",
			filter)
	}
	width, fixed := fixedFormatSize(header.typeTableFormat)
	if !fixed {
		return 0, fmt.Errorf("type table encoding is not fixed-width")
	}
	// The type-table base the header points at is the end of the table. The
	// entries grow backwards from there, so index 1 is the last entry.
	available := header.typeTableBase - lsdaStart
	if available < width || filter > int64(available/width) {
		return 0, fmt.Errorf("type index %d is outside the type table",
			filter)
	}
	entryPos := header.typeTableBase - int(filter)*width
	if entryPos < lsdaStart || entryPos+width > regionEnd {
		return 0, fmt.Errorf("type index %d is outside the type table", filter)
	}
	raw, _, e := r.readFormatValue(entryPos, regionEnd, header.typeTableFormat)
	if e != nil {
		return 0, fmt.Errorf("bad type table entry: %s", e)
	}
	if raw == 0 {
		return 0, nil
	}
	return r.applyPointer(raw, header.typeTableEncoding, entryPos)
}

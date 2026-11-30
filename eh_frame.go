package elf_reader

// This file implements parsing of the DWARF exception-handling tables that
// live in the .eh_frame section of an ELF64 file. Only the pieces needed to
// recover exception edges are implemented: CIE/FDE record framing, the
// augmentation strings, and DWARF pointer encodings. Call frame instructions
// are deliberately skipped by record length; we do not compute CFA or
// return-address rules, and nothing here executes a personality routine or
// unwinds a stack.

import (
	"encoding/binary"
	"fmt"
)

// DWARF exception-handling pointer encoding constants, as defined by the
// "Exception Frames" and "LSDA" parts of the Itanium C++ ABI.
const (
	dwEHPEAbsptr   = 0x00
	dwEHPEULEB128  = 0x01
	dwEHPEUdata2   = 0x02
	dwEHPEUdata4   = 0x03
	dwEHPEUdata8   = 0x04
	dwEHPESLEB128  = 0x09
	dwEHPESdata2   = 0x0a
	dwEHPESdata4   = 0x0b
	dwEHPESdata8   = 0x0c
	dwEHPEOmit     = 0xff
	dwEHPEFormat   = 0x0f
	dwEHPEAppMask  = 0x70
	dwEHPEAbsApp   = 0x00
	dwEHPEPCRelApp = 0x10
	dwEHPEIndirect = 0x80
)

// ehCIE holds the portions of a Common Information Entry that affect how its
// associated FDEs are decoded. The call frame instructions themselves are
// intentionally not modeled.
type ehCIE struct {
	version      uint8
	augmentation string
	hasZ         bool
	fdeEncoding  uint8
	lsdaEncoding uint8
}

// ehFDE holds the decoded location and range of a Function Description Entry
// plus the (optional) address of its language-specific data area.
type ehFDE struct {
	functionStart uint64
	functionEnd   uint64
	lsdaAddress   uint64
	hasLSDA       bool
}

// ehFrameReader provides bounds-checked access to the raw bytes of an ELF64
// file. All positions passed to it are absolute offsets into ELF64File.Raw.
type ehFrameReader struct {
	file  *ELF64File
	raw   []byte
	order binary.ByteOrder
}

func newEHFrameReader(f *ELF64File) (*ehFrameReader, error) {
	if f == nil {
		return nil, fmt.Errorf("nil ELF64 file")
	}
	if f.Endianness == nil {
		return nil, fmt.Errorf("ELF64 file has no byte order")
	}
	return &ehFrameReader{file: f, raw: f.Raw, order: f.Endianness}, nil
}

// addOverflows reports whether a+b cannot be represented as a uint64.
func addOverflows(a, b uint64) bool {
	return a > ^uint64(0)-b
}

// isSignedFormat reports whether the fixed-width format sign-extends.
func isSignedFormat(format uint8) bool {
	switch format {
	case dwEHPESLEB128, dwEHPESdata2, dwEHPESdata4, dwEHPESdata8:
		return true
	}
	return false
}

// fixedFormatSize returns the number of bytes occupied by a fixed-width
// encoding format. The second return value is false for variable-width
// formats (and for unknown formats).
func fixedFormatSize(format uint8) (int, bool) {
	switch format {
	case dwEHPEAbsptr:
		return 8, true
	case dwEHPEUdata2, dwEHPESdata2:
		return 2, true
	case dwEHPEUdata4, dwEHPESdata4:
		return 4, true
	case dwEHPEUdata8, dwEHPESdata8:
		return 8, true
	}
	return 0, false
}

// unsignedFormat maps a signed fixed-width or LEB format to its unsigned
// counterpart, for fields that are lengths rather than addresses.
func unsignedFormat(format uint8) uint8 {
	switch format {
	case dwEHPESLEB128:
		return dwEHPEULEB128
	case dwEHPESdata2:
		return dwEHPEUdata2
	case dwEHPESdata4:
		return dwEHPEUdata4
	case dwEHPESdata8:
		return dwEHPEUdata8
	}
	return format
}

func signExtend(v uint64, bits int) uint64 {
	if bits >= 64 {
		return v
	}
	shift := uint(64 - bits)
	return uint64(int64(v<<shift) >> shift)
}

// byteAt returns one byte at pos, requiring pos < end.
func (r *ehFrameReader) byteAt(pos, end int) (uint8, error) {
	if pos < 0 || end < pos || end > len(r.raw) || pos >= end {
		return 0, fmt.Errorf("read at file offset 0x%x is outside the "+
			"available exception data", pos)
	}
	return r.raw[pos], nil
}

// uintAt reads a big- or little-endian unsigned integer of the given size.
func (r *ehFrameReader) uintAt(pos, size, end int) (uint64, error) {
	if pos < 0 || end < pos || end > len(r.raw) || size < 1 || size > end-pos {
		return 0, fmt.Errorf("read of %d bytes at file offset 0x%x is "+
			"outside the available exception data", size, pos)
	}
	data := r.raw[pos : pos+size]
	switch size {
	case 1:
		return uint64(data[0]), nil
	case 2:
		return uint64(r.order.Uint16(data)), nil
	case 4:
		return uint64(r.order.Uint32(data)), nil
	case 8:
		return r.order.Uint64(data), nil
	}
	return 0, fmt.Errorf("unsupported integer size %d", size)
}

// uleb reads an unsigned LEB128 value, reporting overflow rather than
// silently truncating it.
func (r *ehFrameReader) uleb(pos, end int) (uint64, int, error) {
	start := pos
	var result uint64
	var shift uint
	for i := 0; ; i++ {
		if pos < 0 || end < pos || end > len(r.raw) || pos >= end {
			return 0, 0, fmt.Errorf("truncated ULEB128 value at file "+
				"offset 0x%x", start)
		}
		b := r.raw[pos]
		pos++
		if i > 9 || (i == 9 && b > 1) {
			return 0, 0, fmt.Errorf("ULEB128 overflow at file offset 0x%x",
				start)
		}
		result |= uint64(b&0x7f) << shift
		if b&0x80 == 0 {
			return result, pos - start, nil
		}
		shift += 7
	}
}

// sleb reads a signed LEB128 value, reporting overflow.
func (r *ehFrameReader) sleb(pos, end int) (int64, int, error) {
	start := pos
	var result uint64
	var shift uint
	for i := 0; ; i++ {
		if pos < 0 || end < pos || end > len(r.raw) || pos >= end {
			return 0, 0, fmt.Errorf("truncated SLEB128 value at file "+
				"offset 0x%x", start)
		}
		b := r.raw[pos]
		pos++
		// At the tenth byte only the low bit can fit in 64 bits; allow
		// 0x00..0x01 and 0x7e..0x7f, whose upper bits are just sign
		// extension.
		if i > 9 {
			return 0, 0, fmt.Errorf("SLEB128 overflow at file offset 0x%x",
				start)
		}
		if i == 9 && b&0x7f != 0 && b&0x7f != 0x7f {
			return 0, 0, fmt.Errorf("SLEB128 overflow at file offset 0x%x",
				start)
		}
		result |= uint64(b&0x7f) << shift
		shift += 7
		if b&0x80 == 0 {
			if shift < 64 && b&0x40 != 0 {
				result |= ^uint64(0) << shift
			}
			return int64(result), pos - start, nil
		}
	}
}

// readFormatValue reads a value using only the format (size and signedness)
// bits of a DWARF pointer encoding. Sign-extended values are returned in their
// two's-complement uint64 representation.
func (r *ehFrameReader) readFormatValue(pos, end int, format uint8) (uint64,
	int, error) {
	if size, fixed := fixedFormatSize(format); fixed {
		value, e := r.uintAt(pos, size, end)
		if e != nil {
			return 0, 0, e
		}
		if isSignedFormat(format) {
			value = signExtend(value, size*8)
		}
		return value, size, nil
	}
	switch format {
	case dwEHPEULEB128:
		return r.uleb(pos, end)
	case dwEHPESLEB128:
		value, count, e := r.sleb(pos, end)
		return uint64(value), count, e
	}
	return 0, 0, fmt.Errorf("unsupported pointer encoding format 0x%x",
		format)
}

// applyPointer applies the application and indirect bits of encoding to a raw
// value previously read at file offset pos. pcrel values are based at the
// address, in ELF coordinates, of the encoded field itself.
func (r *ehFrameReader) applyPointer(raw uint64, encoding uint8, pos int) (uint64,
	error) {
	application := encoding & dwEHPEAppMask
	var value uint64
	switch application {
	case dwEHPEAbsApp:
		value = raw
	case dwEHPEPCRelApp:
		value = r.addressAt(pos) + raw
	default:
		return 0, fmt.Errorf("unsupported pointer application 0x%x",
			application)
	}
	if encoding&dwEHPEIndirect != 0 {
		if value == 0 {
			return 0, nil
		}
		return r.readPointerAtAddress(value)
	}
	return value, nil
}

// addressAt converts an absolute file offset into an address in the ELF
// file's own coordinate system. It prefers allocated sections, then any
// section, then loadable segments, and finally falls back to the file offset
// itself.
func (r *ehFrameReader) addressAt(pos int) uint64 {
	filePos := uint64(pos)
	find := func(allocatedOnly bool) (uint64, bool) {
		for i := range r.file.Sections {
			s := &r.file.Sections[i]
			if s.Size == 0 || s.Type == UninitializedSection {
				continue
			}
			if allocatedOnly && !s.Flags.Allocated() {
				continue
			}
			if filePos >= s.FileOffset && filePos < s.FileOffset+s.Size {
				return s.VirtualAddress + (filePos - s.FileOffset), true
			}
		}
		return 0, false
	}
	if value, ok := find(true); ok {
		return value
	}
	if value, ok := find(false); ok {
		return value
	}
	for i := range r.file.Segments {
		s := &r.file.Segments[i]
		if s.Type != LoadableSegment || s.FileSize == 0 {
			continue
		}
		if filePos >= s.FileOffset && filePos < s.FileOffset+s.FileSize {
			return s.VirtualAddress + (filePos - s.FileOffset)
		}
	}
	return filePos
}

// fileOffsetForAddress converts an address in ELF coordinates into an
// absolute file offset. Addresses that fall into uninitialized sections, the
// zero-filled tail of a loadable segment, or nowhere at all are errors; such
// places must not be treated as containing data.
func (r *ehFrameReader) fileOffsetForAddress(addr uint64) (int, error) {
	var matches []uint64
	consider := func(offset uint64) {
		for _, existing := range matches {
			if existing == offset {
				return
			}
		}
		matches = append(matches, offset)
	}
	scanSections := func(allocatedOnly bool) bool {
		found := false
		for i := range r.file.Sections {
			s := &r.file.Sections[i]
			if s.Size == 0 {
				continue
			}
			if allocatedOnly && !s.Flags.Allocated() {
				continue
			}
			if addr < s.VirtualAddress || addr >= s.VirtualAddress+s.Size {
				continue
			}
			offset := s.FileOffset + (addr - s.VirtualAddress)
			if s.Type == UninitializedSection {
				return false
			}
			if offset >= uint64(len(r.raw)) {
				continue
			}
			consider(offset)
			found = true
		}
		return found
	}
	if scanSections(true) {
		if len(matches) > 1 {
			return 0, fmt.Errorf("conflicting mappings for address 0x%x",
				addr)
		}
		return int(matches[0]), nil
	}
	if scanSections(false) {
		if len(matches) > 1 {
			return 0, fmt.Errorf("conflicting mappings for address 0x%x",
				addr)
		}
		return int(matches[0]), nil
	}
	zeroFill := false
	for i := range r.file.Segments {
		s := &r.file.Segments[i]
		if s.Type != LoadableSegment || s.FileSize == 0 {
			continue
		}
		fileEnd := s.VirtualAddress + s.FileSize
		if addr >= s.VirtualAddress && addr < fileEnd {
			consider(s.FileOffset + (addr - s.VirtualAddress))
			continue
		}
		memoryEnd := s.VirtualAddress + s.MemorySize
		if addr >= fileEnd && addr < memoryEnd {
			zeroFill = true
		}
	}
	if len(matches) > 1 {
		return 0, fmt.Errorf("conflicting mappings for address 0x%x", addr)
	}
	if len(matches) == 1 {
		offset := matches[0]
		if offset >= uint64(len(r.raw)) {
			return 0, fmt.Errorf("address 0x%x maps past the end of the "+
				"file", addr)
		}
		return int(offset), nil
	}
	if zeroFill {
		return 0, fmt.Errorf("address 0x%x is in zero-filled memory with no "+
			"file contents", addr)
	}
	return 0, fmt.Errorf("address 0x%x is not backed by file contents", addr)
}

// readPointerAtAddress reads a single ELF64 pointer stored at an address that
// must be backed by the file contents of a PT_LOAD segment. The zero-filled
// tail of a segment, address holes, and PT_LOAD segments that disagree about
// what file offset an address has are all errors.
func (r *ehFrameReader) readPointerAtAddress(addr uint64) (uint64, error) {
	var offsets []uint64
	zeroFill := false
	consider := func(offset uint64) {
		for _, existing := range offsets {
			if existing == offset {
				return
			}
		}
		offsets = append(offsets, offset)
	}
	for i := range r.file.Segments {
		s := &r.file.Segments[i]
		if s.Type != LoadableSegment || s.FileSize == 0 {
			continue
		}
		fileEnd := s.VirtualAddress + s.FileSize
		if addr >= s.VirtualAddress && addr < fileEnd {
			consider(s.FileOffset + (addr - s.VirtualAddress))
			continue
		}
		memoryEnd := s.VirtualAddress + s.MemorySize
		if addr >= fileEnd && addr < memoryEnd {
			zeroFill = true
		}
	}
	if len(offsets) > 1 {
		return 0, fmt.Errorf("conflicting PT_LOAD mappings for address 0x%x",
			addr)
	}
	if len(offsets) == 0 {
		if zeroFill {
			return 0, fmt.Errorf("indirect pointer target 0x%x is in "+
				"zero-filled memory", addr)
		}
		return 0, fmt.Errorf("indirect pointer target 0x%x is not backed by "+
			"a PT_LOAD segment", addr)
	}
	offset := offsets[0]
	if offset > uint64(len(r.raw)) || uint64(len(r.raw))-offset < 8 {
		return 0, fmt.Errorf("indirect pointer target 0x%x lies outside the "+
			"file", addr)
	}
	return r.order.Uint64(r.raw[offset : offset+8]), nil
}

// findSectionByName returns the index of the first section with the given
// name.
func (r *ehFrameReader) findSectionByName(name string) (int, bool) {
	for i := 1; i < len(r.file.Sections); i++ {
		sectionName, e := r.file.GetSectionName(uint16(i))
		if e != nil {
			continue
		}
		if sectionName == name {
			return i, true
		}
	}
	return 0, false
}

// parseCIE parses the CIE whose identifier field starts at contentStart and
// whose record content ends at contentEnd.
func (r *ehFrameReader) parseCIE(contentStart, contentEnd int) (*ehCIE,
	error) {
	pos := contentStart + 4
	version, e := r.byteAt(pos, contentEnd)
	if e != nil {
		return nil, e
	}
	pos++
	if version != 1 && version != 3 {
		return nil, fmt.Errorf("unsupported CIE version %d", version)
	}

	augStart := pos
	for {
		if pos >= contentEnd || pos >= len(r.raw) {
			return nil, fmt.Errorf("unterminated CIE augmentation string")
		}
		c := r.raw[pos]
		pos++
		if c == 0 {
			break
		}
	}
	augmentation := string(r.raw[augStart : pos-1])

	// Code alignment factor.
	if _, _, e = r.uleb(pos, contentEnd); e != nil {
		return nil, e
	}
	_, codeSize, e := r.uleb(pos, contentEnd)
	if e != nil {
		return nil, e
	}
	pos += codeSize
	// Data alignment factor (signed).
	_, dataSize, e := r.sleb(pos, contentEnd)
	if e != nil {
		return nil, e
	}
	pos += dataSize
	// Return address register: one byte in version 1, ULEB128 in version 3.
	if version == 1 {
		if _, e = r.byteAt(pos, contentEnd); e != nil {
			return nil, e
		}
		pos++
	} else {
		_, raSize, e := r.uleb(pos, contentEnd)
		if e != nil {
			return nil, e
		}
		pos += raSize
	}

	cie := &ehCIE{
		version:      version,
		augmentation: augmentation,
		fdeEncoding:  dwEHPEAbsptr,
		lsdaEncoding: dwEHPEOmit,
	}
	if len(augmentation) == 0 {
		return cie, nil
	}
	if augmentation[0] != 'z' {
		return nil, fmt.Errorf("unsupported CIE augmentation %q",
			augmentation)
	}
	cie.hasZ = true
	augLen, augLenSize, e := r.uleb(pos, contentEnd)
	if e != nil {
		return nil, e
	}
	pos += augLenSize
	if augLen > uint64(contentEnd-pos) {
		return nil, fmt.Errorf("CIE augmentation length 0x%x exceeds the "+
			"record", augLen)
	}
	augEnd := pos + int(augLen)
	for i := 1; i < len(augmentation); i++ {
		switch augmentation[i] {
		case 'P':
			encoding, e := r.byteAt(pos, augEnd)
			if e != nil {
				return nil, e
			}
			pos++
			if encoding != dwEHPEOmit {
				_, size, e := r.readFormatValue(pos, augEnd,
					encoding&dwEHPEFormat)
				if e != nil {
					return nil, fmt.Errorf("bad personality pointer "+
						"encoding: %s", e)
				}
				pos += size
			}
		case 'L':
			encoding, e := r.byteAt(pos, augEnd)
			if e != nil {
				return nil, e
			}
			pos++
			cie.lsdaEncoding = encoding
		case 'R':
			encoding, e := r.byteAt(pos, augEnd)
			if e != nil {
				return nil, e
			}
			pos++
			cie.fdeEncoding = encoding
		default:
			return nil, fmt.Errorf("unsupported CIE augmentation character "+
				"%q", augmentation[i])
		}
	}
	if pos != augEnd {
		return nil, fmt.Errorf("CIE augmentation data length does not match " +
			"its augmentation string")
	}
	return cie, nil
}

// parseFDE parses the FDE whose identifier field starts at contentStart. The
// CIE back-pointer is interpreted as an offset from that identifier field, as
// required for .eh_frame.
func (r *ehFrameReader) parseFDE(contentStart, contentEnd int,
	cies map[int]*ehCIE) (*ehFDE, error) {
	idField := contentStart
	pointer, e := r.uintAt(idField, 4, contentEnd)
	if e != nil {
		return nil, e
	}
	if pointer > uint64(idField) {
		return nil, fmt.Errorf("CIE back-pointer 0x%x points before the "+
			"start of the file", pointer)
	}
	cieStart := idField - int(pointer)
	cie, ok := cies[cieStart]
	if !ok {
		return nil, fmt.Errorf("CIE back-pointer does not refer to a CIE "+
			"record (target file offset 0x%x)", cieStart)
	}
	if cie.fdeEncoding == dwEHPEOmit {
		return nil, fmt.Errorf("FDE pointer encoding is omitted")
	}

	pos := contentStart + 4
	initPos := pos
	rawStart, initSize, e := r.readFormatValue(pos, contentEnd,
		cie.fdeEncoding&dwEHPEFormat)
	if e != nil {
		return nil, e
	}
	pos += initSize
	functionStart, e := r.applyPointer(rawStart, cie.fdeEncoding, initPos)
	if e != nil {
		return nil, e
	}

	// The range is a length, not an address: only the encoding's format bits
	// apply (never its pcrel base), and no sign extension is wanted.
	rangeFormat := cie.fdeEncoding & dwEHPEFormat
	if isSignedFormat(rangeFormat) {
		rangeFormat = unsignedFormat(rangeFormat)
	}
	rangeValue, rangeSize, e := r.readFormatValue(pos, contentEnd, rangeFormat)
	if e != nil {
		return nil, e
	}
	pos += rangeSize
	functionEnd := functionStart + rangeValue
	if functionEnd < functionStart {
		return nil, fmt.Errorf("FDE address range overflows")
	}

	fde := &ehFDE{functionStart: functionStart, functionEnd: functionEnd}
	if cie.hasZ {
		augLen, augSize, e := r.uleb(pos, contentEnd)
		if e != nil {
			return nil, e
		}
		pos += augSize
		if augLen > uint64(contentEnd-pos) {
			return nil, fmt.Errorf("FDE augmentation length 0x%x exceeds "+
				"the record", augLen)
		}
		augEnd := pos + int(augLen)
		if cie.lsdaEncoding != dwEHPEOmit && augLen > 0 {
			lsdaPos := pos
			rawLSDA, lsdaSize, e := r.readFormatValue(lsdaPos, augEnd,
				cie.lsdaEncoding&dwEHPEFormat)
			if e != nil {
				return nil, fmt.Errorf("bad LSDA pointer: %s", e)
			}
			pos += lsdaSize
			// A zero encoded value denotes the absence of an LSDA; it is
			// never adjusted by the pcrel base.
			if rawLSDA != 0 {
				address, e := r.applyPointer(rawLSDA, cie.lsdaEncoding,
					lsdaPos)
				if e != nil {
					return nil, e
				}
				fde.hasLSDA = true
				fde.lsdaAddress = address
			}
		}
		pos = augEnd
	}
	// Call frame instructions are skipped entirely.
	_ = pos
	return fde, nil
}

// parseEHFrame scans the .eh_frame section, parses every CIE, then decodes
// every FDE in physical order. Multiple FDEs may share a CIE and the records
// need not be ordered by function address.
func (r *ehFrameReader) parseEHFrame(sectionIndex int) ([]ehFDE, error) {
	header := &r.file.Sections[sectionIndex]
	if header.Type == UninitializedSection {
		return nil, fmt.Errorf("the .eh_frame section has no file contents")
	}
	start := header.FileOffset
	if start > uint64(len(r.raw)) || header.Size > uint64(len(r.raw))-start {
		return nil, fmt.Errorf("the .eh_frame section extends past the end " +
			"of the file")
	}
	sectionStart := int(start)
	sectionEnd := int(start + header.Size)

	type recordInfo struct {
		start        int
		contentStart int
		contentEnd   int
		isCIE        bool
	}
	var records []recordInfo
	pos := sectionStart
	for pos < sectionEnd {
		if sectionEnd-pos < 4 {
			for i := pos; i < sectionEnd; i++ {
				if r.raw[i] != 0 {
					return nil, fmt.Errorf("truncated .eh_frame record at "+
						"file offset 0x%x", pos)
				}
			}
			break
		}
		length := r.order.Uint32(r.raw[pos : pos+4])
		if length == 0 {
			// A zero length marks the end of the records; anything after it
			// is padding.
			break
		}
		if length == 0xffffffff {
			return nil, fmt.Errorf("DWARF64 .eh_frame records are not " +
				"supported")
		}
		if length < 4 {
			return nil, fmt.Errorf("invalid .eh_frame record length %d at "+
				"file offset 0x%x", length, pos)
		}
		contentStart := pos + 4
		contentEnd := contentStart + int(length)
		if contentEnd < contentStart || contentEnd > sectionEnd {
			return nil, fmt.Errorf(".eh_frame record at file offset 0x%x "+
				"extends past the section", pos)
		}
		identifier := r.order.Uint32(r.raw[contentStart : contentStart+4])
		records = append(records, recordInfo{
			start:        pos,
			contentStart: contentStart,
			contentEnd:   contentEnd,
			isCIE:        identifier == 0,
		})
		pos = contentEnd
	}

	cies := make(map[int]*ehCIE)
	for _, record := range records {
		if !record.isCIE {
			continue
		}
		cie, e := r.parseCIE(record.contentStart, record.contentEnd)
		if e != nil {
			return nil, fmt.Errorf("invalid CIE at file offset 0x%x: %s",
				record.start, e)
		}
		cies[record.start] = cie
	}

	var fdes []ehFDE
	for _, record := range records {
		if record.isCIE {
			continue
		}
		fde, e := r.parseFDE(record.contentStart, record.contentEnd, cies)
		if e != nil {
			return nil, fmt.Errorf("invalid FDE at file offset 0x%x: %s",
				record.start, e)
		}
		fdes = append(fdes, *fde)
	}
	return fdes, nil
}

// exceptionRegion returns the file-offset range that contains the given LSDA
// offset. It prefers the section holding the bytes, then a loadable segment.
func (r *ehFrameReader) exceptionRegion(offset int) (int, int, error) {
	if offset < 0 || offset >= len(r.raw) {
		return 0, 0, fmt.Errorf("LSDA file offset 0x%x is outside the file",
			offset)
	}
	filePos := uint64(offset)
	scan := func(allocatedOnly bool) (int, int, bool) {
		for i := range r.file.Sections {
			s := &r.file.Sections[i]
			if s.Size == 0 || s.Type == UninitializedSection {
				continue
			}
			if allocatedOnly && !s.Flags.Allocated() {
				continue
			}
			if filePos >= s.FileOffset && filePos < s.FileOffset+s.Size {
				return int(s.FileOffset), int(s.FileOffset + s.Size), true
			}
		}
		return 0, 0, false
	}
	if start, end, ok := scan(true); ok {
		return start, end, nil
	}
	if start, end, ok := scan(false); ok {
		return start, end, nil
	}
	for i := range r.file.Segments {
		s := &r.file.Segments[i]
		if s.Type != LoadableSegment || s.FileSize == 0 {
			continue
		}
		if filePos >= s.FileOffset && filePos < s.FileOffset+s.FileSize {
			return int(s.FileOffset), int(s.FileOffset + s.FileSize), nil
		}
	}
	return 0, 0, fmt.Errorf("LSDA file offset 0x%x is not part of any "+
		"section or loadable segment", offset)
}

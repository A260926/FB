package elf_reader

// This file contains a small, self-contained ELF64 image builder and a DWARF
// exception-table encoder used by the exception-edge tests. It uses only the
// Go standard library and produces real ELF bytes, which the tests feed
// through ParseELF64File. No internal parser state is injected directly.

import (
	"encoding/binary"
	"fmt"
)

const (
	testProgramHeaderOffset = 0x40
	testSectionHeaderOffset = 0x100
	testTextOffset          = 0x1000
	testTextAddress         = 0x400000 + testTextOffset
	testFrameAddress        = 0x400000 + testFrameOffset
	testLSDAAddress         = 0x400000 + testLSDAOffset
	testTextSize            = 0x100
	testFrameOffset         = 0x2000
	testLSDAOffset          = 0x3000
	testTypeDataOffset      = 0x4000
	testStringTableOffset   = 0x6000
	// Every test section maps file offsets to addresses with this uniform
	// bias, so pcrel encoding can use it to convert field positions.
	testAddressBias = 0x400000
)

// testSectionSpec describes one section to place into a built image.
type testSectionSpec struct {
	name  string
	typ   uint32
	flags uint64
	addr  uint64
	off   int
	data  []byte
}

// testSegmentSpec describes one program header.
type testSegmentSpec struct {
	typ                        uint32
	flags                      uint32
	fileOffset, addr, fileSize uint64
	memSize, align             uint64
}

// testELFImage assembles a complete ELF64 file from section specifications.
type testELFImage struct {
	order    binary.ByteOrder
	fileType uint16
	entry    uint64
	sections []testSectionSpec
	segments []testSegmentSpec
	reserved int
}

func newTestELFImage(order binary.ByteOrder, fileType uint16, entry uint64) *testELFImage {
	return &testELFImage{order: order, fileType: fileType, entry: entry}
}

func (img *testELFImage) addSection(name string, typ uint32, flags uint64,
	addr uint64, off int, data []byte) {
	img.sections = append(img.sections, testSectionSpec{name: name, typ: typ,
		flags: flags, addr: addr, off: off, data: data})
}

// reserveAt grows the internal size hint so the final image covers off+size.
func (img *testELFImage) reserveAt(off, size int) {
	if end := off + size; end > img.reserved {
		img.reserved = end
	}
}

func (img *testELFImage) addSegment(s testSegmentSpec) {
	img.segments = append(img.segments, s)
}

// build assembles the header, program headers, section contents, section name
// table, and section header table.
func (img *testELFImage) build() ([]byte, error) {
	order := img.order

	names := []byte{0}
	nameOffsets := make(map[string]uint32)
	addName := func(name string) uint32 {
		if _, ok := nameOffsets[name]; ok {
			return nameOffsets[name]
		}
		offset := uint32(len(names))
		names = append(names, []byte(name)...)
		names = append(names, 0)
		nameOffsets[name] = offset
		return offset
	}
	for _, s := range img.sections {
		addName(s.name)
	}
	shstrtabIndex := len(img.sections) + 1
	addName(".shstrtab")

	totalSections := len(img.sections) + 2
	sectionHeadersEnd := testSectionHeaderOffset + totalSections*64

	size := img.reserved
	for _, s := range img.sections {
		if end := s.off + len(s.data); end > size {
			size = end
		}
	}
	if end := testStringTableOffset + len(names); end > size {
		size = end
	}
	if sectionHeadersEnd > size {
		size = sectionHeadersEnd
	}
	raw := make([]byte, size)
	for _, s := range img.sections {
		copy(raw[s.off:], s.data)
	}
	copy(raw[testStringTableOffset:], names)

	copy(raw[0:], []byte{0x7f, 'E', 'L', 'F', 2, 1, 1})
	if order == binary.BigEndian {
		raw[5] = 2
	}
	u16 := func(at int, v uint16) { order.PutUint16(raw[at:at+2], v) }
	u32 := func(at int, v uint32) { order.PutUint32(raw[at:at+4], v) }
	u64 := func(at int, v uint64) { order.PutUint64(raw[at:at+8], v) }

	u16(16, img.fileType)
	u16(18, MachineTypeAMD64)
	u32(20, 1)
	u64(24, img.entry)
	u64(32, uint64(testProgramHeaderOffset))
	u64(40, uint64(testSectionHeaderOffset))
	u32(48, 0)
	u16(52, 64)
	u16(54, 56)
	u16(56, uint16(len(img.segments)))
	u16(58, 64)
	u16(60, uint16(totalSections))
	u16(62, uint16(shstrtabIndex))

	for i, s := range img.segments {
		at := testProgramHeaderOffset + i*56
		u32(at, s.typ)
		u32(at+4, s.flags)
		u64(at+8, s.fileOffset)
		u64(at+16, s.addr)
		u64(at+24, s.addr)
		u64(at+32, s.fileSize)
		u64(at+40, s.memSize)
		u64(at+48, s.align)
	}

	for i, s := range img.sections {
		at := testSectionHeaderOffset + (i+1)*64
		u32(at, nameOffsets[s.name])
		u32(at+4, s.typ)
		u64(at+8, s.flags)
		u64(at+16, s.addr)
		u64(at+24, uint64(s.off))
		u64(at+32, uint64(len(s.data)))
		u64(at+48, 1)
	}
	at := testSectionHeaderOffset + (totalSections-1)*64
	u32(at, nameOffsets[".shstrtab"])
	u32(at+4, StringTableSection)
	u64(at+24, uint64(testStringTableOffset))
	u64(at+32, uint64(len(names)))
	u64(at+48, 1)
	return raw, nil
}

// DWARF pointer encodings used by the fixture encoder.
const (
	encAbsptr     = 0x00
	encULEB128    = 0x01
	encUdata2     = 0x02
	encUdata4     = 0x03
	encUdata8     = 0x04
	encSLEB128    = 0x09
	encSdata2     = 0x0a
	encSdata4     = 0x0b
	encSdata8     = 0x0c
	encOmit       = 0xff
	encFormatMask = 0x0f
	encPcrel      = 0x10
	encIndirect   = 0x80
)

func encodeULEB(value uint64) []byte {
	var out []byte
	for {
		b := byte(value & 0x7f)
		value >>= 7
		if value != 0 {
			out = append(out, b|0x80)
		} else {
			out = append(out, b)
			return out
		}
	}
}

func encodeSLEB(value int64) []byte {
	var out []byte
	for {
		b := byte(value & 0x7f)
		value >>= 7
		if (value == 0 && b&0x40 == 0) || (value == -1 && b&0x40 != 0) {
			out = append(out, b)
			return out
		}
		out = append(out, b|0x80)
	}
}

func fixedWidth(format uint8) int {
	switch format {
	case encAbsptr, encUdata8, encSdata8:
		return 8
	case encUdata4, encSdata4:
		return 4
	case encUdata2, encSdata2:
		return 2
	}
	return -1
}

func encodeFixedValue(order binary.ByteOrder, value uint64, format uint8) []byte {
	width := fixedWidth(format)
	if width < 0 {
		panic("encodeFixedValue with variable-width format")
	}
	out := make([]byte, width)
	switch width {
	case 2:
		order.PutUint16(out, uint16(value))
	case 4:
		order.PutUint32(out, uint32(value))
	case 8:
		order.PutUint64(out, value)
	}
	return out
}

// encodeEncodedValue encodes value using the given DWARF pointer encoding at
// the absolute file offset fieldPos, applying the pcrel base when requested.
func encodeEncodedValue(order binary.ByteOrder, value uint64, encoding uint8,
	fieldPos int) []byte {
	format := encoding & encFormatMask
	raw := value
	if encoding&0x70 == encPcrel {
		// pcrel is based on the address of the encoded field, not its file
		// offset. The test image maps file offsets with a uniform bias.
		raw = value - uint64(fieldPos+testAddressBias)
	}
	switch format {
	case encULEB128:
		return encodeULEB(raw)
	case encSLEB128:
		return encodeSLEB(int64(raw))
	}
	return encodeFixedValue(order, raw, format)
}

// cieSpec describes a CIE to emit.
type cieSpec struct {
	version               uint8
	augmentation          string
	augmentationEncodings map[byte]uint8 // 'P', 'L', or 'R' encoding bytes
	personality           uint64         // encoded personality pointer value
}

// cieLayout records where an emitted CIE landed.
type cieLayout struct {
	offset int
	spec   cieSpec
}

// frameBlob is a .eh_frame image under construction.
type frameBlob struct {
	order binary.ByteOrder
	data  []byte
	cies  []cieLayout
}

func newFrameBlob(order binary.ByteOrder) *frameBlob {
	return &frameBlob{order: order}
}

// addRecord appends a length-prefixed record whose content excludes the
// length field.
func (b *frameBlob) addRecord(content []byte) int {
	offset := testFrameOffset + len(b.data)
	length := make([]byte, 4)
	b.order.PutUint32(length, uint32(len(content)))
	b.data = append(b.data, length...)
	b.data = append(b.data, content...)
	return offset
}

// addCIE emits a CIE and returns its index for use by addFDE.
func (b *frameBlob) addCIE(spec cieSpec) int {
	content := make([]byte, 4) // CIE id 0
	content = append(content, spec.version)
	content = append(content, []byte(spec.augmentation)...)
	content = append(content, 0)
	content = append(content, encodeULEB(1)...)  // code alignment
	content = append(content, encodeSLEB(-8)...) // data alignment
	if spec.version == 1 {
		content = append(content, 16)
	} else {
		content = append(content, encodeULEB(16)...)
	}
	if spec.augmentation != "" {
		// The augmentation data is built starting at the location right
		// after the (fixed-size 1 byte) length ULEB. All of the encodings
		// used by the tests fit in a single-byte ULEB length.
		prefix := testFrameOffset + len(b.data) + 4 + len(content)
		augLenSize := 1
		for {
			fieldPos := prefix + augLenSize
			var aug []byte
			for i := 1; i < len(spec.augmentation); i++ {
				c := spec.augmentation[i]
				encoding, ok := spec.augmentationEncodings[c]
				if !ok {
					panic(fmt.Sprintf("no augmentation encoding for %q", c))
				}
				aug = append(aug, encoding)
				if c == 'P' && encoding != encOmit {
					aug = append(aug, encodeEncodedValue(b.order, spec.personality,
						encoding, fieldPos+len(aug))...)
				}
			}
			if len(encodeULEB(uint64(len(aug)))) == augLenSize {
				content = append(content, encodeULEB(uint64(len(aug)))...)
				content = append(content, aug...)
				break
			}
			augLenSize++
		}
	}
	content = append(content, 0, 0, 0, 0) // padding (skipped as CFI)
	offset := b.addRecord(content)
	b.cies = append(b.cies, cieLayout{offset: offset, spec: spec})
	return len(b.cies) - 1
}

// fdeSpec describes an FDE to emit.
type fdeSpec struct {
	cieIndex      int
	functionStart uint64
	functionRange uint64
	hasLSDA       bool
	lsdaAddress   uint64
	extraAug      []byte
}

// addFDE emits an FDE, writing the CIE back-pointer as the distance from the
// FDE's CIE-id field to the CIE record start.
func (b *frameBlob) addFDE(spec fdeSpec) int {
	cie := b.cies[spec.cieIndex]
	idPos := testFrameOffset + len(b.data) + 4
	_ = cie.spec.augmentationEncodings['P']
	content := make([]byte, 4)
	b.order.PutUint32(content, uint32(idPos-cie.offset))

	encoding, ok := cie.spec.augmentationEncodings['R']
	if !ok || encoding == 0 {
		encoding = encAbsptr
	}
	initPos := idPos + 4
	content = append(content, encodeEncodedValue(b.order, spec.functionStart,
		encoding, initPos)...)
	// The range is not an address: it uses the encoding's format only, with
	// no pcrel base, so encode it as a plain format value.
	rangeFormat := encoding & encFormatMask
	if rangeFormat == encULEB128 || rangeFormat == encSLEB128 {
		content = append(content, encodeULEB(spec.functionRange)...)
	} else {
		content = append(content, encodeFixedValue(b.order, spec.functionRange,
			rangeFormat)...)
	}

	if cie.spec.augmentation != "" {
		var aug []byte
		// Compute the LSDA field position, accounting for the augmentation
		// length ULEB that precedes the data.
		prefix := testFrameOffset + len(b.data) + 4 + len(content)
		augLenSize := len(encodeULEB(uint64(len(spec.extraAug))))
		for i := 1; i < len(cie.spec.augmentation); i++ {
			c := cie.spec.augmentation[i]
			if c != 'L' {
				continue
			}
			lsdaEncoding := cie.spec.augmentationEncodings['L']
			fieldPos := prefix + augLenSize + len(aug)
			if spec.hasLSDA {
				aug = append(aug, encodeEncodedValue(b.order, spec.lsdaAddress,
					lsdaEncoding, fieldPos)...)
			} else {
				aug = append(aug, make([]byte, len(encodeEncodedValue(b.order,
					0, lsdaEncoding, fieldPos)))...)
			}
		}
		aug = append(aug, spec.extraAug...)
		content = append(content, encodeULEB(uint64(len(aug)))...)
		content = append(content, aug...)
	}
	content = append(content, 0, 0) // padding (skipped as CFI)
	return b.addRecord(content)
}

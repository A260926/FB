package pe

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math"
	"sort"
)

// This file implements deterministic, structural layout mutation for inert
// synthetic PE32/PE32+ images. It never loads an image, resolves an external
// DLL, or executes code; it only reads and writes bytes.
//
// MutateLayout validates the plan and input, parses with NewFile, and delegates
// to File.LayoutVariant. Both paths serialize through the ordinary File.Bytes
// writer in write.go; there is no separate encoder here.

// Layout mutation limits.
const (
	layoutMaxInput    = 1 << 20 // 1 MiB
	layoutMaxOutput   = 8 << 20 // 8 MiB
	layoutMinAlign    = 512
	layoutMaxAlign    = 65536
	layoutMaxSections = 128
	layoutMaxPad      = 16
	layoutMaxObjects  = 4096
	layoutRelocHdr    = 12
)

// LayoutMutation describes a requested section reordering and padding.
type LayoutMutation struct {
	FileOrder    []int    // permutation of original zero-based section indices
	VirtualOrder []int    // permutation of original zero-based section indices
	RawPad       []uint32 // per original section: alignment units before it
	VirtualPad   []uint32 // per original section: alignment units before it
	FaultIndex   int      // -1 for valid output; otherwise a zero-based References index
	MaxOutput    uint32
}

// LayoutSection reports the placement of one original section.
type LayoutSection struct {
	Section        int
	OldRaw         uint32
	NewRaw         uint32
	OldRVA         uint32
	NewRVA         uint32
	OldSize        uint32
	NewSize        uint32
	OldVirtualSize uint32
	NewVirtualSize uint32
}

// LayoutReference reports one repaired address field.
type LayoutReference struct {
	Kind                 string // "file", "rva", "va"
	OldOffset, NewOffset uint32 // complete field's physical file location
	Width                uint8  // 4 or 8 bytes
	OldValue, NewValue   uint64
}

// LayoutRelocation reports one rebuilt base relocation entry.
type LayoutRelocation struct {
	OldEntryOffset uint32
	NewEntryOffset uint32
	OldSiteRVA     uint32
	NewSiteRVA     uint32
}

// LayoutFault describes the deliberately corrupted reference field.
type LayoutFault struct {
	Field         int
	Offset        uint32
	Width         uint8
	Before, After uint64
}

// LayoutReport is the outcome of a successful layout mutation.
type LayoutReport struct {
	Sections    []LayoutSection    // original index order
	References  []LayoutReference  // increasing OldOffset, unique physical fields
	Relocations []LayoutRelocation // increasing original entry offset
	Fault       *LayoutFault
}

// layoutWriterState is non-nil only on a File produced by LayoutVariant. It
// tells write.go that section placement and the base relocation table are
// already planned, and carries the optional deliberate fault.
type layoutWriterState struct {
	fault *LayoutFault
	// peHeaderOffset is where write.go emits the PE signature; variants keep
	// the original e_lfanew so the DOS header/stub/Rich header bytes pass
	// through unchanged.
	peHeaderOffset int64
	fileAlignment  uint32

	// placement is the planned section layout, indexed by current section
	// order. It is re-applied on every Bytes call so a caller that edits the
	// variant's headers between serializations cannot silently desync the
	// physical layout.
	placement []layoutPlannedSection
}

type layoutPlannedSection struct {
	offset uint32
	rva    uint32
	size   uint32
	vsize  uint32
}

// LayoutVariant plans a layout variant of f and returns it as an independent
// File. f must be an ordinary file-view parse of an inert synthetic image.
func (f *File) LayoutVariant(plan LayoutMutation) (*File, LayoutReport, error) {
	if err := validateLayoutPlan(plan); err != nil {
		return nil, LayoutReport{}, err
	}
	src, err := f.layoutSource()
	if err != nil {
		return nil, LayoutReport{}, err
	}
	return f.planLayoutVariant(plan, src, true)
}

// MutateLayout validates input and plan, plans a variant of the parsed file,
// and serializes it with the real Bytes method.
func MutateLayout(input []byte, plan LayoutMutation) (out []byte, rep LayoutReport, err error) {
	defer func() {
		if err != nil {
			out, rep = nil, LayoutReport{}
		}
	}()

	if len(input) == 0 || len(input) > layoutMaxInput {
		return nil, LayoutReport{}, fmt.Errorf("pe: layout input size %d outside [1,%d]", len(input), layoutMaxInput)
	}
	if err := validateLayoutPlan(plan); err != nil {
		return nil, LayoutReport{}, err
	}
	// Bounded structural prechecks run before NewFile so malformed relocation
	// tables or section extents become errors instead of panics or huge
	// allocations inside the legacy parser.
	if err := precheckLayoutInput(input); err != nil {
		return nil, LayoutReport{}, err
	}

	f, err := NewFile(bytes.NewReader(input))
	if err != nil {
		return nil, LayoutReport{}, fmt.Errorf("pe: layout parse: %v", err)
	}
	defer f.Close()

	v, rep, err := f.LayoutVariant(plan)
	if err != nil {
		return nil, LayoutReport{}, err
	}
	b, err := v.Bytes()
	if err != nil {
		return nil, LayoutReport{}, fmt.Errorf("pe: layout serialize: %v", err)
	}
	if uint64(len(b)) > uint64(plan.MaxOutput) {
		return nil, LayoutReport{}, fmt.Errorf("pe: layout output %d exceeds MaxOutput %d", len(b), plan.MaxOutput)
	}
	return b, rep, nil
}

// precheckLayoutInput performs bounded structural checks on raw bytes before
// delegating to NewFile. It only rejects clearly unsafe shapes; full semantic
// validation happens against the parsed File.
func precheckLayoutInput(input []byte) error {
	if len(input) < 0x40 || binary.LittleEndian.Uint16(input) != 0x5a4d {
		return errors.New("pe: layout input lacks MZ signature")
	}
	peOff := binary.LittleEndian.Uint32(input[0x3c:])
	if uint64(peOff)+24 > uint64(len(input)) {
		return errors.New("pe: layout e_lfanew outside input")
	}
	if string(input[peOff:peOff+4]) != "PE\x00\x00" {
		return errors.New("pe: layout missing PE signature")
	}
	fh := peOff + 4
	nsec := uint32(binary.LittleEndian.Uint16(input[fh+2:]))
	optSize := uint32(binary.LittleEndian.Uint16(input[fh+16:]))
	if nsec > layoutMaxSections {
		return fmt.Errorf("pe: layout section count %d exceeds %d", nsec, layoutMaxSections)
	}
	table := peOff + 24 + optSize
	if uint64(table)+uint64(nsec)*40 > uint64(len(input)) {
		return errors.New("pe: layout section table outside input")
	}
	// Section extents must fit the input before the parser slices them.
	for i := uint32(0); i < nsec; i++ {
		j := table + i*40
		rawOff := binary.LittleEndian.Uint32(input[j+20:])
		rawSize := binary.LittleEndian.Uint32(input[j+16:])
		if uint64(rawOff)+uint64(rawSize) > uint64(len(input)) {
			return fmt.Errorf("pe: layout section %d raw extent outside input", i)
		}
	}
	// Base relocation directory bounds, if present, must describe a complete
	// block sequence inside the input.
	ddBase := peOff + 24 + optSize - 16*8
	if uint64(ddBase)+16*8 > uint64(len(input)) {
		return errors.New("pe: layout data directory outside input")
	}
	relocVA := binary.LittleEndian.Uint32(input[ddBase+IMAGE_DIRECTORY_ENTRY_BASERELOC*8:])
	relocSize := binary.LittleEndian.Uint32(input[ddBase+IMAGE_DIRECTORY_ENTRY_BASERELOC*8+4:])
	if relocVA != 0 && relocSize != 0 {
		if relocSize < 8 || relocSize%2 != 0 {
			return errors.New("pe: layout relocation directory size invalid")
		}
		// Resolve the directory to a section to bound the blocks.
		var relRaw, relAvail uint32
		found := false
		for i := uint32(0); i < nsec; i++ {
			j := table + i*40
			secVA := binary.LittleEndian.Uint32(input[j+12:])
			secVS := binary.LittleEndian.Uint32(input[j+8:])
			rawOff := binary.LittleEndian.Uint32(input[j+20:])
			rawSize := binary.LittleEndian.Uint32(input[j+16:])
			span := secVS
			if rawSize < span {
				span = rawSize
			}
			if relocVA >= secVA && relocVA-secVA < span {
				relRaw = rawOff + (relocVA - secVA)
				relAvail = span - (relocVA - secVA)
				found = true
				break
			}
		}
		if !found || uint64(relRaw)+uint64(relocSize) > uint64(len(input)) || relocSize > relAvail {
			return errors.New("pe: layout relocation directory outside raw data")
		}
		// Walk blocks without trusting their sizes.
		pos := uint32(0)
		for pos < relocSize {
			if pos+8 > relocSize {
				return errors.New("pe: layout truncated relocation block")
			}
			blockSize := binary.LittleEndian.Uint32(input[relRaw+pos+4:])
			if blockSize < 8 || blockSize%2 != 0 || pos+blockSize > relocSize {
				return errors.New("pe: layout relocation block size invalid")
			}
			pos += blockSize
		}
	}
	return nil
}

// layoutSource recovers the exact original input bytes of f.
func (f *File) layoutSource() ([]byte, error) {
	if f.memoryView {
		return nil, errors.New("pe: layout mutation does not accept memory-view files")
	}
	if f.layoutOrigin == nil {
		return nil, errors.New("pe: layout mutation cannot recover original input bytes from this reader")
	}
	return f.layoutOrigin.readAll()
}

func (o *layoutOrigin) readAll() ([]byte, error) {
	if o.size <= 0 || o.size > layoutMaxInput {
		return nil, fmt.Errorf("pe: layout original input size %d outside [1,%d]", o.size, layoutMaxInput)
	}
	buf := make([]byte, o.size)
	n, err := o.src.ReadAt(buf, 0)
	if n != len(buf) {
		if err == nil || err == io.EOF {
			err = io.ErrUnexpectedEOF
		}
		return nil, err
	}
	return buf, nil
}

// snapshotOrigin records the readable extent of r for layout planning. It
// recognizes common in-memory readers and sized files; other readers cannot be
// used as layout sources and yield nil.
func snapshotOrigin(r io.ReaderAt) *layoutOrigin {
	size := int64(-1)
	switch v := r.(type) {
	case *bytes.Reader:
		size = v.Size()
	case *io.SectionReader:
		size = v.Size()
	case io.Seeker:
		if cur, err := v.Seek(0, seekCurrent); err == nil {
			if end, err := v.Seek(0, seekEnd); err == nil {
				size = end
			}
			_, _ = v.Seek(cur, seekStart)
		}
	}
	if size < 0 {
		return nil
	}
	return &layoutOrigin{src: r, size: size}
}

// seekEnd mirrors io.SeekEnd without importing post-Go 1.4 conveniences.
const seekEnd = 2

func validateLayoutPlan(plan LayoutMutation) error {
	if err := checkPermutation("FileOrder", plan.FileOrder); err != nil {
		return err
	}
	if err := checkPermutation("VirtualOrder", plan.VirtualOrder); err != nil {
		return err
	}
	n := len(plan.FileOrder)
	if n != len(plan.VirtualOrder) {
		return errors.New("pe: FileOrder and VirtualOrder lengths differ")
	}
	if n < 1 || n > layoutMaxSections {
		return fmt.Errorf("pe: section count %d outside [1,%d]", n, layoutMaxSections)
	}
	if len(plan.RawPad) != n {
		return fmt.Errorf("pe: RawPad has %d entries, want %d", len(plan.RawPad), n)
	}
	if len(plan.VirtualPad) != n {
		return fmt.Errorf("pe: VirtualPad has %d entries, want %d", len(plan.VirtualPad), n)
	}
	for i, v := range plan.RawPad {
		if v > layoutMaxPad {
			return fmt.Errorf("pe: RawPad[%d]=%d exceeds %d", i, v, layoutMaxPad)
		}
	}
	for i, v := range plan.VirtualPad {
		if v > layoutMaxPad {
			return fmt.Errorf("pe: VirtualPad[%d]=%d exceeds %d", i, v, layoutMaxPad)
		}
	}
	if plan.MaxOutput < 1 || plan.MaxOutput > layoutMaxOutput {
		return fmt.Errorf("pe: MaxOutput %d outside [1,%d]", plan.MaxOutput, layoutMaxOutput)
	}
	if plan.FaultIndex < -1 {
		return fmt.Errorf("pe: FaultIndex %d below -1", plan.FaultIndex)
	}
	return nil
}

func checkPermutation(name string, order []int) error {
	n := len(order)
	if n == 0 {
		return fmt.Errorf("pe: %s is empty", name)
	}
	seen := make([]bool, n)
	for _, idx := range order {
		if idx < 0 || idx >= n {
			return fmt.Errorf("pe: %s entry %d out of range [0,%d)", name, idx, n)
		}
		if seen[idx] {
			return fmt.Errorf("pe: %s repeats section %d", name, idx)
		}
		seen[idx] = true
	}
	return nil
}

// ---------------------------------------------------------------------------
// Decoded image model.

type layoutSectionInfo struct {
	size    uint32
	vsize   uint32
	raw     uint32
	rva     uint32
	data    []byte // Size bytes copied from the original image
	isReloc bool
}

// layoutPayloadField is an address field inside section payload bytes.
type layoutPayloadField struct {
	kind   string // "rva" or "va"
	sec    int    // original section index
	secOff uint32 // byte offset inside the section payload
	width  uint8
	oldVal uint64
	newVal uint64
}

// layoutRelocEntry is one decoded base relocation item; padding items have
// typ == IMAGE_REL_BASED_ABSOLUTE and are dropped from the rebuilt table.
type layoutRelocEntry struct {
	oldOffset uint32 // physical offset of the 2-byte item in the original image
	siteRVA   uint32 // absolute RVA, only for non-padding items
	typ       byte
	newSite   uint32
	newOffset uint32
}

type layoutPlan struct {
	is64         bool
	imageBase    uint64
	fileAlign    uint32
	sectionAlign uint32

	optOff      uint32
	secTableOff uint32
	headerLen   uint32
	headerSize  uint32

	entryPoint uint32
	oldELfanew uint32
	oldDirs    [16]DataDirectory

	secs       []layoutSectionInfo
	relocIndex int

	payloadFields []layoutPayloadField
	relocs        []layoutRelocEntry

	newRaw       []uint32
	newRVA       []uint32
	newSize      []uint32
	newVS        []uint32
	newDirs      [16]DataDirectory
	newEntry     uint32
	sizeOfImage  uint32
	relocTable   []byte
	relocSize    uint32
	relocActive  bool
	relocReserve uint32
	patches      [][]layoutPatch
}

type layoutPatch struct {
	off   uint32
	width uint8
	val   uint64
}

func (f *File) planLayoutVariant(plan LayoutMutation, src []byte, verify bool) (*File, LayoutReport, error) {
	if verify {
		if err := verifyLayoutOrigin(f, src); err != nil {
			return nil, LayoutReport{}, err
		}
	}
	lp, err := decodeLayoutImage(f, src)
	if err != nil {
		return nil, LayoutReport{}, err
	}
	if err := lp.finish(plan); err != nil {
		return nil, LayoutReport{}, err
	}
	report, err := lp.buildReport(plan)
	if err != nil {
		return nil, LayoutReport{}, err
	}
	v, err := lp.buildVariant(f, report)
	if err != nil {
		return nil, LayoutReport{}, err
	}
	return v, report, nil
}

// verifyLayoutOrigin re-parses src and confirms that f describes the same
// on-disk image, so origin coordinates are never guessed for edited objects.
func verifyLayoutOrigin(f *File, src []byte) error {
	g, err := NewFile(bytes.NewReader(src))
	if err != nil {
		return fmt.Errorf("pe: layout origin unreadable: %v", err)
	}
	if f.FileHeader != g.FileHeader {
		return errors.New("pe: layout variant rejects edited file header")
	}
	if len(f.Sections) != len(g.Sections) {
		return errors.New("pe: layout variant rejects edited section count")
	}
	for i := range f.Sections {
		if f.Sections[i].SectionHeader != g.Sections[i].SectionHeader {
			return fmt.Errorf("pe: layout variant rejects edited section header %d", i)
		}
	}
	if !sameOptionalIdentity(f.OptionalHeader, g.OptionalHeader) {
		return errors.New("pe: layout variant rejects edited optional header")
	}
	return nil
}

func sameOptionalIdentity(a, b interface{}) bool {
	switch ah := a.(type) {
	case *OptionalHeader32:
		bh, ok := b.(*OptionalHeader32)
		if !ok {
			return false
		}
		return ah.Magic == bh.Magic && ah.ImageBase == bh.ImageBase &&
			ah.SectionAlignment == bh.SectionAlignment && ah.FileAlignment == bh.FileAlignment &&
			ah.AddressOfEntryPoint == bh.AddressOfEntryPoint && ah.SizeOfImage == bh.SizeOfImage &&
			ah.SizeOfHeaders == bh.SizeOfHeaders && ah.CheckSum == bh.CheckSum &&
			ah.NumberOfRvaAndSizes == bh.NumberOfRvaAndSizes && ah.DataDirectory == bh.DataDirectory
	case *OptionalHeader64:
		bh, ok := b.(*OptionalHeader64)
		if !ok {
			return false
		}
		return ah.Magic == bh.Magic && ah.ImageBase == bh.ImageBase &&
			ah.SectionAlignment == bh.SectionAlignment && ah.FileAlignment == bh.FileAlignment &&
			ah.AddressOfEntryPoint == bh.AddressOfEntryPoint && ah.SizeOfImage == bh.SizeOfImage &&
			ah.SizeOfHeaders == bh.SizeOfHeaders && ah.CheckSum == bh.CheckSum &&
			ah.NumberOfRvaAndSizes == bh.NumberOfRvaAndSizes && ah.DataDirectory == bh.DataDirectory
	default:
		return false
	}
}

// ---------------------------------------------------------------------------
// Structural validation and decoding.

func decodeLayoutImage(f *File, src []byte) (*layoutPlan, error) {
	if f.memoryView {
		return nil, errors.New("pe: layout mutation does not accept memory-view files")
	}
	if f.OptionalHeader == nil {
		return nil, errors.New("pe: layout missing optional header")
	}
	if f.DosHeader.MZSignature != 0x5a4d {
		return nil, errors.New("pe: layout input lacks MZ signature")
	}
	peOff := f.DosHeader.AddressOfNewExeHeader
	if uint64(peOff)+4 > uint64(len(src)) {
		return nil, errors.New("pe: layout e_lfanew outside input")
	}
	if string(src[peOff:peOff+4]) != "PE\x00\x00" {
		return nil, errors.New("pe: layout missing PE signature")
	}

	lp := &layoutPlan{relocIndex: -1}
	var checkSum uint32

	switch hdr := f.OptionalHeader.(type) {
	case *OptionalHeader32:
		if f.Machine != IMAGE_FILE_MACHINE_I386 {
			return nil, fmt.Errorf("pe: PE32 image with machine %#x", f.Machine)
		}
		lp.is64 = false
		lp.imageBase = uint64(hdr.ImageBase)
		checkSum = hdr.CheckSum
		if f.FileHeader.SizeOfOptionalHeader != uint16(binary.Size(OptionalHeader32{})) || hdr.Magic != 0x10b {
			return nil, errors.New("pe: layout unknown PE32 optional header version")
		}
		lp.fileAlign = hdr.FileAlignment
		lp.sectionAlign = hdr.SectionAlignment
		lp.entryPoint = hdr.AddressOfEntryPoint
		lp.oldDirs = hdr.DataDirectory
		if hdr.NumberOfRvaAndSizes != 16 {
			return nil, fmt.Errorf("pe: layout NumberOfRvaAndSizes %d, want 16", hdr.NumberOfRvaAndSizes)
		}
	case *OptionalHeader64:
		if f.Machine != IMAGE_FILE_MACHINE_AMD64 {
			return nil, fmt.Errorf("pe: PE32+ image with machine %#x", f.Machine)
		}
		lp.is64 = true
		lp.imageBase = hdr.ImageBase
		checkSum = hdr.CheckSum
		if f.FileHeader.SizeOfOptionalHeader != uint16(binary.Size(OptionalHeader64{})) || hdr.Magic != 0x20b {
			return nil, errors.New("pe: layout unknown PE32+ optional header version")
		}
		lp.fileAlign = hdr.FileAlignment
		lp.sectionAlign = hdr.SectionAlignment
		lp.entryPoint = hdr.AddressOfEntryPoint
		lp.oldDirs = hdr.DataDirectory
		if hdr.NumberOfRvaAndSizes != 16 {
			return nil, fmt.Errorf("pe: layout NumberOfRvaAndSizes %d, want 16", hdr.NumberOfRvaAndSizes)
		}
	default:
		return nil, errors.New("pe: layout unsupported optional header type")
	}
	if err := checkLayoutAlignment(lp.fileAlign, lp.sectionAlign); err != nil {
		return nil, err
	}

	lp.optOff = peOff + 4 + uint32(binary.Size(FileHeader{}))
	lp.oldELfanew = peOff
	lp.secTableOff = lp.optOff + uint32(f.FileHeader.SizeOfOptionalHeader)
	lp.headerLen = lp.secTableOff + uint32(len(f.Sections))*uint32(binary.Size(SectionHeader32{}))
	lp.headerSize = align32(lp.headerLen, lp.fileAlign)
	if uint64(lp.headerLen) > uint64(len(src)) {
		return nil, errors.New("pe: layout input shorter than header")
	}

	// Data directory support.
	for i := 0; i < 16; i++ {
		dd := lp.oldDirs[i]
		if dd.VirtualAddress == 0 && dd.Size == 0 {
			continue
		}
		switch i {
		case IMAGE_DIRECTORY_ENTRY_IMPORT, IMAGE_DIRECTORY_ENTRY_IAT, IMAGE_DIRECTORY_ENTRY_BASERELOC:
			if dd.VirtualAddress == 0 || dd.Size == 0 {
				return nil, fmt.Errorf("pe: layout data directory %d partially specified", i)
			}
		default:
			return nil, fmt.Errorf("pe: layout unsupported data directory %d (addr %#x size %#x)", i, dd.VirtualAddress, dd.Size)
		}
	}

	// Unsupported tables.
	if f.FileHeader.PointerToSymbolTable != 0 || f.FileHeader.NumberOfSymbols != 0 {
		return nil, errors.New("pe: layout mutation does not support COFF symbol tables")
	}
	if checkSum != 0 {
		return nil, errors.New("pe: layout mutation does not support nonzero checksum")
	}
	if lp.oldDirs[CERTIFICATE_TABLE].VirtualAddress != 0 || lp.oldDirs[CERTIFICATE_TABLE].Size != 0 || len(f.CertificateTable) != 0 {
		return nil, errors.New("pe: layout mutation does not support certificates")
	}
	for _, s := range f.Sections {
		if s.NumberOfRelocations != 0 || len(s.Relocs) != 0 {
			return nil, errors.New("pe: layout mutation does not support COFF section relocations")
		}
	}

	// Sections.
	nsec := len(f.Sections)
	if nsec < 1 || nsec > layoutMaxSections {
		return nil, fmt.Errorf("pe: layout section count %d outside [1,%d]", nsec, layoutMaxSections)
	}
	lp.secs = make([]layoutSectionInfo, nsec)
	names := make(map[string]bool, nsec)
	for i, s := range f.Sections {
		if names[s.Name] {
			return nil, fmt.Errorf("pe: layout duplicate section name %q", s.Name)
		}
		names[s.Name] = true
		if s.Size == 0 {
			return nil, fmt.Errorf("pe: layout section %d has empty raw data", i)
		}
		if s.VirtualSize == 0 {
			return nil, fmt.Errorf("pe: layout section %d has empty virtual size", i)
		}
		if s.VirtualSize > s.Size {
			return nil, fmt.Errorf("pe: layout section %d VirtualSize %#x exceeds Size %#x (virtual tail)", i, s.VirtualSize, s.Size)
		}
		if s.VirtualAddress == 0 || s.Offset == 0 {
			return nil, fmt.Errorf("pe: layout section %d has zero raw offset or RVA", i)
		}
		if uint64(s.Offset)+uint64(s.Size) > uint64(len(src)) {
			return nil, fmt.Errorf("pe: layout section %d raw range exceeds input", i)
		}
		lp.secs[i] = layoutSectionInfo{
			size:  s.Size,
			vsize: s.VirtualSize,
			raw:   s.Offset,
			rva:   s.VirtualAddress,
			data:  append([]byte(nil), src[s.Offset:s.Offset+s.Size]...),
		}
		if s.Name == ".reloc" {
			if lp.relocIndex != -1 {
				return nil, errors.New("pe: layout multiple .reloc sections")
			}
			lp.relocIndex = i
			lp.secs[i].isReloc = true
		}
	}

	if err := checkSectionSpans(lp); err != nil {
		return nil, err
	}
	if err := checkOverlay(lp, src); err != nil {
		return nil, err
	}

	// Base relocation directory placement.
	if dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC]; dd.VirtualAddress != 0 {
		if lp.relocIndex < 0 {
			return nil, errors.New("pe: layout base relocation directory without .reloc section")
		}
		rs := lp.secs[lp.relocIndex]
		if dd.VirtualAddress != rs.rva {
			return nil, errors.New("pe: layout base relocation directory does not start .reloc")
		}
		if uint64(dd.Size) > uint64(rs.size) {
			return nil, errors.New("pe: layout base relocation directory size exceeds .reloc")
		}
	}

	// Imports.
	importSpans, err := lp.decodeImports()
	if err != nil {
		return nil, err
	}
	if err := lp.checkMetadataOverlap(importSpans); err != nil {
		return nil, err
	}

	// The IAT directory must resolve to raw-backed bytes, but its contents are
	// exactly the FT arrays already decoded; it is not separately interpreted.
	if dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_IAT]; dd.VirtualAddress != 0 {
		if _, err := lp.resolveSpan(dd.VirtualAddress, dd.Size); err != nil {
			return nil, fmt.Errorf("pe: layout IAT directory: %v", err)
		}
	}

	// Base relocations.
	if err := lp.decodeRelocations(); err != nil {
		return nil, err
	}
	for i := range lp.relocs {
		e := &lp.relocs[i]
		if e.typ == IMAGE_REL_BASED_ABSOLUTE {
			continue
		}
		si, err := lp.sectionForRVA(e.siteRVA, uint32(lp.ptrWidth()))
		if err != nil {
			return nil, fmt.Errorf("pe: layout relocation site %#x: %v", e.siteRVA, err)
		}
		siteSpan := metadataSpan{start: lp.rawOffset(si, e.siteRVA), size: uint32(lp.ptrWidth()), owner: si}
		for _, sp := range importSpans {
			if siteSpan.overlaps(sp) {
				return nil, fmt.Errorf("pe: layout relocation site %#x overlaps interpreted metadata", e.siteRVA)
			}
		}
		if rd := lp.relocDirectorySpan(); rd.size > 0 && siteSpan.overlaps(rd) {
			return nil, fmt.Errorf("pe: layout relocation site %#x overlaps relocation metadata", e.siteRVA)
		}
	}

	if err := lp.checkPayloadFields(); err != nil {
		return nil, err
	}
	return lp, nil
}

func (lp *layoutPlan) ptrWidth() int {
	if lp.is64 {
		return 8
	}
	return 4
}

func (lp *layoutPlan) relocDirectorySpan() metadataSpan {
	if lp.relocIndex < 0 {
		return metadataSpan{}
	}
	dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC]
	if dd.VirtualAddress == 0 {
		return metadataSpan{}
	}
	return metadataSpan{start: lp.secs[lp.relocIndex].raw, size: dd.Size, owner: lp.relocIndex}
}

func checkLayoutAlignment(fileAlign, sectionAlign uint32) error {
	if !isPowerOfTwo(fileAlign) || fileAlign < layoutMinAlign || fileAlign > layoutMaxAlign {
		return fmt.Errorf("pe: layout FileAlignment %d invalid", fileAlign)
	}
	if !isPowerOfTwo(sectionAlign) || sectionAlign < layoutMinAlign || sectionAlign > layoutMaxAlign {
		return fmt.Errorf("pe: layout SectionAlignment %d invalid", sectionAlign)
	}
	if sectionAlign < fileAlign {
		return fmt.Errorf("pe: layout SectionAlignment %d < FileAlignment %d", sectionAlign, fileAlign)
	}
	return nil
}

func isPowerOfTwo(v uint32) bool { return v != 0 && v&(v-1) == 0 }

func checkSectionSpans(lp *layoutPlan) error {
	n := len(lp.secs)
	for i := 0; i < n; i++ {
		for j := i + 1; j < n; j++ {
			a, b := lp.secs[i], lp.secs[j]
			if spanOverlap(a.raw, a.size, b.raw, b.size) {
				return fmt.Errorf("pe: layout overlapping raw sections %d and %d", i, j)
			}
			if spanOverlap(a.rva, a.vsize, b.rva, b.vsize) {
				return fmt.Errorf("pe: layout overlapping virtual sections %d and %d", i, j)
			}
		}
	}
	return nil
}

func spanOverlap(s1, n1, s2, n2 uint32) bool {
	return n1 != 0 && n2 != 0 && s1 < s2+n2 && s2 < s1+n1
}

func checkOverlay(lp *layoutPlan, src []byte) error {
	var maxEnd uint32
	for _, s := range lp.secs {
		if end := s.raw + s.size; end > maxEnd {
			maxEnd = end
		}
	}
	if uint64(maxEnd) > uint64(len(src)) {
		return errors.New("pe: layout section raw extent exceeds input")
	}
	for i := maxEnd; i < uint32(len(src)); i++ {
		if src[i] != 0 {
			return fmt.Errorf("pe: layout nonzero overlay byte at %#x", i)
		}
	}
	return nil
}

// metadataSpan is a half-open [start,start+size) physical range.
type metadataSpan struct {
	start, size uint32
	owner       int
}

func (s metadataSpan) end() uint32 { return s.start + s.size }

func (s metadataSpan) overlaps(o metadataSpan) bool {
	return spanOverlap(s.start, s.size, o.start, o.size)
}

// sectionForRVA resolves rva to a raw-backed, non-.reloc section with n bytes
// available in both the raw and virtual extents.
func (lp *layoutPlan) sectionForRVA(rva uint32, n uint32) (int, error) {
	for i := range lp.secs {
		s := &lp.secs[i]
		if s.isReloc || rva < s.rva {
			continue
		}
		off := uint64(rva - s.rva)
		if off+uint64(n) <= uint64(s.size) && off+uint64(n) <= uint64(s.vsize) {
			return i, nil
		}
	}
	return -1, fmt.Errorf("pe: layout RVA %#x not in a raw-backed section for %d bytes", rva, n)
}

func (lp *layoutPlan) rawOffset(section int, rva uint32) uint32 {
	s := &lp.secs[section]
	return s.raw + (rva - s.rva)
}

func (lp *layoutPlan) resolveSpan(rva, size uint32) (metadataSpan, error) {
	si, err := lp.sectionForRVA(rva, size)
	if err != nil {
		return metadataSpan{}, err
	}
	return metadataSpan{start: lp.rawOffset(si, rva), size: size, owner: si}, nil
}

// checkMetadataOverlap rejects partial overlaps among interpreted import
// structures while allowing exact aliases visited once.
func (lp *layoutPlan) checkMetadataOverlap(spans []metadataSpan) error {
	type key struct{ start, size uint32 }
	seen := make(map[key]bool, len(spans))
	uniq := spans[:0]
	for _, sp := range spans {
		k := key{sp.start, sp.size}
		if seen[k] {
			continue
		}
		seen[k] = true
		uniq = append(uniq, sp)
	}
	for i := 0; i < len(uniq); i++ {
		for j := i + 1; j < len(uniq); j++ {
			if uniq[i].overlaps(uniq[j]) {
				return fmt.Errorf("pe: layout overlapping interpreted metadata at %#x and %#x", uniq[i].start, uniq[j].start)
			}
		}
	}
	return nil
}

// ---------------------------------------------------------------------------
// Import decoding.

func (lp *layoutPlan) decodeImports() ([]metadataSpan, error) {
	dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_IMPORT]
	if dd.VirtualAddress == 0 && dd.Size == 0 {
		return nil, nil
	}
	descSec, err := lp.sectionForRVA(dd.VirtualAddress, dd.Size)
	if err != nil {
		return nil, fmt.Errorf("pe: layout import directory: %v", err)
	}
	descBase := lp.rawOffset(descSec, dd.VirtualAddress)
	descData := lp.secs[descSec].data
	descOff := int(dd.VirtualAddress - lp.secs[descSec].rva)

	const descSize = 20
	termAt := -1
	for off := 0; off+descSize <= int(dd.Size); off += descSize {
		if isZeroBytes(descData[descOff+off : descOff+off+descSize]) {
			termAt = off
			break
		}
	}
	if termAt < 0 {
		return nil, errors.New("pe: layout import descriptors missing full terminator")
	}
	if termAt/descSize > layoutMaxObjects {
		return nil, errors.New("pe: layout import descriptor count exceeds limit")
	}

	// Interpreted metadata is exactly the descriptors plus the 20-byte
	// terminator; trailing directory padding is not metadata.
	descSpan := metadataSpan{start: descBase, size: uint32(termAt + descSize), owner: descSec}
	spans := []metadataSpan{descSpan}

	entryWidth := uint32(4)
	if lp.is64 {
		entryWidth = 8
	}
	seenField := make(map[uint32]uint8)

	for off := 0; off < termAt; off += descSize {
		p := descData[descOff+off : descOff+off+descSize]
		oft := binary.LittleEndian.Uint32(p[0:4])
		tds := binary.LittleEndian.Uint32(p[4:8])
		fwd := binary.LittleEndian.Uint32(p[8:12])
		nameRVA := binary.LittleEndian.Uint32(p[12:16])
		ft := binary.LittleEndian.Uint32(p[16:20])
		if tds != 0 || fwd != 0 {
			return nil, errors.New("pe: layout import descriptor is bound")
		}
		if oft == 0 && ft == 0 {
			return nil, errors.New("pe: layout import descriptor with zero thunk arrays")
		}
		base := descBase + uint32(off)
		for _, f := range []struct {
			rel uint32
			val uint32
		}{{0, oft}, {12, nameRVA}, {16, ft}} {
			if f.val == 0 {
				continue
			}
			if err := lp.addPayloadField("rva", descSec, base+f.rel, 4, uint64(f.val), seenField); err != nil {
				return nil, err
			}
		}

		// DLL name string, contiguous and terminated in one section.
		dllSec, err := lp.sectionForRVA(nameRVA, 1)
		if err != nil {
			return nil, fmt.Errorf("pe: layout import DLL name: %v", err)
		}
		nameStart := int(nameRVA - lp.secs[dllSec].rva)
		nameData := lp.secs[dllSec].data
		end := bytes.IndexByte(nameData[nameStart:], 0)
		if end < 0 {
			return nil, errors.New("pe: layout import DLL name not terminated in section")
		}
		if end == 0 {
			return nil, errors.New("pe: layout import DLL name empty")
		}
		if end > layoutMaxObjects {
			return nil, errors.New("pe: layout import DLL name exceeds limit")
		}
		nameSpan := metadataSpan{start: lp.rawOffset(dllSec, nameRVA), size: uint32(end + 1), owner: dllSec}
		if nameSpan.overlaps(descSpan) {
			return nil, errors.New("pe: layout import DLL name overlaps descriptor table")
		}
		spans = append(spans, nameSpan)

		// Lookup and IAT arrays. OFT==0 means lookup through FT.
		lookup := oft
		if lookup == 0 {
			lookup = ft
		}
		lkSec, err := lp.sectionForRVA(lookup, entryWidth)
		if err != nil {
			return nil, fmt.Errorf("pe: layout import lookup: %v", err)
		}
		lkData := lp.secs[lkSec].data
		lkStart := int(lookup - lp.secs[lkSec].rva)
		lkCount, lkBytes, err := thunkArrayLength(lkData, lkStart, entryWidth)
		if err != nil {
			return nil, fmt.Errorf("pe: layout import lookup: %v", err)
		}
		lkSpan := metadataSpan{start: lp.rawOffset(lkSec, lookup), size: lkBytes, owner: lkSec}
		if lkSpan.overlaps(descSpan) {
			return nil, errors.New("pe: layout import lookup array overlaps descriptor table")
		}
		spans = append(spans, lkSpan)

		ftSec, err := lp.sectionForRVA(ft, entryWidth)
		if err != nil {
			return nil, fmt.Errorf("pe: layout import IAT: %v", err)
		}
		ftData := lp.secs[ftSec].data
		ftStart := int(ft - lp.secs[ftSec].rva)
		ftCount, ftBytes, err := thunkArrayLength(ftData, ftStart, entryWidth)
		if err != nil {
			return nil, fmt.Errorf("pe: layout import IAT: %v", err)
		}
		ftSpan := metadataSpan{start: lp.rawOffset(ftSec, ft), size: ftBytes, owner: ftSec}
		if ftSpan.overlaps(descSpan) {
			return nil, errors.New("pe: layout import IAT array overlaps descriptor table")
		}
		spans = append(spans, ftSpan)

		if oft != 0 {
			if lkCount != ftCount {
				return nil, errors.New("pe: layout import lookup and IAT lengths differ")
			}
			for i := 0; i < lkCount; i++ {
				lv := readThunk(lkData[lkStart+i*int(entryWidth):], lp.is64)
				fv := readThunk(ftData[ftStart+i*int(entryWidth):], lp.is64)
				if lv != fv {
					return nil, errors.New("pe: layout import lookup and IAT values differ")
				}
			}
		}

		// Walk entries.
		for i := 0; i < lkCount; i++ {
			lv := readThunk(lkData[lkStart+i*int(entryWidth):], lp.is64)
			ordinal, target, err := lp.decodeThunk(lv, i)
			if err != nil {
				return nil, err
			}
			if ordinal {
				continue // ordinal values are not address fields
			}
			hintSec, err := lp.sectionForRVA(target, 2)
			if err != nil {
				return nil, fmt.Errorf("pe: layout import hint/name: %v", err)
			}
			hintStart := int(target - lp.secs[hintSec].rva)
			hintData := lp.secs[hintSec].data
			nmEnd := bytes.IndexByte(hintData[hintStart+2:], 0)
			if nmEnd < 0 {
				return nil, errors.New("pe: layout import hint/name not terminated in section")
			}
			if nmEnd > layoutMaxObjects {
				return nil, errors.New("pe: layout import hint/name exceeds limit")
			}
			hintSpan := metadataSpan{start: lp.rawOffset(hintSec, target), size: uint32(2 + nmEnd + 1), owner: hintSec}
			if hintSpan.overlaps(descSpan) {
				return nil, errors.New("pe: layout import hint/name overlaps descriptor table")
			}
			spans = append(spans, hintSpan)

			if err := lp.addPayloadField("rva", lkSec, lp.rawOffset(lkSec, lookup)+uint32(i)*entryWidth, entryWidth, lv, seenField); err != nil {
				return nil, err
			}
			if oft != 0 {
				fv := readThunk(ftData[ftStart+i*int(entryWidth):], lp.is64)
				if err := lp.addPayloadField("rva", ftSec, lp.rawOffset(ftSec, ft)+uint32(i)*entryWidth, entryWidth, fv, seenField); err != nil {
					return nil, err
				}
			}
		}
	}
	return spans, nil
}

// addPayloadField records a payload address field, deduplicating aliases.
func (lp *layoutPlan) addPayloadField(kind string, sec int, phys, width uint32, oldVal uint64, seen map[uint32]uint8) error {
	if w, ok := seen[phys]; ok {
		if w != uint8(width) {
			return fmt.Errorf("pe: layout conflicting reference widths at %#x", phys)
		}
		return nil
	}
	seen[phys] = uint8(width)
	lp.payloadFields = append(lp.payloadFields, layoutPayloadField{
		kind: kind, sec: sec, secOff: phys - lp.secs[sec].raw,
		width: uint8(width), oldVal: oldVal, newVal: oldVal,
	})
	return nil
}

func thunkArrayLength(data []byte, start int, width uint32) (count int, bytes uint32, err error) {
	for i := 0; i < layoutMaxObjects; i++ {
		pos := start + i*int(width)
		if pos+int(width) > len(data) {
			return 0, 0, errors.New("thunk array not terminated in section")
		}
		if isZeroBytes(data[pos : pos+int(width)]) {
			return i, uint32(i+1) * width, nil
		}
	}
	return 0, 0, errors.New("thunk array exceeds entry limit")
}

func isZeroBytes(b []byte) bool {
	for _, v := range b {
		if v != 0 {
			return false
		}
	}
	return true
}

func readThunk(b []byte, is64 bool) uint64 {
	if is64 {
		return binary.LittleEndian.Uint64(b[:8])
	}
	return uint64(binary.LittleEndian.Uint32(b[:4]))
}

func ordinalFlag(is64 bool) uint64 {
	if is64 {
		return 1 << 63
	}
	return 1 << 31
}

func (lp *layoutPlan) decodeThunk(val uint64, index int) (ordinal bool, target uint32, err error) {
	if val&ordinalFlag(lp.is64) != 0 {
		if !lp.is64 && val&0x7fff0000 != 0 {
			return false, 0, fmt.Errorf("pe: layout ordinal thunk %d has invalid high bits", index)
		}
		if lp.is64 && val&0x7fffffff00000000 != 0 {
			return false, 0, fmt.Errorf("pe: layout ordinal thunk %d has invalid high bits", index)
		}
		return true, 0, nil
	}
	if val > math.MaxUint32 {
		return false, 0, fmt.Errorf("pe: layout named thunk %d value %#x exceeds 32 bits", index, val)
	}
	if val == 0 {
		return false, 0, fmt.Errorf("pe: layout named thunk %d is zero", index)
	}
	return false, uint32(val), nil
}

// ---------------------------------------------------------------------------
// Base relocation decoding.

func (lp *layoutPlan) decodeRelocations() error {
	dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC]
	if dd.VirtualAddress == 0 && dd.Size == 0 {
		return nil
	}
	if lp.relocIndex < 0 {
		return errors.New("pe: layout base relocation directory without .reloc")
	}
	rs := &lp.secs[lp.relocIndex]
	if dd.VirtualAddress != rs.rva {
		return errors.New("pe: layout relocation directory not at .reloc start")
	}
	if dd.Size == 0 || dd.Size > rs.size {
		return errors.New("pe: layout relocation directory size invalid")
	}

	relocType := byte(IMAGE_REL_BASED_HIGHLOW)
	if lp.is64 {
		relocType = IMAGE_REL_BASED_DIR64
	}
	seenSites := make(map[uint32]bool)
	pos := uint32(0)
	for pos < dd.Size {
		if pos+8 > dd.Size {
			return errors.New("pe: layout truncated relocation block header")
		}
		blockVA := binary.LittleEndian.Uint32(rs.data[pos:])
		blockSize := binary.LittleEndian.Uint32(rs.data[pos+4:])
		if blockSize < 8 || blockSize%2 != 0 {
			return fmt.Errorf("pe: layout relocation block size %d invalid", blockSize)
		}
		if pos+blockSize > dd.Size {
			return errors.New("pe: layout relocation block exceeds directory")
		}
		nitems := (blockSize - 8) / 2
		for k := uint32(0); k < nitems; k++ {
			epos := pos + 8 + k*2
			val := binary.LittleEndian.Uint16(rs.data[epos:])
			typ := byte(val >> 12)
			off := val & 0x0fff
			if typ == IMAGE_REL_BASED_ABSOLUTE {
				lp.relocs = append(lp.relocs, layoutRelocEntry{oldOffset: rs.raw + epos, typ: typ})
				continue
			}
			if typ != relocType {
				return fmt.Errorf("pe: layout unsupported relocation type %d", typ)
			}
			siteRVA := blockVA + uint32(off)
			if seenSites[siteRVA] {
				return fmt.Errorf("pe: layout duplicate relocation site %#x", siteRVA)
			}
			seenSites[siteRVA] = true

			siteSec, err := lp.sectionForRVA(siteRVA, uint32(lp.ptrWidth()))
			if err != nil {
				return fmt.Errorf("pe: layout relocation site %#x: %v", siteRVA, err)
			}
			if lp.secs[siteSec].isReloc {
				return errors.New("pe: layout relocation site inside .reloc")
			}
			siteOff := int(siteRVA - lp.secs[siteSec].rva)
			var stored uint64
			if lp.is64 {
				stored = binary.LittleEndian.Uint64(lp.secs[siteSec].data[siteOff:])
			} else {
				stored = uint64(binary.LittleEndian.Uint32(lp.secs[siteSec].data[siteOff:]))
			}
			if stored < lp.imageBase {
				return fmt.Errorf("pe: layout relocation site %#x value below ImageBase", siteRVA)
			}
			targetRVA := stored - lp.imageBase
			if targetRVA > math.MaxUint32 {
				return fmt.Errorf("pe: layout relocation target %#x exceeds 32 bits", targetRVA)
			}
			if _, err := lp.sectionForRVA(uint32(targetRVA), 1); err != nil {
				return fmt.Errorf("pe: layout relocation target %#x not raw-backed", targetRVA)
			}
			lp.relocs = append(lp.relocs, layoutRelocEntry{oldOffset: rs.raw + epos, siteRVA: siteRVA, typ: typ})
			lp.payloadFields = append(lp.payloadFields, layoutPayloadField{
				kind: "va", sec: siteSec, secOff: uint32(siteOff),
				width: uint8(lp.ptrWidth()), oldVal: stored, newVal: stored,
			})
		}
		pos += blockSize
	}
	return nil
}

// checkPayloadFields verifies payload fields are unique and never partially
// overlap one another.
func (lp *layoutPlan) checkPayloadFields() error {
	for i := range lp.payloadFields {
		a := &lp.payloadFields[i]
		if uint64(a.secOff)+uint64(a.width) > uint64(lp.secs[a.sec].size) {
			return fmt.Errorf("pe: layout reference at section %d offset %#x exceeds section", a.sec, a.secOff)
		}
		for j := i + 1; j < len(lp.payloadFields); j++ {
			b := &lp.payloadFields[j]
			if a.sec != b.sec {
				continue
			}
			if spanOverlap(a.secOff, uint32(a.width), b.secOff, uint32(b.width)) {
				return fmt.Errorf("pe: layout partially overlapping reference fields in section %d", a.sec)
			}
		}
	}
	return nil
}

// ---------------------------------------------------------------------------
// Placement and rebuild.

func (lp *layoutPlan) finish(plan LayoutMutation) error {
	nsec := len(lp.secs)
	lp.newRaw = make([]uint32, nsec)
	lp.newRVA = make([]uint32, nsec)
	lp.newSize = make([]uint32, nsec)
	lp.newVS = make([]uint32, nsec)
	lp.patches = make([][]layoutPatch, nsec)

	// Relocation reservation uses the non-padding entry count, but only when the
	// .reloc section actually backs the base relocation directory. A .reloc
	// without that directory is an ordinary section whose bytes are preserved.
	lp.relocActive = lp.relocIndex >= 0 && lp.oldDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress != 0
	nonPad := uint64(0)
	for _, e := range lp.relocs {
		if e.typ != IMAGE_REL_BASED_ABSOLUTE {
			nonPad++
		}
	}
	if lp.relocActive {
		base := uint64(lp.secs[lp.relocIndex].size)
		if budget := nonPad * layoutRelocHdr; budget > base {
			base = budget
		}
		if base > math.MaxUint32 {
			return errors.New("pe: layout relocation reservation overflow")
		}
		lp.relocReserve = align32(uint32(base), lp.fileAlign)
	}

	// File placement.
	cursor := uint64(lp.headerSize)
	for _, idx := range plan.FileOrder {
		cursor = addUnits(cursor, plan.RawPad[idx], lp.fileAlign)
		if cursor > math.MaxUint32 {
			return errors.New("pe: layout raw placement overflow")
		}
		lp.newRaw[idx] = uint32(cursor)
		size := uint64(lp.secs[idx].size)
		if idx == lp.relocIndex && lp.relocActive {
			size = uint64(lp.relocReserve)
		}
		cursor += size
		if cursor > math.MaxUint32 {
			return errors.New("pe: layout raw placement overflow")
		}
	}
	rawEnd := cursor

	// Virtual placement.
	vcursor := uint64(align32(lp.headerSize, lp.sectionAlign))
	for _, idx := range plan.VirtualOrder {
		vcursor = addUnits(vcursor, plan.VirtualPad[idx], lp.sectionAlign)
		if vcursor > math.MaxUint32 {
			return errors.New("pe: layout virtual placement overflow")
		}
		lp.newRVA[idx] = uint32(vcursor)
		vsize := uint64(lp.secs[idx].vsize)
		if idx == lp.relocIndex && lp.relocActive {
			vsize = uint64(lp.relocReserve)
		}
		step := vsize
		if uint64(lp.secs[idx].size) > step {
			step = uint64(lp.secs[idx].size)
		}
		vcursor += uint64(align32(uint32(step), lp.sectionAlign))
		if vcursor > math.MaxUint32 {
			return errors.New("pe: layout virtual placement overflow")
		}
	}
	if vcursor > math.MaxUint32-uint64(lp.sectionAlign) {
		return errors.New("pe: layout SizeOfImage overflow")
	}
	lp.sizeOfImage = align32(uint32(vcursor), lp.sectionAlign)

	for i := range lp.secs {
		lp.newSize[i] = lp.secs[i].size
		lp.newVS[i] = lp.secs[i].vsize
	}
	if lp.relocActive && lp.relocReserve > 0 {
		lp.newSize[lp.relocIndex] = lp.relocReserve
		lp.newVS[lp.relocIndex] = lp.relocReserve
	}

	// Validate complete padded size before any allocation or output.
	if rawEnd > uint64(plan.MaxOutput) {
		return fmt.Errorf("pe: layout output %d exceeds MaxOutput %d", rawEnd, plan.MaxOutput)
	}

	// Rewrite payload fields.
	rvaMap := func(old uint32) (uint32, error) {
		si, err := lp.sectionForRVA(old, 1)
		if err != nil {
			return 0, err
		}
		return lp.newRVA[si] + (old - lp.secs[si].rva), nil
	}
	for i := range lp.payloadFields {
		f := &lp.payloadFields[i]
		switch f.kind {
		case "rva":
			nv, err := rvaMap(uint32(f.oldVal))
			if err != nil {
				return fmt.Errorf("pe: layout reference in section %d at %#x: %v", f.sec, f.secOff, err)
			}
			f.newVal = uint64(nv)
		case "va":
			target := uint32(f.oldVal - lp.imageBase)
			nv, err := rvaMap(target)
			if err != nil {
				return err
			}
			val := lp.imageBase + uint64(nv)
			if !lp.is64 && val > math.MaxUint32 {
				return fmt.Errorf("pe: layout rewritten PE32 VA %#x overflows 32 bits", val)
			}
			f.newVal = val
		default:
			return fmt.Errorf("pe: layout unknown reference kind %q", f.kind)
		}
		lp.patches[f.sec] = append(lp.patches[f.sec], layoutPatch{off: f.secOff, width: f.width, val: f.newVal})
	}

	// Rebuild the base relocation table.
	if err := lp.buildRelocTable(rvaMap); err != nil {
		return err
	}
	if lp.relocActive && lp.relocSize > lp.relocReserve {
		return fmt.Errorf("pe: layout rebuilt relocation table %d exceeds reservation %d", lp.relocSize, lp.relocReserve)
	}

	// Directories, entry point, SizeOfHeaders/Image.
	lp.newDirs = lp.oldDirs
	if dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_IMPORT]; dd.VirtualAddress != 0 {
		nv, err := rvaMap(dd.VirtualAddress)
		if err != nil {
			return fmt.Errorf("pe: layout import directory: %v", err)
		}
		lp.newDirs[IMAGE_DIRECTORY_ENTRY_IMPORT] = DataDirectory{VirtualAddress: nv, Size: dd.Size}
	}
	if dd := lp.oldDirs[IMAGE_DIRECTORY_ENTRY_IAT]; dd.VirtualAddress != 0 {
		nv, err := rvaMap(dd.VirtualAddress)
		if err != nil {
			return fmt.Errorf("pe: layout IAT directory: %v", err)
		}
		lp.newDirs[IMAGE_DIRECTORY_ENTRY_IAT] = DataDirectory{VirtualAddress: nv, Size: dd.Size}
	}
	if lp.oldDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress != 0 {
		if lp.relocSize == 0 {
			lp.newDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC] = DataDirectory{}
		} else {
			lp.newDirs[IMAGE_DIRECTORY_ENTRY_BASERELOC] = DataDirectory{VirtualAddress: lp.newRVA[lp.relocIndex], Size: lp.relocSize}
		}
	}
	lp.newEntry = 0
	if lp.entryPoint != 0 {
		nv, err := rvaMap(lp.entryPoint)
		if err != nil {
			return fmt.Errorf("pe: layout entry point: %v", err)
		}
		lp.newEntry = nv
	}
	return nil
}

func addUnits(cursor uint64, units uint32, align uint32) uint64 {
	return cursor + uint64(units)*uint64(align)
}

func (lp *layoutPlan) buildRelocTable(rvaMap func(uint32) (uint32, error)) error {
	type item struct {
		e    *layoutRelocEntry
		page uint32
		off  uint32
	}
	items := make([]item, 0, len(lp.relocs))
	for i := range lp.relocs {
		e := &lp.relocs[i]
		if e.typ == IMAGE_REL_BASED_ABSOLUTE {
			continue
		}
		nv, err := rvaMap(e.siteRVA)
		if err != nil {
			return fmt.Errorf("pe: layout relocation site %#x: %v", e.siteRVA, err)
		}
		e.newSite = nv
		items = append(items, item{e: e, page: nv &^ 0x0fff, off: nv & 0x0fff})
	}
	sort.SliceStable(items, func(i, j int) bool {
		if items[i].page != items[j].page {
			return items[i].page < items[j].page
		}
		return items[i].off < items[j].off
	})

	var out bytes.Buffer
	relocRaw := uint32(0)
	if lp.relocIndex >= 0 {
		relocRaw = lp.newRaw[lp.relocIndex]
	}
	for i := 0; i < len(items); {
		page := items[i].page
		j := i
		for j < len(items) && items[j].page == page {
			j++
		}
		count := j - i
		padded := count
		if padded%2 != 0 {
			padded++
		}
		var hdr [8]byte
		binary.LittleEndian.PutUint32(hdr[0:], page)
		binary.LittleEndian.PutUint32(hdr[4:], uint32(8+padded*2))
		out.Write(hdr[:])
		blockStart := out.Len()
		for k := i; k < j; k++ {
			items[k].e.newOffset = relocRaw + uint32(blockStart+(k-i)*2)
			var b [2]byte
			binary.LittleEndian.PutUint16(b[:], uint16(items[k].e.typ)<<12|uint16(items[k].off))
			out.Write(b[:])
		}
		if padded > count {
			out.Write([]byte{0, 0})
		}
		i = j
	}
	lp.relocTable = out.Bytes()
	lp.relocSize = uint32(out.Len())
	return nil
}

// ---------------------------------------------------------------------------
// Report construction.

func (lp *layoutPlan) buildReport(plan LayoutMutation) (LayoutReport, error) {
	report := LayoutReport{}

	report.Sections = make([]LayoutSection, len(lp.secs))
	for i := range lp.secs {
		report.Sections[i] = LayoutSection{
			Section:        i,
			OldRaw:         lp.secs[i].raw,
			NewRaw:         lp.newRaw[i],
			OldRVA:         lp.secs[i].rva,
			NewRVA:         lp.newRVA[i],
			OldSize:        lp.secs[i].size,
			NewSize:        lp.newSize[i],
			OldVirtualSize: lp.secs[i].vsize,
			NewVirtualSize: lp.newVS[i],
		}
	}

	var refs []LayoutReference
	// Section PointerToRawData fields (file references) in section headers.
	for i := range lp.secs {
		off := lp.secTableOff + uint32(i)*uint32(binary.Size(SectionHeader32{})) + 20
		refs = append(refs, LayoutReference{
			Kind: "file", OldOffset: off, NewOffset: off, Width: 4,
			OldValue: uint64(lp.secs[i].raw), NewValue: uint64(lp.newRaw[i]),
		})
	}
	// Entry point and supported directory addresses, when nonzero.
	if lp.entryPoint != 0 {
		off := lp.optOff + 16
		refs = append(refs, LayoutReference{
			Kind: "rva", OldOffset: off, NewOffset: off, Width: 4,
			OldValue: uint64(lp.entryPoint), NewValue: uint64(lp.newEntry),
		})
	}
	dirsBase := uint32(0)
	if lp.is64 {
		dirsBase = uint32(binary.Size(OptionalHeader64{})) - 16*8
	} else {
		dirsBase = uint32(binary.Size(OptionalHeader32{})) - 16*8
	}
	for _, di := range []int{IMAGE_DIRECTORY_ENTRY_IMPORT, IMAGE_DIRECTORY_ENTRY_IAT, IMAGE_DIRECTORY_ENTRY_BASERELOC} {
		old := lp.oldDirs[di]
		if old.VirtualAddress == 0 {
			continue
		}
		off := lp.optOff + dirsBase + uint32(di)*8
		refs = append(refs, LayoutReference{
			Kind: "rva", OldOffset: off, NewOffset: off, Width: 4,
			OldValue: uint64(old.VirtualAddress), NewValue: uint64(lp.newDirs[di].VirtualAddress),
		})
	}
	// Payload fields.
	for i := range lp.payloadFields {
		f := &lp.payloadFields[i]
		off := lp.secs[f.sec].raw + f.secOff
		noff := lp.newRaw[f.sec] + f.secOff
		refs = append(refs, LayoutReference{
			Kind: f.kind, OldOffset: off, NewOffset: noff, Width: f.width,
			OldValue: f.oldVal, NewValue: f.newVal,
		})
	}
	sort.SliceStable(refs, func(i, j int) bool { return refs[i].OldOffset < refs[j].OldOffset })
	// Verify increasing, unique physical fields.
	for i := 1; i < len(refs); i++ {
		if refs[i].OldOffset <= refs[i-1].OldOffset {
			return LayoutReport{}, fmt.Errorf("pe: layout duplicate or unordered reference at %#x", refs[i].OldOffset)
		}
	}
	report.References = refs

	// Relocations in increasing original entry offset order.
	for i := range lp.relocs {
		e := &lp.relocs[i]
		if e.typ == IMAGE_REL_BASED_ABSOLUTE {
			continue
		}
		report.Relocations = append(report.Relocations, LayoutRelocation{
			OldEntryOffset: e.oldOffset,
			NewEntryOffset: e.newOffset,
			OldSiteRVA:     e.siteRVA,
			NewSiteRVA:     e.newSite,
		})
	}
	for i := 1; i < len(report.Relocations); i++ {
		if report.Relocations[i].OldEntryOffset <= report.Relocations[i-1].OldEntryOffset {
			return LayoutReport{}, errors.New("pe: layout relocation report not ordered")
		}
	}

	// Deliberate fault.
	if plan.FaultIndex >= len(refs) {
		return LayoutReport{}, fmt.Errorf("pe: layout FaultIndex %d out of range [0,%d)", plan.FaultIndex, len(refs))
	}
	if plan.FaultIndex >= 0 {
		ref := &refs[plan.FaultIndex]
		width := ref.Width
		var after uint64
		if width == 4 {
			after = math.MaxUint32
		} else {
			after = math.MaxUint64
		}
		report.Fault = &LayoutFault{
			Field:  plan.FaultIndex,
			Offset: ref.NewOffset,
			Width:  width,
			Before: ref.NewValue,
			After:  after,
		}
	}
	return report, nil
}

// ---------------------------------------------------------------------------
// Variant construction.

func (lp *layoutPlan) buildVariant(f *File, report LayoutReport) (*File, error) {
	v := new(File)
	v.DosHeader = f.DosHeader
	v.DosExists = f.DosExists
	v.DosStub = f.DosStub
	if f.RichHeader != nil {
		v.RichHeader = append([]byte(nil), f.RichHeader...)
	}
	v.FileHeader = f.FileHeader
	v.FileHeader.NumberOfSections = uint16(len(lp.secs))
	v.FileHeader.PointerToSymbolTable = 0
	v.FileHeader.NumberOfSymbols = 0
	v.LayoutHeader()

	// Optional header deep copy with updated placement fields.
	switch hdr := f.OptionalHeader.(type) {
	case *OptionalHeader32:
		c := *hdr
		c.DataDirectory = lp.newDirs
		c.AddressOfEntryPoint = lp.newEntry
		c.SizeOfImage = lp.sizeOfImage
		c.SizeOfHeaders = lp.headerSize
		v.OptionalHeader = &c
	case *OptionalHeader64:
		c := *hdr
		c.DataDirectory = lp.newDirs
		c.AddressOfEntryPoint = lp.newEntry
		c.SizeOfImage = lp.sizeOfImage
		c.SizeOfHeaders = lp.headerSize
		v.OptionalHeader = &c
	default:
		return nil, errors.New("pe: layout variant optional header type")
	}

	// Sections, in original index order.
	v.Sections = make([]*Section, len(lp.secs))
	for i := range lp.secs {
		data := append([]byte(nil), lp.secs[i].data...)
		if i == lp.relocIndex && lp.relocActive {
			data = make([]byte, lp.relocReserve)
			copy(data, lp.relocTable)
		} else {
			for _, p := range lp.patches[i] {
				switch p.width {
				case 4:
					binary.LittleEndian.PutUint32(data[p.off:], uint32(p.val))
				case 8:
					binary.LittleEndian.PutUint64(data[p.off:], p.val)
				}
			}
		}
		s := &Section{SectionHeader: f.Sections[i].SectionHeader}
		s.VirtualSize = lp.newVS[i]
		s.VirtualAddress = lp.newRVA[i]
		s.Size = lp.newSize[i]
		s.Offset = lp.newRaw[i]
		s.PointerToRelocations = 0
		s.NumberOfRelocations = 0
		s.PointerToLineNumbers = 0
		s.NumberOfLineNumbers = 0
		s.Replace(bytes.NewReader(data), int64(len(data)))
		v.Sections[i] = s
	}

	// Deep-copy the planned base relocation table for introspection.
	v.BaseRelocationTable = lp.cloneRelocationTable()

	v.memoryView = false
	v.layoutOrigin = nil
	v.closer = nil
	v.layoutState = &layoutWriterState{
		peHeaderOffset: int64(lp.oldELfanew),
		fileAlignment:  lp.fileAlign,
	}
	for i, sec := range v.Sections {
		v.layoutState.placement = append(v.layoutState.placement, layoutPlannedSection{
			offset: sec.Offset,
			rva:    sec.VirtualAddress,
			size:   sec.Size,
			vsize:  sec.VirtualSize,
		})
		_ = i
	}
	if report.Fault != nil {
		v.layoutState.fault = report.Fault
	}
	return v, nil
}

// applyTo re-asserts the planned section placement on f and validates it.
// Legacy Bytes callers keep their current behavior; only variants take this
// path, so an edited variant cannot silently misplace physical bytes.
func (s *layoutWriterState) applyTo(f *File) error {
	if s == nil {
		return nil
	}
	if len(s.placement) != len(f.Sections) {
		return fmt.Errorf("pe: layout variant has %d sections, plan has %d", len(f.Sections), len(s.placement))
	}
	for i, sec := range f.Sections {
		p := s.placement[i]
		if sec.Offset != p.offset || sec.VirtualAddress != p.rva || sec.Size != p.size || sec.VirtualSize != p.vsize {
			return fmt.Errorf("pe: layout variant section %q was edited after planning", sec.Name)
		}
		if sec.Offset == 0 || sec.Size == 0 {
			return fmt.Errorf("pe: layout variant section %q has no placement", sec.Name)
		}
		if sec.Offset%uint32(s.fileAlignment) != 0 {
			return fmt.Errorf("pe: layout variant section %q misaligned", sec.Name)
		}
	}
	return nil
}

// LayoutHeader reconciles the file header's optional-header size with the
// selected optional header type.
func (f *File) LayoutHeader() {
	switch f.OptionalHeader.(type) {
	case *OptionalHeader32:
		f.FileHeader.SizeOfOptionalHeader = uint16(binary.Size(OptionalHeader32{}))
	case *OptionalHeader64:
		f.FileHeader.SizeOfOptionalHeader = uint16(binary.Size(OptionalHeader64{}))
	}
}

func (lp *layoutPlan) cloneRelocationTable() *[]RelocationTableEntry {
	if lp.relocSize == 0 {
		empty := []RelocationTableEntry{}
		return &empty
	}
	r := bytes.NewReader(lp.relocTable)
	var blocks []RelocationTableEntry
	read := uint32(0)
	for read < lp.relocSize {
		var blk RelocationBlock
		if err := binary.Read(r, binary.LittleEndian, &blk); err != nil {
			break
		}
		if blk.SizeOfBlock < 8 {
			break
		}
		items := make([]BlockItem, (blk.SizeOfBlock-8)/2)
		for i := range items {
			var b [2]byte
			if _, err := io.ReadFull(r, b[:]); err != nil {
				return nil
			}
			val := binary.LittleEndian.Uint16(b[:])
			items[i] = BlockItem{Type: byte(val >> 12), Offset: val & 0x0fff}
		}
		blocks = append(blocks, RelocationTableEntry{RelocationBlock: blk, BlockItems: items})
		read += blk.SizeOfBlock
	}
	return &blocks
}

// layoutPatchBytes applies the planned fault to a serialized image.
func (s *layoutWriterState) applyFault(b []byte) []byte {
	if s == nil || s.fault == nil {
		return b
	}
	f := s.fault
	if uint64(f.Offset)+uint64(f.Width) > uint64(len(b)) {
		return b
	}
	switch f.Width {
	case 4:
		binary.LittleEndian.PutUint32(b[f.Offset:], uint32(f.After))
	case 8:
		binary.LittleEndian.PutUint64(b[f.Offset:], f.After)
	}
	return b
}

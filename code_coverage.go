package macho

// Offline code-coverage audit of an embedded Mach-O code signature.
//
// AuditCodeCoverage re-derives, for every recognized CodeDirectory in the
// LC_CODE_SIGNATURE SuperBlob, the exact slot-to-file mapping (ordinary pages
// or a packed scatter vector), reads the real file bytes each slot hashes,
// and compares the freshly computed digest with the stored one. It never
// executes the image, touches the keychain, or judges certificate trust.

import (
	"bytes"
	"crypto/sha1"
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"math/bits"
	"slices"

	cstypes "github.com/blacktop/go-macho/pkg/codesign/types"
	"github.com/blacktop/go-macho/types"
)

// Coverage states used in CodePage.State and CoverageState.State.
const (
	coverageMatch       = "match"
	coverageMismatch    = "mismatch"
	coverageUncovered   = "uncovered"
	coverageUnsupported = "unsupported"
	coverageUnsigned    = "unsigned"
)

// CodeCoverageReport is the result of File.AuditCodeCoverage.
type CodeCoverageReport struct {
	// Directories describes every recognized CodeDirectory in physical
	// SuperBlob index order (primary slot 0 first, then alternates).
	Directories []DirectoryAudit
	// Regions is the common refinement of the file-backed executable
	// segment ranges against every directory's page/run boundaries.
	Regions []CoverageRegion
}

// DirectoryAudit explains one CodeDirectory independently of the others.
type DirectoryAudit struct {
	Index      int    // physical order of CodeDirectory entries in the SuperBlob
	SlotType   uint32 // original SuperBlob index type
	BlobOffset uint64 // absolute file offset of the CodeDirectory magic
	CodeLimit  uint64 // effective code limit (CodeLimit64 when present and nonzero)
	HashType   uint8  // directory's declared hash algorithm
	Pages      []CodePage
	// Unsupported is empty when the directory mapping is fully supported;
	// otherwise it explains why the whole mapping is unsupported.
	Unsupported string
}

// CodePage pairs one packed hash slot with the exact file range it protects.
type CodePage struct {
	Slot                         uint32
	FileOffset, Size, HashOffset uint64 // HashOffset points to stored digest bytes
	ScatterIndex                 int    // -1 for a contiguous mapping
	ScatterOffset                uint64 // absolute file offset, zero when absent
	Expected, Actual             []byte
	State                        string // match, mismatch, uncovered, unsupported
}

// CoverageState is one directory's verdict for a CoverageRegion.
type CoverageState struct {
	DirectoryIndex int
	State          string
	Slots          []uint32 // exact contributing hash slots; empty for uncovered/unsigned
}

// CoverageRegion is a maximal run of executable, file-backed bytes with one
// consistent per-directory state vector.
type CoverageRegion struct {
	SegmentIndex int // zero-based among segment commands, not load commands
	FileOffset   uint64
	VMAddress    uint64
	Size         uint64
	Directories  []CoverageState
}

// AuditCodeCoverage re-reads the original source and reports which CodeDirectory
// hash slots protect the executable bytes. It does not modify the input, never
// accumulates state between calls, and returns slices that own their data and
// remain valid after File.Close.
func (f *File) AuditCodeCoverage() (report *CodeCoverageReport, err error) {
	defer func() {
		if r := recover(); r != nil {
			err = fmt.Errorf("code coverage audit failed internally: %v", r)
		}
	}()

	if f.Magic != types.Magic32 && f.Magic != types.Magic64 {
		return nil, fmt.Errorf("code coverage audit supports thin Mach-O32/64 only, got magic %#x", uint32(f.Magic))
	}
	if f.ByteOrder != binary.LittleEndian {
		return nil, fmt.Errorf("code coverage audit supports little-endian Mach-O only")
	}

	execRanges, err := f.executableFileRanges()
	if err != nil {
		return nil, err
	}

	sig := f.codeSignatureLoad()
	if sig == nil {
		return f.unsignedReport(execRanges), nil
	}
	if f.codeSignatureLoadCount() > 1 {
		return nil, fmt.Errorf("malformed Mach-O: duplicate LC_CODE_SIGNATURE commands (singleton load command appears more than once)")
	}

	// Re-read the signature from the original source rather than trusting any
	// cached parse; offsets in the load command are absolute for a thin image.
	if sig.Size == 0 {
		return nil, fmt.Errorf("malformed LC_CODE_SIGNATURE at file offset %#x: zero size", sig.Offset)
	}
	sigEnd, ok := add64(uint64(sig.Offset), uint64(sig.Size))
	if !ok {
		return nil, fmt.Errorf("malformed LC_CODE_SIGNATURE at file offset %#x: offset+size overflows", sig.Offset)
	}
	sigBytes, rerr := readAtChecked(f.sr, uint64(sig.Size), int64(sig.Offset))
	if rerr != nil {
		return nil, fmt.Errorf("failed to read code signature at file offset [%#x,%#x): %v", sig.Offset, sigEnd, rerr)
	}

	dirs, err := auditDirectories(sigBytes, uint64(sig.Offset), f.sr)
	if err != nil {
		return nil, err
	}
	if len(dirs) == 0 {
		// A signature SuperBlob carrying no CodeDirectory authenticates nothing.
		return f.unsignedReport(execRanges), nil
	}

	regions := buildCoverageRegions(execRanges, dirs)
	return &CodeCoverageReport{Directories: dirs, Regions: regions}, nil
}

// execRange is one executable segment's file-backed span plus its VM origin.
type execRange struct {
	segmentIndex int
	fileOffset   uint64
	size         uint64
	vmAddress    uint64 // VM address at fileOffset
}

// executableFileRanges returns file-backed [Offset, Offset+Filesz) spans of
// executable segments, in load order, indexed among segment commands.
func (f *File) executableFileRanges() ([]execRange, error) {
	var ranges []execRange
	segIndex := -1
	for _, l := range f.Loads {
		seg, ok := l.(*Segment)
		if !ok {
			continue
		}
		segIndex++
		if !seg.Prot.Execute() || seg.Filesz == 0 {
			continue
		}
		if seg.Filesz > seg.Memsz {
			return nil, fmt.Errorf("malformed segment %q at file offset %#x: Filesz %#x exceeds Memsz %#x",
				seg.Name, seg.Offset, seg.Filesz, seg.Memsz)
		}
		if _, ok := add64(seg.Offset, seg.Filesz); !ok {
			return nil, fmt.Errorf("malformed segment %q: Offset %#x + Filesz %#x overflows",
				seg.Name, seg.Offset, seg.Filesz)
		}
		ranges = append(ranges, execRange{
			segmentIndex: segIndex,
			fileOffset:   seg.Offset,
			size:         seg.Filesz,
			vmAddress:    seg.Addr, // FileOffset == seg.Offset for the segment start
		})
	}
	return ranges, nil
}

func (f *File) unsignedReport(ranges []execRange) *CodeCoverageReport {
	report := &CodeCoverageReport{}
	for _, r := range ranges {
		report.Regions = append(report.Regions, CoverageRegion{
			SegmentIndex: r.segmentIndex,
			FileOffset:   r.fileOffset,
			VMAddress:    r.vmAddress,
			Size:         r.size,
			Directories: []CoverageState{{
				DirectoryIndex: -1,
				State:          coverageUnsigned,
				Slots:          nil,
			}},
		})
	}
	return report
}

func (f *File) codeSignatureLoad() *CodeSignature {
	for _, l := range f.Loads {
		if s, ok := l.(*CodeSignature); ok {
			return s
		}
	}
	return nil
}

func (f *File) codeSignatureLoadCount() int {
	n := 0
	for _, l := range f.Loads {
		if _, ok := l.(*CodeSignature); ok {
			n++
		}
	}
	return n
}

// sbIndexEntry is one validated SuperBlob index record.
type sbIndexEntry struct {
	typ uint32
	off uint32
}

// auditDirectories validates the SuperBlob and every CodeDirectory it
// recognizes, computes each page digest from real file bytes, and returns
// fully populated DirectoryAudit values in physical index order.
func auditDirectories(sig []byte, sigBase uint64, rd types.MachoReader) ([]DirectoryAudit, error) {
	if len(sig) < 12 {
		return nil, fmt.Errorf("malformed code signature at file offset %#x: %d bytes shorter than SuperBlob header", sigBase, len(sig))
	}
	magic := binary.BigEndian.Uint32(sig[0:4])
	if cstypes.Magic(magic) != cstypes.MAGIC_EMBEDDED_SIGNATURE {
		return nil, fmt.Errorf("malformed code signature at file offset %#x: bad SuperBlob magic %#x", sigBase, magic)
	}
	sbLength := binary.BigEndian.Uint32(sig[4:8])
	count := binary.BigEndian.Uint32(sig[8:12])
	if uint64(sbLength) != uint64(len(sig)) {
		return nil, fmt.Errorf("malformed SuperBlob at file offset %#x: declared length %d != available %d bytes",
			sigBase, sbLength, len(sig))
	}
	indexBytes, ok := mul64(uint64(count), 8)
	if !ok {
		return nil, fmt.Errorf("malformed SuperBlob at file offset %#x: index count %d overflows", sigBase, count)
	}
	indexEnd, ok := add64(12, indexBytes)
	if !ok || indexEnd > uint64(len(sig)) {
		return nil, fmt.Errorf("malformed SuperBlob at file offset %#x: index count %d overruns available %d bytes",
			sigBase, count, len(sig))
	}

	entries := make([]sbIndexEntry, 0, count)
	seenTypes := make(map[uint32]bool)
	for i := uint32(0); i < count; i++ {
		base := 12 + i*8
		ent := sbIndexEntry{
			typ: binary.BigEndian.Uint32(sig[base : base+4]),
			off: binary.BigEndian.Uint32(sig[base+4 : base+8]),
		}
		if ent.off < uint32(indexEnd) {
			return nil, fmt.Errorf("malformed SuperBlob index[%d] at file offset %#x: blob offset %#x precedes index end %#x",
				i, sigBase+uint64(base), ent.off, indexEnd)
		}
		if uint64(ent.off)+8 > uint64(len(sig)) {
			return nil, fmt.Errorf("malformed SuperBlob index[%d] at file offset %#x: blob offset %#x cannot hold a header in %d bytes",
				i, sigBase+uint64(base), ent.off, len(sig))
		}
		if seenTypes[ent.typ] {
			return nil, fmt.Errorf("malformed SuperBlob at file offset %#x: duplicate slot type %#x in index[%d]",
				sigBase, ent.typ, i)
		}
		seenTypes[ent.typ] = true
		entries = append(entries, ent)
	}

	// Every blob must be complete and blobs may not alias each other.
	type span struct{ start, end uint64 }
	blobSpans := make([]span, 0, len(entries))
	for i, ent := range entries {
		bhOff := uint64(ent.off)
		blobLen := uint64(binary.BigEndian.Uint32(sig[bhOff+4 : bhOff+8]))
		if blobLen < 8 {
			return nil, fmt.Errorf("malformed blob at SuperBlob index[%d] file offset %#x: length %d below header size",
				i, sigBase+bhOff, blobLen)
		}
		end, ok := add64(bhOff, blobLen)
		if !ok || end > uint64(len(sig)) {
			return nil, fmt.Errorf("malformed blob at SuperBlob index[%d] file offset [%#x,%#x): overruns signature of %d bytes",
				i, sigBase+bhOff, sigBase+end, len(sig))
		}
		for _, prev := range blobSpans {
			if bhOff < prev.end && prev.start < end {
				return nil, fmt.Errorf("malformed SuperBlob: blob at file offset %#x overlaps blob [%#x,%#x)",
					sigBase+bhOff, sigBase+prev.start, sigBase+prev.end)
			}
		}
		blobSpans = append(blobSpans, span{bhOff, end})
	}

	var audits []DirectoryAudit
	dirIndex := -1
	for physical, ent := range entries {
		if !isCodeDirectorySlot(ent.typ) {
			continue
		}
		dirIndex++
		audit, err := auditOneDirectory(sig, sigBase, ent, dirIndex, physical, rd)
		if err != nil {
			return nil, err
		}
		audits = append(audits, audit)
	}
	return audits, nil
}

func isCodeDirectorySlot(typ uint32) bool {
	if typ == uint32(cstypes.CSSLOT_CODEDIRECTORY) {
		return true
	}
	return typ >= uint32(cstypes.CSSLOT_ALTERNATE_CODEDIRECTORIES) &&
		typ <= uint32(cstypes.CSSLOT_ALTERNATE_CODEDIRECTORIES4)
}

// cdFields are the validated scalar fields of one CodeDirectory.
type cdFields struct {
	version       uint32
	hashOffset    uint32
	identOffset   uint32
	nSpecial      uint32
	nCode         uint32
	codeLimit32   uint32
	hashSize      uint8
	hashType      uint8
	pageExp       uint8
	scatterOffset uint32
	teamOffset    uint32
	codeLimit64   uint64
}

func auditOneDirectory(sig []byte, sigBase uint64, ent sbIndexEntry, dirIndex, physical int, rd types.MachoReader) (DirectoryAudit, error) {
	blobRel := uint64(ent.off)
	blobAbs := sigBase + blobRel
	blobLen := uint64(binary.BigEndian.Uint32(sig[blobRel+4 : blobRel+8]))
	blob := sig[blobRel : blobRel+blobLen]

	audit := DirectoryAudit{Index: dirIndex, SlotType: ent.typ, BlobOffset: blobAbs}
	if binary.BigEndian.Uint32(blob[0:4]) != uint32(cstypes.MAGIC_CODEDIRECTORY) {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (SuperBlob index[%d]): bad magic %#x",
			blobAbs, physical, binary.BigEndian.Uint32(blob[0:4]))
	}

	// Earliest fixed header is 44 bytes including the 8-byte blob header.
	if blobLen < 44 {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): length %d below fixed header",
			blobAbs, dirIndex, blobLen)
	}
	h := cdFields{
		version:     binary.BigEndian.Uint32(blob[8:12]),
		hashOffset:  binary.BigEndian.Uint32(blob[16:20]),
		identOffset: binary.BigEndian.Uint32(blob[20:24]),
		nSpecial:    binary.BigEndian.Uint32(blob[24:28]),
		nCode:       binary.BigEndian.Uint32(blob[28:32]),
		codeLimit32: binary.BigEndian.Uint32(blob[32:36]),
		hashSize:    blob[36],
		hashType:    blob[37],
		pageExp:     blob[39],
	}
	audit.HashType = h.hashType

	// Version-gated fixed header portions must fit inside the declared blob.
	minFixed, err := versionFixedSize(h.version)
	if err != nil {
		audit.Unsupported = err.Error()
		audit.Pages = nil
		return audit, nil
	}
	if blobLen < minFixed {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): length %d below version %#x fixed header size %d",
			blobAbs, dirIndex, blobLen, h.version, minFixed)
	}
	if h.version >= 0x20100 {
		h.scatterOffset = binary.BigEndian.Uint32(blob[44:48])
	}
	if h.version >= 0x20200 {
		h.teamOffset = binary.BigEndian.Uint32(blob[48:52])
	}
	if h.version >= 0x20300 {
		h.codeLimit64 = binary.BigEndian.Uint64(blob[56:64])
	}

	// Identifier must be NUL-terminated inside the blob.
	if h.identOffset == 0 || uint64(h.identOffset) >= blobLen {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): identifier offset %#x outside blob of %d bytes",
			blobAbs, dirIndex, h.identOffset, blobLen)
	}
	idEnd := bytes.IndexByte(blob[h.identOffset:], 0)
	if idEnd < 0 {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): identifier at offset %#x has no NUL terminator inside blob ending %#x",
			blobAbs, dirIndex, blobAbs+uint64(h.identOffset), blobAbs+blobLen)
	}
	if h.teamOffset != 0 {
		if uint64(h.teamOffset) >= blobLen {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): team identifier offset %#x outside blob",
				blobAbs, dirIndex, h.teamOffset)
		}
		if bytes.IndexByte(blob[h.teamOffset:], 0) < 0 {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): team identifier at offset %#x has no NUL terminator",
				blobAbs, dirIndex, blobAbs+uint64(h.teamOffset))
		}
	}

	// Hash sizing: known algorithms demand a specific digest width.
	hashSize := uint64(h.hashSize)
	if hashSize == 0 {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): zero HashSize",
			blobAbs, dirIndex)
	}
	algorithmSupported := true
	switch h.hashType {
	case 1: // SHA-1
		if hashSize != 20 {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): SHA-1 HashSize %d, want 20",
				blobAbs, dirIndex, hashSize)
		}
	case 2: // SHA-256
		if hashSize != 32 {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): SHA-256 HashSize %d, want 32",
				blobAbs, dirIndex, hashSize)
		}
	case 3: // SHA-256 truncated to 20 bytes
		if hashSize != 20 {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): truncated SHA-256 HashSize %d, want 20",
				blobAbs, dirIndex, hashSize)
		}
	default:
		algorithmSupported = false
	}

	// Ordinary hash array (special slots immediately precede index zero).
	slotCount, ok := add64(uint64(h.nSpecial), uint64(h.nCode))
	if !ok {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): slot count overflows",
			blobAbs, dirIndex)
	}
	hashBytes, ok := mul64(slotCount, hashSize)
	if !ok {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): hash array size overflows",
			blobAbs, dirIndex)
	}
	specialBytes, ok := mul64(uint64(h.nSpecial), hashSize)
	if !ok {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): special slot size overflows",
			blobAbs, dirIndex)
	}
	if uint64(h.hashOffset) < specialBytes {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): HashOffset %#x below special-slot prefix %#x",
			blobAbs, dirIndex, h.hashOffset, specialBytes)
	}
	arrayEnd, ok := add64(uint64(h.hashOffset), hashBytes)
	if !ok || arrayEnd > blobLen {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): hash array ending %#x overruns blob of %d bytes",
			blobAbs, dirIndex, arrayEnd, blobLen)
	}

	codeLimit := uint64(h.codeLimit32)
	if h.version >= 0x20300 && h.codeLimit64 != 0 {
		codeLimit = h.codeLimit64
	}
	audit.CodeLimit = codeLimit

	// Scatter vector, if present.
	vector, mappingUnsupported, err := parseScatterVector(blob, blobAbs, blobLen, h, dirIndex)
	if err != nil {
		return audit, err
	}

	// Page geometry and slot-count integrity.
	var pageSize uint64
	wantSlots := uint64(0)
	switch {
	case h.pageExp == 0:
		if codeLimit > 0 {
			wantSlots = 1
		}
		if vector.present {
			mappingUnsupported = "PageSize=0 (single infinite page) cannot combine with a scatter vector"
		}
	case h.pageExp > 30:
		mappingUnsupported = fmt.Sprintf("page-size exponent %d exceeds supported profile maximum 30", h.pageExp)
	default:
		pageSize = uint64(1) << h.pageExp
		wantSlots, ok = ceilDiv(codeLimit, pageSize)
		if !ok {
			return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): code slot count overflows for CodeLimit %#x page size %#x",
				blobAbs, dirIndex, codeLimit, pageSize)
		}
	}

	// An explicitly unsupported mapping dominates: report the whole executable
	// range unsupported instead of guessing remappings or failing later checks.
	if mappingUnsupported != "" {
		audit.Unsupported = mappingUnsupported
		return audit, nil
	}

	if wantSlots != uint64(h.nCode) {
		return audit, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): NCodeSlots %d != ceil(CodeLimit %#x / pageSize %#x) = %d",
			blobAbs, dirIndex, h.nCode, codeLimit, pageSize, wantSlots)
	}

	mappings, err := buildPageMappings(h, vector, pageSize, codeLimit, blobAbs, dirIndex)
	if err != nil {
		return audit, err
	}

	pages := make([]CodePage, 0, len(mappings))
	for _, m := range mappings {
		storedOff := blobAbs + uint64(h.hashOffset) + uint64(m.slot)*hashSize
		expected := append([]byte(nil), blob[uint64(h.hashOffset)+uint64(m.slot)*hashSize:][:hashSize]...)
		page := CodePage{
			Slot:          m.slot,
			FileOffset:    m.fileOffset,
			Size:          m.size,
			HashOffset:    storedOff,
			ScatterIndex:  m.scatterIndex,
			ScatterOffset: m.scatterOffset,
			Expected:      expected,
		}
		data, rerr := readAtChecked(rd, m.size, int64(m.fileOffset))
		if rerr != nil {
			return audit, fmt.Errorf("directory %d slot %d: short read of page file range [%#x,%#x) (signature blob at %#x): %v",
				dirIndex, m.slot, m.fileOffset, m.fileOffset+m.size, blobAbs, rerr)
		}
		if algorithmSupported {
			page.Actual = computePageDigest(h.hashType, data)
		}
		switch {
		case !algorithmSupported:
			page.State = coverageUnsupported
		case isZeroDigest(expected):
			page.State = coverageUncovered
		case bytes.Equal(expected, page.Actual):
			page.State = coverageMatch
		default:
			page.State = coverageMismatch
		}
		pages = append(pages, page)
	}
	audit.Pages = pages
	return audit, nil
}

// versionFixedSize returns the minimum blob size for the declared version.
func versionFixedSize(version uint32) (uint64, error) {
	const blobHeader = 8
	switch {
	case version < 0x20001 || version > 0x20600:
		return 0, fmt.Errorf("unsupported CodeDirectory version %#x (supported profile: 0x20001..0x20600)", version)
	case version < 0x20100:
		return blobHeader + 36, nil
	case version < 0x20200:
		return blobHeader + 36 + 4, nil
	case version < 0x20300:
		return blobHeader + 36 + 4 + 4, nil
	case version < 0x20400:
		return blobHeader + 36 + 4 + 4 + 12, nil
	case version < 0x20500:
		return blobHeader + 36 + 4 + 4 + 12 + 24, nil
	case version < 0x20600:
		return blobHeader + 36 + 4 + 4 + 12 + 24 + 8, nil
	default:
		return blobHeader + 36 + 4 + 4 + 12 + 24 + 8 + 12, nil
	}
}

// scatterVec is the validated scatter vector plus structural flags.
type scatterVec struct {
	present bool
	records []cstypes.ScatterEntry
}

func parseScatterVector(blob []byte, blobAbs, blobLen uint64, h cdFields, dirIndex int) (scatterVec, string, error) {
	var vec scatterVec
	if h.scatterOffset == 0 {
		return vec, "", nil
	}
	if uint64(h.scatterOffset)+24 > blobLen {
		return vec, "", fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter vector at offset %#x cannot hold a 24-byte record in blob of %d bytes",
			blobAbs, dirIndex, h.scatterOffset, blobLen)
	}
	vec.present = true
	unsupported := ""
	cursor := uint64(h.scatterOffset)
	var lastPageEnd uint64
	haveRun := false
	usedPages := uint64(0)
	recordIndex := 0
	for {
		if cursor+24 > blobLen {
			return vec, "", fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter vector at file offset %#x missing Count=0 terminator before blob end %#x",
				blobAbs, dirIndex, blobAbs+cursor, blobAbs+blobLen)
		}
		rec := cstypes.ScatterEntry{
			Count:        binary.BigEndian.Uint32(blob[cursor : cursor+4]),
			Base:         binary.BigEndian.Uint32(blob[cursor+4 : cursor+8]),
			TargetOffset: binary.BigEndian.Uint64(blob[cursor+8 : cursor+16]),
			Spare:        binary.BigEndian.Uint64(blob[cursor+16 : cursor+24]),
			Index:        recordIndex,
			Offset:       blobAbs + cursor,
		}
		if rec.Count == 0 {
			vec.records = append(vec.records, rec)
			break
		}
		if rec.TargetOffset != 0 {
			unsupported = fmt.Sprintf("scatter record %d at file offset %#x uses TargetOffset %#x, which this profile cannot remap",
				recordIndex, rec.Offset, rec.TargetOffset)
		}
		if rec.Spare != 0 {
			unsupported = fmt.Sprintf("scatter record %d at file offset %#x has nonzero reserved spare %#x",
				recordIndex, rec.Offset, rec.Spare)
		}
		runStart := uint64(rec.Base)
		runEnd, ok := add64(runStart, uint64(rec.Count))
		if !ok {
			return vec, "", fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter record %d Base %#x + Count %d overflows",
				blobAbs, dirIndex, recordIndex, rec.Base, rec.Count)
		}
		if haveRun && runStart < lastPageEnd {
			return vec, "", fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter record %d at file offset %#x overlaps or reorders runs (page %#x < previous end %#x)",
				blobAbs, dirIndex, recordIndex, rec.Offset, rec.Base, lastPageEnd)
		}
		usedPages, ok = add64(usedPages, uint64(rec.Count))
		if !ok || usedPages > uint64(h.nCode) {
			return vec, "", fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter run page count %d exceeds NCodeSlots %d",
				blobAbs, dirIndex, usedPages, h.nCode)
		}
		lastPageEnd = runEnd
		haveRun = true
		vec.records = append(vec.records, rec)
		recordIndex++
		cursor += 24
	}
	return vec, unsupported, nil
}

// pageMapping is one packed hash slot's resolved file range.
type pageMapping struct {
	slot          uint32
	fileOffset    uint64
	size          uint64
	scatterIndex  int
	scatterOffset uint64
}

func buildPageMappings(h cdFields, vec scatterVec, pageSize, codeLimit uint64, blobAbs uint64, dirIndex int) ([]pageMapping, error) {
	if !vec.present {
		if h.pageExp == 0 {
			if codeLimit == 0 {
				return nil, nil
			}
			return []pageMapping{{slot: 0, fileOffset: 0, size: codeLimit, scatterIndex: -1}}, nil
		}
		out := make([]pageMapping, 0, h.nCode)
		for i := uint32(0); i < h.nCode; i++ {
			start, ok := mul64(uint64(i), pageSize)
			if !ok || start >= codeLimit {
				return nil, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): page slot %d start overflows CodeLimit %#x",
					blobAbs, dirIndex, i, codeLimit)
			}
			end, ok := add64(start, pageSize)
			if !ok {
				return nil, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): page slot %d end overflows",
					blobAbs, dirIndex, i)
			}
			if end > codeLimit {
				end = codeLimit // short final page uses the real remainder
			}
			out = append(out, pageMapping{
				slot:         i,
				fileOffset:   start,
				size:         end - start,
				scatterIndex: -1,
			})
		}
		return out, nil
	}

	// Packed hash slots are consumed sequentially across nonterminal entries.
	var out []pageMapping
	var slot uint32
	for _, rec := range vec.records {
		if rec.Count == 0 {
			continue
		}
		for k := uint32(0); k < rec.Count; k++ {
			page := uint64(rec.Base) + uint64(k)
			start, ok := mul64(page, pageSize)
			if !ok {
				return nil, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter page %d overflows",
					blobAbs, dirIndex, page)
			}
			if start >= codeLimit {
				return nil, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter page %d at file offset %#x starts at/after CodeLimit %#x",
					blobAbs, dirIndex, page, start, codeLimit)
			}
			end, ok := add64(start, pageSize)
			if !ok {
				return nil, fmt.Errorf("malformed CodeDirectory at file offset %#x (directory %d): scatter page %d end overflows",
					blobAbs, dirIndex, page)
			}
			if end > codeLimit {
				end = codeLimit // clip only the final mapped page
			}
			out = append(out, pageMapping{
				slot:          slot,
				fileOffset:    start,
				size:          end - start,
				scatterIndex:  rec.Index,
				scatterOffset: rec.Offset,
			})
			slot++
		}
	}
	return out, nil
}

func computePageDigest(hashType uint8, data []byte) []byte {
	switch hashType {
	case 1:
		h := sha1.New()
		h.Write(data)
		return h.Sum(nil)
	case 2:
		h := sha256.New()
		h.Write(data)
		return h.Sum(nil)
	case 3:
		h := sha256.New()
		h.Write(data)
		return h.Sum(nil)[:20]
	default:
		return nil
	}
}

func isZeroDigest(b []byte) bool {
	for _, x := range b {
		if x != 0 {
			return false
		}
	}
	return true
}

// buildCoverageRegions splits each executable span at every directory's
// page/run boundaries, attaches per-directory verdicts, then coalesces runs
// whose complete state vectors agree.
func buildCoverageRegions(ranges []execRange, dirs []DirectoryAudit) []CoverageRegion {
	var regions []CoverageRegion
	for _, r := range ranges {
		segStart, segEnd := r.fileOffset, r.fileOffset+r.size
		cuts := map[uint64]struct{}{segStart: {}, segEnd: {}}
		for _, d := range dirs {
			if d.Unsupported != "" {
				continue
			}
			for _, p := range d.Pages {
				pEnd := p.FileOffset + p.Size
				if pEnd <= segStart || p.FileOffset >= segEnd {
					continue
				}
				if p.FileOffset > segStart {
					cuts[p.FileOffset] = struct{}{}
				}
				if pEnd < segEnd {
					cuts[pEnd] = struct{}{}
				}
			}
		}
		bounds := make([]uint64, 0, len(cuts))
		for c := range cuts {
			bounds = append(bounds, c)
		}
		slices.Sort(bounds)

		for i := 0; i+1 < len(bounds); i++ {
			a, b := bounds[i], bounds[i+1]
			if b <= a {
				continue
			}
			states := make([]CoverageState, 0, len(dirs))
			for di, d := range dirs {
				st := CoverageState{DirectoryIndex: di, State: coverageUncovered}
				if d.Unsupported != "" {
					st.State = coverageUnsupported
					states = append(states, st)
					continue
				}
				for _, p := range d.Pages {
					pEnd := p.FileOffset + p.Size
					if p.FileOffset <= a && b <= pEnd {
						st.State = p.State
						if p.State != coverageUncovered {
							// Uncovered bytes carry no contributing slot reference.
							st.Slots = append(st.Slots, p.Slot)
						}
					}
				}
				states = append(states, st)
			}
			regions = append(regions, CoverageRegion{
				SegmentIndex: r.segmentIndex,
				FileOffset:   a,
				VMAddress:    r.vmAddress + (a - segStart),
				Size:         b - a,
				Directories:  states,
			})
		}
	}

	// Coalesce only adjacent regions with identical segment identity, VM
	// continuity, and the complete ordered state-plus-slot vectors.
	var out []CoverageRegion
	for _, reg := range regions {
		if n := len(out); n > 0 {
			prev := &out[n-1]
			if prev.SegmentIndex == reg.SegmentIndex &&
				prev.VMAddress+prev.Size == reg.VMAddress &&
				prev.FileOffset+prev.Size == reg.FileOffset &&
				statesEqual(prev.Directories, reg.Directories) {
				prev.Size += reg.Size
				continue
			}
		}
		out = append(out, reg)
	}
	return out
}

func statesEqual(a, b []CoverageState) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i].DirectoryIndex != b[i].DirectoryIndex || a[i].State != b[i].State {
			return false
		}
		if len(a[i].Slots) != len(b[i].Slots) {
			return false
		}
		for j := range a[i].Slots {
			if a[i].Slots[j] != b[i].Slots[j] {
				return false
			}
		}
	}
	return true
}

// --- checked arithmetic ---------------------------------------------------

func add64(a, b uint64) (uint64, bool) {
	s, carry := bits.Add64(a, b, 0)
	return s, carry == 0
}

func mul64(a, b uint64) (uint64, bool) {
	hi, lo := bits.Mul64(a, b)
	return lo, hi == 0
}

func ceilDiv(a, b uint64) (uint64, bool) {
	if b == 0 {
		return 0, false
	}
	q, rem := a/b, a%b
	if rem != 0 {
		sum, ok := add64(q, 1)
		return sum, ok
	}
	return q, true
}

// readAtChecked reads exactly n bytes and turns a short read into an error
// instead of silently handing back zero padding.
func readAtChecked(rd types.MachoReader, n uint64, off int64) ([]byte, error) {
	if n == 0 {
		return []byte{}, nil
	}
	if n != uint64(int(n)) {
		return nil, fmt.Errorf("read size %#x overflows address space", n)
	}
	buf := make([]byte, int(n))
	got, err := rd.ReadAt(buf, off)
	if err != nil || got != len(buf) {
		if err == nil {
			err = fmt.Errorf("read %d of %d bytes", got, len(buf))
		}
		return nil, err
	}
	return buf, nil
}

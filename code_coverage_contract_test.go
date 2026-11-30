package macho

import (
	"bytes"
	"crypto/sha1"
	"crypto/sha256"
	"encoding/binary"
	"io"
	"os"
	"path/filepath"
	"testing"

	"github.com/blacktop/go-macho/task_support/fixture"
	"github.com/blacktop/go-macho/task_support/taskcheck"
	"github.com/blacktop/go-macho/types"
)

// This file synthesizes thin little-endian Mach-O32/64 images with hand-built
// code signature SuperBlobs so that every slot-to-file relationship can be
// asserted concretely. Nothing here is executed or trust-evaluated.

// --- synthetic builders ----------------------------------------------------

type scatterRec struct {
	count, base uint32
	target      uint64
	spare       uint64
}

type cdSpec struct {
	version     uint32
	slotType    uint32
	hashType    uint8
	hashSize    uint8
	pageExp     uint8
	codeLimit   uint32
	codeLimit64 uint64
	special     int
	digests     [][]byte
	scatter     []scatterRec // nil: no vector; terminator is appended automatically
}

func cdFixedSize(version uint32) int {
	switch {
	case version < 0x20100:
		return 44
	case version < 0x20200:
		return 48
	case version < 0x20300:
		return 52
	case version < 0x20400:
		return 64
	case version < 0x20500:
		return 88
	case version < 0x20600:
		return 96
	default:
		return 108
	}
}

func buildCDBlob(spec cdSpec) []byte {
	be := binary.BigEndian
	fixed := cdFixedSize(spec.version)
	identOff := fixed
	ident := []byte("t\x00")
	specialOff := identOff + len(ident)
	hashOff := specialOff + spec.special*int(spec.hashSize)
	total := hashOff + len(spec.digests)*int(spec.hashSize)
	scatterOff := 0
	if spec.scatter != nil {
		scatterOff = total
		total += 24 * (len(spec.scatter) + 1)
	}
	blob := make([]byte, total)
	be.PutUint32(blob[0:], 0xfade0c02)
	be.PutUint32(blob[4:], uint32(total))
	be.PutUint32(blob[8:], spec.version)
	be.PutUint32(blob[16:], uint32(hashOff))
	be.PutUint32(blob[20:], uint32(identOff))
	be.PutUint32(blob[24:], uint32(spec.special))
	be.PutUint32(blob[28:], uint32(len(spec.digests)))
	be.PutUint32(blob[32:], spec.codeLimit)
	blob[36] = spec.hashSize
	blob[37] = spec.hashType
	blob[39] = spec.pageExp
	if spec.version >= 0x20100 {
		be.PutUint32(blob[44:], uint32(scatterOff))
	}
	if spec.version >= 0x20300 {
		be.PutUint64(blob[56:], spec.codeLimit64)
	}
	copy(blob[identOff:], ident)
	for i, d := range spec.digests {
		copy(blob[hashOff+i*int(spec.hashSize):], d)
	}
	if spec.scatter != nil {
		cur := scatterOff
		for _, r := range spec.scatter {
			be.PutUint32(blob[cur:], r.count)
			be.PutUint32(blob[cur+4:], r.base)
			be.PutUint64(blob[cur+8:], r.target)
			be.PutUint64(blob[cur+16:], r.spare)
			cur += 24
		}
		// terminator: Count=0
		be.PutUint32(blob[cur:], 0)
	}
	return blob
}

type cdBlob struct {
	slotType uint32
	data     []byte
}

func buildSuperBlob(blobs []cdBlob) []byte {
	be := binary.BigEndian
	n := len(blobs)
	headerSize := 12 + 8*n
	total := headerSize
	for _, b := range blobs {
		total += len(b.data)
	}
	out := make([]byte, total)
	be.PutUint32(out[0:], 0xfade0cc0)
	be.PutUint32(out[4:], uint32(total))
	be.PutUint32(out[8:], uint32(n))
	off := headerSize
	for i, b := range blobs {
		base := 12 + 8*i
		be.PutUint32(out[base:], b.slotType)
		be.PutUint32(out[base+4:], uint32(off))
		copy(out[off:], b.data)
		off += len(b.data)
	}
	return out
}

type segSpec struct {
	name           string
	addr, memsz    uint64
	offset, filesz uint64
	prot           int32
}

// lcgFill fills b with deterministic, non-repeating-ish bytes.
func lcgFill(b []byte) {
	x := uint32(0x12345678)
	for i := range b {
		x = x*1103515245 + 12345
		b[i] = byte(x >> 16)
	}
}

func buildMachO64Prefix(segs []segSpec, sigOff uint32, hasSig, duplicateSigCmd bool) []byte {
	le := binary.LittleEndian
	sigCmds := 1
	if duplicateSigCmd {
		sigCmds = 2
	}
	ncmd := uint32(len(segs) + sigCmds)
	if !hasSig {
		ncmd = uint32(len(segs))
	}
	cmdsize := uint32(len(segs))*72 + uint32(sigCmds)*16
	buf := make([]byte, sigOff)
	lcgFill(buf)
	le.PutUint32(buf[0:], uint32(types.Magic64))
	le.PutUint32(buf[4:], 0x01000007) // CPU x86_64
	le.PutUint32(buf[8:], 3)          // CPU subtype
	le.PutUint32(buf[12:], 2)         // MH_EXECUTE
	le.PutUint32(buf[16:], ncmd)
	le.PutUint32(buf[20:], cmdsize)
	le.PutUint32(buf[24:], 0) // flags
	le.PutUint32(buf[28:], 0) // reserved
	pos := uint32(32)
	for _, s := range segs {
		le.PutUint32(buf[pos:], uint32(types.LC_SEGMENT_64))
		le.PutUint32(buf[pos+4:], 72)
		copy(buf[pos+8:], s.name)
		le.PutUint64(buf[pos+24:], s.addr)
		le.PutUint64(buf[pos+32:], s.memsz)
		le.PutUint64(buf[pos+40:], s.offset)
		le.PutUint64(buf[pos+48:], s.filesz)
		le.PutUint32(buf[pos+56:], uint32(s.prot)) // maxprot
		le.PutUint32(buf[pos+60:], uint32(s.prot)) // prot
		le.PutUint32(buf[pos+64:], 0)              // nsects
		le.PutUint32(buf[pos+68:], 0)              // flags
		pos += 72
	}
	if hasSig {
		for i := 0; i < sigCmds; i++ {
			le.PutUint32(buf[pos:], uint32(types.LC_CODE_SIGNATURE))
			le.PutUint32(buf[pos+4:], 16)
			le.PutUint32(buf[pos+8:], sigOff)
			le.PutUint32(buf[pos+12:], 0) // size patched by caller if needed
			pos += 16
		}
	}
	return buf
}

func buildMachO64(segs []segSpec, sig []byte, sigOff uint32, duplicateSigCmd bool) []byte {
	buf := buildMachO64Prefix(segs, sigOff, len(sig) > 0, duplicateSigCmd)
	stampSigSize64(buf, len(segs), uint32(len(sig)), duplicateSigCmd)
	return append(buf, sig...)
}

func stampSigSize64(prefix []byte, nSegs int, sigSize uint32, duplicateSigCmd bool) {
	le := binary.LittleEndian
	sigCmds := 1
	if duplicateSigCmd {
		sigCmds = 2
	}
	for i := 0; i < sigCmds; i++ {
		cmdAt := uint32(32) + uint32(nSegs)*72 + uint32(i)*16
		le.PutUint32(prefix[cmdAt+12:], sigSize)
	}
}

// signedImage64 performs the real codesigning two-step: a probe signature
// determines the final LC_CODE_SIGNATURE size, that size word is stamped into
// the prefix, and only then are the code page digests computed, so every
// stored digest covers the final on-disk bytes.
func signedImage64(t *testing.T, segs []segSpec, sigOff uint32, buildSig func(prefix []byte) []byte) []byte {
	t.Helper()
	probe := buildSig(buildMachO64Prefix(segs, sigOff, true, false))
	prefix := buildMachO64Prefix(segs, sigOff, true, false)
	stampSigSize64(prefix, len(segs), uint32(len(probe)), false)
	sig := buildSig(prefix)
	if len(sig) != len(probe) {
		t.Fatalf("signature length changed between passes: %d != %d", len(sig), len(probe))
	}
	return append(prefix, sig...)
}

func buildMachO32Prefix(seg segSpec, sigOff uint32, hasSig bool) []byte {
	le := binary.LittleEndian
	ncmd := uint32(1)
	cmdsize := uint32(56)
	if hasSig {
		ncmd = 2
		cmdsize += 16
	}
	buf := make([]byte, sigOff)
	lcgFill(buf)
	le.PutUint32(buf[0:], uint32(types.Magic32))
	le.PutUint32(buf[4:], 7)  // i386
	le.PutUint32(buf[8:], 3)  // CPU subtype
	le.PutUint32(buf[12:], 2) // MH_EXECUTE
	le.PutUint32(buf[16:], ncmd)
	le.PutUint32(buf[20:], cmdsize)
	le.PutUint32(buf[24:], 0) // flags
	pos := uint32(28)
	le.PutUint32(buf[pos:], uint32(types.LC_SEGMENT))
	le.PutUint32(buf[pos+4:], 56)
	copy(buf[pos+8:], seg.name)
	le.PutUint32(buf[pos+24:], uint32(seg.addr))
	le.PutUint32(buf[pos+28:], uint32(seg.memsz))
	le.PutUint32(buf[pos+32:], uint32(seg.offset))
	le.PutUint32(buf[pos+36:], uint32(seg.filesz))
	le.PutUint32(buf[pos+40:], uint32(seg.prot)) // maxprot
	le.PutUint32(buf[pos+44:], uint32(seg.prot)) // prot
	le.PutUint32(buf[pos+48:], 0)                // nsects
	le.PutUint32(buf[pos+52:], 0)                // flags
	if hasSig {
		le.PutUint32(buf[pos+56:], uint32(types.LC_CODE_SIGNATURE))
		le.PutUint32(buf[pos+60:], 16)
		le.PutUint32(buf[pos+64:], sigOff)
		le.PutUint32(buf[pos+68:], 0) // size patched by caller
	}
	return buf
}

func buildMachO32(seg segSpec, sig []byte, sigOff uint32) []byte {
	buf := buildMachO32Prefix(seg, sigOff, len(sig) > 0)
	if len(sig) > 0 {
		le := binary.LittleEndian
		le.PutUint32(buf[28+56+12:], uint32(len(sig)))
	}
	return append(buf, sig...)
}

func pageDigest(hashType uint8, p []byte) []byte {
	switch hashType {
	case 1:
		h := sha1.New()
		h.Write(p)
		return h.Sum(nil)
	case 2:
		h := sha256.New()
		h.Write(p)
		return h.Sum(nil)
	case 3:
		h := sha256.New()
		h.Write(p)
		return h.Sum(nil)[:20]
	default:
		return nil
	}
}

// contiguousDigests builds correct stored digests for an ordinary paged CD.
func contiguousDigests(t *testing.T, hashType uint8, pageSize, codeLimit uint32, image []byte) [][]byte {
	t.Helper()
	n := (codeLimit + pageSize - 1) / pageSize
	out := make([][]byte, 0, n)
	for i := uint32(0); i < n; i++ {
		start := i * pageSize
		end := start + pageSize
		if end > codeLimit {
			end = codeLimit
		}
		out = append(out, pageDigest(hashType, image[start:end]))
	}
	return out
}

func mustNewFile(t *testing.T, raw []byte) *File {
	t.Helper()
	f, err := NewFile(bytes.NewReader(raw))
	if err != nil {
		t.Fatalf("NewFile: %v", err)
	}
	return f
}

func regionAt(rs []CoverageRegion, off uint64) *CoverageRegion {
	for i := range rs {
		if rs[i].FileOffset <= off && off < rs[i].FileOffset+rs[i].Size {
			return &rs[i]
		}
	}
	return nil
}

func stateAt(rs []CoverageRegion, off, dirIdx int) (CoverageState, bool) {
	r := regionAt(rs, uint64(off))
	if r == nil || dirIdx >= len(r.Directories) {
		return CoverageState{}, false
	}
	return r.Directories[dirIdx], true
}

func zeroDigest(n int) []byte { return make([]byte, n) }

// --- TestCoverageScatter ---------------------------------------------------

func TestCoverageScatter(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Part 1: the shipped fixture (two packed hashes, pages 0 and 8,
		// 16-byte pages, CodeLimit=144, nine physical slots).
		raw := fixture.Image(true, true)
		f := mustNewFile(t, raw)
		rep, err := f.AuditCodeCoverage()
		c.Check(err == nil, "fixture audit error: %v", err)
		c.Check(len(rep.Directories) == 1, "fixture directories=%d want 1", len(rep.Directories))
		d := rep.Directories[0]
		c.Check(d.SlotType == 0, "fixture slot type %#x", d.SlotType)
		c.Check(d.BlobOffset == 0x214, "fixture blob offset %#x want 0x214", d.BlobOffset)
		c.Check(d.CodeLimit == 0x90, "fixture code limit %#x", d.CodeLimit)
		c.Check(d.HashType == 2, "fixture hash type %d", d.HashType)
		c.Check(len(d.Pages) == 2, "fixture audited pages=%d want 2 (unused trailing slots excluded)", len(d.Pages))

		want0 := sha256.Sum256(raw[0:16])
		want1 := sha256.Sum256(raw[0x80:0x90])
		p0, p1 := d.Pages[0], d.Pages[1]
		c.Check(p0.Slot == 0 && p0.FileOffset == 0 && p0.Size == 16, "page0 range %+v", p0)
		c.Check(p0.ScatterIndex == 0, "page0 scatter index %d", p0.ScatterIndex)
		c.Check(p0.ScatterOffset == 0x214+56, "page0 scatter source %#x", p0.ScatterOffset)
		c.Check(p0.HashOffset == 0x214+128, "page0 digest source %#x", p0.HashOffset)
		c.Check(bytes.Equal(p0.Expected, want0[:]), "page0 stored digest mismatch")
		c.Check(bytes.Equal(p0.Actual, want0[:]), "page0 actual digest mismatch")
		c.Check(p0.State == "match", "page0 state %s", p0.State)
		c.Check(p1.Slot == 1 && p1.FileOffset == 0x80 && p1.Size == 16, "page1 range %+v", p1)
		c.Check(p1.ScatterIndex == 1 && p1.ScatterOffset == 0x214+80, "page1 scatter source %+v", p1)
		c.Check(bytes.Equal(p1.Expected, want1[:]) && p1.State == "match", "page1 digest/state %s", p1.State)

		// The hole between runs and bytes beyond CodeLimit are uncovered.
		hole := regionAt(rep.Regions, 0x20)
		c.Check(hole != nil && hole.Directories[0].State == "uncovered" && len(hole.Directories[0].Slots) == 0,
			"scatter hole region: %+v", hole)
		tail := regionAt(rep.Regions, 0x100)
		c.Check(tail != nil && tail.Directories[0].State == "uncovered", "tail beyond CodeLimit: %+v", tail)

		// The raw parser still exposes all nine physical slots.
		c.Check(len(f.CodeSignature().CodeDirectories[0].CodeSlots) == 9,
			"raw CodeSlots must preserve all nine physical slots")

		// Part 2: custom image, two runs with a gap and trailing unused slots.
		const sigOff = uint32(0x400)
		const pageSize = uint32(16)
		const codeLimit = uint32(0x80) // 8 pages; runs cover pages 0,1 and 5
		seg2 := segSpec{"__TEXT", 0x100000000, 0x400, 0, 0x400, 7}
		var cd []byte
		raw2 := signedImage64(t, []segSpec{seg2}, sigOff, func(prefix []byte) []byte {
			digests := [][]byte{
				pageDigest(2, prefix[0:16]),
				pageDigest(2, prefix[16:32]),
				pageDigest(2, prefix[0x50:0x60]),
			}
			// Five unused trailing slots stay zero.
			for i := 0; i < 5; i++ {
				digests = append(digests, zeroDigest(32))
			}
			cd = buildCDBlob(cdSpec{
				version: 0x20100, slotType: 0, hashType: 2, hashSize: 32, pageExp: 4,
				codeLimit: codeLimit, digests: digests,
				scatter: []scatterRec{{count: 2, base: 0}, {count: 1, base: 5}},
			})
			return buildSuperBlob([]cdBlob{{0, cd}})
		})
		f2 := mustNewFile(t, raw2)
		rep2, err := f2.AuditCodeCoverage()
		c.Check(err == nil, "custom scatter audit: %v", err)
		d2 := rep2.Directories[0]
		c.Check(len(d2.Pages) == 3, "custom scatter pages=%d want 3", len(d2.Pages))
		c.Check(d2.Pages[2].FileOffset == 0x50 && d2.Pages[2].Slot == 2, "packed slot 2 maps file page 5: %+v", d2.Pages[2])
		c.Check(d2.Pages[2].ScatterIndex == 1, "third page belongs to second run: %d", d2.Pages[2].ScatterIndex)
		gap := regionAt(rep2.Regions, 0x30) // pages 2..4 are the executable hole
		c.Check(gap != nil && gap.Directories[0].State == "uncovered", "executable hole must stay uncovered: %+v", gap)
		matched := regionAt(rep2.Regions, 0x58)
		c.Check(matched != nil && matched.Directories[0].State == "match", "second run page: %+v", matched)

		// fullSlots matches the declared NCodeSlots for malformed/unsupported CDs.
		fullSlots := make([][]byte, 8)
		for i := range fullSlots {
			fullSlots[i] = zeroDigest(32)
		}

		// Part 3: structural corruption must be rejected, not guessed.
		// 3a: missing Count=0 terminator (vector runs into the blob end).
		bad := append([]byte(nil), raw2...)
		scatterRel := int(binary.BigEndian.Uint32(cd[44:48]))
		cdHdr := int(sigOff) + 20 // superblob header + one index
		// wipe the terminator and shrink nothing: the walk now reaches blob end.
		termOff := cdHdr + scatterRel + 2*24
		c.Check(termOff+24 <= len(bad), "terminator inside file")
		for i := 0; i < 24; i++ {
			bad[termOff+i] = 0xff
		}
		_, err = mustNewFile(t, bad).AuditCodeCoverage()
		c.Check(err != nil, "missing scatter terminator must error, got nil")

		// 3b: overlapping/backwards runs.
		overlapCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 4, codeLimit: codeLimit,
			digests: fullSlots,
			scatter: []scatterRec{{count: 2, base: 4}, {count: 2, base: 4}},
		})
		overlap := buildMachO64([]segSpec{seg2},
			buildSuperBlob([]cdBlob{{0, overlapCD}}), sigOff, false)
		_, err = mustNewFile(t, overlap).AuditCodeCoverage()
		c.Check(err != nil, "overlapping scatter runs must error, got nil")

		// 3c: sum Count exceeds NCodeSlots (runs consume 4 packed slots, only 3 declared).
		tooManyCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 4, codeLimit: codeLimit,
			digests: fullSlots[:3],
			scatter: []scatterRec{{count: 2, base: 0}, {count: 2, base: 5}},
		})
		tooMany := buildMachO64([]segSpec{seg2},
			buildSuperBlob([]cdBlob{{0, tooManyCD}}), sigOff, false)
		_, err = mustNewFile(t, tooMany).AuditCodeCoverage()
		c.Check(err != nil, "scatter count exceeding NCodeSlots must error, got nil")

		// 3d: nonzero TargetOffset makes the whole mapping explicitly unsupported.
		targCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 4, codeLimit: codeLimit,
			digests: fullSlots,
			scatter: []scatterRec{{count: 2, base: 0, target: 0x100}, {count: 1, base: 5, target: 0x100}},
		})
		targImg := buildMachO64([]segSpec{seg2},
			buildSuperBlob([]cdBlob{{0, targCD}}), sigOff, false)
		repT, err := mustNewFile(t, targImg).AuditCodeCoverage()
		c.Check(err == nil, "TargetOffset is unsupported, not corrupt: %v", err)
		c.Check(repT.Directories[0].Unsupported != "", "TargetOffset directory must report Unsupported")
		c.Check(len(repT.Directories[0].Pages) == 0, "unsupported mapping yields no invented pages")
		anyRegion := regionAt(repT.Regions, 0x10)
		c.Check(anyRegion != nil && anyRegion.Directories[0].State == "unsupported",
			"whole executable range unsupported: %+v", anyRegion)

		// 3e: PageSize=0 combined with scatter is unsupported.
		zeroCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 0, codeLimit: codeLimit,
			digests: [][]byte{zeroDigest(32)},
			scatter: []scatterRec{{count: 1, base: 0}},
		})
		zeroImg := buildMachO64([]segSpec{seg2},
			buildSuperBlob([]cdBlob{{0, zeroCD}}), sigOff, false)
		repZ, err := mustNewFile(t, zeroImg).AuditCodeCoverage()
		c.Check(err == nil, "PageSize=0 scatter unsupported, not corrupt: %v", err)
		c.Check(repZ.Directories[0].Unsupported != "", "PageSize=0+scatter must be unsupported")

		// 3f: a SuperBlob whose declared length disagrees with its real size is
		// tolerated by the legacy parser but must be rejected by the audit.
		lenMismatch := append([]byte(nil), raw2...)
		realSigLen := uint32(len(raw2)) - sigOff
		binary.BigEndian.PutUint32(lenMismatch[sigOff+4:], realSigLen-16)
		fLM, err := NewFile(bytes.NewReader(lenMismatch))
		c.Check(err == nil, "legacy parser still opens length-mismatched SuperBlob: %v", err)
		if err == nil {
			_, err = fLM.AuditCodeCoverage()
			c.Check(err != nil, "SuperBlob length mismatch must error, got nil")
		}
	})
}

// --- TestCoverageConsensus -------------------------------------------------

func TestCoverageConsensus(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		const sigOff = uint32(0x400)
		const codeLimit = uint32(0x300)
		segs := []segSpec{{"__TEXT", 0x100000000, 0x400, 0, 0x400, 7}}
		var cd256, cd1 []byte
		// Two-pass signing so digests cover the final on-disk command layout.
		raw := signedImage64(t, segs, sigOff, func(prefix []byte) []byte {
			// Primary: SHA-256, 16-byte pages. Alternate: SHA-1, 32-byte pages.
			d256 := contiguousDigests(t, 2, 16, codeLimit, prefix)
			d1 := contiguousDigests(t, 1, 32, codeLimit, prefix)
			cd256 = buildCDBlob(cdSpec{
				version: 0x20200, slotType: 0, hashType: 2, hashSize: 32, pageExp: 4,
				codeLimit: codeLimit, digests: d256,
			})
			cd1 = buildCDBlob(cdSpec{
				version: 0x20200, slotType: 0x1000, hashType: 1, hashSize: 20, pageExp: 5,
				codeLimit: codeLimit, digests: d1,
			})
			return buildSuperBlob([]cdBlob{{0, cd256}, {0x1000, cd1}})
		})
		sig := raw[sigOff:] // final signature bytes for the derived images below

		f := mustNewFile(t, raw)
		rep, err := f.AuditCodeCoverage()
		c.Check(err == nil, "two-directory audit: %v", err)
		c.Check(len(rep.Directories) == 2, "directories=%d want 2", len(rep.Directories))
		c.Check(rep.Directories[0].SlotType == 0 && rep.Directories[1].SlotType == 0x1000,
			"slot types %#x %#x", rep.Directories[0].SlotType, rep.Directories[1].SlotType)
		c.Check(rep.Directories[0].BlobOffset != rep.Directories[1].BlobOffset,
			"directories retain distinct physical identities")
		c.Check(len(rep.Directories[0].Pages) == 48, "sha256 pages=%d want 48", len(rep.Directories[0].Pages))
		c.Check(len(rep.Directories[1].Pages) == 24, "sha1 pages=%d want 24", len(rep.Directories[1].Pages))

		// Everything matches initially.
		r0 := regionAt(rep.Regions, 0x50)
		c.Check(r0 != nil, "region at 0x50 exists")
		c.Check(r0.Directories[0].State == "match" && r0.Directories[1].State == "match",
			"initial states: %+v", r0.Directories)

		// Tamper with only the alternate directory's slot-2 digest: byte 0x50
		// stays a match for the primary but a mismatch for the alternate.
		tampered := append([]byte(nil), raw...)
		altBlobAbs := int(rep.Directories[1].BlobOffset)
		altHashOff := binary.BigEndian.Uint32(cd1[16:20])
		slot2 := altBlobAbs + int(altHashOff) + 2*20
		tampered[slot2] ^= 0xff
		repT, err := mustNewFile(t, tampered).AuditCodeCoverage()
		c.Check(err == nil, "tampered audit: %v", err)
		st, ok := stateAt(repT.Regions, 0x50, 0)
		c.Check(ok && st.State == "match" && len(st.Slots) == 1 && st.Slots[0] == 5,
			"primary still matches byte 0x50 via slot 5: %+v", st)
		st, ok = stateAt(repT.Regions, 0x50, 1)
		c.Check(ok && st.State == "mismatch" && st.Slots[0] == 2,
			"alternate mismatches byte 0x50 via slot 2, no masking: %+v", st)

		// Now flip the actual byte at 0x100: both directories must mismatch it.
		tampered[0x100] ^= 0x01
		repB, err := mustNewFile(t, tampered).AuditCodeCoverage()
		c.Check(err == nil, "byte-tamper audit: %v", err)
		st0, _ := stateAt(repB.Regions, 0x100, 0)
		st1, _ := stateAt(repB.Regions, 0x100, 1)
		c.Check(st0.State == "mismatch" && st1.State == "mismatch",
			"real byte flip mismatches both directories: %s %s", st0.State, st1.State)
		c.Check(st0.Slots[0] == 0x100/16 && st1.Slots[0] == 0x100/32,
			"slots identify exact pages: %v %v", st0.Slots, st1.Slots)

		// An all-zero stored digest means uncovered, even next to a mismatch.
		priBlobAbs := int(rep.Directories[0].BlobOffset)
		priHashOff := binary.BigEndian.Uint32(cd256[16:20])
		tampered[priBlobAbs+int(priHashOff)+7*32] = 0 // slot 7 already zero-ish? force full zero
		for i := 0; i < 32; i++ {
			tampered[priBlobAbs+int(priHashOff)+7*32+i] = 0
		}
		repU, err := mustNewFile(t, tampered).AuditCodeCoverage()
		c.Check(err == nil, "zero-digest audit: %v", err)
		su, _ := stateAt(repU.Regions, 0x70, 0)
		c.Check(su.State == "uncovered" && len(su.Slots) == 0, "zero digest page is uncovered: %+v", su)

		// Duplicate directory slot types are rejected (two blobs on slot 0).
		dupSig := buildSuperBlob([]cdBlob{{0, cd256}, {0, cd1}})
		dupImg := buildMachO64(segs, dupSig, sigOff, false)
		_, err = mustNewFile(t, dupImg).AuditCodeCoverage()
		c.Check(err != nil, "duplicate CodeDirectory slot type must error, got nil")

		// Duplicate singleton LC_CODE_SIGNATURE commands are rejected.
		dupCmdImg := buildMachO64(segs, sig, sigOff, true)
		_, err = mustNewFile(t, dupCmdImg).AuditCodeCoverage()
		c.Check(err != nil, "duplicate LC_CODE_SIGNATURE must error, got nil")

		// Two executable segments aliasing the same file bytes keep identity.
		aliasSegs := []segSpec{
			{"__TEXT", 0x100000000, 0x400, 0, 0x400, 7},
			{"__ALIA", 0x200000000, 0x400, 0, 0x400, 7},
		}
		aliasImg := buildMachO64(aliasSegs, sig, sigOff, false)
		repA, err := mustNewFile(t, aliasImg).AuditCodeCoverage()
		c.Check(err == nil, "alias audit: %v", err)
		idx := map[int]bool{}
		for _, r := range repA.Regions {
			idx[r.SegmentIndex] = true
		}
		c.Check(idx[0] && idx[1], "both aliasing executable segments retained: %v", idx)

		// Unsigned image: one unsigned state with DirectoryIndex=-1 and no slots.
		unsigned := buildMachO64(segs, nil, sigOff, false)
		repN, err := mustNewFile(t, unsigned).AuditCodeCoverage()
		c.Check(err == nil, "unsigned audit: %v", err)
		c.Check(len(repN.Directories) == 0 && len(repN.Regions) == 1, "unsigned shape: %+v", repN)
		c.Check(repN.Regions[0].Directories[0].State == "unsigned", "unsigned state")
		c.Check(repN.Regions[0].Directories[0].DirectoryIndex == -1, "unsigned directory index")
		c.Check(len(repN.Regions[0].Directories[0].Slots) == 0, "unsigned carries no slots")

		// No executable bytes means no regions.
		noExec := buildMachO64([]segSpec{{"__DATA", 0x100000000, 0x400, 0, 0x400, 3}}, nil, sigOff, false)
		repNE, err := mustNewFile(t, noExec).AuditCodeCoverage()
		c.Check(err == nil && len(repNE.Regions) == 0, "no-exec image yields no regions: %v", err)
	})
}

// --- TestCoverageLimits ----------------------------------------------------

func TestCoverageLimits(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		const sigOff = uint32(0x400)
		segs := []segSpec{{"__TEXT", 0x100000000, 0x400, 0, 0x400, 7}}
		// Real final prefix bytes, so every stored digest covers actual file content.
		base := buildMachO64Prefix(segs, sigOff, true, false)
		const codeLimit = uint32(100)
		dig := contiguousDigests(t, 2, 32, codeLimit, base)
		c.Check(len(dig) == 4, "short-tail slot count %d", len(dig))
		cd := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 5,
			codeLimit: codeLimit, digests: dig,
		})
		raw := buildMachO64(segs, buildSuperBlob([]cdBlob{{0, cd}}), sigOff, false)
		rep, err := mustNewFile(t, raw).AuditCodeCoverage()
		c.Check(err == nil, "short-tail audit: %v", err)
		last := rep.Directories[0].Pages[3]
		c.Check(last.FileOffset == 96 && last.Size == 4, "short final page range: %+v", last)
		wantTail := sha256.Sum256(base[96:100])
		c.Check(bytes.Equal(last.Actual, wantTail[:]), "short tail hashed over real remainder only")
		c.Check(last.State == "match", "short tail state %s", last.State)

		// PageSize=0: one slot over the whole nonempty range, hashed in full.
		ps0Dig := pageDigest(1, base[:codeLimit])
		ps0 := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 1, hashSize: 20, pageExp: 0,
			codeLimit: codeLimit, digests: [][]byte{ps0Dig},
		})
		rep0, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, ps0}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "PageSize=0 audit: %v", err)
		c.Check(len(rep0.Directories[0].Pages) == 1, "PageSize=0 yields one slot, got %d", len(rep0.Directories[0].Pages))
		c.Check(rep0.Directories[0].Pages[0].FileOffset == 0 && rep0.Directories[0].Pages[0].Size == uint64(codeLimit),
			"PageSize=0 covers whole signature range: %+v", rep0.Directories[0].Pages[0])
		c.Check(rep0.Directories[0].Pages[0].State == "match", "whole-range digest state")

		// PageSize=0 with an empty CodeLimit yields zero slots.
		emptyCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 0,
			codeLimit: 0, digests: nil,
		})
		repE, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, emptyCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "empty CodeLimit audit: %v", err)
		c.Check(len(repE.Directories[0].Pages) == 0, "empty range has no pages")

		// Truncated SHA-256 (type 3, 20 bytes) is a supported algorithm.
		truncDig := pageDigest(3, base[0:16])
		truncCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 3, hashSize: 20, pageExp: 4,
			codeLimit: 32, digests: [][]byte{truncDig, pageDigest(3, base[16:32])},
		})
		repTr, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, truncCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "truncated sha256 audit: %v", err)
		c.Check(len(repTr.Directories[0].Pages[0].Expected) == 20, "truncated digest width 20")
		c.Check(repTr.Directories[0].Pages[0].State == "match", "truncated sha256 matches")

		// A known algorithm with an incompatible hash size is malformed.
		badSizeCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 1, hashSize: 32, pageExp: 4,
			codeLimit: 32, digests: [][]byte{make([]byte, 32), make([]byte, 32)},
		})
		_, err = mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, badSizeCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err != nil, "SHA-1 with 32-byte slots must error, got nil")

		// Unknown algorithm: mapping retained, digest unsupported, outside uncovered.
		unkCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 4, hashSize: 48, pageExp: 4,
			codeLimit: 32, digests: [][]byte{make([]byte, 48), make([]byte, 48)},
		})
		repUnk, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, unkCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "unknown algorithm is unsupported, not corrupt: %v", err)
		c.Check(repUnk.Directories[0].Unsupported == "", "hash-only unsupported keeps the mapping")
		c.Check(len(repUnk.Directories[0].Pages) == 2, "unknown-algorithm pages retained")
		c.Check(repUnk.Directories[0].Pages[0].Actual == nil, "no fabricated digest for unknown algorithm")
		inPage, _ := stateAt(repUnk.Regions, 0x8, 0)
		outPage, _ := stateAt(repUnk.Regions, 0x40, 0)
		c.Check(inPage.State == "unsupported", "mapped page unsupported: %s", inPage.State)
		c.Check(outPage.State == "uncovered", "bytes outside mapping uncovered: %s", outPage.State)

		// Unknown directory version: the entire executable range is unsupported.
		verCD := buildCDBlob(cdSpec{
			version: 0x20700, hashType: 2, hashSize: 32, pageExp: 4,
			codeLimit: 32, digests: [][]byte{make([]byte, 32), make([]byte, 32)},
		})
		repVer, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, verCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "unknown version unsupported, not corrupt: %v", err)
		c.Check(repVer.Directories[0].Unsupported != "", "version 0x20700 reported unsupported")
		c.Check(repVer.Regions[0].Directories[0].State == "unsupported", "whole range unsupported on bad version")

		// Exponent 31 exceeds the profile.
		expCD := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 31,
			codeLimit: codeLimit, digests: dig,
		})
		repExp, err := mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, expCD}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err == nil, "exponent 31 unsupported, not corrupt: %v", err)
		c.Check(repExp.Directories[0].Unsupported != "", "exponent 31 reported unsupported")

		// NCodeSlots inconsistent with CodeLimit/pageSize is corruption.
		wrongSlots := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 5,
			codeLimit: codeLimit, digests: dig[:3], // declares 3 slots, wants 4
		})
		_, err = mustNewFile(t, buildMachO64(segs, buildSuperBlob([]cdBlob{{0, wrongSlots}}), sigOff, false)).AuditCodeCoverage()
		c.Check(err != nil, "wrong NCodeSlots must error, got nil")

		// Identifier without a NUL terminator is corruption.
		noNul := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 5,
			codeLimit: codeLimit, digests: dig,
		})
		for i := binary.BigEndian.Uint32(noNul[20:24]); i < uint32(len(noNul)); i++ {
			noNul[i] = 'x' // wipe every NUL from ident offset onward (breaks terminator)
		}
		_, err = NewFile(bytes.NewReader(buildMachO64(segs, buildSuperBlob([]cdBlob{{0, noNul}}), sigOff, false)))
		c.Check(err != nil, "unterminated identifier must be rejected at parse time, got nil")

		// Thin Mach-O32 little-endian follows the same coordinate rules.
		seg32 := segSpec{"__TEXT", 0x1000, 0x400, 0, 0x400, 7}
		m32base := buildMachO32Prefix(seg32, sigOff, true)
		d32 := contiguousDigests(t, 2, 16, 0x200, m32base)
		cd32 := buildCDBlob(cdSpec{
			version: 0x20100, hashType: 2, hashSize: 32, pageExp: 4,
			codeLimit: 0x200, digests: d32,
		})
		raw32 := buildMachO32(seg32,
			buildSuperBlob([]cdBlob{{0, cd32}}), sigOff)
		f32 := mustNewFile(t, raw32)
		c.Check(f32.Magic == types.Magic32, "synthetic image is Mach-O32")
		rep32, err := f32.AuditCodeCoverage()
		c.Check(err == nil, "Mach-O32 audit: %v", err)
		c.Check(rep32.Directories[0].Pages[0].State == "match", "Mach-O32 page matches")
		c.Check(rep32.Regions[0].VMAddress == 0x1000, "Mach-O32 VM coordinate %#x", rep32.Regions[0].VMAddress)

		// Live short read: the source shrinks after NewFile; the audit must
		// surface the read error instead of hashing zero padding.
		shrink := make([]byte, len(raw))
		copy(shrink, raw)
		mut := &mutableReaderAt{data: shrink}
		fLive, err := NewFile(mut)
		c.Check(err == nil, "live reader NewFile: %v", err)
		mut.resize(64) // cuts inside hashed page [64,96); no zero padding allowed
		_, err = fLive.AuditCodeCoverage()
		c.Check(err != nil, "short source read must error, got nil")

		// Repeated audits start from the original source and never mutate it.
		orig := append([]byte(nil), raw...)
		fRep := mustNewFile(t, raw)
		r1, err := fRep.AuditCodeCoverage()
		c.Check(err == nil, "first repeat audit: %v", err)
		r2, err := fRep.AuditCodeCoverage()
		c.Check(err == nil, "second repeat audit: %v", err)
		c.Check(bytes.Equal(raw, orig), "AuditCodeCoverage modified the input")
		c.Check(len(r1.Regions) == len(r2.Regions), "repeated calls return equivalent reports")
		c.Check(r1.Directories[0].Pages[0].State == r2.Directories[0].Pages[0].State, "repeated states equal")

		// Results own their data and survive File.Close.
		path := filepath.Join(t.TempDir(), "image.bin")
		c.Check(os.WriteFile(path, raw, 0o600) == nil, "write temp image")
		opened, err := Open(path)
		c.Check(err == nil, "Open temp image: %v", err)
		repClosed, err := opened.AuditCodeCoverage()
		c.Check(err == nil, "pre-close audit: %v", err)
		c.Check(opened.Close() == nil, "close file")
		got := repClosed.Directories[0].Pages[0]
		c.Check(len(got.Expected) == 32 && len(got.Actual) == 32 && got.State == "match",
			"digests readable after Close: %+v", got)
		c.Check(repClosed.Regions[len(repClosed.Regions)-1].FileOffset != 0, "regions readable after Close")
	})
}

// mutableReaderAt is a ReaderAt whose backing slice can shrink between calls.
type mutableReaderAt struct {
	data []byte
}

func (m *mutableReaderAt) resize(n int) { m.data = m.data[:n] }

func (m *mutableReaderAt) ReadAt(p []byte, off int64) (int, error) {
	if off < 0 {
		return 0, io.ErrUnexpectedEOF
	}
	if uint64(off) >= uint64(len(m.data)) {
		return 0, io.EOF
	}
	n := copy(p, m.data[off:])
	if n < len(p) {
		return n, io.EOF
	}
	return n, nil
}

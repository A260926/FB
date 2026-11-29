Public Go interface, package macho

Add `func (f *File) AuditCodeCoverage() (*CodeCoverageReport, error)` in `code_coverage.go`. The following exported result fields are required; extra diagnostic fields are welcome.

```go
type CodeCoverageReport struct { Directories []DirectoryAudit; Regions []CoverageRegion }
type DirectoryAudit struct {
    Index int             // physical order of CodeDirectory entries in SuperBlob
    SlotType uint32       // original SuperBlob index type
    BlobOffset uint64     // absolute file offset of CodeDirectory magic
    CodeLimit uint64
    HashType uint8
    Pages []CodePage       // ascending packed hash-slot index
    Unsupported string
}
type CodePage struct {
    Slot uint32
    FileOffset, Size, HashOffset uint64 // HashOffset points to stored digest bytes
    ScatterIndex int                    // -1 for contiguous mapping
    ScatterOffset uint64                // absolute file offset, zero if absent
    Expected, Actual []byte
    State string                        // match, mismatch, uncovered, unsupported
}
type CoverageState struct { DirectoryIndex int; State string; Slots []uint32 }
type CoverageRegion struct {
    SegmentIndex int  // zero-based among all segment commands, not load commands
    FileOffset, VMAddress, Size uint64
    Directories []CoverageState
}
```

Scope: thin little-endian Mach-O32/64. Obtain actual CodeDirectory identities and source bytes through the existing NewFile/LC_CODE_SIGNATURE path, and file-backed executable ranges through existing segments. Do not add a second Mach-O container parser. Preserve existing CodeSignature, CodeDirectory.Scatter, CodeSlots, signing and export interfaces; additional source and scatter-vector fields may be added without changing their old meaning. Audit is a separate opt-in operation, not a certificate or CMS verifier. Repeated calls start from the original source and do not modify input or accumulate records. Returned strings, digests and slices own their data and survive File.Close.

Recognize primary directory slot 0 and all alternate slots 0x1000..0x1004 in physical index order, retaining distinct identities even when blobs or digests are identical. Directory offsets and internal pointers are relative to their containing structures, not to the file or neighboring directory. Validate SuperBlob/index lengths, each complete blob and version-dependent header, identifier terminator, special-slot prefix, and ordinary hash array against that specific CodeDirectory's declared length before reading. Unsupported hash algorithms retain their type and stored digest; never treat them as matching. Supported hash types/sizes are SHA-1 (1/20), SHA-256 (2/32), SHA-256 truncated to its first 20 bytes (3/20). A known algorithm with an incompatible hash size is malformed.

Version fields follow the existing codesign types. Use CodeLimit64 only when present for the version and nonzero, otherwise CodeLimit. Without scatter, positive PageSize is an exponent (1..30 in this profile); slot i hashes file range [i*pageSize,min((i+1)*pageSize,CodeLimit)). The slot count equals ceil(CodeLimit/pageSize). PageSize=0 means a single slot over the whole nonempty range, or zero slots for an empty range. Read the complete page range for each digest before intersecting it with executable segments. Never hash only its executable intersection. All-zero stored digest means uncovered, with no claimed authentication of those bytes; retain the page and its source slot.

Scatter follows the packed-hash-slot interpretation in XNU's `hashes` function: each nonterminal entry's Base is the first file page number; Count is its consecutive page count. Ordinary hash slots are consumed sequentially across entries, not indexed by Base. TargetOffset is not used by that kernel lookup: this profile supports TargetOffset=0 and spare=0 only. Nonzero TargetOffset is an explicitly unsupported directory, not a guessed remapping. Entries are 24-byte big-endian records ending with Count=0, wholly inside the current directory. Runs must be increasing and nonoverlapping in file-page space; sum Count must not exceed NCodeSlots. NCodeSlots still equals ceil(CodeLimit/pageSize), as in CodeDirectory integrity validation. Unused trailing hash slots have no scatter mapping: preserve the original parser's raw CodeSlots, but do not turn unused slots into invented CodePage ranges. Each mapped page starts before CodeLimit; clip only its final end to CodeLimit. Holes between runs are real uncovered bytes. PageSize=0 with scatter is unsupported. Unknown directory versions outside 0x20001..0x20600 and exponent >30 are unsupported. When the mapping itself is unsupported, mark the entire executable range unsupported for that directory. When only the hash is unsupported, retain the known page mapping, with unsupported inside mapped pages and uncovered outside them. All arithmetic is checked before multiplication, shifting, indexing or allocation.

Regions are a common refinement for each executable segment's file-backed [Offset,Offset+Filesz), with VMAddress=Addr+(FileOffset-Offset). Filesz must not exceed Memsz. Preserve segment identity even when two executable segments alias the same file bytes. Split at every intersecting page/run/segment boundary from every directory; each region has all directory states, in directory order. The Slots list identifies the exact contributing page(s), not all pages with the same status. Only coalesce adjacent regions when SegmentIndex, VM continuity, and the complete ordered state-plus-slot-reference vectors agree. Uncovered bytes have an empty Slots list. A mismatching page remains mismatch in every executable intersection even if another directory matches those bytes. No overall trusted/clean boolean is returned. With no signature/directory, each executable segment has one unsigned state with DirectoryIndex=-1 and no slots. An unsigned image with no executable bytes yields no regions.

Reject malformed structure, duplicate singleton code-signature commands, duplicate directory slot types, conflicting/overlapping scatter runs, missing terminator, bad sizes, checked-arithmetic overflow and actual source short reads with an error that includes directory/slot and available absolute file offsets. Return no partial report. Unknown algorithms or supported-profile limits are reported as unsupported, not corruption. Audit must not panic. A reader that permits NewFile but later refuses an audited page must surface its read error rather than produce a digest of zero padding.

References:
https://github.com/apple-oss-distributions/Security/blob/main/OSX/libsecurity_codesigning/lib/codedirectory.h
https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/ubc_subr.c (hashes and scatter validation)

`task_support/fixture.Image` is normal input material, not a verifier. Its scatter image has two packed hashes for file pages 0 and 8 with a 16-byte page size, CodeLimit=144, and nine physical hash slots; the seven unused trailing slots are zero and do not represent covered pages. The probe checks only a minimal unsigned result; the new tests must independently cover all content and source relationships above.

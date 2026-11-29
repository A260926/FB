# PE layout mutation API

Add pe/fuzz_layout.go. Implementation, tests and example use only Go standard packages and this module. All input bytes are data, never executed.

```go
type LayoutMutation struct {
 FileOrder, VirtualOrder []int // permutations of original zero-based section indices
 RawPad, VirtualPad []uint32 // per original section: alignment units before it
 FaultIndex int // -1 for valid output; otherwise a zero-based References index
 MaxOutput uint32
}
type LayoutSection struct {
 Section int
 OldRaw, NewRaw, OldRVA, NewRVA uint32
 OldSize, NewSize, OldVirtualSize, NewVirtualSize uint32
}
type LayoutReference struct {
 Kind string // "file", "rva", "va"
 OldOffset, NewOffset uint32 // complete field's physical file location
 Width uint8 // 4 or 8 bytes
 OldValue, NewValue uint64
}
type LayoutRelocation struct {
 OldEntryOffset, NewEntryOffset, OldSiteRVA, NewSiteRVA uint32
}
type LayoutFault struct {
 Field int
 Offset uint32
 Width uint8
 Before, After uint64
}
type LayoutReport struct {
 Sections []LayoutSection // original index order
 References []LayoutReference // increasing OldOffset, unique physical fields
 Relocations []LayoutRelocation // increasing original entry offset
 Fault *LayoutFault
}
func MutateLayout(input []byte, plan LayoutMutation) ([]byte, LayoutReport, error)
func (f *File) LayoutVariant(plan LayoutMutation) (*File, LayoutReport, error)
```

Production integration: MutateLayout performs bounded source validation, parses with NewFile, calls File.LayoutVariant, and serializes the returned File with its real Bytes method. Do not implement an independent output encoder used only by MutateLayout. The variant owns a deep copy of all required header/section/reference data, can be serialized repeatedly with byte-identical results, and survives closing the original File or overwriting its reader's input. Original File and its parsed fields must not be modified by planning or variant serialization. For this feature LayoutVariant accepts ordinary file-view objects whose headers/sections match the original parse; reject edited objects or memory-view objects clearly rather than guessing origin coordinates. No new limits on legacy NewFile/Bytes callers.

Modify write.go's actual section emission to respect physical offsets independently of section-header order, and reloc_write.go's layout preparation to preserve a variant's already-planned relocation placement and reservation. Legacy unplanned files keep their current public behavior. Both APIs share this path; a private byte buffer that bypasses the existing writer is insufficient. Variant state remains valid across repeated Bytes calls, including a deliberately broken field applied after each valid serialization. MutateLayout's failure returns nil bytes/zero report; LayoutVariant's failure returns nil File/zero report.

Supported subset: little-endian I386 PE32 or AMD64 PE32+, file view only, 1..128 sections, input <=1MiB, FileAlignment and SectionAlignment powers of two in [512,65536], SectionAlignment >= FileAlignment. Input section raw and virtual ranges are nonoverlapping, unique names, nonempty raw data, VirtualSize <= Size; no virtual-only targets. All nonzero data directories except IMPORT, IAT, BASERELOC cause unsupported. No COFF symbol table/section relocations, certificates, nonzero checksum, or nonzero overlay bytes. Unknown header versions, arithmetic wrap, ambiguous/outside/truncated references and metadata overlaps cause error. Use existing NewFile and section-reading model after safe structural prechecks, not an unrelated PE parser. Preserve existing API behavior; no need to fix the legacy ImportedSymbols split-section limitation.

Imports: descriptor directory entirely in one raw-backed section, within declared size has a full five-zero-field terminator; descriptors' TimeDateStamp and ForwarderChain must be zero (unbound). DLL strings, thunk arrays and hint/name objects may be in different sections from the descriptor, but each whole object is contiguous within one section. OFT zero means lookup through FT. Otherwise require the FT values to match lookup values before mutation. Support named/ordinal entries and width-specific high ordinal bit, preserve ordinal and hint. Strings and arrays must terminate within their own section, at most4096 entries/bytes; reject invalid high bits rather than truncating. Rewrite each RVA-valued descriptor field and each nonordinal thunk; aliases are visited once and cannot conflict.

Base relocation directory, if present, starts at the beginning of the unique .reloc section, is bounded by its size and has complete >=8-byte even blocks. I386 supports ABSOLUTE padding/HIGHLOW; AMD64 ABSOLUTE/DIR64. Targets are complete raw-backed pointer fields in other sections; their stored VA must be ImageBase plus a unique raw-backed RVA. A relocation site and its pointed-to section may move independently. Reject overlapping/duplicate relocation sites or sites overlapping interpreted metadata. Do not infer unlisted pointers. ImageBase stays constant; reject rewritten PE32 values that do not fit32 bits. Rebuild nonpadding entries grouped by new target-site page, ascending page then offset; pad odd groups with ABSOLUTE. Preserve a record mapping old nonpadding entry to the new entry.

Placement is deterministic. Keep original header section-table order and original noninterpreted payload bytes. Compute header length from the original e_lfanew, FileHeader, exact class-specific OptionalHeader and section count, rounded up to FileAlignment, and zero header padding. Raw cursor starts at that header length; virtual cursor starts at the same length rounded up to SectionAlignment. In each supplied order, add the original-index pad count times the corresponding alignment, then place the section at the aligned cursor. Raw section sizes stay original, except .reloc: reserve `align(max(original Size,12*N),FileAlignment)` bytes for N nonpadding relocation entries; its new VirtualSize is that reservation. This safe reservation is part of the contract, so table regrouping cannot recursively invalidate the chosen layout. Other VirtualSize stays original. Advance virtual cursor by align(max(NewSize,NewVirtualSize),SectionAlignment). Update SizeOfHeaders, SizeOfImage, directory addresses and sizes, entry RVA if nonzero, and raw/RVA section fields. The relocation directory Size is the rebuilt actual table size, not reserved padding. No minimal-packing requirement.

References includes every nonzero typed address field interpreted above: section PointerToRawData (file), entry/directory RVA, import descriptor/lookup/IAT RVA and relocated stored VA. Do not include zero/ordinal/scalar sizes. Record unchanged addresses too. A field's OldOffset follows original file bytes, NewOffset follows its owning payload/header after placement. The generic report does not count the two-byte base-relocation encoded site as an RVA field; use Relocations for those. Aliased physical fields appear once. Fields cannot partially overlap. No report field borrows mutable input slices.

Validate the whole plan and input before publishing output. Permutations must contain every original index once, pad arrays must have exactly section-count elements, each pad<=16, MaxOutput in1..8MiB; the complete padded result must fit MaxOutput before allocation. On any error return nil output and a zero LayoutReport; do not modify input or plan. A later valid call must still work.

FaultIndex=-1 returns valid repaired bytes. For another valid index, start from the exact same repaired bytes, replace that reference field by all-one bits of its width, and fill Fault with the true position and before/after values. All other bytes equal the valid variant; References still describes the repaired image. Out-of-range FaultIndex is an error. This deliberately invalid byte image is returned for defensive parser testing; it need not pass NewFile. Never execute it.

New pe/fuzz_layout_contract_test.go defines TestLayoutReferences, TestLayoutRelocations, TestLayoutFailures through task_support/taskcheck.Run and C.Check, plus native FuzzLayoutMutation with at least one actual seed. Native fuzz only transforms the bounded synthetic images and checks invariants; normal target command runs its deterministic seed corpus, not an unbounded campaign. Example examples/layout-mutate accepts one output file path and writes a line `layout_mutation_ok` only after calling production and checking real output. Support fixture.Image supplies two inert baseline images; add independent richer fixtures in Go tests.

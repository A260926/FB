# Public exception API contract

Implement these public declarations in the elf_reader package (production files eh_frame.go and exception_edges.go):

```go
type ExceptionAction struct {
    Kind string // "catch" or "cleanup"; filter 0 denotes cleanup
    Filter int64
    TypeInfo uint64 // catch with null TypeInfo means catch-all
    Offset uint64 // absolute original file offset of action record; 0 for implicit cleanup
}
type ExceptionEdge struct {
    FunctionStart, FunctionEnd uint64
    Start, End uint64 // half-open protected call-site interval
    LandingPad uint64 // zero denotes outward propagation
    LSDAOffset, CallSiteOffset, ActionOffset uint64 // absolute file offsets
    Actions []ExceptionAction // ordered; propagation has none, implicit cleanup has one
}
type ExceptionIndex struct { Edges []ExceptionEdge }
func ReadExceptionEdges(f *ELF64File) (*ExceptionIndex, error)
func (idx *ExceptionIndex) Lookup(pc uint64, returnAddress bool) ([]ExceptionEdge, error)
```

Errors return no partial index. Index and action data must remain valid after input Raw changes. Lookup returns all matching entries (empty on uncovered PCs); returnAddress=true means subtract one before matching, and zero return address is an error. Ordinary instruction address zero is not decremented. Do not return the preceding entry for a gap or an exclusive tail.

Call-site start is relative to the FDE function start. LandingPad is relative to LPStart, whose omitted value is function start. Independent witness in fixture.SplitBases: function [0x1000,0x1100), LPStart=0x1080, start=0x10, length=0x10, landing=0x20 => [0x1010,0x1020) and 0x10a0. Instruction 0x1020 misses; return address 0x1020 matches because it denotes instruction 0x101f. Return address 0x1010 misses. Explicit LPStart does not shift protected ranges. LSDA/action offsets above refer to file offsets, not virtual addresses or one-based action indices. No landing pad yields empty Actions; a landing pad with action index zero yields one cleanup with Offset=0 and ActionOffset=0.

Add examples/exception_edges/example.go in package checkedexample (no main), exporting:

```go
func Read(raw []byte) (*elf_reader.ExceptionIndex, error)
```

It must use ParseELF64File then ReadExceptionEdges and return their result/error. Fixed consumer compiles, calls, and checks both production entry and example against the independent witness. Full action graphs, CIE/FDE parsing and all other requirements remain the implementation task; no implementation is supplied by this contract or fixture.

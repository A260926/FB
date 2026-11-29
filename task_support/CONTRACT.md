Public interface (C++17, namespace COFFI)

Define these aggregate types in `coffi/unwind_rewrite.hpp`; implement the function in `coffi/unwind_rewrite.cpp`.

```cpp
struct RuntimeFunction { uint32_t begin, end, unwind; };
struct PrologBoundary { uint32_t old_offset, new_offset; };
struct FunctionLayout {
    RuntimeFunction original;
    uint32_t begin, end;
    std::vector<PrologBoundary> prolog;
};
struct RewriteBinding {
    RuntimeFunction original, output;
    size_t directory_index; // SIZE_MAX for chain-only tuple
    uint32_t xdata_offset;  // relative to requested target xdata RVA
};
struct RewritePlan {
    std::vector<uint8_t> pdata, xdata;
    std::vector<RewriteBinding> bindings;
};
RewritePlan plan_unwind_rewrite(const coffi& image,
    const std::vector<FunctionLayout>& layouts, uint32_t xdata_rva);
```

All offsets are bytes. RUNTIME_FUNCTION is three little-endian uint32 fields, and intervals are half open. Read the exception directory at index 3 using the original COFFI section data and RVAs. Each consumed span must have one unique, complete file-backed section mapping; zero fill is not metadata. A directory of size zero yields an empty plan only with empty layouts. Reject incomplete 12-byte rows, duplicate tuples and overlapping original root intervals. All additions and multiplications must be checked before indexing or allocation.

Supported: AMD64 PE32+, version-1 UNWIND_INFO, flags 0 or CHAININFO=4. E/U handlers, indirect low-bit runtime entries, other versions and unsupported opcodes are errors. The header is 4 bytes; CountOfCodes counts 2-byte slots, not operations. Support PUSH_NONVOL, ALLOC_SMALL, ALLOC_LARGE (both forms), SET_FPREG, SAVE_NONVOL/FAR, SAVE_XMM128/FAR, PUSH_MACHFRAME. Validate their defined opcode/info/slot shapes; preserve header frame fields and all operand bytes. The chain tuple starts at `align_up(4+2*CountOfCodes,4)`. Check complete spans before reading and detect cycles in the tuple-reference graph; shared acyclic records are legal. Chain parents must satisfy the ABI's frame-register and frame-offset consistency. This tool does not execute operations or check machine instructions against caller-supplied layouts.

One layout is required for each unique tuple reachable from an original directory row, including chain-only tuples. Match by all three original fields, never by xdata address alone. Missing, extra and duplicate layouts fail. A layout lists strictly increasing old and new boundaries, beginning with (0,0), including the old prolog size and every primary operation CodeOffset. The maximum old boundary equals SizeOfProlog; extra boundaries inside that range are allowed. A zero-size prolog needs only (0,0). New prolog offsets fit uint8 and the new function size; old primary offsets fit the old prolog. Preserve descending primary-operation order and keep operand slots intact. New root intervals must not overlap; chain-only intervals may share root code as described by their explicit tuples. A parent embedded in a chain uses its own layout, without applying its child's map.

For records with the same original xdata RVA, equal transformed headers, operation bytes and transformed chain tails share one new record; differing content gets different records. Do not merge records originating at different old RVAs. Changes to a chain parent's allocated xdata RVA are part of the transformed tail. Allocate all new records at 4-byte boundaries, fill padding with zero, and point every reference to a complete record. Order original-RVA groups ascending; within each group, order resulting variants by the smallest owning original tuple lexicographically. This makes allocation independent of layout input order. Reject arithmetic overflow, a non-aligned target xdata RVA and overlap between generated xdata bytes and any new function interval. No writing to the original image is involved.

Emit only original directory roots in pdata, sorted by new begin/end, with rewritten unwind fields. Bindings list the original root rows in original row order, followed by chain-only tuples in lexicographic tuple order. Each binding preserves old tuple identity, gives the exact output tuple and xdata offset, and remains valid after image/layout destruction. All failures throw an exception derived from std::exception with original tuple/RVA context; no partial plan is returned.

The format reference is Microsoft's x64 exception handling document:
https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64

`task_support/fixture.hpp` is normal starting material only. Extend it or generate independent buffers for new cases. `task_support/api_consumer.cpp` checks only a small identity-layout result; it does not implement the transformation.

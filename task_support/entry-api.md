# Entry selection C API
The new public header is libudis86/entry_select.h. It includes stdint.h and stddef.h.

    struct ud_entry_candidate { size_t offset; uint32_t weight; int required; };
    struct ud_entry_selection {
        uint32_t selected_mask;
        uint64_t total_weight;
        size_t instruction_count;
        /* further owned instruction, edge, root and witness records designed by implementer */
    };
    enum ud_entry_status { UD_ENTRY_OK=0, UD_ENTRY_UNSAT=1, UD_ENTRY_ARGUMENT=2, UD_ENTRY_NOMEM=3 };
    int ud_select_entries64(const uint8_t *code, size_t size,
        const struct ud_entry_candidate *roots, size_t root_count,
        struct ud_entry_selection **out);
    void ud_entry_selection_free(struct ud_entry_selection *result);

Mask bit i refers to roots[i], not address order. Instruction records are the union of selected root closures; only identical starts share an instruction. All recorded offsets are bytes relative to code[0]. Edges distinguish fallthrough, taken branch, call reference and unresolved transfers. Only execution edges contribute reachability; call references do not. Each instruction provides a bit mask of selected roots reaching it. Invalid roots are reported individually; optional roots whose weight loses to an alternative valid root are not malformed input. All weights must be positive, required must be 0/1. root_count=0 permits code=NULL,size=0 and roots=NULL. Otherwise code and roots must be nonnull, 1<=size<=65536, each root is in range. out must be nonnull; failures set *out=NULL. Free(NULL) is allowed. No partial owned report on failure. Status and fault categories are stable public enums; further record layout is implementer-designed and documented. No computation budget cutoff may return OK with a nonoptimal choice.

Control scope: near CALL/JMP, Jcc and loop/counter branches as listed in prompt; RET/RETF/INT3/UD2/HLT are terminals. Other control transfers (including far CALL/JMP, INT/INTO, IRET variants, SYSCALL/SYSENTER/SYSRET/SYSEXIT, XBEGIN) are unsupported. Instructions not modifying control flow are ordinary. Decoder mnemonic invalid always invalidates that path, even with nonzero length. No attempt to infer runtime branch predicates. A direct internal edge out of [0,size) is invalid. A zero-displacement branch to the next instruction is one shared start, not two instructions.

Tie break is by offsets sorted ascending, preferring selected (1) at the first difference. Reports may preserve original root indices; swapping the input order must preserve selected offset set. A nonempty root with a self-conflicting closure has a witness of two paths within that root; no valid mandatory solution returns UNSAT. The maximum weight valid set is inclusion-maximal because all weights are positive, so every valid excluded root has a conflict with a selected root.

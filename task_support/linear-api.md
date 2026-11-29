Add libregexp-linear.h and libregexp-linear.c. The original libregexp.h API stays usable.

```c
typedef struct LRELinear LRELinear;
typedef struct {
    uint64_t program_states, state_visits, peak_threads, peak_capture_cells;
} LRELinearStats;
LRELinear *lre_linear_prepare(const uint8_t *bc, size_t bc_len,
                             void *opaque, int *status);
int lre_linear_exec(const LRELinear *plan, uint8_t **capture,
                    const uint8_t *text, int cindex, int length,
                    LRELinearStats *stats);
void lre_linear_free(LRELinear *plan);
```

Include stdint.h and stddef.h. prepare sets status=0 on success, -1 for allocation failure, -3 for unsupported syntax/options; NULL on failure. The input is unmodified bytecode returned by this version's lre_compile, with the returned exact length. Source syntax in the prompt is the required subset; an equivalent opcode sequence is supported regardless of how the original source spelled it. Finite counted-register loops need not be expanded; no external bytecode reader is required. A genuinely nullable quantified body, finite counted-register loop, named capture, lookaround or backreference retained in the bytecode is unsupported even when unreachable on one subject. Equivalent spellings such as a{0,1} and a? cannot be distinguished from bytecode and have equal support. Unbounded nested repetitions can compile to set_i32/loop_check_adv instructions with INT32_MAX sentinels and conservative progress checks; the required nonnullable (a+)+ and (a|aa)+ forms must be recognized and supported, not rejected by a blanket opcode ban. Zero quantification of a nonnullable body, including a?, is supported. Empty expressions and empty alternatives without nullable quantified bodies are supported.

exec returns 1 for match, 0 for no match, -1 for allocation failure, -2 for host timeout; -4 for invalid cindex/length or required NULL pointers. text may be NULL only at length=0; use a stable internal empty view if needed. capture has at least 2*lre_get_capture_count(original_bc) elements. On success pointers refer into text, NULL pairs mean nonparticipation. On no match/error clear all capture pairs. A non-NULL stats is required; initialize it on every call. The plan owns its code and captures no subject pointers after exec; free(NULL) is harmless. opaque is borrowed until plan free and used with existing lre_realloc/lre_check_timeout callbacks. No global execution state. Invalid calls do not change plan state.

M=program_states is the number of executable states in the prepared plan (including search scaffolding and epsilon/capture states), fixed for a plan; it must be at most 8*(bc_len+1). G is capture_count, N=length-cindex. state_visits counts each attempted executable-state processing, including rejected/duplicate candidate attempts and zero-width processing. Work hidden in a retry loop is still counted. The bound is state_visits <= 64*(M+1)*(N+1). peak_threads <= 8*(M+1); peak_capture_cells <= 64*(M+1)*(G+1). A capture cell stores one input offset/pointer, not an arbitrarily large history. Document other bounded scalar state and account for any source-sized or input-sized allocations: runtime auxiliary memory is O(M*(G+1)), excluding the caller's subject and output. Preparing may use O(bc_len*(G+1)) space; no path enumeration or determinization with exponential construction. These statistics are execution observations, not formulas filled in after matching.

Byte strings use values 0..255. No flags means ordinary dot/anchor semantics from libregexp; predefined character classes keep the old byte-domain meaning. No Unicode or ignorecase mode is requested. Compilation remains lre_compile; do not claim this endpoint accepts general JavaScript RegExp.

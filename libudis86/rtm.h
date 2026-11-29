#ifndef UD_RTM_H
#define UD_RTM_H
#include <stddef.h>
#include <stdint.h>
/* Public contract only; implementation is to be added in rtm.c. All pc/trace
 * positions are code-buffer offsets, not virtual addresses. GPR order is
 * RAX,RCX,RDX,RBX,RSP,RBP,RSI,RDI,R8..R15. Memory arrays follow input cell order.
 * MOV with FS/GS segment override is UD_RTM_UNSUPPORTED; no segment base is
 * inferred. Unprefixed RIP-relative 8-byte MOV is supported. Every diagnostic,
 * for ANY ud_rtm_reason, makes report.complete=0; unaffected paths remain.
 * complete=1 means no diagnostics and no exploration truncation.
 * Return 0 includes partial reports; invalid parameters/allocation return nonzero
 * and leave *out NULL. Reports own every allocation. Free(NULL) is safe. */
struct ud_rtm_cell { uint64_t address, value; };
struct ud_rtm_input {
 const uint8_t *code; size_t size, entry; uint64_t base, gpr[16];
 const struct ud_rtm_cell *cells; size_t cell_count, max_states; unsigned max_depth;
};
struct ud_rtm_terminal {
 size_t pc; uint64_t gpr[16], memory[16]; size_t *trace, trace_count;
};
enum ud_rtm_event_kind { UD_RTM_COMMIT=1, UD_RTM_ABORT=2 };
struct ud_rtm_event {
 size_t pc; enum ud_rtm_event_kind kind; unsigned depth;
 uint64_t committed_before[16], tentative_before[16], committed_after[16];
 size_t *trace, trace_count;
};
enum ud_rtm_reason {
 UD_RTM_DECODE=1, UD_RTM_UNSUPPORTED, UD_RTM_TARGET,
 UD_RTM_MEMORY, UD_RTM_CONTEXT, UD_RTM_DEPTH, UD_RTM_LIMIT
};
struct ud_rtm_diagnostic { size_t pc; enum ud_rtm_reason reason; };
struct ud_rtm_report {
 int complete; struct ud_rtm_terminal *terminals; size_t terminal_count;
 struct ud_rtm_event *events; size_t event_count;
 struct ud_rtm_diagnostic *diagnostics; size_t diagnostic_count;
};
int ud_rtm_analyze(const struct ud_rtm_input *, struct ud_rtm_report **out);
void ud_rtm_free(struct ud_rtm_report *);
#endif

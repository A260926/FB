/*
 * libregexp-linear.h - explicit linear-time execution path for the
 * bytecode produced by libregexp's compiler (lre_compile).
 *
 * The original lre_exec is a depth-first backtracking interpreter with
 * choice-point stacks.  The LRELinear plan prepared from the same
 * bytecode is executed by a position-synchronous dynamic program over a
 * fixed state graph: every (state, text position) configuration is
 * evaluated at most once, so for a fixed plan the work is linear in the
 * searched text length and the resident state is O(M*(G+1)) where M is
 * the number of plan states and G the capture count.
 *
 * The ordered branch/greedy/lazy semantics and all capture results are
 * kept identical to lre_exec for the supported syntax subset described
 * in task_support/linear-api.md.
 */
#ifndef LIBREGEXP_LINEAR_H
#define LIBREGEXP_LINEAR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LRELinear LRELinear;

typedef struct {
    uint64_t program_states;       /* M: executable states in the plan   */
    uint64_t state_visits;         /* state evaluations performed        */
    uint64_t peak_threads;         /* max live candidate states/layer    */
    uint64_t peak_capture_cells;   /* max offset cells held by runtime   */
} LRELinearStats;

/*
 * Prepare an owned, read-only plan from unmodified lre_compile bytecode
 * of exactly bc_len bytes.  Returns NULL on failure and sets *status to
 * 0 on success, -1 on allocation failure or -3 for unsupported
 * syntax/options/bytecode structures.  The bytecode buffer may be
 * released as soon as prepare returns; the plan keeps its own copy of
 * everything it needs.  opaque is borrowed and passed to the host
 * lre_realloc / lre_check_timeout callbacks.
 */
LRELinear *lre_linear_prepare(const uint8_t *bc, size_t bc_len,
                             void *opaque, int *status);

/*
 * Execute the plan.  capture points at an array of at least
 * 2*lre_get_capture_count(bc) uint8_t* entries (the same layout as
 * lre_exec).  Returns 1 on match, 0 on no match, -1 on host allocation
 * failure, -2 on host timeout and -4 on invalid arguments.  On match
 * capture pairs point into text (NULL pairs mean non-participation); on
 * no match or error all capture pairs are cleared.  stats must be
 * non-NULL and is (re)initialized on every call.
 */
int lre_linear_exec(const LRELinear *plan, uint8_t **capture,
                    const uint8_t *text, int cindex, int length,
                    LRELinearStats *stats);

/* Release a plan and all of its resources.  NULL is harmless. */
void lre_linear_free(LRELinear *plan);

#ifdef __cplusplus
}
#endif

#endif /* LIBREGEXP_LINEAR_H */

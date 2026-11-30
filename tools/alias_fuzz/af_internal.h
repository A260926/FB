/* Internal declarations for the alias-arithmetic fuzzing tool.
 * The public interface lives in tools/alias_fuzz/af.h; everything here is
 * shared between model.c, runner.c, reduce.c and main.c only. */
#ifndef ALIAS_FUZZ_INTERNAL_H
#define ALIAS_FUZZ_INTERNAL_H

#include "tools/alias_fuzz/af.h"

#define AF_SLOTS      16
#define AF_ROLE_V     0u
#define AF_ROLE_Q     1u
#define AF_ROLE_R     2u
#define AF_LIMIT      (INT64_C(4611686018427387903)) /* 2^62 - 1 */

typedef struct {
    uint64_t node;
    af_opcode op;
    int      dst1;              /* set/add/sub/mul: value slot; div: quotient slot */
    int      dst2;              /* div: remainder slot, -1 otherwise */
    int      slot_a, slot_b;    /* operand slots; set: -1 */
    uint64_t ref_a, ref_b;      /* operand node ids; set: 0 */
    char     role_a, role_b;    /* AF_ROLE_V/Q/R; set: 0 */
    int64_t  lit;               /* set literal */
    int64_t  out1, out2;        /* model outputs; out2 only for div */
    unsigned alias_mask;
} af_node;

typedef struct {
    af_node  *items;
    size_t    count, cap;
} af_trace;

/* lifecycle (model.c) */
void af_trace_free(af_trace *t);
int  af_parse(const char *text, size_t len, af_trace *out);
char *af_serialize(const af_trace *t, size_t *out_len);

/* bounded independent integer model (model.c) */
int  af_model_check(const af_trace *t);
int  af_model_arith(af_opcode op, int64_t a, int64_t b, int64_t *q, int64_t *r);
int  af_lit_candidates(int64_t x, int64_t cand[3], int *ncand);

/* replay engine (runner.c) */

/* reducer (reduce.c) */
int af_reduce(const af_trace *t, const af_options *opt, af_result *final_res,
              char **out, size_t *out_len);

/* PRNG used by the generator (model.c) */
uint64_t af_splitmix64(uint64_t *state);

#endif

/*
 * abi_fuzz.h - by-value aggregate ABI fuzzing toolkit for libffi.
 *
 * This header is shared by the CLI (main.c/cli.c), the model/serializer
 * (model.c), the C code generator (codegen.c), the subprocess runner
 * (proc.c), the oracle pipeline (oracle.c), the reducer (reduce.c) and the
 * task contract tests (contract.c).
 *
 * The fuzzed type scope is intentionally narrow and is enforced while
 * building cases:
 *   - FFI_DEFAULT_ABI on the host platform, non-variadic functions only
 *   - 0..AF_MAX_PARAMS parameters
 *   - scalar leaves: int8_t, uint16_t, int32_t, uint64_t, float, double
 *   - non-empty nested structs and fixed-length arrays of the allowed types
 *   - at most AF_MAX_STRUCT_DEPTH struct nesting levels
 *   - at most AF_MAX_LEAVES scalar leaf occurrences per top-level type
 *   - no pointers, unions, bitfields or packed structures
 *
 * Every case is fully described by a text file (see README.md for the
 * format).  Replay reads that file and regenerates identical C sources;
 * it never draws random numbers.
 */
#ifndef ABI_FUZZ_H
#define ABI_FUZZ_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AF_MAX_PARAMS       12
#define AF_MAX_LEAVES        24   /* scalar leaf occurrences per top-level type */
#define AF_MAX_STRUCT_DEPTH  3
#define AF_ID_LEN            24
#define AF_KEY_LEN           320
#define AF_IDENT_LEN         160
#define AF_PATH_LEN          320
#define AF_MAX_ARR_IDX       8

#define AF_CASE_MAGIC        "ABI-FUZZ-CASE"
#define AF_REPORT_MAGIC      "AFREPORT"

/* ------------------------------------------------------------------ */
/* Scalar leaf kinds                                                   */
/* ------------------------------------------------------------------ */
typedef enum {
    AF_K_I8 = 0,   /* int8_t   / FFI_TYPE_SINT8  */
    AF_K_U16,       /* uint16_t / FFI_TYPE_UINT16 */
    AF_K_I32,       /* int32_t  / FFI_TYPE_SINT32 */
    AF_K_U64,       /* uint64_t / FFI_TYPE_UINT64 */
    AF_K_F32,       /* float    / FFI_TYPE_FLOAT  */
    AF_K_F64,       /* double   / FFI_TYPE_DOUBLE */
    AF_K_N
} af_kind;

const char *af_kind_name(af_kind k);    /* "int8_t" etc, used in case files */
const char *af_kind_ctype(af_kind k);   /* "int8_t" etc, used in generated C */
const char *af_kind_ffi(af_kind k);     /* "ffi_type_sint8" (no &) */
unsigned    af_kind_bytes(af_kind k);
int         af_kind_is_float(af_kind k);
af_kind     af_kind_parse(const char *s); /* returns AF_K_N on failure */
uint64_t    af_kind_mask(af_kind k);      /* low 8*bytes bits set */

/* ------------------------------------------------------------------ */
/* Type tree                                                           */
/* ------------------------------------------------------------------ */
typedef enum {
    AF_N_LEAF = 1,
    AF_N_STRUCT = 2,
    AF_N_ARRAY = 3
} af_nkind;

typedef struct af_node {
    char id[AF_ID_LEN];
    af_nkind nk;
    af_kind kind;                 /* AF_N_LEAF only */
    struct af_node **mem;         /* AF_N_STRUCT: ordered members */
    size_t nm;
    struct af_node *elem;         /* AF_N_ARRAY: element type */
    size_t len;                   /* AF_N_ARRAY: fixed length (>=1) */
} af_node;

typedef struct {
    char id[AF_ID_LEN];           /* stable parameter id, e.g. "P0" */
    af_node *type;                /* LEAF or STRUCT, owned by the case */
} af_param;

/*
 * One scalar leaf occurrence in a top-level type.  A leaf declaration
 * inside an array is repeated per index; ident is the reduction-stable
 * identity (leaf node id plus array indices), key is the full canonical
 * path used in case files and reports, fpath is the C field path relative
 * to the generated root variable (e.g. ".f_S6.f_L7" or ".f_A4[2]").
 */
typedef struct {
    char key[AF_KEY_LEN];
    char ident[AF_IDENT_LEN];
    char fpath[AF_PATH_LEN];
    char leaf_id[AF_ID_LEN];
    char root_id[AF_ID_LEN];      /* parameter id ("P0") or "RET" */
    af_kind kind;
    int idx[AF_MAX_ARR_IDX];
    int nidx;
    uint64_t bits;                /* input occurrence value bits */
} af_occ;

typedef enum {
    AF_R_COPY = 0,     /* ret = (T)src1 */
    AF_R_ADD_IMM = 1,  /* ret = (T)(src1 + imm) */
    AF_R_ADD2 = 2,     /* ret = (T)(src1 + src2) */
    AF_R_CONST = 3     /* ret leaf = const_bits (zero-param cases) */
} af_rop;

typedef struct {
    char ret_ident[AF_IDENT_LEN];
    af_rop op;
    char src_ident1[AF_IDENT_LEN];
    char src_ident2[AF_IDENT_LEN];
    int64_t imm;
    uint64_t const_bits;
} af_rule;

typedef struct af_case {
    uint64_t seed;
    char caseid[64];
    char archetype[48];           /* "" for seeded random cases */
    char host[96];
    unsigned idc;                 /* node id allocator counter */

    af_param params[AF_MAX_PARAMS];
    size_t nparams;
    af_node *ret;                 /* return type, owned */

    af_rule *rules;
    size_t nrules;

    af_occ *in;                   /* input leaf occurrences (values live here) */
    size_t nin;
    af_occ *out;                  /* return leaf occurrences */
    size_t nout;
} af_case;

void   af_case_init(af_case *c);
void   af_case_free(af_case *c);
void   af_node_free(af_node *n);
af_case *af_case_clone(const af_case *c);

/* Node builders (ids are allocated from c->idc) */
af_node *af_new_leaf(af_case *c, af_kind k);
af_node *af_new_leaf_named(af_case *c, af_kind k, const char *id);
af_node *af_new_struct(af_case *c, af_node **members, size_t n);
af_node *af_new_struct_named(af_case *c, const char *id, af_node **members, size_t n);
af_node *af_new_array(af_case *c, af_node *elem, size_t len);
af_node *af_new_array_named(af_case *c, const char *id, af_node *elem, size_t len);
int      af_add_param(af_case *c, const char *pid, af_node *type);
void     af_set_return(af_case *c, af_node *ret);
size_t   af_node_occ_count(const af_node *n);
int      af_add_rule(af_case *c, const char *ret_ident, af_rop op,
                      const char *s1, const char *s2, int64_t imm, uint64_t cbits);

/* Rebuild c->in/c->out occurrence lists from the trees; input bits are
 * preserved by ident across structural mutations.  Rules are NOT edited
 * here; mutation helpers repair them. */
int      af_case_recollect(af_case *c);

const af_occ *af_find_in_ident(const af_case *c, const char *ident);
const af_occ *af_find_out_ident(const af_case *c, const char *ident);
int      af_case_has_ident(const af_case *c, const char *ident);
int      af_case_guard_present(const af_case *c, const char *guard_id);

/* Value helpers */
uint64_t af_bits_from_double(af_kind k, double v);
void     af_set_in_bits(af_case *c, const char *ident, uint64_t bits);
void     af_set_in_num(af_case *c, const char *ident, double v);

/* Deterministic RNG (xorshift64) */
typedef struct { uint64_t s; } af_rng;
void     af_rng_seed(af_rng *r, uint64_t seed);
uint64_t af_rng_u64(af_rng *r);
unsigned af_rng_range(af_rng *r, unsigned n); /* n>0 */

/* ------------------------------------------------------------------ */
/* Case generation                                                      */
/* ------------------------------------------------------------------ */
#define AF_FIXED_COUNT 9

/* Build one of the handcrafted deterministic archetypes (index < AF_FIXED_COUNT).
 * These cover: original nested-float aggregate regression, homogeneous
 * float/double aggregates, same-size/align float-vs-integer classification
 * split, mixed int/float nesting, nested tail padding, a 12-parameter
 * register-exhausting signature, and >32-byte returns. */
int af_build_fixed(unsigned index, af_case *c);
const char *af_fixed_name(unsigned index);

/* Build one seeded random case; rng supplies the stream. */
int af_build_random(af_rng *rng, uint64_t seed, unsigned seq, af_case *c);

/* Build the ordered campaign list: fixed archetypes first, then seeded
 * random cases until n total.  Returns malloc'd array of n af_case
 * (caller frees each with af_case_free and the array with free). */
int af_build_campaign(uint64_t seed, size_t n, af_case **out_cases, size_t *out_n);

/* ------------------------------------------------------------------ */
/* Case file serialization (see README.md)                             */
/* ------------------------------------------------------------------ */
int af_case_write(const af_case *c, const char *path);
int af_case_read(const char *path, af_case *out); /* 0 ok, -1 error */

/* ------------------------------------------------------------------ */
/* Verdict / classification                                            */
/* ------------------------------------------------------------------ */
typedef enum {
    AF_CAT_OK = 0,
    AF_CAT_COMPILE,     /* system compiler rejected generated sources */
    AF_CAT_TOOL,        /* harness/infra failure (spawn, IO, bad report) */
    AF_CAT_LAYOUT,      /* native sizeof/align/offsetof != libffi layout */
    AF_CAT_ARG,         /* parameter leaf mismatch (received or preserved) */
    AF_CAT_RET,         /* return leaf mismatch */
    AF_CAT_SENTINEL,    /* caller buffer guard word corrupted */
    AF_CAT_SIGNAL,      /* worker died by signal */
    AF_CAT_TIMEOUT      /* worker/compiler exceeded deadline */
} af_cat;

typedef enum {
    AF_DIR_ANY = 0,
    AF_DIR_CALL = 1,     /* ffi_call -> native function */
    AF_DIR_CLOSURE = 2   /* native caller -> ffi closure */
} af_dir;

const char *af_cat_name(af_cat cat);
af_cat      af_cat_parse(const char *s);
const char *af_dir_name(af_dir d);
af_dir      af_dir_parse(const char *s);

typedef struct {
    af_cat cat;
    af_dir dir;
    int signo;                 /* AF_CAT_SIGNAL */
    char identity[AF_IDENT_LEN + 32]; /* leaf ident or guard id */
    char path[AF_PATH_LEN];
    char want[24];
    char got[24];
    char detail[512];
} af_verdict;

void af_verdict_init(af_verdict *v);

/* Match a candidate verdict against the seed witness under reduction
 * rules: same category and direction; signals keep the exact signal
 * number; leaf/sentinel diffs keep the original identity (and the
 * identity must still exist in the candidate case). */
int af_verdict_matches(const af_verdict *seed, const af_verdict *cand,
                       const af_case *cand_case);

/* ------------------------------------------------------------------ */
/* Subprocess / file helpers (proc.c)                                  */
/* ------------------------------------------------------------------ */
typedef struct {
    int spawn_failed;
    int exited;
    int exit_code;
    int signaled;
    int signo;
    int timed_out;
} af_proc_result;

/* Run argv (NULL terminated) with output redirected to logpath (both
 * stdout and stderr).  timeout_ms <= 0 means no timeout.  Returns 0 when
 * the process was spawned and reaped (res describes outcome); -1 on
 * fork/exec failure (res.spawn_failed set). */
int af_run_capture(const char *const argv[], const char *cwd,
                   const char *logpath, int timeout_ms,
                   af_proc_result *res);

int af_file_read(const char *path, char **buf, size_t *len);
int af_file_write(const char *path, const void *data, size_t len);
int af_file_write_str(const char *path, const char *s);
int af_mkdir_p(const char *path);
int af_copy_file(const char *src, const char *dst);
int af_copy_tree(const char *src, const char *dst); /* copies regular files */
int af_chmod_x(const char *path);

/* Resolve repository root (directory containing task_support/ and
 * .task-build/).  Uses AF_REPO_ROOT when set, else the executable path. */
const char *af_repo_root(void);
const char *af_cc(void);                 /* $CC or "cc" */
const char *af_ffi_include_dir(void);   /* <root>/.task-build/ffi/include */
const char *af_ffi_lib(void);           /* <root>/.task-build/ffi/.libs/libffi.a */

/* ------------------------------------------------------------------ */
/* Code generation (codegen.c)                                         */
/* ------------------------------------------------------------------ */
/* Writes af_types.h, af_native.c and af_worker.c into dir.  All three
 * are regenerated deterministically from the case. */
int af_gen_sources(const af_case *c, const char *dir);

/* ------------------------------------------------------------------ */
/* Oracle pipeline (oracle.c)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    af_verdict v;
    char *report;          /* captured worker stdout/stderr log */
    char dir[1024];        /* work directory used */
    unsigned leaf_checks;  /* number of leaf comparisons performed */
    unsigned guard_checks;
    int call_ran;
    int closure_ran;
    unsigned layout_structs;
    int layout_ok;
} af_oracle_result;

void af_oracle_result_free(af_oracle_result *r);

/* Full isolated oracle run for one case: write case file + sources,
 * compile with the system C compiler into dir, execute the worker
 * subprocess, parse the AF report and classify.  Always returns 0 for
 * normal operation (a compiler failure or worker crash is a verdict,
 * not a return error); -1 only for harness IO/allocation failure. */
int af_oracle_run(const af_case *c, const char *dir, af_oracle_result *res);

/* Classify a captured worker log plus process outcome.  Exposed for the
 * contract's test-dedicated peers. */
void af_classify_report(const af_case *c, const char *logtext,
                        const af_proc_result *pr, af_verdict *v);

typedef struct {
    size_t cases;
    size_t ok;
    size_t findings;
    size_t compile_fail;
    size_t errors;
} af_campaign_summary;

/* Generate the campaign case list and run every case under outdir
 * (cases/<seq>-<caseid>/ and findings/<witness>/). */
int af_campaign_run(uint64_t seed, size_t ncases, const char *outdir,
                    af_campaign_summary *sum);

/* Write a self-contained failure package (sources, case, toolchain
 * info, first diff, movable replay.sh) into pkgdir. */
int af_write_finding_package(const af_case *c, const af_oracle_result *r,
                             const char *case_dir, const char *pkgdir);

/* ------------------------------------------------------------------ */
/* Reduction (reduce.c)                                                */
/* ------------------------------------------------------------------ */
typedef int (*af_reduce_runner)(const af_case *c, const char *workdir,
                                void *user, af_verdict *v);

/* Default runner: af_oracle_run adapted to the callback signature. */
int af_default_reduce_runner(const af_case *c, const char *workdir,
                             void *user, af_verdict *v);

typedef struct {
    const char *outdir;            /* final case.abi + REDUCTION.txt (optional) */
    af_reduce_runner runner;       /* NULL => af_default_reduce_runner */
    void *user;
    unsigned max_rounds;            /* 0 => 64 */
    unsigned max_replays;          /* 0 => 512 */
} af_reduce_opts;

enum {
    AF_REDUCE_EXHAUSTED = 0,       /* full neighborhood scan: no acceptable step */
    AF_REDUCE_CAPPED = 1,
    AF_REDUCE_NO_FAILURE = 2,      /* baseline replay is OK */
    AF_REDUCE_ERROR = 3
};

typedef struct {
    unsigned replays;              /* actual runner invocations */
    unsigned steps;                /* accepted reduction steps */
    unsigned rounds;
    int stopped;                   /* AF_REDUCE_* */
    af_verdict target;             /* baseline verdict preserved */
    af_verdict final;             /* final candidate verdict */
    char final_case_path[1024];
    char log_path[1024];
} af_reduce_stats;

int af_reduce_case(const af_case *seed, const af_reduce_opts *opts,
                   af_reduce_stats *st);

/* ------------------------------------------------------------------ */
/* CLI (cli.c; main.c is a thin wrapper)                               */
/* ------------------------------------------------------------------ */
int af_cli_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* ABI_FUZZ_H */

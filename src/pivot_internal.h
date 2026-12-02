/*
pivot_internal.h

Shared internals of the read-only stack-pivot analyzer.  The symbolic machine
operates on three value kinds and byte origins with writer-history chains.
Nothing here is part of the public ABI.
*/

#ifndef PIVOT_INTERNAL_H
#define PIVOT_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "../include/pivot.h"

#define PIVOT_REGION_LO (-4096)
#define PIVOT_REGION_HI 4095
#define PIVOT_MAX_INSTR 32
#define PIVOT_MAX_STATES 65536
#define PIVOT_GPR_COUNT 16
#define PIVOT_RAX 0
#define PIVOT_RSP 4
#define PIVOT_RBP 5

/* Internal leaf origin kinds. */
enum {
    PO_INPUT = 1,   /* Controllable A[d]. */
    PO_STACK = 2,   /* Opaque S[d]. */
    PO_REG = 3,     /* Opaque initial register byte. */
    PO_CONST = 4,   /* Known constant byte. */
    PO_PTR = 5,     /* Byte of a modeled affine pointer. */
    PO_OPAQUE = 6   /* Unrecoverable computed byte. */
};

/* Writer-history node; newest stores link to the previous history. */
typedef struct PHist {
    uint32_t instruction_offset;
    const struct PHist *parent;
} PHist;

typedef struct {
    uint8_t kind;
    uint8_t reg;       /* PO_REG: 64-bit register index 0..15. */
    uint8_t lane;      /* PO_REG: byte lane 0..7. */
    uint8_t cval;      /* PO_CONST: byte value. */
    uint8_t pbase;     /* PO_PTR: pivot_base. */
    int32_t idx;       /* PO_INPUT/PO_STACK: region byte offset. */
    int64_t poff;      /* PO_PTR: full affine offset of the pointer. */
    const PHist *hist; /* Writer chain, NULL for an untouched initial byte. */
} POrigin;

enum {
    V_OPAQUE = 1,
    V_CONST = 2,
    V_PTR = 3,
    V_BYTES = 4
};

typedef struct {
    uint8_t kind;
    const PHist *hist; /* Memory writer chain for scalar values. */
    union {
        uint64_t c;
        struct {
            uint8_t base;
            int64_t off;
        } p;
        POrigin *b; /* Eight lanes, little endian. */
    } u;
} PValue;

/* One path-local byte store, little-endian byte addressed. */
typedef struct {
    uint8_t base;
    int32_t off;
    POrigin origin;
} PStore;

typedef struct {
    uint32_t offset;
    uint8_t choice; /* pivot_choice. */
} PBranch;

/* Mutable state of one explored path. */
typedef struct {
    PValue regs[PIVOT_GPR_COUNT];
    PStore *mem;
    size_t mem_count;
    size_t mem_cap;
    uint32_t trace[PIVOT_MAX_INSTR];
    PBranch branches[PIVOT_MAX_INSTR];
    int trace_len;
    int branch_len;
    int inst_count;
} PathState;

/* Monotonic bump arena; freed as a whole. */
typedef struct AChunk {
    struct AChunk *next;
    size_t used;
    size_t cap;
    char data[];
} AChunk;

typedef struct {
    AChunk *first;
    AChunk *cur;
} Arena;

void arena_init(Arena *a);
void arena_free(Arena *a);
void *arena_alloc(Arena *a, size_t size);

/* Origin constructors. */
POrigin origin_input(int32_t off);
POrigin origin_stack(int32_t off);
POrigin origin_register(uint8_t reg, uint8_t lane);
POrigin origin_constant(uint8_t v);
POrigin origin_pointer(uint8_t base, int64_t off);
POrigin origin_opaque(void);

/* Value constructors and lane access. */
PValue value_constant(uint64_t c);
PValue value_pointer(uint8_t base, int64_t off);
PValue value_opaque(void);
PValue value_initial_gpr(Arena *a, uint8_t reg);
void value_lane(const PValue *v, unsigned lane, POrigin *out);

/* Checked signed 64-bit affine arithmetic; nonzero on overflow. */
int checked_add_i64(int64_t a, int64_t b, int64_t *out);

/* Path state lifecycle. */
void state_init(Arena *a, PathState *st);
void state_copy(Arena *a, PathState *dst, const PathState *src);
void state_release(PathState *st);

/* Region bounds check for an n-byte access. */
int region_in_bounds(int64_t off, unsigned n);

/*
 * Symbolic memory.  Loads reconstruct a full pointer/constant when all eight
 * bytes share one identity; narrower or mixed loads yield byte vectors.
 * Returns 0 on success, -1 when the access leaves the modeled region.
 */
int mem_load(Arena *a, const PathState *st, uint8_t base, int64_t off,
             unsigned width_bits, PValue *out);
int mem_store(Arena *a, PathState *st, uint32_t writer_offset,
              uint8_t base, int64_t off, unsigned width_bits,
              const PValue *src);

/* Register writes honoring 8/16-bit preservation and 32-bit zero extension. */
void reg_write(Arena *a, PathState *st, uint8_t reg64, unsigned width_bits,
               const PValue *src);

/* Classify eight RET target leaf origins. */
uint8_t classify_target(const POrigin target[8]);

#endif /* PIVOT_INTERNAL_H */

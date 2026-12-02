/*
pivot_audit.c

Defensive-review example for the read-only stack-pivot analyzer.

The program feeds hand-written synthetic byte fragments to pivot_analyze64,
independently verifies the returned paths, offsets and per-byte origins, and
prints an audit trail.  PIVOT_DEMO_OK is printed only after every expected
path and classification is actually present in the result, so a successful
run means the model behaved as documented rather than merely decoding bytes.

Nothing here executes the analyzed fragments; distorm only decodes them.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pivot.h"
#include "task_support/word_store_fixture.h"

static int failures;

static void expect(int condition, const char *what)
{
    if (!condition) {
        printf("AUDIT_FAIL %s\n", what);
        failures++;
    }
}

static const char *origin_name(uint8_t type)
{
    switch (type) {
    case PIVOT_ORIGIN_INPUT_A:  return "InputA";
    case PIVOT_ORIGIN_STACK_S:  return "StackS";
    case PIVOT_ORIGIN_REGISTER: return "Reg";
    case PIVOT_ORIGIN_CONSTANT: return "Const";
    case PIVOT_ORIGIN_POINTER:  return "Pointer";
    default:                    return "Opaque";
    }
}

static const char *class_name(uint8_t cls)
{
    switch (cls) {
    case PIVOT_CLASS_CONTROLLED:  return "controlled";
    case PIVOT_CLASS_FIXED:       return "fixed";
    case PIVOT_CLASS_CONSTRAINED: return "constrained";
    default:                      return "unknown";
    }
}

static const char *stop_name(uint8_t reason)
{
    switch (reason) {
    case PIVOT_STOP_RET:                    return "near-RET";
    case PIVOT_STOP_UNSUPPORTED:            return "unsupported-instruction";
    case PIVOT_STOP_UNRESOLVED_CALL:        return "unresolved-CALL";
    case PIVOT_STOP_UNRESOLVED_INDIRECT:    return "unresolved-indirect";
    case PIVOT_STOP_UNRESOLVED_SYSTEM:      return "unresolved-system";
    case PIVOT_STOP_UNDECODABLE:            return "undecodable";
    case PIVOT_STOP_OUT_OF_BOUNDS:          return "out-of-buffer";
    case PIVOT_STOP_EXTERNAL_TARGET:        return "external-target";
    case PIVOT_STOP_BAD_ADDRESS:            return "address-outside-model";
    case PIVOT_STOP_OFFSET_OVERFLOW:        return "offset-overflow";
    case PIVOT_STOP_LIMIT_INSTRUCTIONS:     return "instruction-cap";
    case PIVOT_STOP_LIMIT_STATES:           return "state-cap";
    default:                                return "?";
    }
}

static void print_return_path(const pivot_path *p)
{
    printf("  entry=%u trace=[", p->entry_offset);
    for (uint16_t i = 0; i < p->instruction_count; i++)
        printf("%s%u", i ? "," : "", p->instruction_offsets[i]);
    printf("] branches=[");
    for (uint16_t i = 0; i < p->branch_count; i++)
        printf("%s%u:%s", i ? "," : "", p->branches[i].instruction_offset,
               p->branches[i].choice == PIVOT_CHOICE_TAKEN ? "taken" :
                                                             "fallthrough");
    printf("] ret@%u imm16=%u\n", p->ret_offset, p->ret_imm16);
    printf("    RSP before %c%lld, after %c%lld (valid=%u), pivot=%s\n",
           p->rsp_before_base == PIVOT_BASE_A ? 'A' : 'S',
           (long long)p->rsp_before_offset,
           p->rsp_after_base == PIVOT_BASE_A ? 'A' : 'S',
           (long long)p->rsp_after_offset, p->rsp_after_valid,
           p->pivot_kind == PIVOT_PIVOT_A ? "MIGRATED-TO-A" :
                                           "ordinary-S-stack");
    printf("    target classification=%s bytes:", class_name(p->target_classification));
    for (int i = 0; i < 8; i++) {
        const pivot_byte_origin *o = &p->target[i];
        printf(" [%d]%s", i, origin_name(o->type));
        if (o->type == PIVOT_ORIGIN_INPUT_A)
            printf("(%d)", o->region_offset);
        else if (o->type == PIVOT_ORIGIN_CONSTANT)
            printf("(0x%02x)", o->constant_value);
        else if (o->type == PIVOT_ORIGIN_REGISTER)
            printf("(r%d.%d)", o->register_index, o->register_byte);
        else if (o->type == PIVOT_ORIGIN_POINTER)
            printf("(%c%lld)", o->pointer_base == PIVOT_BASE_A ? 'A' : 'S',
                   (long long)o->pointer_offset);
        if (o->writer_count) {
            printf("{written@");
            for (uint16_t w = 0; w < o->writer_count; w++)
                printf("%s%u", w ? "," : "", o->writers[w]);
            printf("}");
        }
    }
    printf("\n");
}

static const pivot_path *find_ret_at(const pivot_result *res, uint32_t entry,
                                     uint32_t ret_offset)
{
    for (size_t i = 0; i < res->path_count; i++) {
        const pivot_path *p = &res->paths[i];
        if (p->entry_offset == entry && p->is_return &&
            p->ret_offset == ret_offset)
            return p;
    }
    return NULL;
}

static const pivot_path *find_reason_at(const pivot_result *res,
                                        uint32_t entry, uint8_t reason)
{
    for (size_t i = 0; i < res->path_count; i++) {
        const pivot_path *p = &res->paths[i];
        if (p->entry_offset == entry && p->stop_reason == reason)
            return p;
    }
    return NULL;
}

/* 1. Direct, fully controlled migration: MOV RSP,RAX; RET. */
static void audit_controlled(void)
{
    static const uint8_t code[] = {
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3                          /* ret */
    };
    pivot_result *res = NULL;
    pivot_limits lim = { 32, 65536 };
    expect(pivot_analyze64(code, sizeof(code), 0x1000, &lim, &res) ==
           PIVOT_OK, "controlled: analyze");

    const pivot_path *p = find_ret_at(res, 0, 3);
    expect(p != NULL, "controlled: return path present");
    if (p != NULL) {
        print_return_path(p);
        expect(p->pivot_kind == PIVOT_PIVOT_A, "controlled: pivot is A");
        expect(p->target_classification == PIVOT_CLASS_CONTROLLED,
               "controlled: eight distinct controllable bytes");
        int distinct = 1;
        for (int i = 0; i < 8 && distinct; i++) {
            expect(p->target[i].type == PIVOT_ORIGIN_INPUT_A,
                   "controlled: byte origin InputA");
            expect(p->target[i].region_offset == i,
                   "controlled: little-endian distinct offsets");
            for (int j = i + 1; j < 8; j++)
                if (p->target[j].region_offset == p->target[i].region_offset)
                    distinct = 0;
        }
        expect(distinct, "controlled: pairwise distinct");
        expect(p->rsp_before_offset == 0 && p->rsp_after_offset == 8,
               "controlled: RSP advances through eight target bytes");
    }
    pivot_result_free(res);
}

/* 2. Narrow 16-bit store constrains a migrated return slot. */
static void audit_constrained_word(void)
{
    pivot_result *res = NULL;
    pivot_limits lim = { 32, 65536 };
    expect(pivot_analyze64(word_store_fixture, sizeof(word_store_fixture),
                           0x1000, &lim, &res) == PIVOT_OK,
           "word: analyze");

    const pivot_path *p = find_ret_at(res, 0, 14);
    expect(p != NULL, "word: return path present");
    if (p != NULL) {
        print_return_path(p);
        expect(p->pivot_kind == PIVOT_PIVOT_A, "word: migration to A");
        expect(p->target_classification == PIVOT_CLASS_CONSTRAINED,
               "word: constrained, not mislabeled controlled");
        expect(p->target[0].type == PIVOT_ORIGIN_INPUT_A &&
               p->target[0].region_offset == 0, "word: byte 0 stays InputA(0)");
        expect(p->target[1].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[1].constant_value == 0x41, "word: low byte 0x41");
        expect(p->target[2].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[2].constant_value == 0x42, "word: high byte 0x42");
        expect(p->target[1].writer_count == 1 &&
               p->target[1].writers[0] == 7, "word: writer offset traceable");
        expect(p->target[2].writer_count == 1 &&
               p->target[2].writers[0] == 7, "word: writer offset traceable");
        for (int i = 3; i < 8; i++)
            expect(p->target[i].type == PIVOT_ORIGIN_INPUT_A &&
                   p->target[i].region_offset == i,
                   "word: untouched high bytes remain controllable");
    }
    pivot_result_free(res);
}

/* 3. A plain RET never migrates: RSP stays on the opaque S stack. */
static void audit_ordinary_stack(void)
{
    static const uint8_t code[] = { 0xc3 };
    pivot_result *res = NULL;
    pivot_limits lim = { 32, 65536 };
    expect(pivot_analyze64(code, sizeof(code), 0x1000, &lim, &res) ==
           PIVOT_OK, "stack: analyze");
    const pivot_path *p = find_ret_at(res, 0, 0);
    expect(p != NULL, "stack: return path present");
    if (p != NULL) {
        print_return_path(p);
        expect(p->pivot_kind == PIVOT_PIVOT_S, "stack: ordinary S path");
        expect(p->target_classification == PIVOT_CLASS_UNKNOWN,
               "stack: opaque stack bytes are unknown");
        for (int i = 0; i < 8; i++)
            expect(p->target[i].type == PIVOT_ORIGIN_STACK_S,
                   "stack: target sourced from S");
    }
    pivot_result_free(res);
}

/* 4. Model boundary: unsupported forms end unresolved, never guessed. */
static void audit_boundaries(void)
{
    /* Indirect JMP through a register: no modeled target. */
    static const uint8_t ijmp[] = { 0xff, 0xe0 };
    pivot_result *res = NULL;
    pivot_limits lim = { 32, 65536 };
    expect(pivot_analyze64(ijmp, sizeof(ijmp), 0x1000, &lim, &res) ==
           PIVOT_OK, "boundary: analyze indirect");
    const pivot_path *q = find_reason_at(res, 0,
                                         PIVOT_STOP_UNRESOLVED_INDIRECT);
    expect(q != NULL, "boundary: indirect jmp unresolved");
    if (q != NULL)
        printf("  entry=0 stop=%s at offset %u\n",
               stop_name(q->stop_reason), q->stop_offset);
    pivot_result_free(res);

    /* MOVZX is outside the required instruction set. */
    static const uint8_t movzx[] = { 0x0f, 0xb6, 0xc0 };
    expect(pivot_analyze64(movzx, sizeof(movzx), 0x1000, &lim, &res) ==
           PIVOT_OK, "boundary: analyze movzx");
    q = find_reason_at(res, 0, PIVOT_STOP_UNSUPPORTED);
    expect(q != NULL, "boundary: movzx unsupported");
    if (q != NULL)
        printf("  entry=0 stop=%s at offset %u\n",
               stop_name(q->stop_reason), q->stop_offset);
    pivot_result_free(res);

    /* A truncated final instruction keeps a concrete undecodable stop. */
    static const uint8_t truncated[] = { 0x48, 0x89 };
    expect(pivot_analyze64(truncated, sizeof(truncated), 0x1000, &lim,
                           &res) == PIVOT_OK, "boundary: analyze truncated");
    q = find_reason_at(res, 0, PIVOT_STOP_UNDECODABLE);
    expect(q != NULL, "boundary: truncated instruction undecodable");
    if (q != NULL)
        printf("  entry=0 stop=%s at offset %u\n",
               stop_name(q->stop_reason), q->stop_offset);
    pivot_result_free(res);
}

int main(void)
{
    printf("stack-pivot read-only audit (synthetic bytes, never executed)\n");
    audit_controlled();
    audit_constrained_word();
    audit_ordinary_stack();
    audit_boundaries();

    if (failures != 0) {
        printf("PIVOT_DEMO_FAILED checks=%d\n", failures);
        return 1;
    }
    puts("PIVOT_DEMO_OK");
    return 0;
}

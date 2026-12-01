/*
 * examples/secret_flow.c
 *
 * Self-contained demonstration of ZydisSecretFlowAnalyze on a hand-written
 * x86-64 diamond CFG. The scenario is the implicit-flow case that a purely
 * explicit register-data dependence misses:
 *
 *   a secret flag (caller secret id 0, supplied through request.flags[ZF])
 *   selects between two PUBLIC constants in the two arms; each arm writes one
 *   constant into EAX while executing under the branch control label; both
 *   arms jump to a common post-dominator join; the merged RAX value is then
 *   used as the base of a load.
 *
 * The analyzer must report:
 *   - the entry Jcc branch event carrying secret label bit 0;
 *   - the load-address event at the join carrying the same bit (the control
 *     label was written into the arm destination lanes and survived the merge
 *     as a VALUE label, even though the immediates themselves are public);
 *   - the join instruction-before state with control == 0: post-dominator
 *     control dependence ends at the common join, so control provenance has
 *     recovered while the data provenance remains.
 *
 * The program performs these checks itself and prints SECRET_FLOW_DEMO_OK as
 * its final line on success. It never executes the byte code.
 *
 * Build (as task_support/run.sh does):
 *   cc -std=c99 -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD \
 *      -Iinclude -Idependencies/zycore/include -I.task-build/zydis \
 *      examples/secret_flow.c .task-build/zydis/libZydis.a \
 *      .task-build/zydis/zycore/libZycore.a -lpthread -o secret-flow-demo
 */

#include <Zydis/SecretFlow.h>

#include <stdio.h>
#include <string.h>

#define DEMO_SECRET_BIT ((ZyanU64)1 << 0) /* caller secret id 0 */

static int demo_failures;

#define DEMO_CHECK(cond, expr)                                                        \
    do                                                                                \
    {                                                                                 \
        if (!(cond))                                                                  \
        {                                                                             \
            fprintf(stderr, "DEMO CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, expr); \
            ++demo_failures;                                                          \
        }                                                                             \
    } while (0)

static const ZydisSecretState* demo_state_at(const ZydisSecretReport* r, ZyanUSize off)
{
    for (ZyanUSize i = 0; i < r->state_count; ++i)
    {
        if (r->states[i].offset == off)
        {
            return &r->states[i];
        }
    }
    return NULL;
}

static const ZydisSecretEvent* demo_event_at(const ZydisSecretReport* r, ZyanUSize off,
    ZydisSecretEventKind kind)
{
    for (ZyanUSize i = 0; i < r->event_count; ++i)
    {
        if (r->events[i].offset == off && r->events[i].kind == kind)
        {
            return &r->events[i];
        }
    }
    return NULL;
}

int main(void)
{
    /*
     * Hand-written bytes (virtual base 0):
     *
     *  0  75 07                 jnz  9          ; E: secret ZF selects arm A
     *  2  B8 00 20 00 00        mov  eax,0x2000 ; B (fallthrough arm, public const)
     *  7  EB 07                 jmp  16         ; B -> join J
     *  9  B8 00 10 00 00        mov  eax,0x1000 ; A (taken arm, public const)
     * 14  EB 00                 jmp  16         ; A -> join J
     * 16  8B 08                 mov  ecx,[rax]  ; J: merged constant as address
     * 18  C3                    ret
     */
    static const unsigned char code[] = {
        0x75, 0x07,
        0xB8, 0x00, 0x20, 0x00, 0x00,
        0xEB, 0x07,
        0xB8, 0x00, 0x10, 0x00, 0x00,
        0xEB, 0x00,
        0x8B, 0x08,
        0xC3
    };

    static const ZyanUSize entry_succ[2] = {1, 2}; /* B=block1 at off2, A=block2 at off9 */
    static const ZyanUSize arm_succ[1] = {3};      /* join J = block3 at off16 */

    /* Block numbering is deliberately the natural layout; the analyzer treats
     * successor order as a set and canonicalizes the result by offset. */
    ZydisSecretBlock blocks[4];
    memset(blocks, 0, sizeof(blocks));
    blocks[0].begin = 0;  blocks[0].end = 2;
    blocks[0].successors = entry_succ; blocks[0].successor_count = 2;
    blocks[1].begin = 2;  blocks[1].end = 9;
    blocks[1].successors = arm_succ; blocks[1].successor_count = 1;
    blocks[2].begin = 9;  blocks[2].end = 16;
    blocks[2].successors = arm_succ; blocks[2].successor_count = 1;
    blocks[3].begin = 16; blocks[3].end = 19; /* load + RET, no block successors */

    ZydisSecretRequest request;
    ZydisSecretReport report;
    memset(&request, 0, sizeof(request));
    memset(&report, 0, sizeof(report));

    request.code = code;
    request.length = sizeof(code);
    request.blocks = blocks;
    request.block_count = 4;
    request.entry = 0;
    /* The entry ZF flag carries secret id 0. No GPR is initially secret and no
     * load annotations are supplied: the join load reads an unmarked value. */
    request.flags[3 /* ZF */] = DEMO_SECRET_BIT;

    ZyanStatus status = ZydisSecretFlowAnalyze(&request, &report);
    if (!ZYAN_SUCCESS(status))
    {
        fprintf(stderr, "ZydisSecretFlowAnalyze failed status=0x%08x error_offset=%llu\n",
            (unsigned)status, (unsigned long long)report.error_offset);
        ZydisSecretFlowFree(&report);
        return 1;
    }

    printf("secret-flow demo: %zu reachable instruction states, %zu events\n",
        report.state_count, report.event_count);

    /* Check 1: the entry conditional branch reads the secret ZF and reports it. */
    const ZydisSecretEvent* branch = demo_event_at(&report, 0, ZYDIS_SECRET_BRANCH);
    DEMO_CHECK(branch != NULL, "entry Jcc event exists");
    DEMO_CHECK(branch != NULL && branch->labels == DEMO_SECRET_BIT,
        "entry branch label is the secret bit");

    /* Check 2: the merged constant is used as a load address and the address
     * event carries the secret bit even though both selected constants were
     * public immediates. */
    const ZydisSecretEvent* load_addr =
        demo_event_at(&report, 16, ZYDIS_SECRET_LOAD_ADDRESS);
    DEMO_CHECK(load_addr != NULL, "join load-address event exists");
    DEMO_CHECK(load_addr != NULL && load_addr->labels == DEMO_SECRET_BIT,
        "join load address label is the secret bit");

    /* Check 3: at the join instruction (before the load) the block control
     * label has recovered to zero - post-dominator control dependence ends at
     * the common join - while every byte of RAX still carries the secret label
     * propagated as a VALUE from the controlled arm writes. */
    const ZydisSecretState* join = demo_state_at(&report, 16);
    DEMO_CHECK(join != NULL, "join state exists");
    DEMO_CHECK(join != NULL && join->control == 0, "join control source recovered to 0");
    if (join != NULL)
    {
        for (int byte = 0; byte < 8; ++byte)
        {
            DEMO_CHECK(join->gpr[0][byte] == DEMO_SECRET_BIT,
                "merged RAX byte keeps the secret label");
        }
    }

    /* The arm states are under control (sanity for the contrast above). */
    const ZydisSecretState* arm_b = demo_state_at(&report, 7);
    const ZydisSecretState* arm_a = demo_state_at(&report, 14);
    DEMO_CHECK(arm_b != NULL && arm_b->control == DEMO_SECRET_BIT, "arm B controlled");
    DEMO_CHECK(arm_a != NULL && arm_a->control == DEMO_SECRET_BIT, "arm A controlled");

    if (branch != NULL)
    {
        printf("  off= 0 BRANCH        labels=0x%016llx (secret condition)\n",
            (unsigned long long)branch->labels);
    }
    if (load_addr != NULL)
    {
        printf("  off=16 LOAD_ADDRESS  labels=0x%016llx (secret-selected constant as address)\n",
            (unsigned long long)load_addr->labels);
    }
    if (join != NULL)
    {
        printf("  join off=16 control=0x%016llx rax-lanes=0x%016llx,... (value labels retained)\n",
            (unsigned long long)join->control,
            (unsigned long long)join->gpr[0][0]);
    }

    ZydisSecretFlowFree(&report);

    if (demo_failures != 0)
    {
        fprintf(stderr, "SECRET_FLOW_DEMO_FAILED checks_failed=%d\n", demo_failures);
        return 1;
    }

    puts("SECRET_FLOW_DEMO_OK");
    return 0;
}

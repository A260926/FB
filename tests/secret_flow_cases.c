/*
 * tests/secret_flow_cases.c
 *
 * Registered task_cases for the Zydis SecretFlow analyzer. All machine code is
 * hand-written short byte sequences; the expected labels are independently
 * hand-computed from task_support/contract.md (never taken from the analyzer).
 *
 * Groups:
 *   control - CFG/control-dependence structure: ordinary diamond with the
 *             secret-selected-constant-as-address counterexample, the contract
 *             short flags diamond, a loop with an exit, an irreducible graph,
 *             early return, block/edge order invariance, unreachable blocks and
 *             the rejection cases (no exit, bad edge, truncation, call
 *             isolation, bad request).
 *   lanes   - byte lanes / register aliases / per-instruction transfer rules:
 *             AH/AL/EAX coverage, XOR-same and immediate clearing,
 *             CMOVcc/SETcc condition labels, 32-bit CMOV high lanes, LEA vs
 *             load, per-byte caller load labels.
 *   sinks   - event classification and the two non-equivalent taint shapes:
 *             secret address / public data vs clean address / secret data,
 *             store events, event ordering, load-table validation and report
 *             ownership.
 *
 * This file intentionally defines no main(): task_support/driver.c provides it.
 */

#include "task_support/check.h"

#include <Zydis/SecretFlow.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Secret id bits used by the hand-written cases. Bit k is caller secret k. */
#define SF_S0 ((ZyanU64)1 << 0)
#define SF_S1 ((ZyanU64)1 << 1)
#define SF_S2 ((ZyanU64)1 << 2)
#define SF_S4 ((ZyanU64)1 << 4)
#define SF_S5 ((ZyanU64)1 << 5)
#define SF_S6 ((ZyanU64)1 << 6)
#define SF_S7 ((ZyanU64)1 << 7)
#define SF_S8 ((ZyanU64)1 << 8)
#define SF_S9 ((ZyanU64)1 << 9)

#define SF_FLAG_CF 0
#define SF_FLAG_PF 1
#define SF_FLAG_AF 2
#define SF_FLAG_ZF 3
#define SF_FLAG_SF 4
#define SF_FLAG_OF 5

/* ============================================================================================== */
/* Small query helpers                                                                            */
/* ============================================================================================== */

static const ZydisSecretState* sf_state_at(const ZydisSecretReport* r, ZyanUSize offset)
{
    for (ZyanUSize i = 0; i < r->state_count; ++i)
    {
        if (r->states[i].offset == offset)
        {
            return &r->states[i];
        }
    }
    return NULL;
}

static const ZydisSecretEvent* sf_event_at(const ZydisSecretReport* r, ZyanUSize offset,
    ZydisSecretEventKind kind)
{
    for (ZyanUSize i = 0; i < r->event_count; ++i)
    {
        if (r->events[i].offset == offset && r->events[i].kind == kind)
        {
            return &r->events[i];
        }
    }
    return NULL;
}

static int sf_reports_equal(const ZydisSecretReport* a, const ZydisSecretReport* b)
{
    if (a->state_count != b->state_count || a->event_count != b->event_count)
    {
        return 0;
    }
    for (ZyanUSize i = 0; i < a->state_count; ++i)
    {
        const ZydisSecretState* x = &a->states[i];
        const ZydisSecretState* y = &b->states[i];
        if (x->offset != y->offset || x->control != y->control)
        {
            return 0;
        }
        for (int r = 0; r < 16; ++r)
        {
            for (int b = 0; b < 8; ++b)
            {
                if (x->gpr[r][b] != y->gpr[r][b])
                {
                    return 0;
                }
            }
        }
        for (int f = 0; f < 6; ++f)
        {
            if (x->flags[f] != y->flags[f])
            {
                return 0;
            }
        }
    }
    for (ZyanUSize i = 0; i < a->event_count; ++i)
    {
        const ZydisSecretEvent* x = &a->events[i];
        const ZydisSecretEvent* y = &b->events[i];
        if (x->offset != y->offset || x->kind != y->kind || x->labels != y->labels)
        {
            return 0;
        }
    }
    return 1;
}

/*
 * Runs the same request with block ids reversed and every successor list entry
 * order shuffled, then compares the canonical (offset-sorted) reports. The
 * contract requires block numbering and edge order not to change the result.
 */
static int sf_permutation_equivalent(const ZydisSecretRequest* canon)
{
    ZydisSecretReport r1;
    memset(&r1, 0, sizeof(r1));
    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(canon, &r1)));

    ZyanUSize B = canon->block_count;
    ZydisSecretBlock* nb = (ZydisSecretBlock*)calloc(B, sizeof(ZydisSecretBlock));
    ZyanUSize** ns = (ZyanUSize**)calloc(B, sizeof(ZyanUSize*));
    ZyanUSize* perm = (ZyanUSize*)malloc(B * sizeof(ZyanUSize));
    TASK_CHECK(nb != NULL && ns != NULL && perm != NULL);

    for (ZyanUSize i = 0; i < B; ++i)
    {
        perm[i] = B - 1 - i; /* old block i gets new id B-1-i */
    }
    for (ZyanUSize old = 0; old < B; ++old)
    {
        ZyanUSize nw = perm[old]; /* place the old block at its new index */
        const ZydisSecretBlock* cb = &canon->blocks[old];
        nb[nw] = *cb;
        ZyanUSize nsucc = cb->successor_count ? cb->successor_count : 1;
        ns[nw] = (ZyanUSize*)malloc(nsucc * sizeof(ZyanUSize));
        TASK_CHECK(ns[nw] != NULL);
        nb[nw].successors = ns[nw];
        for (ZyanUSize j = 0; j < cb->successor_count; ++j)
        {
            ns[nw][j] = perm[cb->successors[j]];
        }
        if (cb->successor_count == 2)
        {
            /* Shuffle edge order. */
            ZyanUSize t = ns[nw][0];
            ns[nw][0] = ns[nw][1];
            ns[nw][1] = t;
        }
    }

    ZydisSecretRequest r2 = *canon;
    r2.blocks = nb;
    r2.entry = perm[canon->entry];

    ZydisSecretReport r2rep;
    memset(&r2rep, 0, sizeof(r2rep));
    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&r2, &r2rep)));
    TASK_CHECK(sf_reports_equal(&r1, &r2rep));

    ZydisSecretFlowFree(&r2rep);
    ZydisSecretFlowFree(&r1);
    for (ZyanUSize i = 0; i < B; ++i)
    {
        free(ns[i]);
    }
    free(ns);
    free(perm);
    free(nb);
    return 0;
}

/* Runs a request expecting a specific failure status and error offset. */
static int sf_expect_failure(const ZydisSecretRequest* req, ZyanStatus want, ZyanUSize want_off)
{
    ZydisSecretReport r;
    memset(&r, 0, sizeof(r));
    ZyanStatus st = ZydisSecretFlowAnalyze(req, &r);
    TASK_CHECK(ZYAN_FAILED(st));
    TASK_CHECK(st == want);
    TASK_CHECK(r.error_offset == want_off);
    TASK_CHECK(r.states == NULL);
    TASK_CHECK(r.events == NULL);
    TASK_CHECK(r.state_count == 0 && r.event_count == 0);
    ZydisSecretFlowFree(&r);
    ZydisSecretFlowFree(&r); /* empty report may be freed repeatedly */
    return 0;
}

/* ============================================================================================== */
/* Hand-written graph data                                                                        */
/* ============================================================================================== */

/*
 * Graph A - the headline counterexample (ordinary diamond):
 *
 *   0  E: 75 07          jnz A(9)          ; secret ZF selects the arm
 *   2  B: B8 00 20 00 00 mov eax,0x2000   ; public constant arm (fallthrough)
 *   7  B: EB 07          jmp J(16)
 *   9  A: B8 00 10 00 00 mov eax,0x1000   ; public constant arm (taken)
 *  14  A: EB 00          jmp J(16)
 *  16  J: 8B 08          mov ecx,[rax]     ; merged constant used as address
 *  18  J: C3             ret
 *
 * Both arms jump to the same post-dominator J, so J.control is 0 while the
 * written RAX bytes keep the branch label through the merge.
 */
static const unsigned char ga_code[] = {
    0x75, 0x07,
    0xB8, 0x00, 0x20, 0x00, 0x00,
    0xEB, 0x07,
    0xB8, 0x00, 0x10, 0x00, 0x00,
    0xEB, 0x00,
    0x8B, 0x08,
    0xC3
};
static const ZyanUSize ga_e_succ[2] = {1, 2};
static const ZyanUSize ga_arm_succ[1] = {3};
static const ZydisSecretBlock ga_blocks[4] = {
    {0, 2, ga_e_succ, 2},    /* 0 E */
    {2, 9, ga_arm_succ, 1},  /* 1 B (0x2000 arm) */
    {9, 16, ga_arm_succ, 1}, /* 2 A (0x1000 arm) */
    {16, 19, NULL, 0}       /* 3 J join + load + ret */
};

/*
 * Graph B - the contract's short flags diamond:
 *   0  E: 75 04        jnz A(6)
 *   2  B: 39 C0        cmp eax,eax       ; public operands, controlled write
 *   4  B: EB 04        jmp J(10)
 *   6  A: 39 C0        cmp eax,eax
 *   8  A: EB 00        jmp J(10)
 *  10  J: 75 01        jnz T(13)         ; reads ZF that survived the merge
 *  12  C: C3          ret (fallthrough)
 *  13  T: C3          ret (taken)
 */
static const unsigned char gb_code[] = {
    0x75, 0x04,
    0x39, 0xC0,
    0xEB, 0x04,
    0x39, 0xC0,
    0xEB, 0x00,
    0x75, 0x01,
    0xC3,
    0xC3
};
static const ZyanUSize gb_e_succ[2] = {1, 2};
static const ZyanUSize gb_arm_succ[1] = {3};
static const ZyanUSize gb_j_succ[2] = {4, 5};
static const ZydisSecretBlock gb_blocks[6] = {
    {0, 2, gb_e_succ, 2},
    {2, 6, gb_arm_succ, 1},
    {6, 10, gb_arm_succ, 1},
    {10, 12, gb_j_succ, 2},
    {12, 13, NULL, 0},
    {13, 14, NULL, 0}
};

/*
 * Graph C - loop with an exit:
 *   0  H: 75 05        jnz R(7)         ; loop condition (secret ZF)
 *   2  B: 83 C0 01     add eax,1       ; loop body
 *   5  B: EB F9        jmp H(0)        ; rel -7
 *   7  R: C3           ret
 */
static const unsigned char gc_code[] = {
    0x75, 0x05,
    0x83, 0xC0, 0x01,
    0xEB, 0xF9,
    0xC3
};
static const ZyanUSize gc_h_succ[2] = {1, 2};
static const ZyanUSize gc_b_succ[1] = {0};
static const ZydisSecretBlock gc_blocks[3] = {
    {0, 2, gc_h_succ, 2},
    {2, 7, gc_b_succ, 1},
    {7, 8, NULL, 0}
};

/*
 * Graph D - irreducible cycle {C,B,D} entered from E at two points:
 *   0  E: 75 03        jnz B(5) ; fall C(2)
 *   2  C: 90           nop
 *   3  C: EB 00        jmp B(5)
 *   5  B: 90           nop
 *   6  B: 75 02        jnz R(10) ; fall D(8)
 *   8  D: EB F8        jmp C(2)  ; rel -8
 *  10  R: C3           ret
 */
static const unsigned char gd_code[] = {
    0x75, 0x03,
    0x90,
    0xEB, 0x00,
    0x90,
    0x75, 0x02,
    0xEB, 0xF8,
    0xC3
};
static const ZyanUSize gd_e_succ[2] = {1, 2};
static const ZyanUSize gd_c_succ[1] = {2};
static const ZyanUSize gd_b_succ[2] = {4, 3}; /* provided in non-canonical order */
static const ZyanUSize gd_d_succ[1] = {1};
static const ZydisSecretBlock gd_blocks[5] = {
    {0, 2, gd_e_succ, 2},
    {2, 5, gd_c_succ, 1},
    {5, 8, gd_b_succ, 2},
    {8, 10, gd_d_succ, 1},
    {10, 11, NULL, 0}
};

/*
 * Graph E - early return diamond: one arm is RET directly, the other carries
 * the selected constant and reaches J. Under the contract edge rule E's
 * immediate post-dominator is the virtual exit, so J stays control-dependent
 * on E (contrast Graph A where J.control returns to 0).
 *   0  E: 75 01        jnz B(3) ; fall A(2)
 *   2  A: C3           ret (early)
 *   3  B: B8 00 10 00 00 mov eax,0x1000
 *   8  B: EB 00        jmp J(10)
 *  10  J: 8B 08        mov ecx,[rax]
 *  12  J: C3           ret
 */
static const unsigned char ge_code[] = {
    0x75, 0x01,
    0xC3,
    0xB8, 0x00, 0x10, 0x00, 0x00,
    0xEB, 0x00,
    0x8B, 0x08,
    0xC3
};
static const ZyanUSize ge_e_succ[2] = {1, 2};
static const ZyanUSize ge_b_succ[1] = {3};
static const ZydisSecretBlock ge_blocks[4] = {
    {0, 2, ge_e_succ, 2},
    {2, 3, NULL, 0},
    {3, 10, ge_b_succ, 1},
    {10, 13, NULL, 0}
};

/*
 * Graph F - three-block tail used by the sink classification cases:
 *   0 E: 8B 08        mov ecx,[rax]
 *   2 E: 85 C9        test ecx,ecx
 *   4 E: 75 01        jnz L(7) ; fall F(6)
 *   6 F: C3           ret
 *   7 L: C3           ret
 */
static const unsigned char gf_code[] = {
    0x8B, 0x08,
    0x85, 0xC9,
    0x75, 0x01,
    0xC3,
    0xC3
};
static const ZyanUSize gf_e_succ[2] = {1, 2};
static const ZydisSecretBlock gf_blocks[3] = {
    {0, 6, gf_e_succ, 2},
    {6, 7, NULL, 0},
    {7, 8, NULL, 0}
};
static const ZydisSecretLoad gf_secret_load[] = {
    {0, {SF_S0, 0, 0, 0, 0, 0, 0, 0}}
};

/*
 * Graph G - lane aliasing sequence (single block, entry control 0):
 *   0  88 CC          mov ah,cl       ; AH (RAX byte1) <- CL (RCX byte0)
 *   2  88 E0          mov al,ah       ; AL (RAX byte0) <- AH (byte1)
 *   4  89 D8          mov eax,ebx    ; 32-bit write: bytes0..3 copied, 4..7 cleared
 *   6  0F B6 C0       movzx eax,al    ; high bytes of EAX are zero
 *   9  0F BE C0       movsx eax,al    ; extension bytes take source top byte label
 *  12  48 63 C0       movsxd rax,eax  ; RAX bytes4..7 take EAX byte3 label
 *  15  31 C0          xor eax,eax     ; same register -> public zero
 *  17  83 E0 00       and eax,0       ; whole zero immediate byte clears labels
 *  20  83 C8 FF       or eax,-1       ; whole 0xFF immediate bytes clear labels
 *  23  0F 94 C0       setz al         ; byte0 <- condition ZF labels
 *  26  C3             ret
 */
static const unsigned char gg_code[] = {
    0x88, 0xCC,
    0x88, 0xE0,
    0x89, 0xD8,
    0x0F, 0xB6, 0xC0,
    0x0F, 0xBE, 0xC0,
    0x48, 0x63, 0xC0,
    0x31, 0xC0,
    0x83, 0xE0, 0x00,
    0x83, 0xC8, 0xFF,
    0x0F, 0x94, 0xC0,
    0xC3
};
static const ZydisSecretBlock gg_blocks[1] = {
    {0, 27, NULL, 0}
};

/*
 * Graph H - 64-bit CMOVcc and SETcc with a seeded secret ZF:
 *   0  48 0F 44 C3    cmovz rax,rbx
 *   4  0F 94 C0       setz al
 *   7  C3             ret
 */
static const unsigned char gh_code[] = {
    0x48, 0x0F, 0x44, 0xC3,
    0x0F, 0x94, 0xC0,
    0xC3
};
static const ZydisSecretBlock gh_blocks[1] = {
    {0, 8, NULL, 0}
};

/*
 * Graph L5 - 32-bit CMOV in a controlled diamond; the high 4 RAX bytes of a
 * 32-bit write contain only the block control label.
 *   0  E: 75 05       jnz A(7) ; fall B(2)
 *   2  B: 0F 44 C3    cmovz eax,ebx
 *   5  B: EB 05       jmp J(12)
 *   7  A: 0F 44 C3    cmovz eax,ebx
 *  10  A: EB 00       jmp J(12)
 *  12  J: C3          ret
 */
static const unsigned char gl5_code[] = {
    0x75, 0x05,
    0x0F, 0x44, 0xC3,
    0xEB, 0x05,
    0x0F, 0x44, 0xC3,
    0xEB, 0x00,
    0xC3
};
static const ZyanUSize gl5_e_succ[2] = {1, 2};
static const ZyanUSize gl5_arm_succ[1] = {3};
static const ZydisSecretBlock gl5_blocks[4] = {
    {0, 2, gl5_e_succ, 2},
    {2, 7, gl5_arm_succ, 1},
    {7, 12, gl5_arm_succ, 1},
    {12, 13, NULL, 0}
};

/*
 * Graph L6 - LEA is address arithmetic (no event); the following real load and
 * store report their address events with the LEA-derived labels:
 *   0   48 8D 44 4B 10  lea rax,[rbx+rcx*2+0x10]
 *   5   48 8B 10        mov rdx,[rax]
 *   8   48 89 18        mov [rax],rbx
 *  11   C3              ret
 */
static const unsigned char gl6_code[] = {
    0x48, 0x8D, 0x44, 0x4B, 0x10,
    0x48, 0x8B, 0x10,
    0x48, 0x89, 0x18,
    0xC3
};
static const ZydisSecretBlock gl6_blocks[1] = {
    {0, 12, NULL, 0}
};

/* Graph L7 - per-byte caller load labels; address label must not enter value. */
static const unsigned char gl7_code[] = {
    0x8B, 0x08, /* 0 mov ecx,[rax] (32-bit load, width 4) */
    0xC3        /* 2 ret */
};
static const ZydisSecretBlock gl7_blocks[1] = {
    {0, 3, NULL, 0}
};
static const ZydisSecretLoad gl7_load[] = {
    {0, {SF_S0, SF_S1, SF_S2, SF_S8, 0, 0, 0, 0}}
};

/* Graph S3 - secret store address. */
static const unsigned char gs3_code[] = {
    0x48, 0x89, 0x03, /* 0 mov [rbx],rax */
    0xC3              /* 3 ret */
};
static const ZydisSecretBlock gs3_blocks[1] = {
    {0, 4, NULL, 0}
};

/* Graph S4 - event ordering and store-not-updating-loads:
 *   0  mov rax,[rbx]   (secret RBX address; value unlisted -> public)
 *   3  mov [rbx],rax   (secret RBX store address)
 *   6  mov ecx,[rax]   (clean RAX: the loaded value is public)
 *   8  test ecx,ecx
 *  10  ret
 */
static const unsigned char gs4_code[] = {
    0x48, 0x8B, 0x03,
    0x48, 0x89, 0x03,
    0x8B, 0x08,
    0x85, 0xC9,
    0xC3
};
static const ZydisSecretBlock gs4_blocks[1] = {
    {0, 11, NULL, 0}
};

/* Graph C7 - reachable NOP+RET plus an unrelated unreachable block. */
static const unsigned char gc7_code[] = {
    0x90, 0xC3,                         /* 0 E: nop; 1 ret */
    0xB8, 0x01, 0x00, 0x00, 0x00,      /* 2 U: mov eax,1 */
    0xC3                                /* 7 U: ret */
};
static const ZydisSecretBlock gc7_blocks[2] = {
    {0, 2, NULL, 0},
    {2, 8, NULL, 0}
};

/* Graph C8 - no-exit reachable closed loop. */
static const unsigned char gc8_code[] = {0xEB, 0xFE};
static const ZyanUSize gc8_succ[1] = {0};
static const ZydisSecretBlock gc8_blocks[1] = {
    {0, 2, gc8_succ, 1}
};

/* ============================================================================================== */
/* Group: control                                                                                 */
/* ============================================================================================== */

/*
 * Counterexample 1 against "only explicit register data dependence": the secret
 * condition selects two PUBLIC constants in controlled arms; the control label
 * is written into the destination lanes, survives the merge as a value label,
 * and then reaches an address event. A pure explicit propagation (immediate
 * writes carry no labels) would report no address event here.
 */
static int case_control_diamond_implicit_constant_address(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = ga_code;
    req.length = sizeof(ga_code);
    req.blocks = ga_blocks;
    req.block_count = 4;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0; /* entry ZF provenance = secret id 0 */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 7);
    TASK_CHECK(r.event_count == 2);

    /* Offset order of the seven instructions. */
    {
        static const ZyanUSize want_off[7] = {0, 2, 7, 9, 14, 16, 18};
        for (ZyanUSize i = 0; i < 7; ++i)
        {
            TASK_CHECK(r.states[i].offset == want_off[i]);
        }
    }

    const ZydisSecretEvent* eb = sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH);
    const ZydisSecretEvent* el = sf_event_at(&r, 16, ZYDIS_SECRET_LOAD_ADDRESS);
    TASK_CHECK(eb != NULL && eb->labels == SF_S0);
    TASK_CHECK(el != NULL && el->labels == SF_S0);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS) == NULL);

    /* Arm states execute under the branch control label. */
    const ZydisSecretState* s_bmov = sf_state_at(&r, 2);
    const ZydisSecretState* s_bjmp = sf_state_at(&r, 7);
    const ZydisSecretState* s_amov = sf_state_at(&r, 9);
    const ZydisSecretState* s_ajmp = sf_state_at(&r, 14);
    TASK_CHECK(s_bmov && s_bmov->control == SF_S0);
    TASK_CHECK(s_bjmp && s_bjmp->control == SF_S0);
    TASK_CHECK(s_amov && s_amov->control == SF_S0);
    TASK_CHECK(s_ajmp && s_ajmp->control == SF_S0);
    if (s_bjmp)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_bjmp->gpr[0][b] == SF_S0); /* RAX after mov imm */
        }
    }
    if (s_ajmp)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_ajmp->gpr[0][b] == SF_S0);
        }
    }

    /* At the common post-dominator join control has recovered to zero, but the
     * value written inside the branches keeps the secret label. */
    const ZydisSecretState* s_join = sf_state_at(&r, 16);
    const ZydisSecretState* s_ret = sf_state_at(&r, 18);
    TASK_CHECK(s_join != NULL && s_join->control == 0);
    TASK_CHECK(s_ret != NULL && s_ret->control == 0);
    if (s_join)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_join->gpr[0][b] == SF_S0);
        }
    }

    TASK_CHECK(sf_permutation_equivalent(&req) == 0);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* The contract's mandated short example: controlled CMP of public EAX,EAX
 * stamps every modified defined flag with the control label; at the join the
 * block control is back to 0 but ZF still carries S, so the join Jcc reports. */
static int case_control_short_flags_rejoin(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gb_code;
    req.length = sizeof(gb_code);
    req.blocks = gb_blocks;
    req.block_count = 6;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 8);
    TASK_CHECK(r.event_count == 2);

    const ZydisSecretEvent* e0 = sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH);
    const ZydisSecretEvent* e10 = sf_event_at(&r, 10, ZYDIS_SECRET_BRANCH);
    TASK_CHECK(e0 && e0->labels == SF_S0);
    TASK_CHECK(e10 && e10->labels == SF_S0);

    const ZydisSecretState* s_b_cmp_before = sf_state_at(&r, 2);
    const ZydisSecretState* s_b_jmp = sf_state_at(&r, 4);
    const ZydisSecretState* s_a_jmp = sf_state_at(&r, 8);
    const ZydisSecretState* s_join = sf_state_at(&r, 10);
    TASK_CHECK(s_b_cmp_before && s_b_cmp_before->control == SF_S0);
    TASK_CHECK(s_b_cmp_before->flags[SF_FLAG_ZF] == SF_S0);

    /* After the controlled CMP all six modified defined flags carry S. */
    if (s_b_jmp)
    {
        TASK_CHECK(s_b_jmp->control == SF_S0);
        for (int f = 0; f < 6; ++f)
        {
            TASK_CHECK(s_b_jmp->flags[f] == SF_S0);
        }
    }
    if (s_a_jmp)
    {
        TASK_CHECK(s_a_jmp->control == SF_S0);
        for (int f = 0; f < 6; ++f)
        {
            TASK_CHECK(s_a_jmp->flags[f] == SF_S0);
        }
    }

    /* Join: control recovered, flags merged and still secret. */
    TASK_CHECK(s_join && s_join->control == 0);
    if (s_join)
    {
        for (int f = 0; f < 6; ++f)
        {
            TASK_CHECK(s_join->flags[f] == SF_S0);
        }
    }

    TASK_CHECK(sf_permutation_equivalent(&req) == 0);

    /* Re-running yields byte-identical canonical reports (fixpoint stable). */
    ZydisSecretReport r2;
    memset(&r2, 0, sizeof(r2));
    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r2)));
    TASK_CHECK(sf_reports_equal(&r, &r2));
    ZydisSecretFlowFree(&r2);

    ZydisSecretFlowFree(&r);
    return 0;
}

/* Loop with a real exit: analysis terminates at a stable fixpoint, the loop body
 * is control-influenced and the exit RET block keeps propagated data labels. */
static int case_control_loop_with_exit(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gc_code;
    req.length = sizeof(gc_code);
    req.blocks = gc_blocks;
    req.block_count = 3;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 4);
    TASK_CHECK(r.event_count == 1);
    const ZydisSecretEvent* e = sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH);
    TASK_CHECK(e && e->labels == SF_S0);

    const ZydisSecretState* s_body = sf_state_at(&r, 2);
    const ZydisSecretState* s_exit = sf_state_at(&r, 7);
    TASK_CHECK(s_body && s_body->control == SF_S0);
    TASK_CHECK(s_exit && s_exit->control == 0);
    TASK_CHECK(s_exit->flags[SF_FLAG_ZF] == SF_S0);

    TASK_CHECK(sf_permutation_equivalent(&req) == 0);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Irreducible graph (cycle with two entries): accepted, both conditional
 * branches reported, and reordering the non-canonical successor list is stable. */
static int case_control_irreducible_graph(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gd_code;
    req.length = sizeof(gd_code);
    req.blocks = gd_blocks;
    req.block_count = 5;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 7);
    TASK_CHECK(r.event_count == 2);
    const ZydisSecretEvent* e0 = sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH);
    const ZydisSecretEvent* e6 = sf_event_at(&r, 6, ZYDIS_SECRET_BRANCH);
    TASK_CHECK(e0 && e0->labels == SF_S0);
    TASK_CHECK(e6 && e6->labels == SF_S0);

    /* Every reachable instruction has a state, offsets sorted. */
    static const ZyanUSize want[7] = {0, 2, 3, 5, 6, 8, 10};
    for (ZyanUSize i = 0; i < 7; ++i)
    {
        TASK_CHECK(r.states[i].offset == want[i]);
    }

    TASK_CHECK(sf_permutation_equivalent(&req) == 0);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Early return: unlike the ordinary diamond, the join block is still
 * control-dependent on E because one arm terminates directly at RET and E's
 * immediate post-dominator is the virtual exit. This is the second structural
 * counterexample to "control stays on forever" vs "control ends at any merge". */
static int case_control_early_return(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = ge_code;
    req.length = sizeof(ge_code);
    req.blocks = ge_blocks;
    req.block_count = 4;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 6);
    TASK_CHECK(r.event_count == 2);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH) != NULL);
    const ZydisSecretEvent* el = sf_event_at(&r, 10, ZYDIS_SECRET_LOAD_ADDRESS);
    TASK_CHECK(el && el->labels == SF_S0);

    const ZydisSecretState* s_ret_arm = sf_state_at(&r, 2);
    const ZydisSecretState* s_join = sf_state_at(&r, 10);
    const ZydisSecretState* s_tail = sf_state_at(&r, 12);
    TASK_CHECK(s_ret_arm && s_ret_arm->control == SF_S0);
    /* The join has NOT recovered control in the early-return shape. */
    TASK_CHECK(s_join && s_join->control == SF_S0);
    TASK_CHECK(s_tail && s_tail->control == SF_S0);
    if (s_join)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_join->gpr[0][b] == SF_S0);
        }
    }

    ZydisSecretFlowFree(&r);
    return 0;
}

/* An unreachable block is decoded/validated but contributes no state/event and
 * its default labels are never merged into the reachable graph. */
static int case_control_unreachable_block(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gc7_code;
    req.length = sizeof(gc7_code);
    req.blocks = gc7_blocks;
    req.block_count = 2;
    req.entry = 0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 2);
    TASK_CHECK(r.event_count == 0);
    TASK_CHECK(r.states[0].offset == 0);
    TASK_CHECK(r.states[1].offset == 1);
    TASK_CHECK(sf_state_at(&r, 2) == NULL);
    TASK_CHECK(sf_state_at(&r, 7) == NULL);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Reachable closed loop with no RET exit is rejected with a located error and
 * no partial report. */
static int case_control_no_exit_rejected(void)
{
    ZydisSecretRequest req;
    memset(&req, 0, sizeof(req));
    req.code = gc8_code;
    req.length = sizeof(gc8_code);
    req.blocks = gc8_blocks;
    req.block_count = 1;
    req.entry = 0;

    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, 0) == 0);
    return 0;
}

/* Caller successor list that disagrees with the encoded branch target is a
 * graph error at the terminator offset. */
static int case_control_bad_edge_rejected(void)
{
    static const ZyanUSize wrong_e_succ[2] = {1, 3}; /* 3 is the join, not an arm */
    static const ZyanUSize arm_succ[1] = {3};
    static const ZydisSecretBlock bad_blocks[4] = {
        {0, 2, wrong_e_succ, 2},
        {2, 9, arm_succ, 1},
        {9, 16, arm_succ, 1},
        {16, 19, NULL, 0}
    };
    ZydisSecretRequest req;
    memset(&req, 0, sizeof(req));
    req.code = ga_code;
    req.length = sizeof(ga_code);
    req.blocks = bad_blocks;
    req.block_count = 4;
    req.entry = 0;

    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, 0) == 0);

    /* Encoded Jcc target lies outside every block (fallthrough is the RET
     * block at offset 2). The provided two successor ids are in range; the
     * machine-code target cannot be resolved. */
    static const unsigned char code[] = {0x75, 0x7F, 0xC3}; /* jnz +127 -> off 129 */
    static const ZyanUSize succ[2] = {1, 1};
    static const ZydisSecretBlock blks[2] = {
        {0, 2, succ, 2},
        {2, 3, NULL, 0}
    };
    ZydisSecretRequest req2;
    memset(&req2, 0, sizeof(req2));
    req2.code = code;
    req2.length = sizeof(code);
    req2.blocks = blks;
    req2.block_count = 2;
    req2.entry = 0;
    TASK_CHECK(sf_expect_failure(&req2, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, 0) == 0);
    return 0;
}

/* Truncated instructions are decode errors located at the instruction start. */
static int case_control_truncated_rejected(void)
{
    static const unsigned char short_jcc[] = {0x75};
    static const ZydisSecretBlock b1[1] = {{0, 1, NULL, 0}};
    ZydisSecretRequest req;
    memset(&req, 0, sizeof(req));
    req.code = short_jcc;
    req.length = sizeof(short_jcc);
    req.blocks = b1;
    req.block_count = 1;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_DECODE, 0) == 0);

    static const unsigned char near_jcc[] = {0x0F, 0x85, 0x00};
    static const ZydisSecretBlock b2[1] = {{0, 3, NULL, 0}};
    ZydisSecretRequest req2;
    memset(&req2, 0, sizeof(req2));
    req2.code = near_jcc;
    req2.length = sizeof(near_jcc);
    req2.blocks = b2;
    req2.block_count = 1;
    TASK_CHECK(sf_expect_failure(&req2, ZYDIS_SECRET_FLOW_STATUS_DECODE, 0) == 0);

    /* An instruction crossing the block end is rejected even with bytes left in
     * the overall buffer. */
    static const unsigned char crossing[] = {0x75, 0x01, 0xC3};
    static const ZydisSecretBlock b3[2] = {{0, 1, NULL, 0}, {1, 3, NULL, 0}};
    ZydisSecretRequest req3;
    memset(&req3, 0, sizeof(req3));
    req3.code = crossing;
    req3.length = sizeof(crossing);
    req3.blocks = b3;
    req3.block_count = 2;
    TASK_CHECK(sf_expect_failure(&req3, ZYDIS_SECRET_FLOW_STATUS_DECODE, 0) == 0);
    return 0;
}

/* CALL / indirect transfer / stack / loop / vector / prefix / address-size
 * cases are all outside the supported subset and must fail as unsupported at
 * the offending instruction offset (call isolation). */
static int case_control_unsupported_isolation(void)
{
    struct {
        const unsigned char* code;
        ZyanUSize len;
        ZyanUSize off;
    } tabs[] = {
        {(const unsigned char[]){0xE8, 0x00, 0x00, 0x00, 0x00}, 5, 0}, /* direct CALL */
        {(const unsigned char[]){0xFF, 0xD0}, 2, 0},                   /* indirect CALL */
        {(const unsigned char[]){0xFF, 0xE0}, 2, 0},                   /* indirect JMP rax */
        {(const unsigned char[]){0x50}, 1, 0},                         /* PUSH rax */
        {(const unsigned char[]){0x58}, 1, 0},                         /* POP rax */
        {(const unsigned char[]){0xE2, 0xFE}, 2, 0},                   /* LOOP */
        {(const unsigned char[]){0xE3, 0x00}, 2, 0},                   /* JRCXZ */
        {(const unsigned char[]){0x0F, 0x10, 0xC0}, 3, 0},             /* MOVUPS (vector) */
        {(const unsigned char[]){0xF0, 0x01, 0x00}, 3, 0},             /* LOCK add */
        {(const unsigned char[]){0x64, 0x8B, 0x00}, 3, 0},             /* FS override */
        {(const unsigned char[]){0x65, 0x8B, 0x00}, 3, 0},             /* GS override */
        {(const unsigned char[]){0x67, 0x8B, 0x00}, 3, 0},             /* 32-bit addr override */
        {(const unsigned char[]){0xF3, 0xA4}, 2, 0}                    /* REP MOVSB */
    };
    for (ZyanUSize i = 0; i < sizeof(tabs) / sizeof(tabs[0]); ++i)
    {
        ZydisSecretBlock b = {0, tabs[i].len, NULL, 0};
        ZydisSecretRequest req;
        memset(&req, 0, sizeof(req));
        req.code = tabs[i].code;
        req.length = tabs[i].len;
        req.blocks = &b;
        req.block_count = 1;
        ZydisSecretReport r;
        memset(&r, 0, sizeof(r));
        ZyanStatus st = ZydisSecretFlowAnalyze(&req, &r);
        TASK_CHECK(ZYAN_FAILED(st));
        TASK_CHECK(st == ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED);
        TASK_CHECK(r.error_offset == tabs[i].off);
        TASK_CHECK(r.states == NULL && r.events == NULL);
        ZydisSecretFlowFree(&r);
    }
    return 0;
}

/* Parameter / graph-shape errors with the documented locations. */
static int case_control_request_shape_errors(void)
{
    ZydisSecretReport r;
    memset(&r, 0, sizeof(r));
    TASK_CHECK(ZYAN_FAILED(ZydisSecretFlowAnalyze(NULL, &r)));
    ZydisSecretRequest req0;
    memset(&req0, 0, sizeof(req0));
    TASK_CHECK(ZYAN_FAILED(ZydisSecretFlowAnalyze(&req0, NULL)));
    ZydisSecretFlowFree(NULL);

    static const unsigned char code[] = {0x90, 0xC3};
    /* entry out of range -> location-less parameter error. */
    static const ZydisSecretBlock b_entry[1] = {{0, 2, NULL, 0}};
    ZydisSecretRequest req;
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = b_entry;
    req.block_count = 1;
    req.entry = 5;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST,
        (ZyanUSize)-1) == 0);

    /* block range past the buffer. */
    static const ZydisSecretBlock b_range[1] = {{0, 3, NULL, 0}};
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = b_range;
    req.block_count = 1;
    req.entry = 0;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, 0) == 0);

    /* successor id out of range. */
    static const ZyanUSize bad_succ[1] = {9};
    static const ZydisSecretBlock b_succ[1] = {{0, 2, bad_succ, 1}};
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = b_succ;
    req.block_count = 1;
    req.entry = 0;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, 0) == 0);

    /* overlapping block ranges (both inside the buffer) -> graph error. */
    static const unsigned char overlap_code[] = {0x90, 0x90, 0xC3, 0xC3};
    static const ZydisSecretBlock b_overlap[2] = {
        {0, 2, NULL, 0},
        {1, 3, NULL, 0}
    };
    memset(&req, 0, sizeof(req));
    req.code = overlap_code;
    req.length = sizeof(overlap_code);
    req.blocks = b_overlap;
    req.block_count = 2;
    req.entry = 0;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, 1) == 0);

    /* null block array with positive count. */
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.block_count = 1;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST,
        (ZyanUSize)-1) == 0);

    return 0;
}

/* ============================================================================================== */
/* Group: lanes                                                                                   */
/* ============================================================================================== */

/* AH/AL/EAX byte-lane coverage with independently computed labels. */
static int case_lanes_ah_al_eax(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gg_code;
    req.length = sizeof(gg_code);
    req.blocks = gg_blocks;
    req.block_count = 1;
    req.gpr[0][0] = SF_S0; /* initial AL  */
    req.gpr[0][1] = SF_S1; /* initial AH  */
    req.gpr[0][2] = SF_S2;
    req.gpr[0][3] = SF_S8;
    req.gpr[1][0] = SF_S4; /* CL */
    req.gpr[3][0] = SF_S5; /* BL */
    req.gpr[3][1] = SF_S6; /* BH */
    req.gpr[3][2] = SF_S7;
    req.gpr[3][3] = SF_S8;
    req.flags[SF_FLAG_ZF] = SF_S9; /* overwritten later by XOR */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 11);
    TASK_CHECK(r.event_count == 0);

    const ZydisSecretState* s2 = sf_state_at(&r, 2);  /* after mov ah,cl */
    const ZydisSecretState* s4 = sf_state_at(&r, 4);  /* after mov al,ah */
    const ZydisSecretState* s6 = sf_state_at(&r, 6);  /* after mov eax,ebx */
    const ZydisSecretState* s9 = sf_state_at(&r, 9);  /* after movzx */
    const ZydisSecretState* s12 = sf_state_at(&r, 12);/* after movsx */
    const ZydisSecretState* s15 = sf_state_at(&r, 15);/* after movsxd */
    const ZydisSecretState* s17 = sf_state_at(&r, 17);/* after xor */
    const ZydisSecretState* s26 = sf_state_at(&r, 26);/* before ret, after setz */

    TASK_CHECK(s2 != NULL);
    if (s2)
    {
        TASK_CHECK(s2->gpr[0][0] == SF_S0);  /* AL untouched by AH write */
        TASK_CHECK(s2->gpr[0][1] == SF_S4);  /* AH <- CL */
        TASK_CHECK(s2->gpr[0][2] == SF_S2);
        TASK_CHECK(s2->gpr[0][3] == SF_S8);
    }
    TASK_CHECK(s4 != NULL);
    if (s4)
    {
        TASK_CHECK(s4->gpr[0][0] == SF_S4); /* AL <- AH (which held CL) */
        TASK_CHECK(s4->gpr[0][1] == SF_S4); /* AH unchanged */
        TASK_CHECK(s4->gpr[0][2] == SF_S2);
        TASK_CHECK(s4->gpr[0][3] == SF_S8);
    }
    TASK_CHECK(s6 != NULL);
    if (s6)
    {
        TASK_CHECK(s6->gpr[0][0] == SF_S5);
        TASK_CHECK(s6->gpr[0][1] == SF_S6);
        TASK_CHECK(s6->gpr[0][2] == SF_S7);
        TASK_CHECK(s6->gpr[0][3] == SF_S8);
        for (int b = 4; b < 8; ++b)
        {
            TASK_CHECK(s6->gpr[0][b] == 0); /* 32-bit write clears high bytes */
        }
    }
    TASK_CHECK(s9 != NULL);
    if (s9) /* movzx: only AL label survives, extension bytes public */
    {
        TASK_CHECK(s9->gpr[0][0] == SF_S5);
        for (int b = 1; b < 8; ++b)
        {
            TASK_CHECK(s9->gpr[0][b] == 0);
        }
    }
    TASK_CHECK(s12 != NULL);
    if (s12) /* movsx: extension bytes take source top (byte0) label */
    {
        for (int b = 0; b < 4; ++b)
        {
            TASK_CHECK(s12->gpr[0][b] == SF_S5);
        }
        for (int b = 4; b < 8; ++b)
        {
            TASK_CHECK(s12->gpr[0][b] == 0);
        }
    }
    TASK_CHECK(s15 != NULL);
    if (s15) /* movsxd: RAX extension bytes take EAX top byte (byte3) */
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s15->gpr[0][b] == SF_S5); /* all EAX bytes were SF_S5 */
        }
    }
    TASK_CHECK(s17 != NULL);
    if (s17) /* xor eax,eax: deterministic public zero; flags public */
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s17->gpr[0][b] == 0);
        }
        for (int f = 0; f < 6; ++f)
        {
            TASK_CHECK(s17->flags[f] == 0);
        }
    }
    TASK_CHECK(s26 != NULL);
    if (s26) /* and 0 / or -1 clear data labels; SETcc reads clean ZF */
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s26->gpr[0][b] == 0);
        }
        TASK_CHECK(s26->gpr[0][0] == 0); /* SETZ wrote public ZF */
    }

    ZydisSecretFlowFree(&r);
    return 0;
}

/* XOR with different registers unions lane labels; TEST derives PF/ZF/SF from
 * the result bytes and leaves AF undefined (a later AF read would be rejected;
 * no supported condition reads AF). */
static int case_lanes_xor_and_logic_flags(void)
{
    static const unsigned char code[] = {
        0x31, 0xD8, /* 0 xor eax,ebx */
        0x85, 0xC0, /* 2 test eax,eax */
        0xC3        /* 4 ret */
    };
    static const ZydisSecretBlock blks[1] = {{0, 5, NULL, 0}};
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = blks;
    req.block_count = 1;
    req.gpr[0][0] = SF_S0; /* RAX byte0 secret 0 */
    req.gpr[3][0] = SF_S1; /* RBX byte0 secret 1 */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 3);

    const ZydisSecretState* s_test = sf_state_at(&r, 2); /* after xor */
    const ZydisSecretState* s_ret = sf_state_at(&r, 4);   /* after test */
    TASK_CHECK(s_test && s_test->gpr[0][0] == (SF_S0 | SF_S1));
    for (int b = 1; b < 8; ++b)
    {
        TASK_CHECK(s_test->gpr[0][b] == 0);
    }
    TASK_CHECK(s_ret != NULL);
    if (s_ret)
    {
        TASK_CHECK(s_ret->flags[SF_FLAG_CF] == 0);
        TASK_CHECK(s_ret->flags[SF_FLAG_OF] == 0);
        TASK_CHECK(s_ret->flags[SF_FLAG_PF] == (SF_S0 | SF_S1));
        TASK_CHECK(s_ret->flags[SF_FLAG_ZF] == (SF_S0 | SF_S1));
        TASK_CHECK(s_ret->flags[SF_FLAG_SF] == (SF_S0 | SF_S1));
        TASK_CHECK(s_ret->flags[SF_FLAG_AF] == 0); /* undefined storage */
    }
    TASK_CHECK(r.event_count == 0);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* CMOVcc merges old destination + source + condition flags + control into each
 * low byte; SETcc writes only the condition label. */
static int case_lanes_cmov_setcc(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gh_code;
    req.length = sizeof(gh_code);
    req.blocks = gh_blocks;
    req.block_count = 1;
    req.flags[SF_FLAG_ZF] = SF_S0;
    req.gpr[0][0] = SF_S2; /* old RAX/AL */
    req.gpr[3][0] = SF_S1; /* RBX/BL source */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 3);
    TASK_CHECK(r.event_count == 0);

    const ZydisSecretState* s_set = sf_state_at(&r, 4); /* after CMOV */
    const ZydisSecretState* s_ret = sf_state_at(&r, 7); /* after SET */
    TASK_CHECK(s_set != NULL);
    if (s_set)
    {
        TASK_CHECK(s_set->gpr[0][0] == (SF_S0 | SF_S1 | SF_S2)); /* 1|2|4 = 7 */
        for (int b = 1; b < 8; ++b)
        {
            TASK_CHECK(s_set->gpr[0][b] == SF_S0); /* condition label in every byte */
        }
        TASK_CHECK(s_set->flags[SF_FLAG_ZF] == SF_S0);
    }
    TASK_CHECK(s_ret != NULL);
    if (s_ret)
    {
        TASK_CHECK(s_ret->gpr[0][0] == SF_S0); /* SET byte = condition only */
        for (int b = 1; b < 8; ++b)
        {
            TASK_CHECK(s_ret->gpr[0][b] == SF_S0); /* other bytes untouched */
        }
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* 32-bit CMOV under control: low bytes merge all inputs/condition/control and
 * the zero-extended high 4 bytes contain only the control label; the join
 * recovers control while RAX keeps the label. */
static int case_lanes_cmov32_control_high(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gl5_code;
    req.length = sizeof(gl5_code);
    req.blocks = gl5_blocks;
    req.block_count = 4;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 6);
    TASK_CHECK(r.event_count == 1);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH) != NULL);

    const ZydisSecretState* s_arm_jmp = sf_state_at(&r, 5);
    const ZydisSecretState* s_join_ret = sf_state_at(&r, 12);
    TASK_CHECK(s_arm_jmp && s_arm_jmp->control == SF_S0);
    if (s_arm_jmp)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_arm_jmp->gpr[0][b] == SF_S0); /* high4 = control only */
        }
    }
    TASK_CHECK(s_join_ret && s_join_ret->control == 0);
    if (s_join_ret)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_join_ret->gpr[0][b] == SF_S0);
        }
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* LEA is not a memory access (no event) and each result byte takes the union of
 * the used base/index bytes; a later real load and store report address events
 * carrying those labels. */
static int case_lanes_lea_vs_load(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gl6_code;
    req.length = sizeof(gl6_code);
    req.blocks = gl6_blocks;
    req.block_count = 1;
    req.gpr[3][0] = SF_S0; /* RBX */
    req.gpr[1][0] = SF_S1; /* RCX */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 4);
    TASK_CHECK(r.event_count == 2);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS) == NULL); /* LEA no event */

    const ZydisSecretState* s_after_lea = sf_state_at(&r, 5);
    const ZydisSecretState* s_ret = sf_state_at(&r, 11);
    TASK_CHECK(s_after_lea != NULL);
    if (s_after_lea)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_after_lea->gpr[0][b] == (SF_S0 | SF_S1)); /* 3 */
        }
    }
    const ZydisSecretEvent* el = sf_event_at(&r, 5, ZYDIS_SECRET_LOAD_ADDRESS);
    const ZydisSecretEvent* es = sf_event_at(&r, 8, ZYDIS_SECRET_STORE_ADDRESS);
    TASK_CHECK(el && el->labels == (SF_S0 | SF_S1));
    TASK_CHECK(es && es->labels == (SF_S0 | SF_S1));
    TASK_CHECK(s_ret != NULL);
    if (s_ret)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_ret->gpr[0][b] == (SF_S0 | SF_S1));
        }
        /* The unlisted load value is public, so RDX stayed clean. */
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_ret->gpr[2][b] == 0);
        }
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Caller load labels define the loaded bytes per position; the address labels
 * are independent and must not be folded into the load value. */
static int case_lanes_load_table_per_byte(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gl7_code;
    req.length = sizeof(gl7_code);
    req.blocks = gl7_blocks;
    req.block_count = 1;
    req.loads = gl7_load;
    req.load_count = 1;
    req.gpr[0][0] = SF_S2; /* secret ADDRESS in RAX (id2) */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 2);
    TASK_CHECK(r.event_count == 1);
    const ZydisSecretEvent* el = sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS);
    TASK_CHECK(el && el->labels == SF_S2); /* address only, not the value marks */

    const ZydisSecretState* s_ret = sf_state_at(&r, 2);
    TASK_CHECK(s_ret != NULL);
    if (s_ret)
    {
        TASK_CHECK(s_ret->gpr[1][0] == SF_S0); /* ECX byte0 <- load label[0] */
        TASK_CHECK(s_ret->gpr[1][1] == SF_S1);
        TASK_CHECK(s_ret->gpr[1][2] == SF_S2);
        TASK_CHECK(s_ret->gpr[1][3] == SF_S8);
        for (int b = 4; b < 8; ++b)
        {
            TASK_CHECK(s_ret->gpr[1][b] == 0); /* width-4 write clears high */
        }
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* ============================================================================================== */
/* Group: sinks                                                                                   */
/* ============================================================================================== */

/* "Secret address reads public data": address event fires with the secret
 * address labels; the loaded value is unmarked (public), so the later TEST/Jcc
 * stays clean and no branch event is emitted. This is counterexample shape A
 * against conflating address and data taint. */
static int case_sinks_secret_address_public_data(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gf_code;
    req.length = sizeof(gf_code);
    req.blocks = gf_blocks;
    req.block_count = 3;
    req.entry = 0;
    req.gpr[0][0] = SF_S0; /* secret address base RAX byte0 */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 5);
    TASK_CHECK(r.event_count == 1);
    const ZydisSecretEvent* el = sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS);
    TASK_CHECK(el && el->labels == SF_S0);
    TASK_CHECK(sf_event_at(&r, 4, ZYDIS_SECRET_BRANCH) == NULL);

    const ZydisSecretState* s_branch = sf_state_at(&r, 4);
    TASK_CHECK(s_branch != NULL);
    if (s_branch)
    {
        for (int b = 0; b < 8; ++b)
        {
            TASK_CHECK(s_branch->gpr[1][b] == 0); /* ECX loaded public */
        }
        for (int f = 0; f < 6; ++f)
        {
            TASK_CHECK(s_branch->flags[f] == 0); /* TEST of public ECX */
        }
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* "Clean address reads secret data": the address is public so no address event
 * is reported; the caller-marked load value carries S into ECX, the TEST stamps
 * ZF/PF/SF and the following Jcc reports the secret branch label. The later
 * public-value condition rule is preserved. */
static int case_sinks_clean_address_secret_data(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gf_code;
    req.length = sizeof(gf_code);
    req.blocks = gf_blocks;
    req.block_count = 3;
    req.entry = 0;
    req.loads = gf_secret_load;
    req.load_count = 1;
    /* RAX address stays all-zero (public). */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 5);
    TASK_CHECK(r.event_count == 1);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS) == NULL);
    const ZydisSecretEvent* eb = sf_event_at(&r, 4, ZYDIS_SECRET_BRANCH);
    TASK_CHECK(eb && eb->labels == SF_S0);

    const ZydisSecretState* s_branch = sf_state_at(&r, 4);
    TASK_CHECK(s_branch != NULL);
    if (s_branch)
    {
        TASK_CHECK(s_branch->gpr[1][0] == SF_S0); /* secret loaded byte */
        TASK_CHECK(s_branch->flags[SF_FLAG_ZF] == SF_S0);
        TASK_CHECK(s_branch->flags[SF_FLAG_PF] == SF_S0);
        TASK_CHECK(s_branch->flags[SF_FLAG_SF] == SF_S0);
        TASK_CHECK(s_branch->flags[SF_FLAG_CF] == 0);
        TASK_CHECK(s_branch->flags[SF_FLAG_OF] == 0);
    }
    ZydisSecretFlowFree(&r);
    return 0;
}

/* A secret store address produces exactly a STORE_ADDRESS event; stores never
 * update the load table or model memory writes. */
static int case_sinks_store_address(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gs3_code;
    req.length = sizeof(gs3_code);
    req.blocks = gs3_blocks;
    req.block_count = 1;
    req.gpr[3][0] = SF_S0; /* RBX secret address */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 2);
    TASK_CHECK(r.event_count == 1);
    const ZydisSecretEvent* es = sf_event_at(&r, 0, ZYDIS_SECRET_STORE_ADDRESS);
    TASK_CHECK(es && es->labels == SF_S0);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_LOAD_ADDRESS) == NULL);
    TASK_CHECK(sf_event_at(&r, 0, ZYDIS_SECRET_BRANCH) == NULL);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Events are emitted in offset/kind order and the store does not create a
 * write-read model: the subsequent load from the stored register value is
 * public because the first load was unmarked. */
static int case_sinks_event_ordering(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = gs4_code;
    req.length = sizeof(gs4_code);
    req.blocks = gs4_blocks;
    req.block_count = 1;
    req.gpr[3][0] = SF_S0; /* RBX */

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.state_count == 5);
    TASK_CHECK(r.event_count == 2);
    TASK_CHECK(r.events[0].offset == 0);
    TASK_CHECK(r.events[0].kind == ZYDIS_SECRET_LOAD_ADDRESS);
    TASK_CHECK(r.events[0].labels == SF_S0);
    TASK_CHECK(r.events[1].offset == 3);
    TASK_CHECK(r.events[1].kind == ZYDIS_SECRET_STORE_ADDRESS);
    TASK_CHECK(r.events[1].labels == SF_S0);
    TASK_CHECK(sf_event_at(&r, 6, ZYDIS_SECRET_LOAD_ADDRESS) == NULL);
    TASK_CHECK(sf_event_at(&r, 8, ZYDIS_SECRET_BRANCH) == NULL);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* Load annotation table validation: duplicates, non-load offsets and labels
 * beyond the actual load width are rejected with the located offset and no
 * partial report. */
static int case_sinks_load_table_validation(void)
{
    static const unsigned char code[] = {0x8B, 0x08, 0xC3}; /* load@0 width4, ret@2 */
    static const ZydisSecretBlock blks[1] = {{0, 3, NULL, 0}};

    ZydisSecretLoad dup[] = {
        {0, {SF_S0, 0, 0, 0, 0, 0, 0, 0}},
        {0, {0, 0, 0, 0, 0, 0, 0, 0}}
    };
    ZydisSecretRequest req;
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = blks;
    req.block_count = 1;
    req.loads = dup;
    req.load_count = 2;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, 0) == 0);

    ZydisSecretLoad nonload[] = {{2, {SF_S0, 0, 0, 0, 0, 0, 0, 0}}}; /* offset2 = RET */
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = blks;
    req.block_count = 1;
    req.loads = nonload;
    req.load_count = 1;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, 2) == 0);

    ZydisSecretLoad wide[] = {{0, {0, 0, 0, 0, SF_S0, 0, 0, 0}}}; /* labels[4] > width4 */
    memset(&req, 0, sizeof(req));
    req.code = code;
    req.length = sizeof(code);
    req.blocks = blks;
    req.block_count = 1;
    req.loads = wide;
    req.load_count = 1;
    TASK_CHECK(sf_expect_failure(&req, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, 0) == 0);

    /* A load marker at an unreachable MOV load is still a load position and is
     * accepted by table validation (the block graph just does not emit it). */
    static const unsigned char code2[] = {
        0x90, 0xC3,                         /* 0 E nop/ret */
        0x8B, 0x08, 0xC3                    /* 2 U mov ecx,[rax]; ret */
    };
    static const ZydisSecretBlock blks2[2] = {
        {0, 2, NULL, 0},
        {2, 5, NULL, 0}
    };
    ZydisSecretLoad mark_unreach[] = {{2, {SF_S0, 0, 0, 0, 0, 0, 0, 0}}};
    ZydisSecretRequest req2;
    ZydisSecretReport r;
    memset(&req2, 0, sizeof(req2));
    memset(&r, 0, sizeof(r));
    req2.code = code2;
    req2.length = sizeof(code2);
    req2.blocks = blks2;
    req2.block_count = 2;
    req2.entry = 0;
    req2.loads = mark_unreach;
    req2.load_count = 1;
    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req2, &r)));
    TASK_CHECK(r.state_count == 2); /* only the reachable NOP/RET */
    ZydisSecretFlowFree(&r);
    return 0;
}

/* The report owns independent data: Free releases and resets; a report can be
 * reused for a fresh analysis and Free is safe on an empty report. */
static int case_sinks_report_ownership_free(void)
{
    ZydisSecretRequest req;
    ZydisSecretReport r;
    memset(&req, 0, sizeof(req));
    memset(&r, 0, sizeof(r));
    req.code = ga_code;
    req.length = sizeof(ga_code);
    req.blocks = ga_blocks;
    req.block_count = 4;
    req.entry = 0;
    req.flags[SF_FLAG_ZF] = SF_S0;

    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req, &r)));
    TASK_CHECK(r.states != NULL && r.events != NULL);
    ZydisSecretFlowFree(&r);
    TASK_CHECK(r.states == NULL && r.events == NULL);
    TASK_CHECK(r.state_count == 0 && r.event_count == 0);
    TASK_CHECK(r.error_offset == 0);
    ZydisSecretFlowFree(&r); /* repeated free */

    static const unsigned char code[] = {0x90, 0xC3};
    static const ZydisSecretBlock blks[1] = {{0, 2, NULL, 0}};
    ZydisSecretRequest req2;
    memset(&req2, 0, sizeof(req2));
    req2.code = code;
    req2.length = sizeof(code);
    req2.blocks = blks;
    req2.block_count = 1;
    TASK_CHECK(ZYAN_SUCCESS(ZydisSecretFlowAnalyze(&req2, &r)));
    TASK_CHECK(r.state_count == 2 && r.event_count == 0);
    TASK_CHECK(r.states[0].offset == 0 && r.states[1].offset == 1);
    ZydisSecretFlowFree(&r);
    return 0;
}

/* ============================================================================================== */
/* Registered cases                                                                               */
/* ============================================================================================== */

const struct task_case task_cases[] =
{
    {"control", "diamond_implicit_constant_address",      case_control_diamond_implicit_constant_address},
    {"control", "short_flags_diamond_rejoin",             case_control_short_flags_rejoin},
    {"control", "loop_with_exit_stable",                  case_control_loop_with_exit},
    {"control", "irreducible_graph",                     case_control_irreducible_graph},
    {"control", "early_return_no_join_recovery",          case_control_early_return},
    {"control", "unreachable_block_excluded",             case_control_unreachable_block},
    {"control", "no_exit_loop_rejected",                  case_control_no_exit_rejected},
    {"control", "bad_edge_rejected",                      case_control_bad_edge_rejected},
    {"control", "truncated_bytes_rejected",               case_control_truncated_rejected},
    {"control", "unsupported_instruction_isolation",      case_control_unsupported_isolation},
    {"control", "request_shape_errors",                   case_control_request_shape_errors},

    {"lanes",   "ah_al_eax_coverage",                    case_lanes_ah_al_eax},
    {"lanes",   "xor_different_regs_logic_flags",        case_lanes_xor_and_logic_flags},
    {"lanes",   "cmov_setcc_condition_labels",            case_lanes_cmov_setcc},
    {"lanes",   "cmov32_control_high_lanes",            case_lanes_cmov32_control_high},
    {"lanes",   "lea_vs_load_address",                   case_lanes_lea_vs_load},
    {"lanes",   "load_table_per_byte_labels",            case_lanes_load_table_per_byte},

    {"sinks",   "secret_address_public_data",            case_sinks_secret_address_public_data},
    {"sinks",   "clean_address_secret_data_branch",      case_sinks_clean_address_secret_data},
    {"sinks",   "store_address_event",                   case_sinks_store_address},
    {"sinks",   "event_ordering",                        case_sinks_event_ordering},
    {"sinks",   "load_table_validation",                 case_sinks_load_table_validation},
    {"sinks",   "report_ownership_and_free",             case_sinks_report_ownership_free}
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

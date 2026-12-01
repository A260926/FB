// Regression tests for stackaudit::analyze (analysis/contract.md).
//
// This file only registers cases through task_support/check.h; the test driver
// in task_support/driver.c supplies main().  The cases encode the scenarios
// called out by the task: normal frames, delayed ancestor-slot exposure, one
// callee reached from different call sites/contexts, full alias save/restore,
// single-byte destruction of a saved alias, pre-return stack pivots, shared
// PCs with different stack states, loops, truncation and the state budget.

#include "task_support/check.h"
#include "analysis/return_slots.h"

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace stackaudit;

namespace {

// Tiny byte builder with rel8/rel32 back-patching so hand-written branches
// and calls keep correct offsets as the layout grows.
struct Code {
    std::vector<std::uint8_t> b;

    void put(std::uint8_t x) { b.push_back(x); }
    void seq(std::initializer_list<std::uint8_t> xs) {
        for (std::uint8_t x : xs) b.push_back(x);
    }
    std::size_t size() const { return b.size(); }

    // Emits a short branch opcode with a placeholder rel8; returns the index of
    // the rel8 byte for rel8().
    std::size_t jcc8(std::uint8_t op) {
        put(op);
        std::size_t p = b.size();
        put(0);
        return p;
    }
    std::size_t jmp8() { return jcc8(0xEB); }

    // Emits E8/E9 with a placeholder rel32; returns the rel32 field index.
    std::size_t call32() {
        put(0xE8);
        std::size_t p = b.size();
        b.resize(b.size() + 4, 0);
        return p;
    }

    void rel8(std::size_t rel_pos, std::size_t target_pc) {
        int rel = static_cast<int>(target_pc) - static_cast<int>(rel_pos + 1);
        b[rel_pos] = static_cast<std::uint8_t>(rel & 0xFF);
    }
    void rel32(std::size_t rel_pos, std::size_t target_pc) {
        std::int32_t rel =
            static_cast<std::int32_t>(target_pc) -
            static_cast<std::int32_t>(rel_pos + 4);
        b[rel_pos + 0] = static_cast<std::uint8_t>(rel & 0xFF);
        b[rel_pos + 1] = static_cast<std::uint8_t>((rel >> 8) & 0xFF);
        b[rel_pos + 2] = static_cast<std::uint8_t>((rel >> 16) & 0xFF);
        b[rel_pos + 3] = static_cast<std::uint8_t>((rel >> 24) & 0xFF);
    }
};

Report analyze_code(const Code &c, std::size_t entry = 0, Options opt = Options{}) {
    return analyze(c.b.data(), c.b.size(), entry, opt);
}

bool witness_equals(const Report &r, std::initializer_list<std::size_t> expected) {
    if (r.witness.size() != expected.size()) return false;
    std::size_t i = 0;
    for (std::size_t x : expected) {
        if (r.witness[i] != x) return false;
        ++i;
    }
    return true;
}

// Shared assertion for a full corruption report.  Returns 0 on success; the
// TASK_CHECK macro returns 1 from the calling case on the first failure.
int expect_corrupt(const Report &r, Reason reason, std::size_t fault_pc,
                   std::size_t call_pc, int slot_offset,
                   std::initializer_list<std::size_t> witness) {
    TASK_CHECK(r.status == Status::Corrupt);
    TASK_CHECK(r.reason == reason);
    TASK_CHECK(r.fault_pc == fault_pc);
    TASK_CHECK(r.call_pc == call_pc);
    TASK_CHECK(r.slot_offset == slot_offset);
    TASK_CHECK(witness_equals(r, witness));
    TASK_CHECK(r.states > 0);
    return 0;
}

int expect_incomplete(const Report &r, Reason reason,
                      std::initializer_list<std::size_t> witness) {
    TASK_CHECK(r.status == Status::Incomplete);
    TASK_CHECK(r.reason == reason);
    TASK_CHECK(witness_equals(r, witness));
    TASK_CHECK(r.states > 0);
    return 0;
}

int expect_safe(const Report &r, std::size_t states) {
    TASK_CHECK(r.status == Status::Safe);
    TASK_CHECK(r.reason == Reason::None);
    TASK_CHECK(r.witness.empty());
    TASK_CHECK(r.states == states);
    return 0;
}

// ---------------------------------------------------------------------------
// aliases group: pointer-alias coherence and call-context identity
// ---------------------------------------------------------------------------

static int aliases_roundtrip_restores_pointer(void) {
    Code c;
    c.seq({0x48, 0x8D, 0x44, 0x24, 0xF0});  // 0  lea rax,[rsp-16]
    c.seq({0x48, 0x89, 0x44, 0x24, 0xE8});  // 5  mov [rsp-24],rax  (coherent group)
    c.seq({0x48, 0x8B, 0x5C, 0x24, 0xE8});  // 10 mov rbx,[rsp-24] (exact restore)
    c.seq({0xC6, 0x03, 0x00});              // 15 mov byte [rbx],0 (ordinary slot)
    c.put(0xC3);                             // 18 ret
    return expect_safe(analyze_code(c), 5);
}

static int aliases_single_byte_clobber_destroys_coherence(void) {
    Code c;
    c.seq({0x48, 0x8D, 0x44, 0x24, 0xF0});  // 0  lea rax,[rsp-16]
    c.seq({0x48, 0x89, 0x44, 0x24, 0xE8});  // 5  save alias at [rsp-24]
    c.seq({0xC6, 0x44, 0x24, 0xE8, 0x00});  // 10 overwrite one saved byte
    c.seq({0x48, 0x8B, 0x5C, 0x24, 0xE8});  // 15 reload -> Unknown
    c.seq({0xC6, 0x03, 0x00});              // 20 write through Unknown base
    c.put(0xC3);                             // 23 ret
    return expect_incomplete(analyze_code(c), Reason::Unsupported,
                             {0, 5, 10, 15, 20});
}

static int aliases_saved_pointer_writes_ancestor_slot(void) {
    Code c;
    c.seq({0xE8, 0x01, 0x00, 0x00, 0x00});  // 0  call 6
    c.put(0xC3);                             // 5  root ret (continuation)
    c.seq({0x48, 0x8D, 0x44, 0x24, 0x08});  // 6  lea rax,[rsp+8] == Stack(0)
    c.seq({0x48, 0x89, 0x44, 0x24, 0xF0});  // 11 save pointer at [rsp-16]
    c.seq({0x48, 0x8B, 0x5C, 0x24, 0xF0});  // 16 restore rbx intact
    c.seq({0xC6, 0x03, 0x00});              // 21 mov [rbx],0 -> root slot byte 0
    c.put(0xC3);                             // 24 callee ret
    // length 25; the callee returns cleanly first, the root RET then reads the
    // dirty ancestor slot.
    Report r = analyze_code(c);
    return expect_corrupt(r, Reason::ReturnBytes, 5, 25, 0,
                          {0, 6, 11, 16, 21, 24, 5});
}

static int aliases_rex_extended_registers(void) {
    Code c;
    c.seq({0x4C, 0x8D, 0x44, 0x24, 0xF0});  // 0  lea r8,[rsp-16] (REX.W+R)
    c.seq({0x4C, 0x89, 0x44, 0x24, 0xE8});  // 5  mov [rsp-24],r8
    c.seq({0x4C, 0x8B, 0x4C, 0x24, 0xE8});  // 10 mov r9,[rsp-24]
    c.seq({0x41, 0xC6, 0x01, 0x00});        // 15 mov byte [r9],0 (REX.B base r9)
    c.put(0xC3);                             // 19 ret
    return expect_safe(analyze_code(c), 5);
}

// One shared callee PC reached from two call sites with different RSP and
// therefore different protected slot offsets/call contexts.  The shorter
// corruption is the site-A path; the report must carry site A's context.
static int aliases_same_callee_two_call_sites(void) {
    Code c;
    std::size_t j0 = c.jcc8(0x70);                 // 0  jcc -> L_Bpath (8)
    std::size_t ca = c.call32();                    // 2  call site A -> callee (18)
    c.put(0xC3);                                    // 7  root ret A continuation
    std::size_t l_bpath = c.size();                 // 8
    c.seq({0x48, 0x83, 0xEC, 0x08});               // 8  sub rsp,8
    std::size_t cb = c.call32();                    // 12 call site B -> callee (18)
    c.put(0xC3);                                    // 17 root ret B continuation
    std::size_t callee = c.size();                  // 18
    c.put(0x55);                                    // 18 push rbp
    c.seq({0x48, 0x89, 0xE5});                     // 19 mov rbp,rsp
    c.seq({0xC6, 0x45, 0x08, 0x00});               // 22 mov [rbp+8],0 (own slot)
    c.put(0xC9);                                    // 26 leave
    c.put(0xC3);                                    // 27 ret (fault)
    c.rel8(j0, l_bpath);
    c.rel32(ca, callee);
    c.rel32(cb, callee);

    Report r = analyze_code(c);
    TASK_CHECK(r.states >= 10);  // both call contexts at PC 18 were explored
    return expect_corrupt(r, Reason::ReturnBytes, 27, 2, -8,
                          {0, 2, 18, 19, 22, 26, 27});
}

// Straight-line version of call site B: same callee code, but the call slot is
// at -16 and the report must attribute the corruption to call_pc=4.
static int aliases_shared_pc_different_stack_state(void) {
    Code c;
    c.seq({0x48, 0x83, 0xEC, 0x08});               // 0  sub rsp,8 -> Stack(-8)
    std::size_t cb = c.call32();                    // 4  call -> callee (10)
    c.put(0xC3);                                    // 9  root ret
    std::size_t callee = c.size();                  // 10
    c.put(0x55);                                    // 10 push rbp
    c.seq({0x48, 0x89, 0xE5});                     // 11 mov rbp,rsp
    c.seq({0xC6, 0x45, 0x08, 0x00});               // 14 mov [rbp+8],0
    c.put(0xC9);                                    // 18 leave
    c.put(0xC3);                                    // 19 ret (fault)
    c.rel32(cb, callee);

    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 19, 4, -16,
                          {0, 4, 10, 11, 14, 18, 19});
}

// PUSH of a known Stack alias creates a coherent group; POP restores it; the
// restored pointer then writes the root slot.  Exercises the PUSH/POP alias
// rules (not only MOV load/store).
static int aliases_push_pop_coherent_roundtrip(void) {
    Code c;
    c.seq({0x48, 0x8D, 0x44, 0x24, 0x00});  // 0  lea rax,[rsp+0] = Stack(0)
    c.put(0x50);                             // 5  push rax: group at [-8,0)
    c.put(0x5B);                             // 6  pop rbx: exact restore
    c.seq({0xC6, 0x03, 0x00});              // 7  mov [rbx],0 -> root byte 0
    c.put(0xC3);                             // 10 root ret (fault)
    TASK_CHECK(c.size() == 11);
    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 10, 11, 0,
                          {0, 5, 6, 7, 10});
}

// ---------------------------------------------------------------------------
// returns group: RET/CALL/frame-slot mechanics and reporting
// ---------------------------------------------------------------------------

static int returns_root_ret_safe(void) {
    Code c;
    c.put(0xC3);
    return expect_safe(analyze_code(c), 1);
}

// The exact six-byte demonstration also used by examples/return_slots.cpp and
// task_support/demo_check.sh.
static int returns_demo_six_bytes(void) {
    Code c;
    c.seq({0xC6, 0x44, 0x24, 0x07, 0x00});  // 0 mov byte [rsp+7],0 (root slot byte 7)
    c.put(0xC3);                             // 5 ret
    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 5, 6, 0, {0, 5});
}

// The required fully written-out path: the callee uses its frame pointer to
// write the caller's ROOT return slot, returns intact, and only then the root
// RET observes the dirty byte.  Every instruction start of the witness is
// pinned here, not merely compared against a second analysis.
static int returns_ancestor_delayed_exposure_full_path(void) {
    Code c;
    c.seq({0xE8, 0x01, 0x00, 0x00, 0x00});  // 0  call 6 (site 0, slot [-8,0))
    c.put(0xC3);                             // 5  root continuation / root RET
    c.put(0x55);                             // 6  push rbp        rsp=-16
    c.seq({0x48, 0x89, 0xE5});              // 7  mov rbp,rsp    rbp=Stack(-16)
    c.seq({0xC6, 0x45, 0x10, 0x00});        // 10 mov [rbp+16],0 addr=0 (root byte0)
    c.put(0xC9);                             // 14 leave
    c.put(0xC3);                             // 15 callee RET (its own slot clean)
    TASK_CHECK(c.size() == 16);

    Report r = analyze_code(c);
    TASK_CHECK(r.status == Status::Corrupt);
    TASK_CHECK(r.reason == Reason::ReturnBytes);
    TASK_CHECK(r.fault_pc == 5);             // the consuming root RET
    TASK_CHECK(r.call_pc == 16);             // root synthetic call_pc == code length
    TASK_CHECK(r.slot_offset == 0);
    TASK_CHECK(witness_equals(r, {0, 6, 7, 10, 14, 15, 5}));
    TASK_CHECK(r.states == 7);

    // The same input must re-analyze to the identical report and must not have
    // mutated the input bytes.
    std::vector<std::uint8_t> before = c.b;
    Report r2 = analyze(c.b.data(), c.b.size(), 0);
    TASK_CHECK(c.b == before);
    TASK_CHECK(r2.status == r.status);
    TASK_CHECK(r2.reason == r.reason);
    TASK_CHECK(r2.fault_pc == r.fault_pc);
    TASK_CHECK(r2.call_pc == r.call_pc);
    TASK_CHECK(r2.slot_offset == r.slot_offset);
    TASK_CHECK(witness_equals(r2, {0, 6, 7, 10, 14, 15, 5}));
    return 0;
}

static int returns_clean_nested_call_frame(void) {
    Code c;
    c.seq({0xE8, 0x05, 0x00, 0x00, 0x00});  // 0 call 10
    c.put(0xC3);                             // 5 root ret
    c.seq({0x90, 0x90, 0x90, 0x90});        // 6..9 padding
    c.put(0xC3);                             // 10 callee ret
    TASK_CHECK(c.size() == 11);
    return expect_safe(analyze_code(c), 3);
}

static int returns_stack_pivot_before_ret(void) {
    Code c;
    c.put(0x58);  // 0 pop rax: RSP 0 -> 8 (reads root slot, does not consume it)
    c.put(0xC3);  // 1 ret: RSP=8 != top slot offset 0
    return expect_corrupt(analyze_code(c), Reason::StackPivot, 1, 2, 0, {0, 1});
}

static int returns_overlapping_call_pivot(void) {
    Code c;
    c.put(0x58);                             // 0 pop rax: RSP -> 8
    c.seq({0xE8, 0x00, 0x00, 0x00, 0x00});  // 1 call rel0 -> 6; new slot [0,8)
    c.put(0xC3);                             // 6 (never reached: overlap fault)
    TASK_CHECK(c.size() == 7);
    // The CALL's fresh slot overlaps the active root slot [0,8): StackPivot at
    // the CALL; the affected older slot is the root slot (call_pc=length=7).
    return expect_corrupt(analyze_code(c), Reason::StackPivot, 1, 7, 0, {0, 1});
}

static int returns_ret_imm16_zero_adjust_clean(void) {
    Code c;
    std::size_t call = c.call32();   // 0 call -> callee at 6
    c.put(0xC3);                     // 5 root ret
    std::size_t callee = c.size();   // 6
    c.seq({0xC2, 0x00, 0x00});      // 6 ret imm16=0
    c.rel32(call, callee);
    return expect_safe(analyze_code(c), 3);
}

static int returns_ret_imm16_adjust_out_of_range(void) {
    Code c;
    c.seq({0xC2, 0xFF, 0xFF});  // ret 0xffff: RSP after pop ~65543, outside [-256,8]
    return expect_incomplete(analyze_code(c), Reason::OutOfRange, {0});
}

static int returns_depth_limit(void) {
    // Root CALL -> f0; each f_i is CALL f_{i+1}; RET.  With max_depth=2 the
    // call at PC 12 would create the third sub-call and is refused.
    Code c;
    std::size_t root_call = c.call32();   // 0
    c.put(0xC3);                         // 5 root ret
    std::size_t f0 = c.size();           // 6
    std::vector<std::size_t> calls;
    for (int i = 0; i < 4; ++i) {
        calls.push_back(c.call32());
        c.put(0xC3);
    }
    c.rel32(root_call, f0);
    for (std::size_t i = 0; i < calls.size(); ++i)
        c.rel32(calls[i], calls[i] + 5);  // next call opcode = rel field + 5
    Options opt;
    opt.max_states = 10000;
    opt.max_depth = 2;
    Report r = analyze_code(c, 0, opt);
    int rc = expect_incomplete(r, Reason::Limit, {0, 6, 12});
    if (rc) return rc;

    // Default depth (8): the root CALL plus loop indices 0..6 create the eight
    // allowed sub-call layers (PCs 0,6,...,42).  Loop index 7 at PC 48 would
    // create the ninth and is refused with Limit.
    Code d;
    std::size_t rc0 = d.call32();
    d.put(0xC3);
    std::size_t df0 = d.size();
    std::vector<std::size_t> dcalls;
    for (int i = 0; i < 10; ++i) {
        dcalls.push_back(d.call32());
        d.put(0xC3);
    }
    d.rel32(rc0, df0);
    for (std::size_t i = 0; i < dcalls.size(); ++i)
        d.rel32(dcalls[i], dcalls[i] + 5);
    Report r2 = analyze_code(d);
    TASK_CHECK(r2.status == Status::Incomplete);
    TASK_CHECK(r2.reason == Reason::Limit);
    TASK_CHECK(witness_equals(r2, {0, 6, 12, 18, 24, 30, 36, 42, 48}));
    return 0;
}

// A 66-prefixed 16-bit immediate store is the allowed 16-bit MOV form and
// still marks the two touched root-slot bytes dirty.
static int returns_16bit_store_marks_dirty(void) {
    Code c;
    c.seq({0x66, 0xC7, 0x44, 0x24, 0x00, 0x00, 0x00});  // 0 mov word [rsp],0
    c.put(0xC3);                                          // 7 ret
    TASK_CHECK(c.size() == 8);
    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 7, 8, 0, {0, 7});
}

// At a RET, StackPivot is reported before ReturnBytes even when the top slot
// is also dirty (the POP moved RSP away from the slot offset).
static int returns_pivot_precedence_over_dirty(void) {
    Code c;
    c.seq({0xC6, 0x44, 0x24, 0x07, 0x00});  // 0 store root byte 7 (dirty)
    c.put(0x58);                             // 5 pop rax: RSP 0 -> 8
    c.put(0xC3);                             // 6 ret: RSP != slot offset 0
    TASK_CHECK(c.size() == 7);
    return expect_corrupt(analyze_code(c), Reason::StackPivot, 6, 7, 0, {0, 5, 6});
}

// ---------------------------------------------------------------------------
// search group: ordering, cycles, decoding limits, budget and validation
// ---------------------------------------------------------------------------

// Equal-length diamond: both arms dirty the root slot; the lex-smaller offset
// vector ([0,2,3,8,18] vs [0,10,15,16,18]) must win.
static int search_diamond_lex_order(void) {
    Code c;
    std::size_t j0 = c.jcc8(0x70);               // 0  jcc -> L_B (10)
    c.put(0x90);                                 // 2  arm A nop
    c.seq({0xC6, 0x44, 0x24, 0x00, 0x00});      // 3  arm A store byte 0
    std::size_t ja = c.jmp8();                   // 8  jmp L_RET (18)
    std::size_t l_b = c.size();                  // 10
    c.seq({0xC6, 0x44, 0x24, 0x01, 0x00});      // 10 arm B store byte 1
    c.put(0x90);                                 // 15 arm B nop
    std::size_t jb = c.jmp8();                   // 16 jmp L_RET (18)
    std::size_t l_ret = c.size();                // 18
    c.put(0xC3);                                 // 18 shared root RET
    c.rel8(j0, l_b);
    c.rel8(ja, l_ret);
    c.rel8(jb, l_ret);
    TASK_CHECK(l_b == 10 && l_ret == 18);
    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 18, 19, 0,
                          {0, 2, 3, 8, 18});
}

static int search_loop_same_state_dedup(void) {
    Code c;
    c.seq({0xEB, 0xFE});  // 0 jmp -2 -> 0: revisits the identical root state
    return expect_safe(analyze_code(c), 1);
}

static int search_loop_with_clean_exit(void) {
    Code c;
    c.seq({0x75, 0x03});  // 0 jcc -> 5 (root ret)
    c.seq({0xEB, 0xFC});  // 2 jmp -4 -> 0 (cycle, same complete state)
    c.put(0x90);          // 4
    c.put(0xC3);          // 5 root ret
    return expect_safe(analyze_code(c), 3);
}

static int search_truncated_instruction(void) {
    Code c;
    c.seq({0xC6, 0x44, 0x24, 0x07});  // store needs 5 bytes, only 4 present
    return expect_incomplete(analyze_code(c), Reason::Decode, {0});
}

static int search_unsupported_opcode(void) {
    Code c;
    c.seq({0x0F, 0x0B});  // ud2: decodes with HDE but is outside the subset
    return expect_incomplete(analyze_code(c), Reason::Unsupported, {0});
}

static int search_unknown_base_address(void) {
    Code c;
    c.seq({0x48, 0x8B, 0x00});  // mov rax,[rax]; RAX is Unknown
    return expect_incomplete(analyze_code(c), Reason::Unsupported, {0});
}

static int search_stack_access_out_of_range(void) {
    Code c;
    c.seq({0x48, 0x83, 0xC4, 0x7F});             // 0 add rsp,127 -> Stack(127)
    c.seq({0xC6, 0x44, 0x24, 0x00, 0x00});      // 4 mov byte [rsp],0 -> outside
    return expect_incomplete(analyze_code(c), Reason::OutOfRange, {0, 4});
}

// One branch decodes a five-byte span at PC 2; the other jumps to PC 6, which
// is the last byte of that span (an interior target).  The Safe-looking branch
// must not mask the late decode conflict.
static int search_interior_target_conflict(void) {
    Code c;
    std::size_t j0 = c.jcc8(0x70);                        // 0 jcc -> 6
    c.seq({0xC6, 0x44, 0x24, 0xF0, 0x00});               // 2 store [rsp-16],0
    c.put(0xC3);                                          // 7 root ret
    c.rel8(j0, 6);
    return expect_incomplete(analyze_code(c), Reason::Decode, {0, 6});
}

// A loop whose RSP alias grows each iteration produces distinct complete
// states; the state budget must stop the search with Incomplete/Limit and
// report exactly the processed-state cap.
static int search_state_budget(void) {
    Code c;
    c.seq({0x48, 0x83, 0xC4, 0x01});  // 0 add rsp,1
    std::size_t j = c.jmp8();         // 4 jmp -> 0
    c.rel8(j, 0);
    Options opt;
    opt.max_states = 5;
    opt.max_depth = 8;
    Report r = analyze_code(c, 0, opt);
    TASK_CHECK(r.status == Status::Incomplete);
    TASK_CHECK(r.reason == Reason::Limit);
    TASK_CHECK(r.states == 5);
    TASK_CHECK(!r.witness.empty());
    return 0;
}

// Entry is an in-range offset; bytes before it are never decoded or scanned.
static int search_entry_offset_skips_unreachable(void) {
    Code c;
    c.seq({0x0F, 0x0B, 0xC3});  // 0 ud2 (unreachable), 2 root ret
    return expect_safe(analyze_code(c, 2), 1);
}

static int search_invalid_arguments(void) {
    Report r;
    r = analyze(nullptr, 0, 0);
    TASK_CHECK(r.status == Status::Invalid);
    TASK_CHECK(r.reason == Reason::None);
    TASK_CHECK(r.states == 0);
    TASK_CHECK(r.witness.empty());

    r = analyze(nullptr, 4, 0);
    TASK_CHECK(r.status == Status::Invalid);
    TASK_CHECK(r.states == 0);
    TASK_CHECK(r.witness.empty());

    std::vector<std::uint8_t> empty;
    r = analyze(empty.data(), 0, 0);
    TASK_CHECK(r.status == Status::Invalid);
    TASK_CHECK(r.states == 0);

    std::vector<std::uint8_t> too_long(4097, 0x90);
    r = analyze(too_long.data(), too_long.size(), 0);
    TASK_CHECK(r.status == Status::Invalid);
    TASK_CHECK(r.states == 0);

    Code one;
    one.put(0xC3);
    r = analyze(one.b.data(), one.b.size(), 1);  // entry == length
    TASK_CHECK(r.status == Status::Invalid);

    Options bad_states;
    bad_states.max_states = 0;
    r = analyze(one.b.data(), one.b.size(), 0, bad_states);
    TASK_CHECK(r.status == Status::Invalid);
    bad_states.max_states = 1000001;
    r = analyze(one.b.data(), one.b.size(), 0, bad_states);
    TASK_CHECK(r.status == Status::Invalid);

    Options bad_depth;
    bad_depth.max_depth = 0;
    r = analyze(one.b.data(), one.b.size(), 0, bad_depth);
    TASK_CHECK(r.status == Status::Invalid);
    bad_depth.max_depth = 9;
    r = analyze(one.b.data(), one.b.size(), 0, bad_depth);
    TASK_CHECK(r.status == Status::Invalid);

    // Boundary options are accepted and the root RET is Safe.
    Options edge;
    edge.max_states = 1;
    edge.max_depth = 1;
    r = analyze(one.b.data(), one.b.size(), 0, edge);
    TASK_CHECK(r.status == Status::Safe);
    return 0;
}

static int search_repeated_analysis_is_stateless(void) {
    Code c;
    c.seq({0xC6, 0x44, 0x24, 0x07, 0x00, 0xC3});
    std::vector<std::uint8_t> snapshot = c.b;
    Report a = analyze(c.b.data(), c.b.size(), 0);
    Report b = analyze(c.b.data(), c.b.size(), 0);
    TASK_CHECK(c.b == snapshot);  // input untouched
    TASK_CHECK(a.status == b.status);
    TASK_CHECK(a.reason == b.reason);
    TASK_CHECK(a.fault_pc == b.fault_pc);
    TASK_CHECK(a.call_pc == b.call_pc);
    TASK_CHECK(a.slot_offset == b.slot_offset);
    TASK_CHECK(a.witness == b.witness);
    TASK_CHECK(a.states == b.states);

    Code root;
    root.put(0xC3);
    Report s = analyze(root.b.data(), root.b.size(), 0);
    TASK_CHECK(s.status == Status::Safe);  // no leftover state from the corrupt run
    return 0;
}

// A loop that repeatedly builds the same coherent store identity pattern must
// converge after canonical renaming of live group ids (no absolute counter).
static int search_loop_coherent_store_canonical_dedup(void) {
    Code c;
    c.seq({0x48, 0x8D, 0x04, 0x24});        // 0  lea rax,[rsp] = Stack(0) (4 bytes)
    c.seq({0x48, 0x89, 0x44, 0x24, 0xF0});  // 4  mov [rsp-16],rax (coherent)
    c.seq({0x48, 0x8B, 0x44, 0x24, 0xF0});  // 9  mov rax,[rsp-16] (restore)
    std::size_t j = c.jmp8();                // 14 jmp -> 0
    c.rel8(j, 0);
    TASK_CHECK(c.size() == 16);
    return expect_safe(analyze_code(c), 6);
}

// One branch proves a short corruption while the other branch ends unresolved
// (ud2).  The proven shortest corruption is reported even though an incomplete
// endpoint was also reachable.
static int search_corruption_precedence_over_incomplete(void) {
    Code c;
    std::size_t j0 = c.jcc8(0x70);               // 0 jcc -> ud2 arm at 8
    c.seq({0xC6, 0x44, 0x24, 0x00, 0x00});      // 2 arm A: dirty root byte 0
    c.put(0xC3);                                 // 7 arm A root RET (fault)
    std::size_t l_b = c.size();                  // 8
    c.seq({0x0F, 0x0B});                         // 8 ud2 (Unsupported)
    c.rel8(j0, l_b);
    TASK_CHECK(l_b == 8 && c.size() == 10);
    return expect_corrupt(analyze_code(c), Reason::ReturnBytes, 7, 10, 0,
                          {0, 2, 7});
}

}  // namespace

const struct task_case task_cases[] = {
    {"aliases", "roundtrip_restores_pointer", aliases_roundtrip_restores_pointer},
    {"aliases", "single_byte_clobber_coherence", aliases_single_byte_clobber_destroys_coherence},
    {"aliases", "saved_pointer_ancestor_slot", aliases_saved_pointer_writes_ancestor_slot},
    {"aliases", "rex_extended_registers", aliases_rex_extended_registers},
    {"aliases", "same_callee_two_call_sites", aliases_same_callee_two_call_sites},
    {"aliases", "shared_pc_different_stack_state", aliases_shared_pc_different_stack_state},
    {"aliases", "push_pop_coherent_roundtrip", aliases_push_pop_coherent_roundtrip},

    {"returns", "root_ret_safe", returns_root_ret_safe},
    {"returns", "demo_six_bytes", returns_demo_six_bytes},
    {"returns", "ancestor_delayed_exposure_full_path", returns_ancestor_delayed_exposure_full_path},
    {"returns", "clean_nested_call_frame", returns_clean_nested_call_frame},
    {"returns", "stack_pivot_before_ret", returns_stack_pivot_before_ret},
    {"returns", "overlapping_call_pivot", returns_overlapping_call_pivot},
    {"returns", "ret_imm16_zero_adjust_clean", returns_ret_imm16_zero_adjust_clean},
    {"returns", "ret_imm16_adjust_out_of_range", returns_ret_imm16_adjust_out_of_range},
    {"returns", "depth_limit", returns_depth_limit},
    {"returns", "store16_marks_dirty", returns_16bit_store_marks_dirty},
    {"returns", "pivot_precedence_over_dirty", returns_pivot_precedence_over_dirty},

    {"search", "diamond_lex_order", search_diamond_lex_order},
    {"search", "loop_same_state_dedup", search_loop_same_state_dedup},
    {"search", "loop_with_clean_exit", search_loop_with_clean_exit},
    {"search", "truncated_instruction", search_truncated_instruction},
    {"search", "unsupported_opcode", search_unsupported_opcode},
    {"search", "unknown_base_address", search_unknown_base_address},
    {"search", "stack_access_out_of_range", search_stack_access_out_of_range},
    {"search", "interior_target_conflict", search_interior_target_conflict},
    {"search", "state_budget", search_state_budget},
    {"search", "entry_offset_skips_unreachable", search_entry_offset_skips_unreachable},
    {"search", "invalid_arguments", search_invalid_arguments},
    {"search", "repeated_analysis_stateless", search_repeated_analysis_is_stateless},
    {"search", "loop_coherent_store_canonical_dedup", search_loop_coherent_store_canonical_dedup},
    {"search", "corruption_precedence_over_incomplete", search_corruption_precedence_over_incomplete},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

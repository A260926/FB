/*
    tests/bank_cfg_cases.cpp

    Registration table for task_support/driver.c. Five groups are required by
    task_support/run.sh: decode, banks, returns, fixedpoint, incomplete.

    The hand-built images below exercise every scenario from the task brief:
      * all 256 opcodes: structured vs legacy length/text agreement, short
        buffer rejection;
      * subroutine switching banks and returning to the same logical address
        mapped by the new bank (constants must not cross banks);
      * a two-bank sample cross-checked instruction-by-instruction against
        the original chips m6502_tick execution;
      * known/unknown bank-register writes and the 1/2/4/8/16 bank mask;
      * zero-page indirect JMP with NMOS page-wrap (and unresolved pointers);
      * instructions straddling the $BFFF/$C000 mapping boundary;
      * normal callee writing ordinary RAM and paired RTS return;
      * callee explicitly writing the hardware stack page -> stop at write;
      * recursion depth limit and unknown reads forcing both branches;
      * branch join + back edge forcing old nodes to be re-merged;
      * stable sorted output/paths and the max_positions incomplete limit.
*/

#include "task_support/check.h"

#include "analysis/bank_cfg.h"
#include "util/m6502dasm.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

/* The original CPU is only used by the independent cross-check case. */
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#define CHIPS_IMPL
#include "chips/m6502.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

using namespace bankcfg;

/*--------------------------------------------------------------------------*/
/* image builders                                                            */
/*--------------------------------------------------------------------------*/

struct Img {
    MemoryImage image;
    explicit Img(int bank_count = 1) {
        image.fixed.assign(kFixedRomSize, 0);
        image.banks.assign(static_cast<std::size_t>(bank_count),
                           std::vector<uint8_t>(kBankSize, 0));
    }
    void fixed_at(uint16_t logical, std::initializer_list<uint8_t> bytes) {
        std::size_t off = static_cast<std::size_t>(logical - kFixedRomBase);
        std::size_t i = 0;
        for (uint8_t b : bytes) image.fixed[off + (i++)] = b;
    }
    void bank_at(int bank, uint16_t logical,
                 std::initializer_list<uint8_t> bytes) {
        std::size_t off = static_cast<std::size_t>(logical - kBankWindowBase);
        std::size_t i = 0;
        for (uint8_t b : bytes) {
            image.banks[static_cast<std::size_t>(bank)][off + (i++)] = b;
        }
    }
};

InitialZp zp_with(std::initializer_list<std::pair<uint8_t, uint8_t>> known) {
    InitialZp zp;
    for (const auto& kv : known) {
        zp.known[kv.first] = 1;
        zp.values[kv.first] = kv.second;
    }
    return zp;
}

AnalyzeResult run_analyze(const MemoryImage& image,
                          uint16_t entry = kFixedRomBase,
                          int initial_bank = 0,
                          int depth = 8,
                          std::size_t max_positions = 200000,
                          const InitialZp& zp = InitialZp{}) {
    Options options;
    options.entry = entry;
    options.initial_bank = static_cast<uint8_t>(initial_bank);
    options.max_return_depth = depth;
    options.max_positions = max_positions;
    options.zp = zp;
    return analyzeBankCfg(image, options);
}

const Node* node_at(const AnalyzeResult& r, int bank, uint16_t pc,
                    std::vector<uint16_t> stack = {}) {
    return r.findNode(bank, pc, stack);
}

const Edge* edge_from(const AnalyzeResult& r, int node_id, EdgeKind kind) {
    for (const Edge& e : r.edges) {
        if (e.from == node_id && e.kind == kind) return &e;
    }
    return nullptr;
}

int count_edges(const AnalyzeResult& r, EdgeKind kind) {
    int n = 0;
    for (const Edge& e : r.edges) if (e.kind == kind) ++n;
    return n;
}

const Issue* issue_of(const AnalyzeResult& r, IssueKind kind,
                      int bank = -99, int pc = -1) {
    for (const Issue& i : r.issues) {
        if (i.kind != kind) continue;
        if (bank != -99 && i.bank != bank) continue;
        if (pc != -1 && i.pc != static_cast<uint16_t>(pc)) continue;
        return &i;
    }
    return nullptr;
}

bool key_less(const Node& a, const Node& b) {
    if (a.bank != b.bank) return a.bank < b.bank;
    if (a.pc != b.pc) return a.pc < b.pc;
    return a.return_stack < b.return_stack;
}

/* Scenario A shared by the bank graph case and the CPU cross-check:
   root ROM calls bank0 dispatcher; the bank0 sub switches to bank 1 and
   returns to the same logical address $8003, whose bank1 bytes are the
   actually executed code. */
void build_switch_return_image(Img& im) {
    /* reset vector for the real CPU run (analyzer uses the explicit entry) */
    im.fixed_at(0xFFFC, {0x00});
    im.fixed_at(0xFFFD, {0xC0});
    /* $C000: JSR $8000 ; $C003: BRK */
    im.fixed_at(0xC000, {0x20, 0x00, 0x80});
    im.fixed_at(0xC003, {0x00});
    /* bank0 dispatcher at $8000: JSR $8010; return site $8003 has bank0
       code that must never execute on the switched return path. */
    im.bank_at(0, 0x8000, {0x20, 0x10, 0x80});
    im.bank_at(0, 0x8003, {0xA9, 0x0A, 0x85, 0x20, 0x60});
    /* bank0 sub half at $8010: LDA #$01; STA $5FF0 (switch to bank 1).
       The next instruction at $8015 is fetched under the NEW mapping, so
       the post-switch half (LDA #$55; RTS) is provided by bank1. */
    im.bank_at(0, 0x8010, {0xA9, 0x01, 0x8D, 0xF0, 0x5F});
    im.bank_at(1, 0x8015, {0xA9, 0x55, 0x60});
    /* bank1 mapping of the same logical return site $8003. */
    im.bank_at(1, 0x8003, {0xA9, 0x77, 0x85, 0x20, 0x60});
}

/*--------------------------------------------------------------------------*/
/* structured disassembler helpers                                           */
/*--------------------------------------------------------------------------*/

struct ByteReader {
    const uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
};

int buffered_fetch(void* user_data, uint8_t* out) {
    ByteReader* r = static_cast<ByteReader*>(user_data);
    if (r->pos >= r->size) return 1;
    *out = r->data[r->pos++];
    return 0;
}

/* The legacy text entry passes one user_data to both callbacks, so the
   streaming reader and the text sink share a single context. */
struct TextDasmCtx {
    const uint8_t* data = nullptr;
    std::size_t pos = 0;
    std::string text;
};

uint8_t text_ctx_input(void* user_data) {
    TextDasmCtx* ctx = static_cast<TextDasmCtx*>(user_data);
    return ctx->data[ctx->pos++];
}

void text_ctx_output(char c, void* user_data) {
    static_cast<TextDasmCtx*>(user_data)->text.push_back(c);
}

m6502dasm_status_t decode_bytes(const std::vector<uint8_t>& bytes,
                                uint16_t pc,
                                m6502dasm_insn_t& ins) {
    ByteReader r{bytes.data(), bytes.size(), 0};
    return m6502dasm_decode(pc, buffered_fetch, &r, &ins);
}

std::string text_bytes(const std::vector<uint8_t>& bytes, uint16_t pc) {
    TextDasmCtx ctx;
    ctx.data = bytes.data();
    m6502dasm_op(pc, text_ctx_input, text_ctx_output, &ctx);
    return ctx.text;
}

/*--------------------------------------------------------------------------*/
/* group decode                                                              */
/*--------------------------------------------------------------------------*/

int t_decode_all_256(void) {
    for (unsigned op = 0; op < 256; ++op) {
        uint8_t raw[3] = {static_cast<uint8_t>(op), 0x11, 0x22};

        ByteReader br{raw, sizeof(raw), 0};
        m6502dasm_insn_t ins;
        m6502dasm_status_t st =
            m6502dasm_decode(0x8000, buffered_fetch, &br, &ins);
        TASK_CHECK(st == M6502_DASM_OK);
        TASK_CHECK(ins.opcode == static_cast<uint8_t>(op));
        TASK_CHECK(ins.length >= 1 && ins.length <= 3);
        for (unsigned i = 0; i < ins.length; ++i) {
            TASK_CHECK(ins.bytes[i] == raw[i]);
        }

        TextDasmCtx tctx;
        tctx.data = raw;
        uint16_t end =
            m6502dasm_op(0x8000, text_ctx_input, text_ctx_output, &tctx);
        TASK_CHECK(static_cast<unsigned>(end - 0x8000) == ins.length);
        TASK_CHECK(!tctx.text.empty());
        TASK_CHECK(ins.name != nullptr);
        /* The text entry starts with the shared resolved mnemonic. */
        TASK_CHECK(tctx.text.compare(0, std::strlen(ins.name), ins.name) == 0);
    }

    /* Representative exact structured fields and text results. */
    m6502dasm_insn_t ins;
    TASK_CHECK(decode_bytes({0xA9, 0x2A}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 2 && ins.mode == M6502_DASM_MODE_IMM &&
               ins.operand == 0x2A && ins.indirect == 0);
    TASK_CHECK(text_bytes({0xA9, 0x2A}, 0x8000) == "LDA #$2A");

    TASK_CHECK(decode_bytes({0x4C, 0x07, 0x80}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 3 && ins.mode == M6502_DASM_MODE_JMP &&
               ins.operand == 0x8007 && ins.indirect == 0);
    TASK_CHECK(text_bytes({0x4C, 0x07, 0x80}, 0x8000) == "JMP $8007");

    TASK_CHECK(decode_bytes({0x6C, 0x00, 0x02}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.mode == M6502_DASM_MODE_JMP && ins.indirect == 1 &&
               ins.operand == 0x0200);
    TASK_CHECK(text_bytes({0x6C, 0x00, 0x02}, 0x8000) == "JMP ($0200)");

    TASK_CHECK(decode_bytes({0x20, 0x00, 0x80}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.mode == M6502_DASM_MODE_JSR && ins.operand == 0x8000);

    TASK_CHECK(decode_bytes({0x8D, 0x00, 0x02}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.mode == M6502_DASM_MODE_ABS && ins.operand == 0x0200);

    TASK_CHECK(decode_bytes({0xA5, 0x10}, 0x8000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.mode == M6502_DASM_MODE_ZP && ins.operand == 0x10);

    /* Branch target is the resolved address (start + 2 + signed rel). */
    TASK_CHECK(decode_bytes({0xD0, 0x05}, 0xC003, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.mode == M6502_DASM_MODE_BRA && ins.length == 2 &&
               ins.rel == 5 && ins.operand == 0xC00A);
    TASK_CHECK(text_bytes({0xD0, 0x05}, 0xC003) == "BNE $C00A");

    /* Negative relative offset with 16-bit wrap. */
    TASK_CHECK(decode_bytes({0xD0, 0xFD}, 0x8101, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.rel == static_cast<int8_t>(0xFD));
    TASK_CHECK(ins.operand == 0x8100);
    return 0;
}

int t_decode_short_buffers(void) {
    m6502dasm_insn_t ins;
    TASK_CHECK(decode_bytes({}, 0xC000, ins) == M6502_DASM_TRUNCATED);
    TASK_CHECK(decode_bytes({0xAD}, 0xC000, ins) == M6502_DASM_TRUNCATED);
    TASK_CHECK(decode_bytes({0xAD, 0x00}, 0xC000, ins) == M6502_DASM_TRUNCATED);
    TASK_CHECK(decode_bytes({0xAD, 0x00, 0xC0}, 0xC000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 3 && ins.operand == 0xC000);

    TASK_CHECK(decode_bytes({0xA9}, 0xC000, ins) == M6502_DASM_TRUNCATED);
    TASK_CHECK(decode_bytes({0xA9, 0x2A}, 0xC000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 2);

    /* 1-byte implied opcode needs only the opcode. */
    TASK_CHECK(decode_bytes({0x00}, 0xC000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 1 && ins.opcode == 0x00);
    TASK_CHECK(decode_bytes({0xEA}, 0xC000, ins) == M6502_DASM_OK);
    TASK_CHECK(ins.length == 1);

    /* Bad arguments fail explicitly instead of dereferencing null. */
    ByteReader r{nullptr, 0, 0};
    TASK_CHECK(m6502dasm_decode(0, nullptr, &r, &ins) == M6502_DASM_BADARG);
    TASK_CHECK(m6502dasm_decode(0, buffered_fetch, &r, nullptr) ==
               M6502_DASM_BADARG);

    /* The legacy text entry still works on its own streaming callback. */
    TASK_CHECK(text_bytes({0xEA}, 0xC000) == "NOP");
    TASK_CHECK(text_bytes({0x00}, 0xC000) == "BRK");
    return 0;
}

int t_decode_cross_boundary(void) {
    /* 3-byte instruction at $BFFD: opcode+lo in bank0, hi at $BFFF (last
       bank byte), so the operand address is assembled across the mapping
       boundary and the following PC is $C000 in the fixed ROM. */
    {
        Img im(1);
        im.fixed_at(0xC010, {0x4C, 0xFD, 0xBF}); /* entry: JMP $BFFD */
        im.fixed_at(0xC000, {0x00});              /* BRK at successor $C000 */
        im.bank_at(0, 0xBFFD, {0xAD, 0x00, 0xC0}); /* LDA $C000 */

        AnalyzeResult r = run_analyze(im.image, 0xC010);
        TASK_CHECK(r.complete);
        const Node* b = node_at(r, 0, 0xBFFD);
        TASK_CHECK(b != nullptr);
        TASK_CHECK(b->length == 3);
        TASK_CHECK(b->mode == M6502_DASM_MODE_ABS);
        TASK_CHECK(b->encoding.size() == 3);
        TASK_CHECK(!b->encoding[0].in_fixed);
        TASK_CHECK(b->encoding[0].bank_index == 0);
        TASK_CHECK(b->encoding[0].file_offset == 0x3FFD);
        TASK_CHECK(b->encoding[0].byte == 0xAD);
        TASK_CHECK(b->encoding[1].file_offset == 0x3FFE);
        TASK_CHECK(b->encoding[1].byte == 0x00);
        TASK_CHECK(!b->encoding[2].in_fixed);
        TASK_CHECK(b->encoding[2].file_offset == 0x3FFF);
        TASK_CHECK(b->encoding[2].byte == 0xC0);
        const Edge* e = edge_from(r, b->id, EdgeKind::Sequential);
        TASK_CHECK(e != nullptr);
        TASK_CHECK(r.nodes[static_cast<std::size_t>(e->to)].pc == 0xC000);
        const Node* brk = node_at(r, 0, 0xC000);
        TASK_CHECK(brk != nullptr && brk->mnemonic == "BRK");
    }

    /* 2-byte instruction whose opcode is the last bank byte at $BFFF and
       whose immediate operand is the first fixed-ROM byte at $C000. */
    {
        Img im(1);
        im.fixed_at(0xC010, {0x4C, 0xFF, 0xBF}); /* entry: JMP $BFFF */
        im.fixed_at(0xC000, {0x2A});              /* straddling operand */
        im.fixed_at(0xC001, {0x00});              /* BRK at $C001 */
        im.bank_at(0, 0xBFFF, {0xA9});            /* LDA #imm opcode */

        AnalyzeResult r = run_analyze(im.image, 0xC010);
        TASK_CHECK(r.complete);
        const Node* b = node_at(r, 0, 0xBFFF);
        TASK_CHECK(b != nullptr);
        TASK_CHECK(b->length == 2 && b->mnemonic == "LDA");
        TASK_CHECK(!b->encoding[0].in_fixed);
        TASK_CHECK(b->encoding[0].bank_index == 0);
        TASK_CHECK(b->encoding[0].file_offset == 0x3FFF);
        TASK_CHECK(b->encoding[0].byte == 0xA9);
        TASK_CHECK(b->encoding[1].in_fixed);
        TASK_CHECK(b->encoding[1].file_offset == 0x00);
        TASK_CHECK(b->encoding[1].byte == 0x2A);
        const Node* brk = node_at(r, 0, 0xC001);
        TASK_CHECK(brk != nullptr && brk->mnemonic == "BRK");
    }
    return 0;
}

/*--------------------------------------------------------------------------*/
/* group banks                                                               */
/*--------------------------------------------------------------------------*/

int t_banks_return_other_code(void) {
    Img im(2);
    build_switch_return_image(im);
    AnalyzeResult r = run_analyze(im.image);

    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());
    TASK_CHECK(r.nodes.size() == 10);
    TASK_CHECK(r.edges.size() == 9);

    const Node* root = node_at(r, 0, 0xC000);
    const Node* disp = node_at(r, 0, 0x8000, {0xC003});
    const Node* sub = node_at(r, 0, 0x8010, {0xC003, 0x8003});
    const Node* sw = node_at(r, 0, 0x8012, {0xC003, 0x8003});
    const Node* after_sw = node_at(r, 1, 0x8015, {0xC003, 0x8003});
    const Node* rts_sub = node_at(r, 1, 0x8017, {0xC003, 0x8003});
    const Node* ret_site = node_at(r, 1, 0x8003, {0xC003});
    const Node* at_sta = node_at(r, 1, 0x8005, {0xC003});
    const Node* rts_ret = node_at(r, 1, 0x8007, {0xC003});
    const Node* root_brk = node_at(r, 1, 0xC003, {});
    TASK_CHECK(root && disp && sub && sw && after_sw && rts_sub &&
               ret_site && at_sta && rts_ret && root_brk);

    /* The same logical address $8003 in bank0 with this return context is
       a different position and must not be merged with the bank1 node. */
    TASK_CHECK(node_at(r, 0, 0x8003, {0xC003}) == nullptr);

    /* The returned bytes come from bank1's file offsets. */
    TASK_CHECK(ret_site->encoding.size() == 2);
    TASK_CHECK(ret_site->encoding[0].byte == 0xA9);
    TASK_CHECK(ret_site->encoding[1].byte == 0x77);
    TASK_CHECK(!ret_site->encoding[0].in_fixed);
    TASK_CHECK(ret_site->encoding[0].bank_index == 1);
    TASK_CHECK(ret_site->encoding[0].file_offset == 0x0003);
    TASK_CHECK(ret_site->encoding[1].file_offset == 0x0004);

    /* Bank1 constants propagate; bank0's $0A must not leak. */
    TASK_CHECK(at_sta->state.a.known);
    TASK_CHECK(at_sta->state.a.value == 0x77);
    TASK_CHECK(rts_ret->state.zp[0x20].known);
    TASK_CHECK(rts_ret->state.zp[0x20].value == 0x77);
    for (const Node& n : r.nodes) {
        TASK_CHECK(!(n.state.a.known && n.state.a.value == 0x0A));
    }
    TASK_CHECK(root_brk->mnemonic == "BRK");

    const Edge* e1 = edge_from(r, root->id, EdgeKind::Call);
    TASK_CHECK(e1 != nullptr);
    TASK_CHECK(e1->return_address == 0xC003);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(e1->to)].bank == 0);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(e1->to)].pc == 0x8000);

    const Edge* e2 = edge_from(r, disp->id, EdgeKind::Call);
    TASK_CHECK(e2 != nullptr);
    TASK_CHECK(e2->return_address == 0x8003);

    const Edge* esw = edge_from(r, sw->id, EdgeKind::BankSwitch);
    TASK_CHECK(esw != nullptr);
    TASK_CHECK(esw->old_bank == 0 && esw->new_bank == 1);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(esw->to)].bank == 1);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(esw->to)].pc == 0x8015);

    const Edge* er1 = edge_from(r, rts_sub->id, EdgeKind::Return);
    TASK_CHECK(er1 != nullptr);
    TASK_CHECK(er1->return_address == 0x8003);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(er1->to)].bank == 1);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(er1->to)].pc == 0x8003);

    const Edge* er2 = edge_from(r, rts_ret->id, EdgeKind::Return);
    TASK_CHECK(er2 != nullptr);
    TASK_CHECK(er2->return_address == 0xC003);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(er2->to)].pc == 0xC003);

    for (const Node& n : r.nodes) {
        if (n.id != r.root_id) TASK_CHECK(!n.path_edges.empty());
    }
    return 0;
}

/*--- real m6502_tick cross-check of the two-bank sample --------------------*/

struct CpuEvent {
    uint16_t addr;
    int bank;
    uint8_t opcode;
    std::vector<uint8_t> encoding;
};

static int run_cpu_crosscheck(const MemoryImage& image, int bank_count,
                              std::vector<CpuEvent>& events,
                              uint8_t& zp20, uint8_t& a_reg) {
    m6502_t cpu;
    m6502_desc_t desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.bcd_disabled = true;
    uint64_t pins = m6502_init(&cpu, &desc);

    std::array<uint8_t, 0x10000> ram{};
    int cur_bank = 0;

    auto read_bus = [&](uint16_t a) -> uint8_t {
        if (a >= kFixedRomBase) return image.fixed[a - kFixedRomBase];
        if (a >= kBankWindowBase) {
            return image.banks[static_cast<std::size_t>(cur_bank)]
                              [a - kBankWindowBase];
        }
        return ram[a];
    };
    auto write_bus = [&](uint16_t a, uint8_t d) {
        if (a == kBankRegisterAddr) {
            cur_bank = d & static_cast<uint8_t>(bank_count - 1);
        } else if (a < kBankWindowBase) {
            ram[a] = d;
        }
    };

    bool done = false;
    for (int tick = 0; tick < 6000 && !done; ++tick) {
        pins = m6502_tick(&cpu, pins);
        uint16_t addr = M6502_GET_ADDR(pins);
        if (pins & M6502_RW) {
            uint8_t data = read_bus(addr);
            if (pins & M6502_SYNC) {
                CpuEvent ev;
                ev.addr = addr;
                ev.bank = cur_bank;
                ev.opcode = data;
                for (int i = 0; i < 3; ++i) {
                    ev.encoding.push_back(read_bus(
                        static_cast<uint16_t>(addr + i)));
                }
                events.push_back(std::move(ev));
                if (addr == 0xC003 && data == 0x00) done = true;
            }
            M6502_SET_DATA(pins, data);
        } else {
            uint8_t data = M6502_GET_DATA(pins);
            write_bus(addr, data);
        }
    }

    zp20 = ram[0x20];
    a_reg = m6502_a(&cpu);
    return static_cast<int>(events.size());
}

int t_banks_cpu_tick_crosscheck(void) {
    Img im(2);
    build_switch_return_image(im);
    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());

    std::vector<CpuEvent> events;
    uint8_t zp20 = 0xFF;
    uint8_t a_reg = 0xFF;
    int nev = run_cpu_crosscheck(im.image, 2, events, zp20, a_reg);
    TASK_CHECK(nev == 10);
    TASK_CHECK(nev == static_cast<int>(r.nodes.size()));

    /* Recover the single execution-order chain from the root (this sample
       has no conditional branches, so each node has one outgoing edge). */
    std::vector<const Node*> chain;
    const Node* cur = &r.nodes[static_cast<std::size_t>(r.root_id)];
    chain.push_back(cur);
    for (;;) {
        const Edge* next = nullptr;
        for (const Edge& e : r.edges) {
            if (e.from == cur->id && (!next || e.id < next->id)) next = &e;
        }
        if (!next) break;
        cur = &r.nodes[static_cast<std::size_t>(next->to)];
        chain.push_back(cur);
    }
    TASK_CHECK(chain.size() == events.size());

    const int expected_banks[10] = {0, 0, 0, 0, 1, 1, 1, 1, 1, 1};
    const EdgeKind expected_kinds[9] = {
        EdgeKind::Call, EdgeKind::Call, EdgeKind::Sequential,
        EdgeKind::BankSwitch, EdgeKind::Sequential, EdgeKind::Return,
        EdgeKind::Sequential, EdgeKind::Sequential, EdgeKind::Return};

    std::vector<EdgeKind> chain_kinds;
    cur = &r.nodes[static_cast<std::size_t>(r.root_id)];
    for (std::size_t i = 0; i < events.size(); ++i) {
        const Node* n = chain[i];
        const CpuEvent& ev = events[i];
        TASK_CHECK(n->bank == ev.bank);
        TASK_CHECK(n->pc == ev.addr);
        TASK_CHECK(ev.bank == expected_banks[i]);
        TASK_CHECK(!n->encoding.empty());
        TASK_CHECK(n->encoding[0].byte == ev.opcode);
        TASK_CHECK(n->encoding[0].byte == n->opcode);
        for (std::size_t k = 0; k < n->encoding.size(); ++k) {
            TASK_CHECK(n->encoding[k].byte == ev.encoding[k]);
            uint16_t logical = static_cast<uint16_t>(n->pc + k);
            const ByteOrigin& o = n->encoding[k];
            if (logical >= kFixedRomBase) {
                TASK_CHECK(o.in_fixed);
                TASK_CHECK(o.file_offset == logical - kFixedRomBase);
                TASK_CHECK(o.byte == im.image.fixed[o.file_offset]);
            } else if (logical >= kBankWindowBase) {
                TASK_CHECK(!o.in_fixed);
                TASK_CHECK(o.bank_index == n->bank);
                TASK_CHECK(o.file_offset == logical - kBankWindowBase);
                TASK_CHECK(o.byte ==
                           im.image.banks[static_cast<std::size_t>(n->bank)]
                                         [o.file_offset]);
            }
        }
        if (i + 1 < events.size()) {
            const Edge* e = nullptr;
            for (const Edge& cand : r.edges) {
                if (cand.from == n->id) {
                    if (!e || cand.id < e->id) e = &cand;
                }
            }
            TASK_CHECK(e != nullptr);
            chain_kinds.push_back(e->kind);
        }
    }
    TASK_CHECK(chain_kinds.size() == 9);
    for (int i = 0; i < 9; ++i) {
        TASK_CHECK(static_cast<int>(chain_kinds[static_cast<std::size_t>(i)]) ==
                   static_cast<int>(expected_kinds[i]));
    }

    /* Concrete CPU result after the switched-bank return sequence. */
    TASK_CHECK(zp20 == 0x77);
    TASK_CHECK(a_reg == 0x77);
    return 0;
}

int t_banks_unknown_write_fans(void) {
    Img im(2);
    im.fixed_at(0xC000, {0xAD, 0x00, 0x02}); /* LDA $0200 (unknown RAM) */
    im.fixed_at(0xC003, {0x8D, 0xF0, 0x5F}); /* STA $5FF0, unknown A */
    im.fixed_at(0xC006, {0x4C, 0x00, 0x80}); /* JMP $8000 */
    im.bank_at(0, 0x8000, {0xA9, 0x11, 0x00}); /* LDA #$11; BRK */
    im.bank_at(1, 0x8000, {0xA9, 0x22, 0x00}); /* LDA #$22; BRK */

    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete); /* unknown reads/fan-out are modelled, not pending */

    const Node* w = node_at(r, 0, 0xC003);
    TASK_CHECK(w != nullptr);
    int switches = 0;
    bool seen0 = false, seen1 = false;
    for (const Edge& e : r.edges) {
        if (e.from == w->id && e.kind == EdgeKind::BankSwitch) {
            ++switches;
            TASK_CHECK(e.old_bank == 0);
            if (e.new_bank == 0) seen0 = true;
            if (e.new_bank == 1) seen1 = true;
            TASK_CHECK(r.nodes[static_cast<std::size_t>(e.to)].pc == 0xC006);
        }
    }
    TASK_CHECK(switches == 2);
    TASK_CHECK(seen0 && seen1);

    const Node* n0 = node_at(r, 0, 0x8000);
    const Node* n1 = node_at(r, 1, 0x8000);
    TASK_CHECK(n0 && n1);
    TASK_CHECK(n0->encoding[1].byte == 0x11);
    TASK_CHECK(n1->encoding[1].byte == 0x22);
    const Node* s0 = node_at(r, 0, 0x8002);
    const Node* s1 = node_at(r, 1, 0x8002);
    TASK_CHECK(s0 && s1);
    TASK_CHECK(s0->state.a.known && s0->state.a.value == 0x11);
    TASK_CHECK(s1->state.a.known && s1->state.a.value == 0x22);
    return 0;
}

int t_banks_all_counts_mask(void) {
    const int counts[5] = {1, 2, 4, 8, 16};
    for (int n : counts) {
        Img im(n);
        uint8_t selected = static_cast<uint8_t>(n - 1);
        /* LDA #(n-1); STA $5FF0; JMP $8000 */
        im.fixed_at(0xC000, {0xA9, selected, 0x8D, 0xF0, 0x5F,
                             0x4C, 0x00, 0x80});
        for (int b = 0; b < n; ++b) {
            im.bank_at(b, 0x8000,
                       {0xA9, static_cast<uint8_t>(0x40 + b), 0x00});
        }
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(r.complete);

        const Node* w = node_at(r, 0, 0xC002);
        TASK_CHECK(w != nullptr);
        const Edge* sw = edge_from(r, w->id, EdgeKind::BankSwitch);
        TASK_CHECK(sw != nullptr);
        TASK_CHECK(sw->new_bank == n - 1);
        TASK_CHECK(edge_from(r, w->id, EdgeKind::BankSwitch) == sw);
        int sw_count = 0;
        for (const Edge& e : r.edges) {
            if (e.from == w->id && e.kind == EdgeKind::BankSwitch) ++sw_count;
        }
        TASK_CHECK(sw_count == 1);

        const Node* chosen = node_at(r, n - 1, 0x8000);
        TASK_CHECK(chosen != nullptr);
        TASK_CHECK(chosen->encoding[1].byte ==
                   static_cast<uint8_t>(0x40 + (n - 1)));
        for (int b = 0; b < n - 1; ++b) {
            TASK_CHECK(node_at(r, b, 0x8000) == nullptr);
        }
    }
    return 0;
}

int t_banks_zp_indirect_wrap(void) {
    /* (a) JMP ($00FF): low byte @$00FF, NMOS wrap puts the high byte at
       $0000 (same zero page) -> target $C010. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x6C, 0xFF, 0x00});
        im.fixed_at(0xC010, {0x00});
        InitialZp zp = zp_with({{0x00, 0xC0}, {0xFF, 0x10}});
        AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 8, 200000, zp);
        TASK_CHECK(r.complete);
        const Node* root = node_at(r, 0, 0xC000);
        const Edge* je = edge_from(r, root->id, EdgeKind::Jump);
        TASK_CHECK(je != nullptr);
        TASK_CHECK(je->address == 0xC010);
        TASK_CHECK(r.nodes[static_cast<std::size_t>(je->to)].pc == 0xC010);
        TASK_CHECK(node_at(r, 0, 0xC010) != nullptr);
    }

    /* (b) JMP ($00FE): ordinary zero-page pointer $00FE/$00FF -> $C005. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x6C, 0xFE, 0x00});
        im.fixed_at(0xC005, {0x00});
        InitialZp zp = zp_with({{0xFE, 0x05}, {0xFF, 0xC0}});
        AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 8, 200000, zp);
        TASK_CHECK(r.complete);
        const Node* root = node_at(r, 0, 0xC000);
        const Edge* je = edge_from(r, root->id, EdgeKind::Jump);
        TASK_CHECK(je != nullptr && je->address == 0xC005);
    }

    /* (c) JMP ($02FF): pointer lives in the stack/RAM page whose bytes are
       unknown -> unresolved_indirect with the wrap addresses reported. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x6C, 0xFF, 0x02});
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::UnresolvedIndirect);
        TASK_CHECK(is != nullptr);
        TASK_CHECK(is->pc == 0xC000 && is->opcode == 0x6C);
        TASK_CHECK(is->reason.find("$02FF") != std::string::npos);
        TASK_CHECK(is->reason.find("$0200") != std::string::npos);
        const Node* root = node_at(r, 0, 0xC000);
        TASK_CHECK(root != nullptr);
        TASK_CHECK(edge_from(r, root->id, EdgeKind::Jump) == nullptr);
    }

    /* (d) JMP ($C0FF): pointer is in the fixed ROM page ending at $C0FF;
       NMOS wrap takes the high byte from $C000 (same page base). */
    {
        Img im(1);
        im.fixed_at(0xC020, {0x6C, 0xFF, 0xC0}); /* entry at $C020 */
        im.fixed_at(0xC000, {0xC0});             /* high pointer byte @$C000 */
        im.fixed_at(0xC0FF, {0x10});             /* low pointer byte @$C0FF */
        im.fixed_at(0xC010, {0x00});             /* target BRK */
        AnalyzeResult r = run_analyze(im.image, 0xC020, 0);
        TASK_CHECK(r.complete);
        const Node* root = node_at(r, 0, 0xC020);
        const Edge* je = edge_from(r, root->id, EdgeKind::Jump);
        TASK_CHECK(je != nullptr);
        TASK_CHECK(je->address == 0xC010);
    }

    /* (e) JMP ($BFFF): bank-window page-end wrap; high byte comes from
       $BF00 inside the same bank page (not $C000). */
    {
        Img im(2);
        im.fixed_at(0xC020, {0x6C, 0xFF, 0xBF}); /* entry at $C020 */
        im.fixed_at(0xC010, {0x00});             /* target BRK (fixed ROM) */
        im.bank_at(0, 0xBF00, {0xC0});           /* high pointer byte @$BF00 */
        im.bank_at(0, 0xBFFF, {0x10});           /* low pointer byte @$BFFF */
        AnalyzeResult r = run_analyze(im.image, 0xC020, 0);
        TASK_CHECK(r.complete);
        const Node* root = node_at(r, 0, 0xC020);
        const Edge* je = edge_from(r, root->id, EdgeKind::Jump);
        TASK_CHECK(je != nullptr);
        TASK_CHECK(je->address == 0xC010);
    }
    return 0;
}

/*--------------------------------------------------------------------------*/
/* group returns                                                             */
/*--------------------------------------------------------------------------*/

int t_returns_normal_callee(void) {
    Img im(1);
    im.fixed_at(0xC000, {0xA9, 0x33});          /* LDA #$33 */
    im.fixed_at(0xC002, {0x20, 0x00, 0x80});    /* JSR $8000, RA=$C005 */
    im.fixed_at(0xC005, {0xA5, 0x10});          /* LDA $10 */
    im.fixed_at(0xC007, {0x8D, 0x00, 0x02});    /* STA $0200 (ordinary RAM) */
    im.fixed_at(0xC00A, {0x00});                /* BRK */
    im.bank_at(0, 0x8000, {0xA9, 0x44,         /* LDA #$44 */
                            0x85, 0x10,         /* STA $10 (ZP summary) */
                            0x8D, 0x00, 0x02,   /* STA $0200 ordinary RAM */
                            0x60});             /* RTS */

    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());
    TASK_CHECK(r.nodes.size() == 9);
    TASK_CHECK(r.edges.size() == 8);

    const Node* call_site = node_at(r, 0, 0xC002);
    const Node* callee = node_at(r, 0, 0x8000, {0xC005});
    const Node* callee_rts = node_at(r, 0, 0x8007, {0xC005});
    const Node* returned = node_at(r, 0, 0xC005, {});
    TASK_CHECK(call_site && callee && callee_rts && returned);

    const Edge* ce = edge_from(r, call_site->id, EdgeKind::Call);
    TASK_CHECK(ce != nullptr && ce->return_address == 0xC005);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(ce->to)].id == callee->id);

    const Edge* re = edge_from(r, callee_rts->id, EdgeKind::Return);
    TASK_CHECK(re != nullptr && re->return_address == 0xC005);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(re->to)].id == returned->id);

    /* The callee's zero-page write and register value survive the paired
       return (RTS carries the callee state). */
    TASK_CHECK(returned->state.zp[0x10].known);
    TASK_CHECK(returned->state.zp[0x10].value == 0x44);
    const Node* after_load = node_at(r, 0, 0xC007, {});
    TASK_CHECK(after_load != nullptr);
    TASK_CHECK(after_load->state.a.known);
    TASK_CHECK(after_load->state.a.value == 0x44);
    TASK_CHECK(issue_of(r, IssueKind::UnsupportedStackWrite) == nullptr);
    return 0;
}

int t_returns_stack_override(void) {
    Img im(1);
    im.fixed_at(0xC000, {0x20, 0x00, 0x80}); /* JSR $8000, RA=$C003 */
    im.fixed_at(0xC003, {0x00});             /* BRK, must stay unreached */
    im.bank_at(0, 0x8000, {0xA9, 0x99,       /* LDA #$99 */
                            0x8D, 0x00, 0x01, /* STA $0100 stack page */
                            0x60});           /* RTS at $8005, must be skipped */

    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(!r.complete);

    const Issue* is = issue_of(r, IssueKind::UnsupportedStackWrite);
    TASK_CHECK(is != nullptr);
    TASK_CHECK(is->bank == 0 && is->pc == 0x8002 && is->opcode == 0x8D);
    TASK_CHECK(is->reason.find("$0100") != std::string::npos);

    const Node* sw = node_at(r, 0, 0x8002, {0xC003});
    TASK_CHECK(sw != nullptr);
    TASK_CHECK(sw->encoding.size() == 3);
    TASK_CHECK(sw->encoding[1].byte == 0x00);
    TASK_CHECK(sw->encoding[2].byte == 0x01);

    /* The path stops at the write: the RTS node and the root return site
       must not exist, and there must be no return edge. */
    TASK_CHECK(node_at(r, 0, 0x8005, {0xC003}) == nullptr);
    TASK_CHECK(node_at(r, 0, 0xC003) == nullptr);
    TASK_CHECK(count_edges(r, EdgeKind::Return) == 0);

    const Node* root = node_at(r, 0, 0xC000);
    TASK_CHECK(root != nullptr);
    TASK_CHECK(edge_from(r, root->id, EdgeKind::Call) != nullptr);
    TASK_CHECK(node_at(r, 0, 0x8000, {0xC003}) != nullptr);
    return 0;
}

int t_returns_recursion_depth(void) {
    Img im(1);
    im.fixed_at(0xC000, {0xA2, 0x02});       /* LDX #$02 */
    im.fixed_at(0xC002, {0x20, 0x00, 0x80}); /* JSR $8000, RA=$C005 */
    im.fixed_at(0xC005, {0x00});             /* BRK */
    /* $8000 DEX ; $8001 BEQ $8006 ; $8003 JSR $8000 ; $8006 RTS */
    im.bank_at(0, 0x8000, {0xCA, 0xF0, 0x03,
                           0x20, 0x00, 0x80,
                           0x60});

    /* Depth limit 2: root call + one recursive call fit; known X drives the
       BEQ differently in the two stack contexts. */
    AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 2);
    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());

    const Node* outer_head = node_at(r, 0, 0x8000, {0xC005});
    const Node* inner_head = node_at(r, 0, 0x8000, {0xC005, 0x8006});
    const Node* outer_beq = node_at(r, 0, 0x8001, {0xC005});
    const Node* inner_beq = node_at(r, 0, 0x8001, {0xC005, 0x8006});
    TASK_CHECK(outer_head && inner_head && outer_beq && inner_beq);

    /* Outer frame: X=2 -> DEX gives X=1, Z=0 -> BEQ known not taken. */
    TASK_CHECK(edge_from(r, outer_beq->id, EdgeKind::BranchNotTaken) != nullptr);
    TASK_CHECK(edge_from(r, outer_beq->id, EdgeKind::BranchTaken) == nullptr);
    /* Inner frame: X=1 -> DEX gives X=0, Z=1 -> BEQ known taken. */
    TASK_CHECK(edge_from(r, inner_beq->id, EdgeKind::BranchTaken) != nullptr);
    TASK_CHECK(edge_from(r, inner_beq->id, EdgeKind::BranchNotTaken) == nullptr);

    TASK_CHECK(count_edges(r, EdgeKind::Call) == 2);
    TASK_CHECK(count_edges(r, EdgeKind::Return) == 2);
    const Node* root_brk = node_at(r, 0, 0xC005, {});
    TASK_CHECK(root_brk != nullptr && root_brk->mnemonic == "BRK");

    /* Depth limit 1: the recursive JSR at $8003 is blocked explicitly. */
    AnalyzeResult r2 = run_analyze(im.image, 0xC000, 0, 1);
    TASK_CHECK(!r2.complete);
    const Issue* is = issue_of(r2, IssueKind::ReturnDepthLimit);
    TASK_CHECK(is != nullptr);
    TASK_CHECK(is->pc == 0x8003);
    TASK_CHECK(node_at(r2, 0, 0x8000, {0xC005, 0x8006}) == nullptr);
    return 0;
}

int t_returns_unknown_read_both_branches(void) {
    Img im(1);
    im.fixed_at(0xC000, {0xAD, 0x00, 0x02}); /* LDA $0200 unknown */
    im.fixed_at(0xC003, {0xD0, 0x07});       /* BNE $C00C */
    im.fixed_at(0xC005, {0xA9, 0x01});       /* LDA #$01 (not taken) */
    im.fixed_at(0xC007, {0x85, 0x10});       /* STA $10 */
    im.fixed_at(0xC009, {0x4C, 0x10, 0xC0}); /* JMP $C010 */
    im.fixed_at(0xC00C, {0xA9, 0x02});       /* LDA #$02 (taken) */
    im.fixed_at(0xC00E, {0x85, 0x11});       /* STA $11 */
    im.fixed_at(0xC010, {0x85, 0x12});       /* STA $12 (join) */
    im.fixed_at(0xC012, {0x00});             /* BRK */

    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete);

    const Node* b = node_at(r, 0, 0xC003);
    TASK_CHECK(b != nullptr);
    const Edge* taken = edge_from(r, b->id, EdgeKind::BranchTaken);
    const Edge* not_taken = edge_from(r, b->id, EdgeKind::BranchNotTaken);
    TASK_CHECK(taken != nullptr && not_taken != nullptr);
    TASK_CHECK(taken->address == 0xC00C);
    TASK_CHECK(not_taken->address == 0xC005);

    /* Path-specific constants remain visible at the last single-predecessor
       nodes. */
    const Node* sta10 = node_at(r, 0, 0xC009);
    TASK_CHECK(sta10 != nullptr);
    TASK_CHECK(sta10->state.zp[0x10].known);
    TASK_CHECK(sta10->state.zp[0x10].value == 0x01);
    const Node* sta11_entry = node_at(r, 0, 0xC00E);
    TASK_CHECK(sta11_entry != nullptr);
    TASK_CHECK(sta11_entry->state.a.known);
    TASK_CHECK(sta11_entry->state.a.value == 0x02);

    /* The join at $C010 merges A=#$01 vs A=#$02 -> unknown. */
    const Node* join = node_at(r, 0, 0xC010);
    TASK_CHECK(join != nullptr);
    TASK_CHECK(!join->state.a.known);
    const Node* brk = node_at(r, 0, 0xC012);
    TASK_CHECK(brk != nullptr && brk->mnemonic == "BRK");
    return 0;
}

/* Absolute addressing into $0000-$00FF must still go through the ZP summary:
   LDA $0020 reads the known ZP marker, STA $0021 updates the summary, and
   a later LDA $0021 observes the stored constant. */
int t_returns_absolute_zp_summary(void) {
    Img im(1);
    InitialZp zp = zp_with({{0x20, 0x5A}});
    im.fixed_at(0xC000, {0xAD, 0x20, 0x00}); /* LDA $0020 */
    im.fixed_at(0xC003, {0x8D, 0x21, 0x00}); /* STA $0021 (abs -> ZP) */
    im.fixed_at(0xC006, {0xAD, 0x21, 0x00}); /* LDA $0021 */
    im.fixed_at(0xC009, {0x00});             /* BRK */

    AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 8, 200000, zp);
    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());

    const Node* sta = node_at(r, 0, 0xC003);
    TASK_CHECK(sta != nullptr);
    TASK_CHECK(sta->state.a.known && sta->state.a.value == 0x5A);

    const Node* lda21 = node_at(r, 0, 0xC006);
    TASK_CHECK(lda21 != nullptr);
    TASK_CHECK(lda21->state.zp[0x21].known);
    TASK_CHECK(lda21->state.zp[0x21].value == 0x5A);

    const Node* brk = node_at(r, 0, 0xC009);
    TASK_CHECK(brk != nullptr);
    TASK_CHECK(brk->state.a.known && brk->state.a.value == 0x5A);
    return 0;
}

/*--------------------------------------------------------------------------*/
/* group fixedpoint                                                          */
/*--------------------------------------------------------------------------*/

int t_fixedpoint_backedge_remerge(void) {
    Img im(1);
    im.fixed_at(0xC000, {0xA9, 0x01});       /* LDA #$01 */
    im.fixed_at(0xC002, {0x85, 0x10});       /* STA $10 -> zp10=1 */
    im.fixed_at(0xC004, {0xA5, 0x10});       /* head: LDA $10 */
    im.fixed_at(0xC006, {0xC9, 0x01});       /* CMP #$01 */
    im.fixed_at(0xC008, {0xD0, 0x07});       /* BNE $C011 */
    im.fixed_at(0xC00A, {0xA9, 0x02});       /* LDA #$02 */
    im.fixed_at(0xC00C, {0x85, 0x10});       /* STA $10 -> zp10=2 */
    im.fixed_at(0xC00E, {0x4C, 0x04, 0xC0}); /* back edge JMP $C004 */
    im.fixed_at(0xC011, {0x00});             /* exit BRK */

    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete);
    TASK_CHECK(r.issues.empty());

    /* The head is first reached with zp10=1 but the back edge merges
       zp10=2; the final head state must be unknown and the head must have
       been reprocessed so the BNE explores both sides. */
    const Node* head = node_at(r, 0, 0xC004);
    TASK_CHECK(head != nullptr);
    TASK_CHECK(!head->state.zp[0x10].known);
    TASK_CHECK(!head->state.a.known);

    const Node* bne = node_at(r, 0, 0xC008);
    TASK_CHECK(bne != nullptr);
    /* The merged head reads an unknown ZP value; LDA/CMP propagate unknown
       flags to the BNE node, which therefore explores both sides. */
    TASK_CHECK(!bne->state.z.known);
    TASK_CHECK(edge_from(r, bne->id, EdgeKind::BranchTaken) != nullptr);
    TASK_CHECK(edge_from(r, bne->id, EdgeKind::BranchNotTaken) != nullptr);

    const Node* exit_brk = node_at(r, 0, 0xC011);
    TASK_CHECK(exit_brk != nullptr && exit_brk->mnemonic == "BRK");
    const Edge* taken = edge_from(r, bne->id, EdgeKind::BranchTaken);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(taken->to)].id ==
               exit_brk->id);

    const Node* back = node_at(r, 0, 0xC00E);
    TASK_CHECK(back != nullptr);
    const Edge* be = edge_from(r, back->id, EdgeKind::Jump);
    TASK_CHECK(be != nullptr);
    TASK_CHECK(r.nodes[static_cast<std::size_t>(be->to)].id == head->id);

    /* Convergence: running again yields the same graph. */
    AnalyzeResult r2 = run_analyze(im.image);
    TASK_CHECK(r2.nodes.size() == r.nodes.size());
    TASK_CHECK(r2.edges.size() == r.edges.size());
    for (std::size_t i = 0; i < r.nodes.size(); ++i) {
        TASK_CHECK(r2.nodes[i].bank == r.nodes[i].bank);
        TASK_CHECK(r2.nodes[i].pc == r.nodes[i].pc);
        TASK_CHECK(r2.nodes[i].return_stack == r.nodes[i].return_stack);
        TASK_CHECK(r2.nodes[i].state.zp[0x10].known ==
                   r.nodes[i].state.zp[0x10].known);
    }
    return 0;
}

int t_fixedpoint_sorted_paths(void) {
    Img im(2);
    build_switch_return_image(im);
    AnalyzeResult r = run_analyze(im.image);
    TASK_CHECK(r.complete);

    /* Nodes are stably sorted by (bank, pc, return stack). */
    for (std::size_t i = 1; i < r.nodes.size(); ++i) {
        TASK_CHECK(!key_less(r.nodes[i], r.nodes[i - 1]));
        TASK_CHECK(r.nodes[i].id == static_cast<int>(i));
    }
    /* Edge ids are contiguous and ordered by (from, kind, to). */
    for (std::size_t i = 0; i < r.edges.size(); ++i) {
        TASK_CHECK(r.edges[i].id == static_cast<int>(i));
    }
    for (std::size_t i = 1; i < r.edges.size(); ++i) {
        const Edge& a = r.edges[i - 1];
        const Edge& b = r.edges[i];
        TASK_CHECK(a.from < b.from ||
                   (a.from == b.from &&
                    static_cast<int>(a.kind) <= static_cast<int>(b.kind)));
    }
    /* Every stored path is a real edge chain from the root to the node. */
    for (const Node& n : r.nodes) {
        if (n.id == r.root_id) {
            TASK_CHECK(n.path_edges.empty());
            continue;
        }
        TASK_CHECK(!n.path_edges.empty());
        int cur = r.root_id;
        for (int eid : n.path_edges) {
            TASK_CHECK(eid >= 0 &&
                       static_cast<std::size_t>(eid) < r.edges.size());
            const Edge& e = r.edges[static_cast<std::size_t>(eid)];
            TASK_CHECK(e.from == cur);
            cur = e.to;
        }
        TASK_CHECK(cur == n.id);
    }
    /* Issues are sorted (empty here) and summary counts match. */
    TASK_CHECK(r.summaryLine().find("complete=1") != std::string::npos);
    return 0;
}

/*--------------------------------------------------------------------------*/
/* group incomplete                                                          */
/*--------------------------------------------------------------------------*/

int t_incomplete_position_limit(void) {
    Img im(2);
    im.fixed_at(0xC000, {0xAD, 0x00, 0x02});
    im.fixed_at(0xC003, {0x8D, 0xF0, 0x5F});
    im.fixed_at(0xC006, {0x4C, 0x00, 0x80});
    im.bank_at(0, 0x8000, {0xA9, 0x11, 0x00});
    im.bank_at(1, 0x8000, {0xA9, 0x22, 0x00});

    AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 8, 4);
    TASK_CHECK(!r.complete);
    TASK_CHECK(r.nodes.size() <= 4);
    TASK_CHECK(r.root_id >= 0 && !r.nodes.empty());
    const Issue* is = issue_of(r, IssueKind::PositionLimit);
    TASK_CHECK(is != nullptr);
    TASK_CHECK(!is->reason.empty());

    /* The same image with a sane budget converges completely. */
    AnalyzeResult r2 = run_analyze(im.image);
    TASK_CHECK(r2.complete);
    TASK_CHECK(r2.issues.empty());
    TASK_CHECK(r2.nodes.size() == 8);
    return 0;
}

int t_incomplete_misc_pending(void) {
    /* Empty-stack RTS is an explicit pending item. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x60});
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::EmptyStackReturn);
        TASK_CHECK(is != nullptr && is->pc == 0xC000);
        TASK_CHECK(r.nodes.size() == 1);
        TASK_CHECK(r.edges.empty());
    }

    /* A legal opcode outside the supported subset stops the path. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x01, 0x10}); /* ORA ($10,X) */
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::UnsupportedOpcode);
        TASK_CHECK(is != nullptr);
        TASK_CHECK(is->opcode == 0x01 && is->pc == 0xC000);
        TASK_CHECK(node_at(r, 0, 0xC001) == nullptr);
    }

    /* A truly illegal opcode is reported too. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0xFF, 0xFF, 0xFF});
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        TASK_CHECK(issue_of(r, IssueKind::UnsupportedOpcode) != nullptr);
    }

    /* Bad return depth is a configuration error with no fabricated graph. */
    {
        Img im(1);
        AnalyzeResult r = run_analyze(im.image, 0xC000, 0, 0);
        TASK_CHECK(!r.complete);
        TASK_CHECK(issue_of(r, IssueKind::BadConfig) != nullptr);
        TASK_CHECK(r.nodes.empty());
    }

    /* Bank counts other than 1/2/4/8/16 are rejected. */
    {
        MemoryImage image;
        image.fixed.assign(kFixedRomSize, 0);
        image.banks.assign(3, std::vector<uint8_t>(kBankSize, 0));
        Options options;
        AnalyzeResult r = analyzeBankCfg(image, options);
        TASK_CHECK(!r.complete);
        TASK_CHECK(issue_of(r, IssueKind::BadConfig) != nullptr);
        TASK_CHECK(r.nodes.empty());
    }

    /* Entry outside the fixed ROM window is rejected. */
    {
        Img im(1);
        Options options;
        options.entry = 0x8000;
        AnalyzeResult r = analyzeBankCfg(im.image, options);
        TASK_CHECK(!r.complete);
        TASK_CHECK(issue_of(r, IssueKind::BadConfig) != nullptr);
    }
    return 0;
}

/* Encoding bytes that run past the backed image (PC wrap into RAM) and
   control transfers targeting RAM both carry a location and force
   complete=false while keeping the local graph. */
int t_incomplete_encoding_and_ram_targets(void) {
    /* Opcode at the last fixed-ROM byte $FFFF; the immediate operand wraps
       to $0000 which has no image backing -> missing_encoding at $FFFF. */
    {
        Img im(1);
        im.fixed_at(0xFFFF, {0xA9}); /* LDA #imm, operand would be at $0000 */
        AnalyzeResult r = run_analyze(im.image, 0xFFFF);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::MissingEncoding);
        TASK_CHECK(is != nullptr);
        TASK_CHECK(is->pc == 0xFFFF && is->opcode == 0xA9);
        const Node* n = node_at(r, 0, 0xFFFF);
        TASK_CHECK(n != nullptr && n->decode_failed);
        TASK_CHECK(r.nodes.size() == 1);
    }

    /* JMP absolute into $0200 (ordinary RAM) -> jump_to_ram at the site. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x4C, 0x00, 0x02}); /* JMP $0200 */
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::JumpToRam);
        TASK_CHECK(is != nullptr);
        TASK_CHECK(is->pc == 0xC000 && is->opcode == 0x4C);
        const Node* root = node_at(r, 0, 0xC000);
        TASK_CHECK(root != nullptr);
        TASK_CHECK(edge_from(r, root->id, EdgeKind::Jump) == nullptr);
    }

    /* JSR into the stack/RAM page is likewise a jump_to_ram, not a call. */
    {
        Img im(1);
        im.fixed_at(0xC000, {0x20, 0x00, 0x01}); /* JSR $0100 */
        AnalyzeResult r = run_analyze(im.image);
        TASK_CHECK(!r.complete);
        const Issue* is = issue_of(r, IssueKind::JumpToRam);
        TASK_CHECK(is != nullptr);
        TASK_CHECK(is->pc == 0xC000 && is->opcode == 0x20);
        TASK_CHECK(count_edges(r, EdgeKind::Call) == 0);
    }
    return 0;
}

} /* namespace */

/*--------------------------------------------------------------------------*/
/* registration table consumed by task_support/driver.c                      */
/*--------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
    {"decode", "decode_all_256_lengths_and_text", t_decode_all_256},
    {"decode", "decode_structured_fields_and_short_buffers",
     t_decode_short_buffers},
    {"decode", "decode_cross_mapping_boundary", t_decode_cross_boundary},

    {"banks", "banks_return_to_switched_bank_other_code",
     t_banks_return_other_code},
    {"banks", "banks_cpu_tick_crosscheck", t_banks_cpu_tick_crosscheck},
    {"banks", "banks_unknown_write_fans_all", t_banks_unknown_write_fans},
    {"banks", "banks_all_counts_mask", t_banks_all_counts_mask},
    {"banks", "banks_zp_indirect_wrap", t_banks_zp_indirect_wrap},

    {"returns", "returns_normal_callee_ram_write_pairing",
     t_returns_normal_callee},
    {"returns", "returns_stack_override_stops_at_write",
     t_returns_stack_override},
    {"returns", "returns_recursion_depth_limit", t_returns_recursion_depth},
    {"returns", "returns_unknown_read_both_branches",
     t_returns_unknown_read_both_branches},
    {"returns", "returns_absolute_address_uses_zp_summary",
     t_returns_absolute_zp_summary},

    {"fixedpoint", "fixedpoint_backedge_remerge_head",
     t_fixedpoint_backedge_remerge},
    {"fixedpoint", "fixedpoint_sorted_output_and_paths",
     t_fixedpoint_sorted_paths},

    {"incomplete", "incomplete_position_limit", t_incomplete_position_limit},
    {"incomplete", "incomplete_misc_pending_and_config",
     t_incomplete_misc_pending},
    {"incomplete", "incomplete_encoding_and_ram_targets",
     t_incomplete_encoding_and_ram_targets},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

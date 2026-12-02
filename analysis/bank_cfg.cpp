/*
    bank_cfg.cpp - bank-switched 6502 conservative reachability analysis.

    This module is a static data-flow analysis only. It never calls
    m6502_tick and never parses disassembler text back into semantics:
    instruction decoding goes through the structured m6502dasm_decode()
    entry which shares the original opcode/addressing table and byte fetch
    rules with the text disassembler.
*/

#define CHIPS_UTIL_IMPL
#include "../util/m6502dasm.h"

#include "bank_cfg.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace bankcfg {

const char* edgeKindName(EdgeKind kind) {
    switch (kind) {
        case EdgeKind::Sequential:     return "sequential";
        case EdgeKind::Jump:           return "jump";
        case EdgeKind::BranchTaken:    return "branch_taken";
        case EdgeKind::BranchNotTaken: return "branch_not_taken";
        case EdgeKind::Call:           return "call";
        case EdgeKind::Return:         return "return";
        case EdgeKind::BankSwitch:     return "bank_switch";
    }
    return "?";
}

const char* issueKindName(IssueKind kind) {
    switch (kind) {
        case IssueKind::UnsupportedOpcode:      return "unsupported_opcode";
        case IssueKind::UnsupportedStackWrite:   return "unsupported_stack_write";
        case IssueKind::UnresolvedIndirect:      return "unresolved_indirect";
        case IssueKind::JumpToRam:              return "jump_to_ram";
        case IssueKind::MissingEncoding:        return "missing_encoding";
        case IssueKind::EmptyStackReturn:        return "empty_stack_return";
        case IssueKind::ReturnDepthLimit:       return "return_depth_limit";
        case IssueKind::PositionLimit:          return "position_limit";
        case IssueKind::BadConfig:              return "bad_config";
    }
    return "?";
}

bool readRawImageFile(const std::string& path,
                      std::vector<uint8_t>& out,
                      std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open image file: " + path;
        return false;
    }
    f.seekg(0, std::ios::end);
    std::streamoff size = f.tellg();
    if (size < 0) {
        error = "cannot determine size of image file: " + path;
        return false;
    }
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(size));
    if (size > 0 && !f.read(reinterpret_cast<char*>(out.data()), size)) {
        error = "cannot read image file: " + path;
        return false;
    }
    return true;
}

const Node* AnalyzeResult::findNode(int bank,
                                   uint16_t pc,
                                   const std::vector<uint16_t>& return_stack) const {
    for (const Node& n : nodes) {
        if (n.bank == bank && n.pc == pc && n.return_stack == return_stack) {
            return &n;
        }
    }
    return nullptr;
}

const Node* AnalyzeResult::findNode(int bank, uint16_t pc) const {
    static const std::vector<uint16_t> empty;
    return findNode(bank, pc, empty);
}

std::string AnalyzeResult::summaryLine() const {
    std::ostringstream os;
    os << "complete=" << (complete ? 1 : 0)
       << " nodes=" << nodes.size()
       << " edges=" << edges.size()
       << " issues=" << issues.size();
    return os.str();
}

namespace {

std::string hex2(uint8_t v) {
    char buf[4];
    std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(v));
    return std::string(buf);
}

std::string hex4(uint16_t v) {
    char buf[6];
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(v));
    return std::string(buf);
}

AbstractCell cellConst(uint8_t v) { return AbstractCell{true, v}; }
AbstractCell cellUnknown() { return AbstractCell{false, 0}; }

/* Flat-lattice merge of two abstract cells. The destination is the join of
   all incoming flows at one position: equal constants stay constant,
   anything conflicting (different constants or an unknown) becomes
   unknown. Returns true when the destination changed. */
bool mergeCell(AbstractCell& dst, const AbstractCell& src) {
    if (!dst.known) {
        return false; /* already unknown (top) */
    }
    if (!src.known) {
        dst.known = false;
        dst.value = 0;
        return true;
    }
    if (dst.value != src.value) {
        dst.known = false;
        dst.value = 0;
        return true;
    }
    return false;
}

bool mergeState(AbstractState& dst, const AbstractState& src) {
    bool changed = false;
    changed |= mergeCell(dst.a, src.a);
    changed |= mergeCell(dst.x, src.x);
    changed |= mergeCell(dst.y, src.y);
    changed |= mergeCell(dst.n, src.n);
    changed |= mergeCell(dst.z, src.z);
    changed |= mergeCell(dst.c, src.c);
    for (std::size_t i = 0; i < kZpSize; ++i) {
        changed |= mergeCell(dst.zp[i], src.zp[i]);
    }
    return changed;
}

AbstractState makeInitialState(const InitialZp& zp) {
    AbstractState s; /* registers and flags start unknown */
    for (std::size_t i = 0; i < kZpSize; ++i) {
        if (zp.known[i]) {
            s.zp[i] = cellConst(zp.values[i]);
        }
    }
    return s;
}

void setNZFromValue(AbstractState& s, uint8_t v) {
    s.n = cellConst(static_cast<uint8_t>((v & 0x80u) ? 1u : 0u));
    s.z = cellConst(static_cast<uint8_t>(v == 0 ? 1u : 0u));
}

void setNZFromCell(AbstractState& s, const AbstractCell& v) {
    if (!v.known) {
        s.n = cellUnknown();
        s.z = cellUnknown();
        return;
    }
    setNZFromValue(s, v.value);
}

AbstractCell incCell(const AbstractCell& v) {
    if (!v.known) return cellUnknown();
    return cellConst(static_cast<uint8_t>(v.value + 1u));
}

AbstractCell decCell(const AbstractCell& v) {
    if (!v.known) return cellUnknown();
    return cellConst(static_cast<uint8_t>(v.value - 1u));
}

AbstractCell aluImm(const AbstractCell& acc, uint8_t imm,
                    uint8_t (*op)(uint8_t, uint8_t)) {
    if (!acc.known) return cellUnknown();
    return cellConst(op(acc.value, imm));
}

uint8_t opAnd(uint8_t a, uint8_t b) { return static_cast<uint8_t>(a & b); }
uint8_t opOr(uint8_t a, uint8_t b) { return static_cast<uint8_t>(a | b); }
uint8_t opEor(uint8_t a, uint8_t b) { return static_cast<uint8_t>(a ^ b); }

enum class Tri { False, True, Unknown };

struct PosKey {
    int bank;
    uint16_t pc;
    std::vector<uint16_t> stk;

    bool operator<(const PosKey& o) const {
        if (bank != o.bank) return bank < o.bank;
        if (pc != o.pc) return pc < o.pc;
        return stk < o.stk; /* lexicographic vector compare */
    }
};

struct IEdge {
    std::size_t from = 0;
    std::size_t to = 0;
    EdgeKind kind = EdgeKind::Sequential;
    uint16_t address = 0;
    uint16_t retaddr = 0;
    int old_bank = -1;
    int new_bank = -1;
    std::string note;
};

struct INode {
    PosKey key;
    AbstractState state;
    m6502dasm_insn_t ins{};
    bool decoded = false;
    bool decode_failed = false;
    std::vector<ByteOrigin> code;
};

struct CodeFetchCtx {
    const class Analyzer* analyzer;
    int bank;
    uint16_t addr;
    std::vector<ByteOrigin> origins;
};

int codeFetchCb(void* user_data, uint8_t* byte_out);

class Analyzer {
public:
    Analyzer(const MemoryImage& image, const Options& options)
        : image_(image), options_(options), bank_count_(image.banks.size()) {}

    AnalyzeResult run() {
        AnalyzeResult result;
        std::string config_error;
        if (!validateConfig(config_error)) {
            result.complete = false;
            result.issues.push_back(
                Issue{IssueKind::BadConfig, -1, 0, 0, config_error});
            return result;
        }

        PosKey root_key{options_.initial_bank, options_.entry, {}};
        AbstractState root_state = makeInitialState(options_.zp);
        root_index_ = createNode(root_key, root_state);
        work_.push_back(root_index_);

        /* Chaotic worklist iteration. Every merge is monotone on the flat
           lattice (constant -> unknown), so each node state changes only
           finitely often and the iteration converges. */
        std::size_t steps = 0;
        const std::size_t kHardStepLimit = 50000000;
        while (!work_.empty()) {
            std::size_t ui = work_.front();
            work_.pop_front();
            if (++steps > kHardStepLimit) {
                addIssue(IssueKind::PositionLimit,
                          nodes_[ui].key.bank, nodes_[ui].key.pc,
                          nodes_[ui].ins.opcode,
                          "analysis iteration safety limit reached");
                break;
            }
            processNode(ui);
        }

        finalize(result);
        return result;
    }

    /* Memory mapping shared by code fetch and data reads. */
    bool readCodeByte(uint16_t addr, int bank,
                      uint8_t* byte_out, ByteOrigin* origin) const {
        if (addr >= kFixedRomBase) {
            std::size_t off = static_cast<std::size_t>(addr - kFixedRomBase);
            if (off >= image_.fixed.size()) return false;
            uint8_t b = image_.fixed[off];
            *byte_out = b;
            origin->byte = b;
            origin->in_fixed = true;
            origin->bank_index = -1;
            origin->file_offset = static_cast<uint32_t>(off);
            return true;
        }
        if (addr >= kBankWindowBase) {
            std::size_t off = static_cast<std::size_t>(addr - kBankWindowBase);
            if (bank < 0 || static_cast<std::size_t>(bank) >= image_.banks.size() ||
                off >= image_.banks[static_cast<std::size_t>(bank)].size()) {
                return false;
            }
            uint8_t b = image_.banks[static_cast<std::size_t>(bank)][off];
            *byte_out = b;
            origin->byte = b;
            origin->in_fixed = false;
            origin->bank_index = bank;
            origin->file_offset = static_cast<uint32_t>(off);
            return true;
        }
        /* $0000-$7FFF is RAM/IO with no backing image: encoding bytes are
           not available from the provided images. */
        return false;
    }

private:
    const MemoryImage& image_;
    const Options& options_;
    std::size_t bank_count_;

    std::map<PosKey, std::size_t> pos_index_;
    std::vector<INode> nodes_;
    std::deque<std::size_t> work_;
    std::vector<IEdge> edges_;
    std::set<std::tuple<std::size_t, int, std::size_t>> edge_keys_;
    std::vector<Issue> issues_;
    std::set<std::string> issue_keys_;
    std::size_t root_index_ = 0;

    bool validateConfig(std::string& error) const {
        if (image_.fixed.size() != kFixedRomSize) {
            error = "fixed ROM image must be exactly 16384 bytes ($C000-$FFFF)";
            return false;
        }
        switch (image_.banks.size()) {
            case 1: case 2: case 4: case 8: case 16: break;
            default:
                error = "bank count must be one of 1,2,4,8,16 (got " +
                        std::to_string(image_.banks.size()) + ")";
                return false;
        }
        for (std::size_t i = 0; i < image_.banks.size(); ++i) {
            if (image_.banks[i].size() != kBankSize) {
                error = "bank image " + std::to_string(i) +
                        " must be exactly 16384 bytes ($8000-$BFFF)";
                return false;
            }
        }
        if (options_.entry < kFixedRomBase) {
            error = "entry must be a ROM address in $C000-$FFFF (got $" +
                    hex4(options_.entry) + ")";
            return false;
        }
        if (static_cast<std::size_t>(options_.initial_bank) >= image_.banks.size()) {
            error = "initial bank " + std::to_string(options_.initial_bank) +
                    " is out of range for " +
                    std::to_string(image_.banks.size()) + " banks";
            return false;
        }
        if (options_.max_return_depth < 1 || options_.max_return_depth > 8) {
            error = "max_return_depth must be in 1..8 (got " +
                    std::to_string(options_.max_return_depth) + ")";
            return false;
        }
        if (options_.max_positions == 0) {
            error = "max_positions must be at least 1";
            return false;
        }
        return true;
    }

    std::size_t createNode(const PosKey& key, const AbstractState& state) {
        INode node;
        node.key = key;
        node.state = state;
        nodes_.push_back(std::move(node));
        std::size_t id = nodes_.size() - 1;
        pos_index_[key] = id;
        return id;
    }

    void addIssue(IssueKind kind, int bank, uint16_t pc, uint8_t opcode,
                  const std::string& reason) {
        std::string key = std::to_string(static_cast<int>(kind)) + "|" +
                         std::to_string(bank) + "|" + hex4(pc) + "|" +
                         hex2(opcode) + "|" + reason;
        if (issue_keys_.insert(key).second) {
            issues_.push_back(Issue{kind, bank, pc, opcode, reason});
        }
    }

    /* Merge an outgoing abstract state into a successor position and record
       the edge. New positions consume one of the max_positions budget. */
    void flow(std::size_t from,
              const PosKey& target,
              const AbstractState& state,
              EdgeKind kind,
              uint16_t address,
              uint16_t return_address,
              int old_bank,
              int new_bank,
              const std::string& note) {
        std::size_t to;
        auto it = pos_index_.find(target);
        if (it != pos_index_.end()) {
            to = it->second;
            if (mergeState(nodes_[to].state, state)) {
                work_.push_back(to);
            }
        } else {
            if (nodes_.size() >= options_.max_positions) {
                const INode& u = nodes_[from];
                addIssue(IssueKind::PositionLimit, u.key.bank, u.key.pc,
                         u.ins.opcode,
                         "analysis position limit max_positions=" +
                         std::to_string(options_.max_positions) +
                         " reached; successor at bank " +
                         std::to_string(target.bank) + " pc $" + hex4(target.pc) +
                         " was not created");
                return;
            }
            to = createNode(target, state);
            work_.push_back(to);
        }

        auto key = std::make_tuple(from, static_cast<int>(kind), to);
        if (edge_keys_.insert(key).second) {
            IEdge e;
            e.from = from;
            e.to = to;
            e.kind = kind;
            e.address = address;
            e.retaddr = return_address;
            e.old_bank = old_bank;
            e.new_bank = new_bank;
            e.note = note;
            edges_.push_back(std::move(e));
        }
    }

    AbstractCell readData(uint16_t addr, int bank,
                           const AbstractState& state) const {
        if (addr >= kFixedRomBase) {
            return cellConst(image_.fixed[addr - kFixedRomBase]);
        }
        if (addr >= kBankWindowBase) {
            return cellConst(image_.banks[static_cast<std::size_t>(bank)]
                                          [addr - kBankWindowBase]);
        }
        if (addr < kZpSize) {
            return state.zp[addr]; /* zero-page summary */
        }
        /* Stack page, $5FF0/$5FF1 and all other RAM/IO reads are unknown. */
        return cellUnknown();
    }

    void processNode(std::size_t ui) {
        INode& u = nodes_[ui];
        const PosKey& key = u.key;

        CodeFetchCtx ctx;
        ctx.analyzer = this;
        ctx.bank = key.bank;
        ctx.addr = key.pc;

        m6502dasm_insn_t ins;
        m6502dasm_status_t status =
            m6502dasm_decode(key.pc, codeFetchCb, &ctx, &ins);
        u.code = std::move(ctx.origins);

        if (status != M6502_DASM_OK) {
            u.decode_failed = true;
            if (!u.code.empty()) {
                u.ins.opcode = u.code.front().byte;
                u.ins.length = static_cast<uint8_t>(u.code.size());
            }
            uint8_t op = u.code.empty() ? 0u : u.code.front().byte;
            addIssue(IssueKind::MissingEncoding, key.bank, key.pc, op,
                     "instruction at bank " + std::to_string(key.bank) +
                     " $ " + hex4(key.pc) +
                     " is not fully backed by the provided images");
            return;
        }
        u.ins = ins;
        u.decoded = true;

        dispatch(ui, ins);
    }

    void emitSequential(std::size_t ui, const m6502dasm_insn_t& ins,
                        const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        uint16_t next_pc = static_cast<uint16_t>(k.pc + ins.length);
        PosKey target{k.bank, next_pc, k.stk};
        flow(ui, target, state, EdgeKind::Sequential, next_pc, 0, -1, -1, "");
    }

    /* Absolute store through the supported STA/STX/STY instructions. */
    void handleAbsoluteStore(std::size_t ui,
                              const m6502dasm_insn_t& ins,
                              uint16_t addr,
                              const AbstractCell& value,
                              AbstractState& state) {
        const PosKey& k = nodes_[ui].key;

        if (addr < kZpSize) {
            /* Absolute access into $0000-$00FF still uses the ZP summary. */
            state.zp[addr] = value;
            emitSequential(ui, ins, state);
            return;
        }
        if (addr >= kStackPageBase && addr <= kStackPageEnd) {
            addIssue(IssueKind::UnsupportedStackWrite, k.bank, k.pc,
                     ins.opcode,
                     (ins.name ? std::string(ins.name) : std::string("STORE")) +
                         " absolute write to hardware stack page $" + hex4(addr) +
                         " at bank " + std::to_string(k.bank) + " $" +
                         hex4(k.pc) + "; path stopped because a real return "
                         "slot may be overwritten");
            return;
        }
        if (addr == kBankRegisterAddr) {
            handleBankRegisterWrite(ui, ins, value, state);
            return;
        }
        /* Writes to other RAM create no readable constant, and ROM is
           read-only (no self-modification modelled). */
        emitSequential(ui, ins, state);
    }

    void handleBankRegisterWrite(std::size_t ui,
                                 const m6502dasm_insn_t& ins,
                                 const AbstractCell& value,
                                 const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        uint16_t next_pc = static_cast<uint16_t>(k.pc + ins.length);
        uint8_t mask = static_cast<uint8_t>(bank_count_ - 1);

        if (value.known) {
            int new_bank = static_cast<int>(value.value & mask);
            PosKey target{new_bank, next_pc, k.stk};
            flow(ui, target, state, EdgeKind::BankSwitch, next_pc, 0,
                 k.bank, new_bank,
                 "write $5FF0=#$" + hex2(value.value) +
                 " selects bank " + std::to_string(new_bank));
            return;
        }
        /* Unknown written value: every possible bank of the power-of-two
           set must be explored. */
        for (std::size_t b = 0; b < bank_count_; ++b) {
            int new_bank = static_cast<int>(b);
            PosKey target{new_bank, next_pc, k.stk};
            flow(ui, target, state, EdgeKind::BankSwitch, next_pc, 0,
                 k.bank, new_bank,
                 "write $5FF0 with unknown value; possible bank " +
                     std::to_string(new_bank));
        }
    }

    Tri branchCondition(uint8_t opcode, const AbstractState& s) const {
        switch (opcode) {
            case 0xD0: /* BNE: Z == 0 */
                if (!s.z.known) return Tri::Unknown;
                return s.z.value == 0 ? Tri::True : Tri::False;
            case 0xF0: /* BEQ: Z == 1 */
                if (!s.z.known) return Tri::Unknown;
                return s.z.value == 1 ? Tri::True : Tri::False;
            case 0x30: /* BMI: N == 1 */
                if (!s.n.known) return Tri::Unknown;
                return s.n.value == 1 ? Tri::True : Tri::False;
            case 0x10: /* BPL: N == 0 */
                if (!s.n.known) return Tri::Unknown;
                return s.n.value == 0 ? Tri::True : Tri::False;
            case 0x90: /* BCC: C == 0 */
                if (!s.c.known) return Tri::Unknown;
                return s.c.value == 0 ? Tri::True : Tri::False;
            case 0xB0: /* BCS: C == 1 */
                if (!s.c.known) return Tri::Unknown;
                return s.c.value == 1 ? Tri::True : Tri::False;
            default:
                return Tri::Unknown;
        }
    }

    void emitBranch(std::size_t ui, const m6502dasm_insn_t& ins,
                    const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        uint16_t fallthrough = static_cast<uint16_t>(k.pc + ins.length);
        uint16_t taken_target = ins.operand; /* decoder resolved pc+2+rel */
        Tri cond = branchCondition(ins.opcode, state);

        auto emit_taken = [&]() {
            if (taken_target < kBankWindowBase) {
                addIssue(IssueKind::JumpToRam, k.bank, k.pc, ins.opcode,
                         "conditional branch target $" + hex4(taken_target) +
                         " is RAM/IO (no image code) at bank " +
                         std::to_string(k.bank) + " $" + hex4(k.pc));
                return;
            }
            PosKey target{k.bank, taken_target, k.stk};
            flow(ui, target, state, EdgeKind::BranchTaken, taken_target, 0,
                 -1, -1, "branch taken -> $" + hex4(taken_target));
        };
        auto emit_not_taken = [&]() {
            PosKey target{k.bank, fallthrough, k.stk};
            flow(ui, target, state, EdgeKind::BranchNotTaken, fallthrough, 0,
                 -1, -1, "branch not taken -> $" + hex4(fallthrough));
        };

        if (cond == Tri::True) {
            emit_taken();
        } else if (cond == Tri::False) {
            emit_not_taken();
        } else {
            emit_taken();
            emit_not_taken();
        }
    }

    void handleJumpIndirect(std::size_t ui,
                            const m6502dasm_insn_t& ins,
                            const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        uint16_t ptr = ins.operand;
        /* NMOS 6502 page-wrap: the high pointer byte is taken from the same
           page, e.g. pointer $02FF -> high byte address $0200, not $0300. */
        uint16_t low_addr = ptr;
        uint16_t high_addr =
            static_cast<uint16_t>((ptr & 0xFF00u) |
                                  (((ptr & 0x00FFu) + 1u) & 0x00FFu));

        AbstractCell lo = readData(low_addr, k.bank, state);
        AbstractCell hi = readData(high_addr, k.bank, state);
        if (!lo.known || !hi.known) {
            addIssue(IssueKind::UnresolvedIndirect, k.bank, k.pc, ins.opcode,
                     "JMP ($" + hex4(ptr) + ") target pointer is not fully "
                     "known: low byte @$" + hex4(low_addr) +
                     (lo.known ? "=known" : "=unknown") + ", high byte @$" +
                     hex4(high_addr) + (hi.known ? "=known" : "=unknown") +
                     "; no target guessing");
            return;
        }
        uint16_t target = static_cast<uint16_t>(lo.value |
                                                (static_cast<uint16_t>(hi.value) << 8));
        if (target < kBankWindowBase) {
            addIssue(IssueKind::JumpToRam, k.bank, k.pc, ins.opcode,
                     "JMP ($" + hex4(ptr) + ") resolves to RAM target $" +
                     hex4(target) + "; path stopped");
            return;
        }
        PosKey target_key{k.bank, target, k.stk};
        flow(ui, target_key, state, EdgeKind::Jump, target, 0, -1, -1,
             "JMP ($" + hex4(ptr) + ") -> $" + hex4(target));
    }

    void handleJsr(std::size_t ui, const m6502dasm_insn_t& ins,
                   const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        if (k.stk.size() >= static_cast<std::size_t>(options_.max_return_depth)) {
            addIssue(IssueKind::ReturnDepthLimit, k.bank, k.pc, ins.opcode,
                     "JSR at bank " + std::to_string(k.bank) + " $" +
                     hex4(k.pc) + " would make return depth " +
                     std::to_string(k.stk.size() + 1) + " > limit " +
                     std::to_string(options_.max_return_depth));
            return;
        }
        uint16_t target = ins.operand;
        if (target < kBankWindowBase) {
            addIssue(IssueKind::JumpToRam, k.bank, k.pc, ins.opcode,
                     "JSR target $" + hex4(target) + " is RAM/IO at bank " +
                     std::to_string(k.bank) + " $" + hex4(k.pc) +
                     "; path stopped");
            return;
        }
        uint16_t return_address = static_cast<uint16_t>(k.pc + ins.length);
        std::vector<uint16_t> new_stack = k.stk;
        new_stack.push_back(return_address);
        PosKey callee_key{k.bank, target, std::move(new_stack)};
        flow(ui, callee_key, state, EdgeKind::Call, target, return_address,
             -1, -1,
             "JSR $" + hex4(target) + "; pushes return $" + hex4(return_address));
    }

    void handleRts(std::size_t ui, const AbstractState& state) {
        const PosKey& k = nodes_[ui].key;
        if (k.stk.empty()) {
            addIssue(IssueKind::EmptyStackReturn, k.bank, k.pc, 0x60,
                     "RTS at bank " + std::to_string(k.bank) + " $" +
                     hex4(k.pc) + " has an empty modelled return stack");
            return;
        }
        uint16_t return_address = k.stk.back();
        std::vector<uint16_t> new_stack(k.stk.begin(), k.stk.end() - 1);
        /* The return position uses the bank active when RTS executes: the
           callee may have switched banks, so the return bytes are fetched
           under the new mapping. Registers/flags/ZP are carried unchanged
           (RTS itself does not modify them). */
        PosKey return_key{k.bank, return_address, std::move(new_stack)};
        flow(ui, return_key, state, EdgeKind::Return, return_address,
             return_address, -1, -1,
             "RTS returns to $" + hex4(return_address) + " in bank " +
             std::to_string(k.bank));
    }

    void dispatch(std::size_t ui, const m6502dasm_insn_t& ins) {
        INode& u = nodes_[ui];
        const PosKey& k = u.key;
        AbstractState s = u.state; /* transform a copy; node state stays merged */

        switch (ins.opcode) {
            /*---- loads ----------------------------------------------------*/
            case 0xA9: /* LDA #imm */
                s.a = cellConst(ins.bytes[1]);
                setNZFromValue(s, ins.bytes[1]);
                emitSequential(ui, ins, s);
                break;
            case 0xA5: /* LDA zp */
                s.a = s.zp[ins.bytes[1]];
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;
            case 0xAD: /* LDA abs */
                s.a = readData(ins.operand, k.bank, s);
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;
            case 0xA2: /* LDX #imm */
                s.x = cellConst(ins.bytes[1]);
                setNZFromValue(s, ins.bytes[1]);
                emitSequential(ui, ins, s);
                break;
            case 0xA6: /* LDX zp */
                s.x = s.zp[ins.bytes[1]];
                setNZFromCell(s, s.x);
                emitSequential(ui, ins, s);
                break;
            case 0xAE: /* LDX abs */
                s.x = readData(ins.operand, k.bank, s);
                setNZFromCell(s, s.x);
                emitSequential(ui, ins, s);
                break;
            case 0xA0: /* LDY #imm */
                s.y = cellConst(ins.bytes[1]);
                setNZFromValue(s, ins.bytes[1]);
                emitSequential(ui, ins, s);
                break;
            case 0xA4: /* LDY zp */
                s.y = s.zp[ins.bytes[1]];
                setNZFromCell(s, s.y);
                emitSequential(ui, ins, s);
                break;
            case 0xAC: /* LDY abs */
                s.y = readData(ins.operand, k.bank, s);
                setNZFromCell(s, s.y);
                emitSequential(ui, ins, s);
                break;

            /*---- stores ---------------------------------------------------*/
            case 0x85: /* STA zp */
                s.zp[ins.bytes[1]] = s.a;
                emitSequential(ui, ins, s);
                break;
            case 0x86: /* STX zp */
                s.zp[ins.bytes[1]] = s.x;
                emitSequential(ui, ins, s);
                break;
            case 0x84: /* STY zp */
                s.zp[ins.bytes[1]] = s.y;
                emitSequential(ui, ins, s);
                break;
            case 0x8D: /* STA abs */
                handleAbsoluteStore(ui, ins, ins.operand, s.a, s);
                break;
            case 0x8E: /* STX abs */
                handleAbsoluteStore(ui, ins, ins.operand, s.x, s);
                break;
            case 0x8C: /* STY abs */
                handleAbsoluteStore(ui, ins, ins.operand, s.y, s);
                break;

            /*---- register transfers --------------------------------------*/
            case 0xAA: /* TAX */
                s.x = s.a;
                setNZFromCell(s, s.x);
                emitSequential(ui, ins, s);
                break;
            case 0xA8: /* TAY */
                s.y = s.a;
                setNZFromCell(s, s.y);
                emitSequential(ui, ins, s);
                break;
            case 0x8A: /* TXA */
                s.a = s.x;
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;
            case 0x98: /* TYA */
                s.a = s.y;
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;

            /*---- immediate ALU -------------------------------------------*/
            case 0x29: /* AND #imm */
                s.a = aluImm(s.a, ins.bytes[1], opAnd);
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;
            case 0x09: /* ORA #imm */
                s.a = aluImm(s.a, ins.bytes[1], opOr);
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;
            case 0x49: /* EOR #imm */
                s.a = aluImm(s.a, ins.bytes[1], opEor);
                setNZFromCell(s, s.a);
                emitSequential(ui, ins, s);
                break;

            /*---- index increments/decrements ------------------------------*/
            case 0xE8: /* INX */
                s.x = incCell(s.x);
                setNZFromCell(s, s.x);
                emitSequential(ui, ins, s);
                break;
            case 0xCA: /* DEX */
                s.x = decCell(s.x);
                setNZFromCell(s, s.x);
                emitSequential(ui, ins, s);
                break;
            case 0xC8: /* INY */
                s.y = incCell(s.y);
                setNZFromCell(s, s.y);
                emitSequential(ui, ins, s);
                break;
            case 0x88: /* DEY */
                s.y = decCell(s.y);
                setNZFromCell(s, s.y);
                emitSequential(ui, ins, s);
                break;

            /*---- compares ------------------------------------------------*/
            case 0xC9: /* CMP #imm (A) */
                compareCell(ui, ins, s, s.a, ins.bytes[1]);
                break;
            case 0xE0: /* CPX #imm (X) */
                compareCell(ui, ins, s, s.x, ins.bytes[1]);
                break;
            case 0xC0: /* CPY #imm (Y) */
                compareCell(ui, ins, s, s.y, ins.bytes[1]);
                break;

            /*---- flag control --------------------------------------------*/
            case 0x18: /* CLC */
                s.c = cellConst(0);
                emitSequential(ui, ins, s);
                break;
            case 0x38: /* SEC */
                s.c = cellConst(1);
                emitSequential(ui, ins, s);
                break;

            /*---- branches ------------------------------------------------*/
            case 0xD0: case 0xF0: case 0x30: case 0x10:
            case 0x90: case 0xB0:
                emitBranch(ui, ins, s);
                break;

            /*---- jumps / calls / returns ---------------------------------*/
            case 0x4C: /* JMP abs */ {
                uint16_t target = ins.operand;
                if (target < kBankWindowBase) {
                    addIssue(IssueKind::JumpToRam, k.bank, k.pc, ins.opcode,
                             "JMP absolute target $" + hex4(target) +
                             " is RAM/IO at bank " + std::to_string(k.bank) +
                             " $" + hex4(k.pc) + "; path stopped");
                    break;
                }
                PosKey target_key{k.bank, target, k.stk};
                flow(ui, target_key, s, EdgeKind::Jump, target, 0, -1, -1,
                     "JMP $" + hex4(target));
                break;
            }
            case 0x6C: /* JMP indirect */
                handleJumpIndirect(ui, ins, s);
                break;
            case 0x20: /* JSR */
                handleJsr(ui, ins, s);
                break;
            case 0x60: /* RTS */
                handleRts(ui, s);
                break;

            /*---- misc terminals ------------------------------------------*/
            case 0xEA: /* NOP */
                emitSequential(ui, ins, s);
                break;
            case 0x00: /* BRK: analysis scope terminates, no interrupts */
                break;

            default:
                addIssue(IssueKind::UnsupportedOpcode, k.bank, k.pc, ins.opcode,
                         "opcode $" + hex2(ins.opcode) +
                         (ins.name ? std::string(" (") + ins.name + ")" : "") +
                         " is outside the supported analysis subset at bank " +
                         std::to_string(k.bank) + " $" + hex4(k.pc) +
                         "; path stopped");
                break;
        }
    }

    void compareCell(std::size_t ui, const m6502dasm_insn_t& ins,
                    AbstractState& s, const AbstractCell& reg, uint8_t imm) {
        if (!reg.known) {
            /* Unknown compared register: comparison flags stay unknown. */
            s.n = cellUnknown();
            s.z = cellUnknown();
            s.c = cellUnknown();
        } else {
            uint8_t diff = static_cast<uint8_t>(reg.value - imm);
            s.n = cellConst(static_cast<uint8_t>((diff & 0x80u) ? 1u : 0u));
            s.z = cellConst(static_cast<uint8_t>(diff == 0 ? 1u : 0u));
            s.c = cellConst(static_cast<uint8_t>(reg.value >= imm ? 1u : 0u));
        }
        emitSequential(ui, ins, s);
    }

    void finalize(AnalyzeResult& result) {
        std::vector<std::size_t> node_order(nodes_.size());
        for (std::size_t i = 0; i < node_order.size(); ++i) node_order[i] = i;
        std::sort(node_order.begin(), node_order.end(),
                  [&](std::size_t a, std::size_t b) {
                      return nodes_[a].key < nodes_[b].key;
                  });

        std::vector<int> public_node_id(nodes_.size(), -1);
        result.nodes.reserve(nodes_.size());
        for (std::size_t oi : node_order) {
            public_node_id[oi] = static_cast<int>(result.nodes.size());
            const INode& n = nodes_[oi];
            Node pn;
            pn.id = public_node_id[oi];
            pn.bank = n.key.bank;
            pn.pc = n.key.pc;
            pn.return_stack = n.key.stk;
            pn.opcode = n.ins.opcode;
            pn.length = n.ins.length;
            pn.mode = n.ins.mode;
            pn.mnemonic = n.ins.name ? std::string(n.ins.name) : std::string();
            pn.encoding = n.code;
            pn.state = n.state;
            pn.decode_failed = n.decode_failed;
            result.nodes.push_back(std::move(pn));
        }
        result.root_id = public_node_id[root_index_];

        std::vector<std::size_t> edge_order(edges_.size());
        for (std::size_t i = 0; i < edge_order.size(); ++i) edge_order[i] = i;
        std::sort(edge_order.begin(), edge_order.end(),
                  [&](std::size_t a, std::size_t b) {
                      const IEdge& ea = edges_[a];
                      const IEdge& eb = edges_[b];
                      int fa = public_node_id[ea.from];
                      int fb = public_node_id[eb.from];
                      if (fa != fb) return fa < fb;
                      if (static_cast<int>(ea.kind) != static_cast<int>(eb.kind)) {
                          return static_cast<int>(ea.kind) <
                                 static_cast<int>(eb.kind);
                      }
                      int ta = public_node_id[ea.to];
                      int tb = public_node_id[eb.to];
                      if (ta != tb) return ta < tb;
                      if (ea.address != eb.address) return ea.address < eb.address;
                      return a < b;
                  });

        std::vector<int> public_edge_id(edges_.size(), -1);
        result.edges.reserve(edges_.size());
        for (std::size_t ei : edge_order) {
            public_edge_id[ei] = static_cast<int>(result.edges.size());
            const IEdge& e = edges_[ei];
            Edge pe;
            pe.id = public_edge_id[ei];
            pe.from = public_node_id[e.from];
            pe.to = public_node_id[e.to];
            pe.kind = e.kind;
            pe.address = e.address;
            pe.return_address = e.retaddr;
            pe.old_bank = e.old_bank;
            pe.new_bank = e.new_bank;
            pe.note = e.note;
            result.edges.push_back(std::move(pe));
        }

        /* One deterministic root path per node via BFS over the sorted edge
           list (edges already carry stable ids). */
        std::vector<std::vector<int>> adj(result.nodes.size());
        for (const Edge& e : result.edges) {
            adj[static_cast<std::size_t>(e.from)].push_back(e.id);
        }
        std::vector<int> parent_edge(result.nodes.size(), -1);
        std::vector<int> parent_node(result.nodes.size(), -1);
        std::vector<char> seen(result.nodes.size(), 0);
        std::deque<int> bfs;
        if (result.root_id >= 0) {
            seen[static_cast<std::size_t>(result.root_id)] = 1;
            bfs.push_back(result.root_id);
        }
        while (!bfs.empty()) {
            int cur = bfs.front();
            bfs.pop_front();
            for (int eid : adj[static_cast<std::size_t>(cur)]) {
                const Edge& e = result.edges[static_cast<std::size_t>(eid)];
                int v = e.to;
                if (!seen[static_cast<std::size_t>(v)]) {
                    seen[static_cast<std::size_t>(v)] = 1;
                    parent_edge[static_cast<std::size_t>(v)] = eid;
                    parent_node[static_cast<std::size_t>(v)] = cur;
                    bfs.push_back(v);
                }
            }
        }
        for (std::size_t i = 0; i < result.nodes.size(); ++i) {
            std::vector<int> path;
            int cur = static_cast<int>(i);
            while (cur != result.root_id &&
                   parent_edge[static_cast<std::size_t>(cur)] >= 0) {
                path.push_back(
                    parent_edge[static_cast<std::size_t>(cur)]);
                cur = parent_node[static_cast<std::size_t>(cur)];
                if (cur < 0) break;
            }
            std::reverse(path.begin(), path.end());
            result.nodes[i].path_edges = std::move(path);
        }

        std::sort(issues_.begin(), issues_.end(),
                  [](const Issue& a, const Issue& b) {
                      if (a.bank != b.bank) return a.bank < b.bank;
                      if (a.pc != b.pc) return a.pc < b.pc;
                      if (static_cast<int>(a.kind) != static_cast<int>(b.kind)) {
                          return static_cast<int>(a.kind) <
                                 static_cast<int>(b.kind);
                      }
                      return a.reason < b.reason;
                  });
        result.issues = issues_;
        result.complete = issues_.empty();
        result.positions_created = nodes_.size();
    }
};

int codeFetchCb(void* user_data, uint8_t* byte_out) {
    CodeFetchCtx* ctx = static_cast<CodeFetchCtx*>(user_data);
    ByteOrigin origin;
    uint8_t b = 0;
    if (!ctx->analyzer->readCodeByte(ctx->addr, ctx->bank, &b, &origin)) {
        return 1;
    }
    *byte_out = b;
    ctx->origins.push_back(origin);
    ctx->addr = static_cast<uint16_t>(ctx->addr + 1); /* 16-bit wrap */
    return 0;
}

} /* namespace */

AnalyzeResult analyzeBankCfg(const MemoryImage& image, const Options& options) {
    Analyzer analyzer(image, options);
    return analyzer.run();
}

} /* namespace bankcfg */

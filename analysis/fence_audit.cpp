/*
 * fence_audit.cpp - rvaudit::analyze implementation.
 *
 * Complete-state BFS over the single-hart dual-view protocol model described
 * in checks/model_contract.md. Decoding goes through the production bounded
 * entry rv_decode64_bounded (src/riscv-disas.c); this file only implements
 * the protocol state machine and the supported instruction subset.
 */

#include "analysis/fence_audit.h"

#include "riscv-disas.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rvaudit {
namespace {

constexpr size_t kMaxImageBytes = 256;
constexpr size_t kMaxStates = 200000;

struct Reg {
    bool known = false;
    uint64_t value = 0;
};

/* A complete semantic state. The walked path is deliberately not part of
 * the state key: the same semantic state reached via different paths is
 * deduplicated. */
struct State {
    size_t pc = 0;  /* image-relative offset of the next fetch */
    std::array<Reg, 32> reg{};
    std::vector<uint8_t> data;       /* D: latest data view */
    std::vector<uint8_t> fetch;      /* I: published instruction view */
    std::vector<int32_t> dirtySrc;  /* last store offset per byte; -1 clean */
    std::vector<size_t> bestPath;    /* best (shortest, then lex) trail */
};

struct QueueItem {
    size_t index;
};

struct HazardCandidate {
    std::vector<size_t> path;
    size_t byteOffset = 0;
    size_t storeOffset = 0;
    uint8_t instructionByte = 0;
    uint8_t dataByte = 0;
};

struct Transition {
    bool pending = false;
    std::string reason;
    State next;
};

void appendU64(std::string& key, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        key.push_back(static_cast<char>((value >> (8 * i)) & 0xffu));
    }
}

void appendI32(std::string& key, int32_t value) {
    appendU64(key, static_cast<uint64_t>(static_cast<uint32_t>(value)));
}

/* Canonical byte serialization of the complete semantic state. */
std::string stateKey(const State& s) {
    std::string key;
    key.reserve(16 + 32 * 9 + s.data.size() * 2 + s.dirtySrc.size() * 4);
    appendU64(key, static_cast<uint64_t>(s.pc));
    for (const Reg& r : s.reg) {
        key.push_back(r.known ? '\1' : '\0');
        appendU64(key, r.value);
    }
    key.append(reinterpret_cast<const char*>(s.data.data()), s.data.size());
    key.append(reinterpret_cast<const char*>(s.fetch.data()), s.fetch.size());
    for (int32_t src : s.dirtySrc) {
        appendI32(key, src);
    }
    return key;
}

bool regKnown(const State& s, unsigned reg) {
    return reg == 0 || s.reg[reg].known;
}

uint64_t regValue(const State& s, unsigned reg) {
    return reg == 0 ? 0 : s.reg[reg].value;
}

void setReg(State& s, unsigned reg, uint64_t value) {
    if (reg != 0) {
        s.reg[reg].known = true;
        s.reg[reg].value = value;
    }
}

void setUnknown(State& s, unsigned reg) {
    if (reg != 0) {
        s.reg[reg] = Reg{};
    }
}

uint64_t signExtendImm(int32_t imm) {
    return static_cast<uint64_t>(static_cast<int64_t>(imm));
}

/* Map a runtime virtual address into [base, base + imageSize). */
bool mapImageAddress(uint64_t address, uint64_t base, size_t imageSize,
                     size_t& offset) {
    if (address < base) {
        return false;
    }
    uint64_t delta = address - base;
    if (delta >= static_cast<uint64_t>(imageSize)) {
        return false;
    }
    offset = static_cast<size_t>(delta);
    return true;
}

uint64_t readLittleEndian(const std::vector<uint8_t>& view, size_t offset,
                          unsigned width) {
    uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        value |= static_cast<uint64_t>(view[offset + i]) << (8 * i);
    }
    return value;
}

uint64_t signExtendLoad(uint64_t raw, unsigned width) {
    if (width == 1) {
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(raw)));
    }
    if (width == 2) {
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(raw)));
    }
    if (width == 4) {
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(raw)));
    }
    return raw;
}

std::string offsetText(size_t offset) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%zu", offset);
    return std::string(buffer);
}

/*
 * Execute one already-fetched and byte-checked instruction. The instruction
 * was decoded from the I view with the production decoder; `length` is its
 * final 2 or 4 byte length. Returns zero or more transitions: normally one
 * successor, a pending marker for a path that cannot be modeled, or no
 * transitions for EBREAK (normal path termination). Unknown-condition branches
 * yield two transitions (one per arm; an out-of-range arm is pending).
 */
std::vector<Transition> executeInstruction(const State& current,
                                            const rv_decode& dec,
                                            size_t length,
                                            uint64_t base,
                                            size_t imageSize) {
    std::vector<Transition> transitions;
    const size_t pc = current.pc;
    const unsigned op = static_cast<unsigned>(dec.op);

    auto addPending = [&](const std::string& reason) {
        Transition t;
        t.pending = true;
        t.reason = reason;
        transitions.push_back(std::move(t));
    };
    auto addSuccessor = [&](State next) {
        Transition t;
        t.pending = false;
        t.next = std::move(next);
        transitions.push_back(std::move(t));
    };
    /* Straight-line instructions continue at pc + final instruction length. */
    auto addFallthrough = [&](State next) {
        next.pc = pc + length;
        addSuccessor(std::move(next));
    };
    auto targetTransition = [&](int64_t target) -> Transition {
        Transition t;
        if (target < 0 || static_cast<uint64_t>(target) >= imageSize) {
            t.pending = true;
            t.reason = "computed pc out of image at offset " + offsetText(pc) +
                       " target=" + std::to_string(target);
            return t;
        }
        size_t targetOffset = static_cast<size_t>(target);
        if ((targetOffset & 1U) != 0) {
            t.pending = true;
            t.reason = "odd target pc at offset " + offsetText(pc) +
                       " target=" + offsetText(targetOffset);
            return t;
        }
        State next = current;
        next.pc = targetOffset;
        t.pending = false;
        t.next = std::move(next);
        return t;
    };

    switch (dec.op) {
    case rv_op_ebreak:
        /* Normal termination of this path; no successor. */
        return transitions;

    case rv_op_fence:
        /* Ordinary FENCE orders memory but does not publish the data view. */
        addFallthrough(current);
        return transitions;

    case rv_op_fence_i: {
        /* FENCE.I publishes D into I and clears every dirty source. */
        State next = current;
        next.fetch = next.data;
        std::fill(next.dirtySrc.begin(), next.dirtySrc.end(), int32_t{-1});
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_lui: {
        State next = current;
        setReg(next, dec.rd, signExtendImm(dec.imm));
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_auipc: {
        State next = current;
        uint64_t actualPc = base + static_cast<uint64_t>(pc);
        setReg(next, dec.rd, actualPc + signExtendImm(dec.imm));
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_addi: {
        State next = current;
        if (regKnown(current, dec.rs1)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) + signExtendImm(dec.imm));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_add: {
        State next = current;
        if (regKnown(current, dec.rs1) && regKnown(current, dec.rs2)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) + regValue(current, dec.rs2));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_sub: {
        State next = current;
        if (regKnown(current, dec.rs1) && regKnown(current, dec.rs2)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) - regValue(current, dec.rs2));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_andi: {
        State next = current;
        if (regKnown(current, dec.rs1)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) & signExtendImm(dec.imm));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_ori: {
        State next = current;
        if (regKnown(current, dec.rs1)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) | signExtendImm(dec.imm));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_xori: {
        State next = current;
        if (regKnown(current, dec.rs1)) {
            setReg(next, dec.rd,
                   regValue(current, dec.rs1) ^ signExtendImm(dec.imm));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_slli:
    case rv_op_srli: {
        State next = current;
        unsigned shift = static_cast<unsigned>(dec.imm) & 0x3fu;
        if (regKnown(current, dec.rs1)) {
            uint64_t value = regValue(current, dec.rs1);
            setReg(next, dec.rd,
                   op == rv_op_slli ? (value << shift) : (value >> shift));
        } else {
            setUnknown(next, dec.rd);
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_lb:
    case rv_op_lbu:
    case rv_op_lh:
    case rv_op_lhu:
    case rv_op_lw:
    case rv_op_lwu:
    case rv_op_ld: {
        unsigned width;
        bool signedLoad;
        switch (dec.op) {
        case rv_op_lb:  width = 1; signedLoad = true;  break;
        case rv_op_lbu: width = 1; signedLoad = false; break;
        case rv_op_lh:  width = 2; signedLoad = true;  break;
        case rv_op_lhu: width = 2; signedLoad = false; break;
        case rv_op_lw:  width = 4; signedLoad = true;  break;
        case rv_op_lwu: width = 4; signedLoad = false; break;
        default:        width = 8; signedLoad = false; break;  /* ld */
        }
        if (!regKnown(current, dec.rs1)) {
            addPending("load address unknown at offset " + offsetText(pc));
            return transitions;
        }
        uint64_t address =
            regValue(current, dec.rs1) + signExtendImm(dec.imm);
        size_t offset;
        if (!mapImageAddress(address, base, imageSize, offset) ||
            offset + width > imageSize) {
            addPending("load outside image at offset " + offsetText(pc) +
                       " address=" + std::to_string(address) +
                       " width=" + std::to_string(width));
            return transitions;
        }
        uint64_t raw = readLittleEndian(current.data, offset, width);
        uint64_t value = signedLoad ? signExtendLoad(raw, width) : raw;
        State next = current;
        setReg(next, dec.rd, value);
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_sb:
    case rv_op_sh:
    case rv_op_sw:
    case rv_op_sd: {
        unsigned width;
        switch (dec.op) {
        case rv_op_sb: width = 1; break;
        case rv_op_sh: width = 2; break;
        case rv_op_sw: width = 4; break;
        default:       width = 8; break;  /* sd */
        }
        if (!regKnown(current, dec.rs1)) {
            addPending("store address unknown at offset " + offsetText(pc));
            return transitions;
        }
        if (!regKnown(current, dec.rs2)) {
            addPending("store value unknown at offset " + offsetText(pc));
            return transitions;
        }
        uint64_t address =
            regValue(current, dec.rs1) + signExtendImm(dec.imm);
        size_t offset;
        if (!mapImageAddress(address, base, imageSize, offset) ||
            offset + width > imageSize) {
            addPending("store outside image at offset " + offsetText(pc) +
                       " address=" + std::to_string(address) +
                       " width=" + std::to_string(width));
            return transitions;
        }
        /* Validate the whole range and both known operands before mutating. */
        State next = current;
        uint64_t value = regValue(current, dec.rs2);
        for (unsigned i = 0; i < width; ++i) {
            size_t byteOffset = offset + i;
            uint8_t written =
                static_cast<uint8_t>((value >> (8 * i)) & 0xffu);
            next.data[byteOffset] = written;
            if (written == next.fetch[byteOffset]) {
                next.dirtySrc[byteOffset] = -1;
            } else {
                /* Rewriting the same dirty value still refreshes the source. */
                next.dirtySrc[byteOffset] = static_cast<int32_t>(pc);
            }
        }
        addFallthrough(std::move(next));
        return transitions;
    }

    case rv_op_beq:
    case rv_op_bne:
    case rv_op_bltu:
    case rv_op_bgeu: {
        int taken = -1;  /* -1 = condition unknown */
        unsigned rs1 = static_cast<unsigned>(dec.rs1);
        unsigned rs2 = static_cast<unsigned>(dec.rs2);
        if (rs1 == rs2) {
            /* Same register identity is preserved even when its value is
             * unknown: equality/unsigned comparison with itself is fixed. */
            switch (dec.op) {
            case rv_op_beq:  taken = 1; break;
            case rv_op_bne:   taken = 0; break;
            case rv_op_bltu:  taken = 0; break;
            case rv_op_bgeu:  taken = 1; break;
            default:          taken = -1; break;
            }
        } else if (regKnown(current, rs1) && regKnown(current, rs2)) {
            uint64_t x = regValue(current, rs1);
            uint64_t y = regValue(current, rs2);
            bool condition = false;
            switch (dec.op) {
            case rv_op_beq:  condition = (x == y); break;
            case rv_op_bne:  condition = (x != y); break;
            case rv_op_bltu: condition = (x < y); break;
            case rv_op_bgeu: condition = (x >= y); break;
            default: break;
            }
            taken = condition ? 1 : 0;
        }
        int64_t takenTarget =
            static_cast<int64_t>(pc) + static_cast<int64_t>(dec.imm);
        int64_t fallthroughTarget =
            static_cast<int64_t>(pc) + static_cast<int64_t>(length);
        if (taken == 1) {
            transitions.push_back(targetTransition(takenTarget));
        } else if (taken == 0) {
            transitions.push_back(targetTransition(fallthroughTarget));
        } else {
            /* Unknown condition: explore both arms. */
            transitions.push_back(targetTransition(takenTarget));
            transitions.push_back(targetTransition(fallthroughTarget));
        }
        return transitions;
    }

    case rv_op_jal: {
        /* Target is computed from the old state before the link is written. */
        int64_t target =
            static_cast<int64_t>(pc) + static_cast<int64_t>(dec.imm);
        Transition targetStep = targetTransition(target);
        if (!targetStep.pending) {
            State next = std::move(targetStep.next);
            setReg(next, dec.rd, base + static_cast<uint64_t>(pc) + length);
            targetStep.next = std::move(next);
        }
        transitions.push_back(std::move(targetStep));
        return transitions;
    }

    case rv_op_jalr: {
        if (!regKnown(current, dec.rs1)) {
            addPending("jalr rs1 unknown at offset " + offsetText(pc));
            return transitions;
        }
        uint64_t targetAddress =
            (regValue(current, dec.rs1) + signExtendImm(dec.imm)) & ~1ULL;
        size_t targetOffset;
        if (!mapImageAddress(targetAddress, base, imageSize, targetOffset)) {
            addPending("jalr target outside image at offset " +
                       offsetText(pc) + " target=" +
                       std::to_string(targetAddress));
            return transitions;
        }
        State next = current;
        next.pc = targetOffset;
        setReg(next, dec.rd, base + static_cast<uint64_t>(pc) + length);
        addSuccessor(std::move(next));
        return transitions;
    }

    default:
        addPending("unsupported instruction at offset " + offsetText(pc) +
                   " op=" + std::to_string(op));
        return transitions;
    }
}

bool pathLess(const std::vector<size_t>& a, const std::vector<size_t>& b) {
    if (a.size() != b.size()) {
        return a.size() < b.size();
    }
    return a < b;
}

Report makeInvalid(size_t imageSize, std::string reason) {
    Report report;
    report.status = Status::Invalid;
    report.fetch_offset = imageSize;
    report.store_offset = imageSize;
    report.byte_offset = imageSize;
    report.reason = std::move(reason);
    return report;
}

}  // namespace

Report analyze(const std::vector<uint8_t>& image,
               uint64_t base,
               size_t entry,
               size_t maxStates) {
    const size_t imageSize = image.size();

    if (imageSize < 2 || imageSize > kMaxImageBytes ||
        (imageSize & 1U) != 0) {
        return makeInvalid(imageSize,
            "image size must be an even number of bytes in [2,256]");
    }
    if ((base & 1ULL) != 0) {
        return makeInvalid(imageSize, "base must be even");
    }
    if (base > UINT64_MAX - static_cast<uint64_t>(imageSize)) {
        return makeInvalid(imageSize, "base + image size overflows uint64");
    }
    if (entry >= imageSize || (entry & 1U) != 0) {
        return makeInvalid(imageSize, "entry must be an even offset inside the image");
    }
    if (maxStates < 1 || maxStates > kMaxStates) {
        return makeInvalid(imageSize, "max_states must be in [1,200000]");
    }

    State initial;
    initial.pc = entry;
    initial.data = image;
    initial.fetch = image;
    initial.dirtySrc.assign(imageSize, int32_t{-1});
    initial.reg.fill(Reg{});
    initial.reg[0] = Reg{true, 0};
    initial.bestPath.clear();

    std::vector<State> states;
    states.reserve(maxStates);
    std::unordered_map<std::string, size_t> visited;
    visited.reserve(maxStates * 2 + 1);
    std::vector<QueueItem> queue;
    queue.reserve(maxStates);
    size_t queueHead = 0;

    states.push_back(std::move(initial));
    visited.emplace(stateKey(states[0]), 0);
    queue.push_back(QueueItem{0});

    size_t explored = 0;
    std::vector<HazardCandidate> hazards;
    std::string pendingReason;
    std::vector<size_t> pendingPath;

    bool budgetExceeded = false;
    std::string budgetReason;
    std::vector<size_t> budgetPath;

    while (queueHead < queue.size() && !budgetExceeded) {
        const size_t stateIndex = queue[queueHead++].index;
        State state = states[stateIndex];  /* working copy; states are immutable */
        ++explored;

        /* Path of fetch offsets including the fetch at this state's PC. */
        std::vector<size_t> currentPath = state.bestPath;
        currentPath.push_back(state.pc);

        /* Bounded structured fetch from the published I view only. */
        const size_t available = imageSize - state.pc;
        rv_decode decoded;
        size_t instructionLength = 0;
        int decodeResult = rv_decode64_bounded(
            state.fetch.data() + state.pc, available,
            base + static_cast<uint64_t>(state.pc), &decoded,
            &instructionLength);

        if (decodeResult == -2) {
            if (pendingReason.empty()) {
                pendingReason = "truncated instruction fetch at offset " +
                                offsetText(state.pc);
                pendingPath = currentPath;
            }
            continue;
        }
        if (decodeResult == -3) {
            if (pendingReason.empty()) {
                pendingReason = "illegal instruction or unsupported length "
                                "at offset " + offsetText(state.pc);
                pendingPath = currentPath;
            }
            continue;
        }
        if (decodeResult != 0) {
            if (pendingReason.empty()) {
                pendingReason = "bounded decoder failed at offset " +
                                offsetText(state.pc) + " rc=" +
                                std::to_string(decodeResult);
                pendingPath = currentPath;
            }
            continue;
        }

        /* Compare exactly the bytes covered by the final instruction length. */
        size_t differingByte = imageSize;
        for (size_t k = 0; k < instructionLength; ++k) {
            size_t byteOffset = state.pc + k;
            if (state.data[byteOffset] != state.fetch[byteOffset]) {
                differingByte = byteOffset;
                break;  /* ascending scan: first is the minimal position */
            }
        }

        if (differingByte != imageSize) {
            HazardCandidate candidate;
            candidate.path = currentPath;
            candidate.byteOffset = differingByte;
            candidate.instructionByte = state.fetch[differingByte];
            candidate.dataByte = state.data[differingByte];
            int32_t source = state.dirtySrc[differingByte];
            candidate.storeOffset = source < 0 ? 0 : static_cast<size_t>(source);
            hazards.push_back(std::move(candidate));
            /* This path stops at the unsynchronized fetch. */
            continue;
        }

        std::vector<Transition> transitions =
            executeInstruction(state, decoded, instructionLength, base,
                              imageSize);

        std::vector<State> successors;
        for (Transition& transition : transitions) {
            if (transition.pending) {
                if (pendingReason.empty()) {
                    pendingReason = std::move(transition.reason);
                    pendingPath = currentPath;
                }
            } else {
                successors.push_back(std::move(transition.next));
            }
        }

        /* Same-parent successors enter the queue by ascending target offset. */
        std::sort(successors.begin(), successors.end(),
                  [](const State& a, const State& b) { return a.pc < b.pc; });

        for (State& successor : successors) {
            successor.bestPath = currentPath;
            std::string key = stateKey(successor);
            if (visited.find(key) != visited.end()) {
                /* Semantically identical complete state: dedup ends loops.
                 * The walked path is not part of the state. */
                continue;
            }
            if (states.size() >= maxStates) {
                /* Accepting this would be the (maxStates+1)-th distinct state. */
                budgetExceeded = true;
                budgetReason = "state_budget: accepted " +
                               std::to_string(states.size()) + " distinct states, "
                               "limit " + std::to_string(maxStates);
                budgetPath = currentPath;
                break;
            }
            size_t newIndex = states.size();
            states.push_back(std::move(successor));
            visited.emplace(std::move(key), newIndex);
            queue.push_back(QueueItem{newIndex});
        }
    }

    if (budgetExceeded) {
        Report report;
        report.status = Status::Incomplete;
        report.fetch_offset = imageSize;
        report.store_offset = imageSize;
        report.byte_offset = imageSize;
        report.explored = explored;
        report.path = std::move(budgetPath);
        report.reason = std::move(budgetReason);
        return report;
    }

    if (!hazards.empty()) {
        const HazardCandidate* best = &hazards[0];
        for (const HazardCandidate& candidate : hazards) {
            if (pathLess(candidate.path, best->path)) {
                best = &candidate;
            }
        }
        Report report;
        report.status = Status::Hazard;
        report.fetch_offset = best->path.back();
        report.store_offset = best->storeOffset;
        report.byte_offset = best->byteOffset;
        report.explored = explored;
        report.instruction_byte = best->instructionByte;
        report.data_byte = best->dataByte;
        report.path = best->path;
        report.reason.clear();
        return report;
    }

    if (!pendingReason.empty()) {
        Report report;
        report.status = Status::Incomplete;
        report.fetch_offset = imageSize;
        report.store_offset = imageSize;
        report.byte_offset = imageSize;
        report.explored = explored;
        report.path = std::move(pendingPath);
        report.reason = std::move(pendingReason);
        return report;
    }

    Report report;
    report.status = Status::Clean;
    report.fetch_offset = imageSize;
    report.store_offset = imageSize;
    report.byte_offset = imageSize;
    report.explored = explored;
    return report;
}

}  // namespace rvaudit

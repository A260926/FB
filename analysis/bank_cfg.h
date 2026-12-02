#ifndef BANK_CFG_H
#define BANK_CFG_H

/*
    bank_cfg.h - conservative reachability analysis for bank-switched 6502
    controller firmware.

    Memory map (fixed by the task):
        $C000-$FFFF : one fixed 16 KiB ROM (file offset addr - $C000)
        $8000-$BFFF : the currently selected 16 KiB bank
                      (file offset addr - $8000)
        $0000-$00FF : 256 zero-page bytes, tracked as abstract constants
                      or unknown
        $0100-$01FF : hardware stack page (explicit writes are a pending
                      unsupported_stack_write; JSR/RTS use the modelled
                      return stack instead)
        $5FF0       : bank register; a write selects value & (bank_count-1)
        $5FF1       : read always unknown
        all other RAM reads are unknown

    A *position* is (current bank, logical PC, complete return-address stack).
    The root entry (a ROM address) starts with an empty return stack which
    does not consume the caller-configured depth (1..8).

    The graph is a conservative possible-reachability graph: abstract cells
    carry either one constant or "unknown"; merging predecessors keeps a
    constant only when all incoming constants agree. Known constants and
    known branches are still propagated precisely (a known conditional takes
    one side only), while unknown conditions explore both sides.

    All data in AnalyzeResult is owned by the result; the analyzer never
    stores pointers into the caller's images.
*/

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bankcfg {

constexpr std::size_t kFixedRomSize = 0x4000; /* 16 KiB */
constexpr std::size_t kBankSize = 0x4000;     /* 16 KiB */
constexpr std::size_t kZpSize = 256;
constexpr uint16_t kFixedRomBase = 0xC000;
constexpr uint16_t kBankWindowBase = 0x8000;
constexpr uint16_t kBankRegisterAddr = 0x5FF0;
constexpr uint16_t kBankStatusAddr = 0x5FF1;
constexpr uint16_t kStackPageBase = 0x0100;
constexpr uint16_t kStackPageEnd = 0x01FF;

/* Raw images read from disk (or built by a caller). fixed must be exactly
   kFixedRomSize bytes; banks must contain 1, 2, 4, 8 or 16 vectors, each
   exactly kBankSize bytes. */
struct MemoryImage {
    std::vector<uint8_t> fixed;
    std::vector<std::vector<uint8_t>> banks;
};

/* Initial zero-page contents. A byte is only a known constant when its
   `known` flag is set; otherwise the cell starts unknown. */
struct InitialZp {
    std::array<uint8_t, kZpSize> values{};
    std::array<uint8_t, kZpSize> known{};
};

struct Options {
    uint16_t entry = kFixedRomBase; /* root entry, must be in $C000-$FFFF */
    uint8_t initial_bank = 0;      /* must be < image.banks.size() */
    InitialZp zp;                  /* all cells unknown by default */
    int max_return_depth = 8;     /* JSR nesting limit, 1..8 */
    std::size_t max_positions = 200000; /* distinct positions (nodes) cap */
};

/* One abstract cell: either a single known constant or unknown (bottom of
   the flat lattice). */
struct AbstractCell {
    bool known = false;
    uint8_t value = 0;
};

/* Abstract entry state of a position. A/X/Y and the N/Z/C flags plus all
   256 zero-page bytes are propagated independently. Other flags and the
   stack pointer are intentionally not tracked. */
struct AbstractState {
    AbstractCell a;
    AbstractCell x;
    AbstractCell y;
    AbstractCell n;
    AbstractCell z;
    AbstractCell c;
    std::array<AbstractCell, kZpSize> zp{};
};

/* Origin of one actual encoding byte: which input file and offset supplied
   it. Exactly one of in_fixed / bank_index is meaningful. */
struct ByteOrigin {
    uint8_t byte = 0;
    bool in_fixed = false;       /* true: fixed ROM file */
    int bank_index = -1;         /* bank file index when !in_fixed */
    uint32_t file_offset = 0;    /* offset inside that 16 KiB file */
};

enum class EdgeKind {
    Sequential,       /* ordinary fall-through (next instruction) */
    Jump,             /* unconditional JMP absolute / indirect */
    BranchTaken,     /* conditional branch, condition held */
    BranchNotTaken,  /* conditional branch, condition failed */
    Call,            /* JSR */
    Return,          /* RTS */
    BankSwitch       /* write to $5FF0 */
};

const char* edgeKindName(EdgeKind kind);

enum class IssueKind {
    UnsupportedOpcode,       /* opcode outside the analysed subset */
    UnsupportedStackWrite,  /* explicit STA/STX/STY abs to $0100-$01FF */
    UnresolvedIndirect,     /* JMP () pointer byte unknown */
    JumpToRam,              /* control transfer target outside ROM/bank windows */
    MissingEncoding,        /* instruction bytes not backed by an image */
    EmptyStackReturn,       /* RTS with empty modelled return stack */
    ReturnDepthLimit,       /* JSR would exceed max_return_depth */
    PositionLimit,          /* max_positions reached */
    BadConfig               /* invalid options/image */
};

const char* issueKindName(IssueKind kind);

struct Edge {
    int id = -1;
    int from = -1;           /* node id */
    int to = -1;             /* node id */
    EdgeKind kind = EdgeKind::Sequential;
    uint16_t address = 0;    /* relevant target / fall-through address */
    uint16_t return_address = 0; /* Call: pushed RA; Return: popped RA */
    int old_bank = -1;       /* BankSwitch only */
    int new_bank = -1;       /* BankSwitch only */
    std::string note;        /* human readable detail */
};

struct Issue {
    IssueKind kind = IssueKind::UnsupportedOpcode;
    int bank = -1;           /* location bank register */
    uint16_t pc = 0;         /* location logical PC */
    uint8_t opcode = 0;      /* instruction opcode when applicable */
    std::string reason;      /* readable explanation including addresses */
};

struct Node {
    int id = -1;
    int bank = 0;                          /* bank register at position */
    uint16_t pc = 0;                        /* logical instruction address */
    std::vector<uint16_t> return_stack;     /* full return-address stack */
    uint8_t opcode = 0;
    uint8_t length = 0;                     /* decoded instruction length */
    uint8_t mode = 0;                       /* m6502dasm_mode_t value */
    std::string mnemonic;
    std::vector<ByteOrigin> encoding;       /* actual bytes + origins */
    AbstractState state;                    /* final merged entry state */
    std::vector<int> path_edges;            /* edge ids root -> this node */
    bool decode_failed = false;             /* encoding could not be fully read */
};

struct AnalyzeResult {
    bool complete = true;
    int root_id = -1;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Issue> issues;
    std::size_t positions_created = 0;

    /* Find the node for an exact position key, or nullptr. The result keeps
       all nodes sorted by (bank, pc, return stack). */
    const Node* findNode(int bank,
                         uint16_t pc,
                         const std::vector<uint16_t>& return_stack) const;
    const Node* findNode(int bank, uint16_t pc) const;

    /* One-line summary, e.g. "complete=1 nodes=10 edges=9 issues=0". */
    std::string summaryLine() const;
};

/* Run the static bank-aware reachability analysis. The call is synchronous
   and never invokes the m6502 tick/execution trace. The returned result is
   fully independent of `image` and `options`. */
AnalyzeResult analyzeBankCfg(const MemoryImage& image, const Options& options);

/* Read a raw 16 KiB image file into a vector. Returns false and fills error
   on failure (missing file / unreadable). Size validation against the
   expected 16 KiB is the caller's/analyzer's job but this reports the size
   via out_size when requested. */
bool readRawImageFile(const std::string& path,
                      std::vector<uint8_t>& out,
                      std::string& error);

} /* namespace bankcfg */

#endif /* BANK_CFG_H */

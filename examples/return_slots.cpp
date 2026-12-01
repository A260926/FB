// Command-line consumer of stackaudit::analyze.
//
// Usage: return_slots <raw-code-file>
//
// Reads the file as raw x86-64 machine-code bytes (never executes them), runs
// the return-slot analysis with entry offset 0 and default options, and
// prints one machine-checkable report line:
//
//   RETURN_DEMO status=<Safe|Corrupt|Incomplete|Invalid> fault_pc=<n>
//               call_pc=<n> slot_offset=<n> witness=<comma list>
//
// A second RETURN_DETAIL line carries the reason and processed-state count.
// The process exits 0 whenever the input was read and analyzed (including
// Corrupt/Incomplete); it exits 2 only for usage / file problems.

#include "analysis/return_slots.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

const char *status_name(stackaudit::Status s) {
    switch (s) {
        case stackaudit::Status::Safe: return "Safe";
        case stackaudit::Status::Corrupt: return "Corrupt";
        case stackaudit::Status::Incomplete: return "Incomplete";
        case stackaudit::Status::Invalid: return "Invalid";
    }
    return "Unknown";
}

const char *reason_name(stackaudit::Reason r) {
    switch (r) {
        case stackaudit::Reason::None: return "None";
        case stackaudit::Reason::ReturnBytes: return "ReturnBytes";
        case stackaudit::Reason::StackPivot: return "StackPivot";
        case stackaudit::Reason::Unsupported: return "Unsupported";
        case stackaudit::Reason::Limit: return "Limit";
        case stackaudit::Reason::OutOfRange: return "OutOfRange";
        case stackaudit::Reason::Decode: return "Decode";
    }
    return "Unknown";
}

std::string witness_list(const std::vector<std::size_t> &w) {
    std::string out;
    for (std::size_t i = 0; i < w.size(); ++i) {
        if (i) out.push_back(',');
        out += std::to_string(w[i]);
    }
    return out;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fputs("usage: return_slots <raw-code-file>\n", stderr);
        return 2;
    }

    std::ifstream file(argv[1], std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "return_slots: cannot open %s\n", argv[1]);
        return 2;
    }
    std::vector<std::uint8_t> code((std::istreambuf_iterator<char>(file)),
                                   std::istreambuf_iterator<char>());
    if (!file.eof() && file.fail()) {
        std::fprintf(stderr, "return_slots: failed reading %s\n", argv[1]);
        return 2;
    }

    stackaudit::Report r =
        stackaudit::analyze(code.data(), code.size(), 0, stackaudit::Options{});

    std::printf("RETURN_DEMO status=%s fault_pc=%zu call_pc=%zu slot_offset=%d "
                "witness=%s\n",
                status_name(r.status), r.fault_pc, r.call_pc, r.slot_offset,
                witness_list(r.witness).c_str());
    std::printf("RETURN_DETAIL reason=%s states=%zu bytes=%zu\n",
                reason_name(r.reason), r.states, code.size());
    return 0;
}

// Command-line entry point for the DWARF layout comparison module.
// Usage: layout_compare LEFT_ELF LEFT_ROOT_DIE RIGHT_ELF RIGHT_ROOT_DIE
// The two DIE arguments are byte offsets inside each .debug_info section.
// Exactly one line is printed: compatible, incompatible or indeterminate.
// Hard format errors terminate with a non-zero status after a diagnostic.
#include "layout_compare.hh"
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

namespace {
const char *verdictName(dwarf_layout::Verdict v) {
    switch (v) {
    case dwarf_layout::Verdict::compatible:
        return "compatible";
    case dwarf_layout::Verdict::incompatible:
        return "incompatible";
    case dwarf_layout::Verdict::indeterminate:
        return "indeterminate";
    }
    return "indeterminate";
}

std::uint64_t parseOffset(const char *text) {
    std::size_t consumed = 0;
    std::string s(text);
    int base = 10;
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0)
        base = 16;
    unsigned long long v = std::stoull(s, &consumed, base);
    if (consumed != s.size())
        throw std::runtime_error("invalid DIE offset: " + s);
    return static_cast<std::uint64_t>(v);
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 5) {
        std::cerr << "usage: " << (argc ? argv[0] : "layout_compare")
                  << " LEFT_ELF LEFT_ROOT_DIE RIGHT_ELF RIGHT_ROOT_DIE\n";
        return 2;
    }
    try {
        std::uint64_t left_off = parseOffset(argv[2]);
        std::uint64_t right_off = parseOffset(argv[4]);
        dwarf_layout::Comparison c =
            dwarf_layout::compare(argv[1], left_off, argv[3], right_off);
        // All three verdicts are successful outcomes; only failures exit
        // non-zero so harnesses running under set -e keep working.
        std::cout << verdictName(c.verdict) << '\n';
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "error: " << e.what() << '\n';
        return 3;
    }
}

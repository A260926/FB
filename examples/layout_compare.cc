// layout_compare - command line front end for the DWARF layout comparison
// module (src/layout/layout_compare.hh).
//
// Usage:
//   layout_compare <left-elf>  <left-root-die-offset-in-.debug_info> \
//                  <right-elf> <right-root-die-offset-in-.debug_info>
//
// On success it prints exactly one line: compatible, incompatible or
// indeterminate.  It never executes the ELF files and never touches a target
// process; only libdwarf reads the sections.

#include "layout_compare.hh"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

std::uint64_t parseOffset(const char *text, const char *which) {
    if (text == nullptr || *text == '\0')
        throw std::runtime_error(std::string("missing ") + which +
                                 " root DIE offset");
    char *end = nullptr;
    unsigned long long value = std::strtoull(text, &end, 0);
    if (end == text || (end != nullptr && *end != '\0'))
        throw std::runtime_error(std::string("invalid ") + which +
                                 " root DIE offset: " + text);
    return static_cast<std::uint64_t>(value);
}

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

}  // namespace

int main(int argc, char **argv) {
    if (argc != 5) {
        std::cerr << "usage: " << (argc > 0 ? argv[0] : "layout_compare")
                  << " <left-elf> <left-info-die> <right-elf> "
                     "<right-info-die>\n";
        return 2;
    }
    try {
        std::string leftElf = argv[1];
        std::string rightElf = argv[3];
        std::uint64_t leftDie = parseOffset(argv[2], "left");
        std::uint64_t rightDie = parseOffset(argv[4], "right");

        dwarf_layout::Comparison result =
            dwarf_layout::compare(leftElf, leftDie, rightElf, rightDie);

        // The machine-readable contract is a single result name on stdout.
        std::cout << verdictName(result.verdict) << '\n';
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "layout_compare: " << e.what() << '\n';
        return 1;
    }
}

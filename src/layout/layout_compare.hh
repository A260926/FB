#ifndef DWARF_LAYOUT_CONTRACT_HH
#define DWARF_LAYOUT_CONTRACT_HH
#include <cstdint>
#include <string>
#include <vector>
namespace dwarf_layout {
enum class Verdict { compatible, incompatible, indeterminate };
struct Witness {
 std::string path;
 std::uint64_t left_die, right_die;
 std::string reason;
};
struct Comparison { Verdict verdict; std::vector<Witness> witnesses; };
Comparison compare(const std::string &left_elf, std::uint64_t left_info_die,
                   const std::string &right_elf, std::uint64_t right_info_die);
}
#endif

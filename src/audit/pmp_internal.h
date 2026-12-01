#ifndef RV8_AUDIT_PMP_INTERNAL_H
#define RV8_AUDIT_PMP_INTERNAL_H
#include "src/audit/pmp.h"
namespace rv8audit {
inline constexpr uint32_t kAddrMask = 0x3fffffffu;
inline constexpr uint32_t kMstatusMask = (1u << 17) | (3u << 11);
inline constexpr uint32_t kMppMask = 3u << 11;
inline constexpr uint32_t kMprvBit = 1u << 17;
inline constexpr uint64_t kPhysTop = uint64_t(1) << 32;

void validate_state(const State& st);
void validate_ranges(const std::vector<Range>& ranges);

struct Cover { uint64_t lo, hi; };
// Returns false for OFF entries and empty TOR intervals.
bool entry_cover(const State& st, int index, Cover& out);

// Sorted, disjoint, merged copy of the protection ranges (touching is merged).
std::vector<Range> normalize_ranges(const std::vector<Range>& ranges);
}
#endif

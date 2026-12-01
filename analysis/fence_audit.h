/*
 * fence_audit.h - single-hart dual-view instruction/data coherence audit.
 *
 * The analyzer models a small synthetic image with two byte views:
 *   D - the latest data view (stores update this),
 *   I - the published instruction-fetch view (fetches decode from this).
 * Ordinary FENCE keeps both views apart; FENCE.I publishes D into I.
 *
 * This is a conservative protocol model: a Hazard means the model allows an
 * unsynchronized fetch, it does not predict what a particular CPU cache does.
 * The input image is never modified and every call starts from fresh state.
 */

#ifndef RV_AUDIT_FENCE_AUDIT_H
#define RV_AUDIT_FENCE_AUDIT_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rvaudit {

enum class Status {
    Clean,
    Hazard,
    Incomplete,
    Invalid
};

struct Report {
    Status status = Status::Invalid;

    /* For Hazard: image-relative offset of the failing fetch, the store
     * instruction offset that last wrote the dirty byte and the minimal
     * differing byte offset. For every non-Hazard result these three are
     * image.size(). */
    size_t fetch_offset = 0;
    size_t store_offset = 0;
    size_t byte_offset = 0;

    /* Number of distinct semantic states popped and processed. */
    size_t explored = 0;

    /* I-view and D-view byte at byte_offset (0 for non-Hazard). */
    uint8_t instruction_byte = 0;
    uint8_t data_byte = 0;

    /* Hazard: shortest entry-to-fetch instruction-offset sequence.
     * Incomplete: the path leading to the first pending condition.
     * Clean/Invalid: empty. */
    std::vector<size_t> path;

    /* Concrete pending/invalid reason; empty for Clean and Hazard. */
    std::string reason;
};

/*
 * Analyze one local synthetic image.
 *
 * image      : 2..256 bytes, even length (read-only).
 * base       : even runtime virtual start; base + image.size() must not
 *              overflow uint64.
 * entry      : even byte offset inside image.
 * max_states : 1..200000, cap on accepted distinct complete states
 *              (the initial state counts).
 *
 * Returns Status::Invalid for any out-of-contract argument.
 */
Report analyze(const std::vector<uint8_t>& image,
               uint64_t base,
               size_t entry,
               size_t max_states);

}  // namespace rvaudit

#endif  // RV_AUDIT_FENCE_AUDIT_H

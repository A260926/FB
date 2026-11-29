#ifndef CORE_SOURCEENVELOPE_H
#define CORE_SOURCEENVELOPE_H

#include <array>
#include <atomic>
#include <cstdint>

/**
 * A source's active output frame clock. Clocks live in a per-context pool (one
 * per source slot) that is only released when the context is destroyed, so a
 * voice from an older playback can never race a dangling pointer. A playback
 * generation guards against an old voice adding to a newer playback that
 * reuses the same slot.
 */
struct SourceClock {
    std::atomic<std::int64_t> mFrames{0};
    std::atomic<unsigned int> mGeneration{0u};
};

/**
 * A source's gain envelope. Key frame numbers are output frames relative to
 * the start of the current playback of the source. The data is snapshot into
 * the voice's property container, so the mixer only ever reads an immutable
 * copy and never needs to allocate, free, or lock.
 */
struct SourceEnvelope {
    static constexpr unsigned int MaxPoints{256};

    unsigned int mCount{0u};
    std::array<std::int64_t,MaxPoints> mFrames{};
    std::array<float,MaxPoints> mGains{};

    [[nodiscard]] bool empty() const noexcept { return mCount == 0u; }

    /**
     * Gets the envelope gain for the given active output frame. Frames before
     * the first point use the first gain, frames after the last point use the
     * last gain, and frames in between are linearly interpolated. A frame that
     * lands exactly on a point uses that point's gain.
     */
    [[nodiscard]] float gainAt(std::int64_t frame) const noexcept;
};

#endif /* CORE_SOURCEENVELOPE_H */

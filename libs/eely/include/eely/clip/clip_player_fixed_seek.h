#pragma once

#include "eely/clip/clip_cursor.h"
#include "eely/clip/clip_impl_fixed_seek.h"
#include "eely/clip/clip_player_base.h"
#include "eely/skeleton/skeleton_pose.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace eely::internal {
// Counters describing the work a single `clip_player_fixed_seek::play` call did.
struct clip_seek_stats final {
  // Number of stream records actually decoded (a header plus its payload).
  std::size_t decoded_records{0};

  // Number of checkpoint time comparisons performed while selecting a snapshot.
  std::size_t checkpoint_comparisons{0};

  // Number of checkpoints restored (zero or one).
  std::size_t restored_checkpoints{0};
};

// Read-only sizes of the seek index, used to verify the documented bounds.
struct clip_seek_layout final {
  // Number of encoded records in the stream (P).
  std::size_t encoded_records{0};

  // Number of animated component cursors after rest channels are removed (C).
  std::size_t component_count{0};

  // Number of serialized checkpoints (N).
  std::size_t checkpoint_count{0};
};

// Player for clips compressed with `clip_compression_scheme::fixed_seek`.
// The cooked clip is shared read-only: every player keeps its own cursor,
// so several players seeking over the same clip never interfere.
class clip_player_fixed_seek final : public clip_player_base {
public:
  explicit clip_player_fixed_seek(const clip_metadata_fixed_seek& metadata,
                                  std::span<const uint16_t> data);

  [[nodiscard]] float get_duration_s() override;

  // `time_s` must be finite and within [0.0F; duration].
  // Does not allocate heap memory.
  void play(float time_s, skeleton_pose& out_pose) override;

  // Return counters for the last `play` call.
  [[nodiscard]] const clip_seek_stats& get_last_seek_stats() const;

  // Return read-only seek index sizes.
  [[nodiscard]] clip_seek_layout get_seek_layout() const;

private:
  const clip_metadata_fixed_seek& _metadata;
  const std::span<const uint16_t> _data;

  cursor _cursor;
  clip_seek_stats _stats;
};
}  // namespace eely::internal

#pragma once

#include "eely/base/bit_reader.h"
#include "eely/clip/clip_impl_base.h"
#include "eely/clip/clip_impl_fixed.h"
#include "eely/clip/clip_uncooked.h"
#include "eely/skeleton/skeleton.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace eely::internal {
// Sentinel joint index stored in checkpoints when no joint has been read yet.
// Uses the reserved invalid index (fits in `bits_joints_count`), never a real joint.
static constexpr uint32_t fixed_seek_invalid_joint_index{static_cast<uint32_t>(joints_max_count)};

// `clip_compression_scheme::fixed_seek` stores the exact same interleaved uint16_t
// quantized stream as `clip_compression_scheme::fixed` for the same input,
// together with a sparse set of decoding checkpoints.
//
// A checkpoint is a complete, serializable snapshot of the streaming decoder
// (the `cursor` used by the fixed player) right after a prefix of the stream
// has been consumed. A byte offset alone is not enough, because records may
// omit the joint index and/or the time field, and translation, rotation and
// scale each keep their own interpolation interval (two keys per component).
// A full pose is not enough either, because the decoder has to keep both ends
// of every component interval to continue interpolating.
//
// Snapshot contents and the time range each one covers:
//   - `need_time_s` is the time from which the record right after the snapshot
//     becomes *necessary* data. It is the "time to use" of that record,
//     i.e. the previous key time of the component it carries, never the time
//     of its (future) key. A checkpoint with `need_time_s < t` is therefore
//     guaranteed to be a state the forward decoder would already have reached
//     when playing at `t`. Checkpoints are ordered by non-decreasing
//     `need_time_s`, which is what makes the binary search valid.
//   - `data_pos` is the index (in uint16_t elements, not bytes) of the next
//     record to decode.
//   - `last_data_time_s` and `last_data_joint_index` are the carried stream
//     fields needed by records that omit the time/joint header fields.
//   - one `fixed_seek_component_snapshot` per animated component (C of them,
//     at most three per joint after rest channels are removed), holding both
//     ends of the component's interpolation interval.
//
// Checkpoints are taken every 32 consumed records during cooking, when full
// decoding is allowed. For P >= 1 records this produces exactly ceil(P / 32)
// checkpoints (the empty-state one plus one on each 32-record boundary),
// which is within the required ceil(P / 32) + 2 budget. Total checkpoint
// storage is O((C + 1) * (ceil(P / 32) + 1)), where P is the number of
// encoded records (a header together with its time/TRS payload). After
// restoring at most one checkpoint, a player decodes at most 32 more
// records to reach any requested time.

// Snapshot of a single transform component cursor at a checkpoint.
struct fixed_seek_component_snapshot final {
  // Interval times. A negative value means that end of the interval is absent,
  // mirroring `cursor_component`.
  float left_time_s{-1.0F};
  float right_time_s{-1.0F};

  // Interval values. Quaternions use all four slots, float3 components use
  // the first three (the fourth is written as zero).
  float left_value[4]{0.0F, 0.0F, 0.0F, 0.0F};
  float right_value[4]{0.0F, 0.0F, 0.0F, 0.0F};
};

// A single sparse decoding checkpoint.
struct fixed_seek_checkpoint final {
  // Smallest play time (strictly) above which this checkpoint can be restored.
  float need_time_s{0.0F};

  // Index of the next uint16_t record to decode after restoring.
  uint32_t data_pos{0};

  // Carried stream state at `data_pos`.
  float last_data_time_s{-1.0F};
  uint32_t last_data_joint_index{fixed_seek_invalid_joint_index};

  // Full per-component decoder state, in the canonical component order
  // (all translations, then all rotations, then all scales, each in joint order).
  std::vector<fixed_seek_component_snapshot> components;
};

// Metadata for clips compressed with `clip_compression_scheme::fixed_seek`.
// It mirrors the fixed metadata fields (which stay byte-for-byte compatible)
// and only adds the seek index and the layout sizes. It is kept separate so
// that `clip_metadata_fixed` and its `final` contract remain unchanged.
struct clip_metadata_fixed_seek final : public clip_metadata_base {
  // Same per-joint component and range metadata as `clip_metadata_fixed`.
  std::vector<joint_components> joints_components;
  std::vector<joint_range> joints_ranges;

  // Number of encoded records in the stream (P).
  uint32_t encoded_records{0};

  // Number of animated component cursors after rest channels are removed (C).
  uint32_t component_count{0};

  // Sparse decoding checkpoints, ordered by non-decreasing `need_time_s`.
  std::vector<fixed_seek_checkpoint> checkpoints;
};

// Implementation for clips compressed with `clip_compression_scheme::fixed_seek`.
class clip_impl_fixed_seek final : public clip_impl_base {
public:
  explicit clip_impl_fixed_seek(bit_reader& reader);

  explicit clip_impl_fixed_seek(float duration_s,
                                const std::vector<clip_uncooked_track>& tracks,
                                bool is_additive,
                                const skeleton& skeleton);

  void serialize(bit_writer& writer) const override;

  [[nodiscard]] const clip_metadata_base* get_metadata() const override;

  [[nodiscard]] std::unique_ptr<clip_player_base> create_player() const override;

  // Read-only access to the quantized uint16_t stream.
  [[nodiscard]] std::span<const uint16_t> get_data() const;

private:
  clip_metadata_fixed_seek _metadata;
  std::vector<uint16_t> _data;
};
}  // namespace eely::internal

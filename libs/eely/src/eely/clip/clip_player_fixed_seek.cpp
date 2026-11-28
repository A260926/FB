#include "eely/clip/clip_player_fixed_seek.h"

#include "eely/base/base_utils.h"
#include "eely/clip/clip_cooking_none_fixed.h"
#include "eely/clip/clip_cursor.h"
#include "eely/clip/clip_impl_fixed_seek.h"
#include "eely/clip/clip_utils.h"
#include "eely/math/quantization.h"
#include "eely/skeleton/skeleton_pose.h"

#include <gsl/narrow>
#include <gsl/util>

#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

namespace eely::internal {
namespace {
// Restore a float3 component (translation/scale) from a checkpoint snapshot.
void restore_component(cursor_component<float3>& component,
                       const fixed_seek_component_snapshot& snapshot)
{
  component.left_time_s = snapshot.left_time_s;
  component.right_time_s = snapshot.right_time_s;
  component.left = float3{snapshot.left_value[0], snapshot.left_value[1], snapshot.left_value[2]};
  component.right =
      float3{snapshot.right_value[0], snapshot.right_value[1], snapshot.right_value[2]};
}

// Restore a quaternion component (rotation) from a checkpoint snapshot.
void restore_component(cursor_component<quaternion>& component,
                       const fixed_seek_component_snapshot& snapshot)
{
  component.left_time_s = snapshot.left_time_s;
  component.right_time_s = snapshot.right_time_s;
  component.left = quaternion{snapshot.left_value[0], snapshot.left_value[1],
                              snapshot.left_value[2], snapshot.left_value[3]};
  component.right = quaternion{snapshot.right_value[0], snapshot.right_value[1],
                               snapshot.right_value[2], snapshot.right_value[3]};
}
}  // namespace

clip_player_fixed_seek::clip_player_fixed_seek(const clip_metadata_fixed_seek& metadata,
                                               std::span<const uint16_t> data)
    : _metadata{metadata}, _data{data}
{
  cursor_init(_cursor, _metadata.joints_components);
}

float clip_player_fixed_seek::get_duration_s()
{
  return _metadata.duration_s;
}

void clip_player_fixed_seek::play(const float time_s, skeleton_pose& out_pose)
{
  using flags = compression_key_flags;

  EXPECTS(std::isfinite(time_s));
  EXPECTS(time_s >= 0.0F && time_s <= _metadata.duration_s);

  if (_metadata.is_additive) {
    out_pose.reset(skeleton_pose::type::additive);
  }
  else {
    out_pose.reset(skeleton_pose::type::absolute);
  }

  _stats = clip_seek_stats{};

  const std::vector<fixed_seek_checkpoint>& checkpoints{_metadata.checkpoints};
  const gsl::index checkpoints_count{std::ssize(checkpoints)};
  EXPECTS(checkpoints_count > 0);

  // Select the last checkpoint whose next record is necessary strictly before
  // `time_s` (its "time to use" is smaller than `time_s`). This mirrors the
  // strict `right_time_s < time_s` outdated test of the streaming decoder.
  // If none matches (e.g. `time_s == 0.0F`), the empty first checkpoint is used.
  gsl::index low{0};
  gsl::index high{checkpoints_count};

  while (low < high) {
    const gsl::index mid{low + (high - low) / 2};

    ++_stats.checkpoint_comparisons;
    if (checkpoints[mid].need_time_s < time_s) {
      low = mid + 1;
    }
    else {
      high = mid;
    }
  }

  const gsl::index selected_index{low == 0 ? 0 : low - 1};
  const fixed_seek_checkpoint& checkpoint{checkpoints[selected_index]};
  ++_stats.restored_checkpoints;

  // Restore the full decoder state (at most one checkpoint per play).

  _cursor.last_data_pos = checkpoint.data_pos;
  _cursor.last_data_time_s = checkpoint.last_data_time_s;
  _cursor.last_data_joint_index =
      checkpoint.last_data_joint_index == fixed_seek_invalid_joint_index
          ? std::numeric_limits<gsl::index>::max()
          : gsl::narrow<gsl::index>(checkpoint.last_data_joint_index);
  _cursor.last_play_time_s = time_s;

  gsl::index snapshot_index{0};
  for (cursor_component<float3>& component : _cursor.translations) {
    restore_component(component, checkpoint.components[snapshot_index++]);
  }
  for (cursor_component<quaternion>& component : _cursor.rotations) {
    restore_component(component, checkpoint.components[snapshot_index++]);
  }
  for (cursor_component<float3>& component : _cursor.scales) {
    restore_component(component, checkpoint.components[snapshot_index++]);
  }
  EXPECTS(snapshot_index == std::ssize(checkpoint.components));

  // Forward decode from the checkpoint, identical logic to the fixed player.

  gsl::index data_pos{_cursor.last_data_pos};

  gsl::index cursor_translation_index{0};
  gsl::index cursor_rotation_index{0};
  gsl::index cursor_scale_index{0};
  gsl::index metadata_index{0};

  const gsl::index data_size{std::ssize(_data)};

  while (data_pos < data_size) {
    const uint16_t header{_data[data_pos]};

    const bool has_joint_index{has_flag(header, flags::has_joint_index)};
    const bool has_time{has_flag(header, flags::has_time)};
    const bool has_translation{has_flag(header, flags::has_translation)};
    const bool has_rotation{has_flag(header, flags::has_rotation)};
    const bool has_scale{has_flag(header, flags::has_scale)};

    EXPECTS(has_translation || has_rotation || has_scale);

    if (has_joint_index) {
      _cursor.last_data_joint_index = header >> 5;
    }

    cursor_component<float3>* translation{nullptr};
    cursor_component<quaternion>* rotation{nullptr};
    cursor_component<float3>* scale{nullptr};

    bool outdated{false};

    if (has_translation) {
      translation = &get_by_joint_index(_cursor.translations, cursor_translation_index,
                                        _cursor.last_data_joint_index);
      outdated |= cursor_component_is_outdated(*translation, time_s);
    }

    if (has_rotation) {
      rotation = &get_by_joint_index(_cursor.rotations, cursor_rotation_index,
                                     _cursor.last_data_joint_index);
      outdated |= cursor_component_is_outdated(*rotation, time_s);
    }

    if (has_scale) {
      scale = &get_by_joint_index(_cursor.scales, cursor_scale_index,
                                  _cursor.last_data_joint_index);
      outdated |= cursor_component_is_outdated(*scale, time_s);
    }

    if (!outdated) {
      // If this joint is not outdated, others are not as well.
      // This is guaranteed by the sorting.
      break;
    }

    ++_stats.decoded_records;
    ++data_pos;

    if (has_time) {
      _cursor.last_data_time_s = float_dequantize({.data = _data[data_pos],
                                                   .bits_count = 16,
                                                   .range_from = 0.0F,
                                                   .range_length = _metadata.duration_s});
      ++data_pos;
    }

    if (has_translation) {
      const joint_range& joint_metadata{get_by_joint_index(_metadata.joints_ranges, metadata_index,
                                                           _cursor.last_data_joint_index)};

      float_dequantize_params params{.bits_count = 16,
                                     .range_from = joint_metadata.range_translation_from,
                                     .range_length = joint_metadata.range_translation_length};

      params.data = _data[data_pos + 0];
      const float x{float_dequantize(params)};

      params.data = _data[data_pos + 1];
      const float y{float_dequantize(params)};

      params.data = _data[data_pos + 2];
      const float z{float_dequantize(params)};

      data_pos += 3;

      cursor_component_advance(*translation, float3{x, y, z}, _cursor.last_data_time_s);
    }

    if (has_rotation) {
      const quaternion value{quaternion_dequantize(_data.subspan(data_pos, 4))};
      data_pos += 4;

      cursor_component_advance(*rotation, value, _cursor.last_data_time_s);
    }

    if (has_scale) {
      const joint_range& joint_metadata{get_by_joint_index(_metadata.joints_ranges, metadata_index,
                                                           _cursor.last_data_joint_index)};

      float_dequantize_params params{.bits_count = 16,
                                     .range_from = joint_metadata.range_scale_from,
                                     .range_length = joint_metadata.range_scale_length};

      params.data = _data[data_pos + 0];
      const float x{float_dequantize(params)};

      params.data = _data[data_pos + 1];
      const float y{float_dequantize(params)};

      params.data = _data[data_pos + 2];
      const float z{float_dequantize(params)};

      data_pos += 3;

      cursor_component_advance(*scale, float3{x, y, z}, _cursor.last_data_time_s);
    }
  }

  _cursor.last_data_pos = data_pos;

  cursor_calculate_pose(_cursor, time_s, out_pose);
}

const clip_seek_stats& clip_player_fixed_seek::get_last_seek_stats() const
{
  return _stats;
}

clip_seek_layout clip_player_fixed_seek::get_seek_layout() const
{
  return clip_seek_layout{.encoded_records = _metadata.encoded_records,
                          .component_count = _metadata.component_count,
                          .checkpoint_count = _metadata.checkpoints.size()};
}
}  // namespace eely::internal

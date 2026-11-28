#include "eely/clip/clip_impl_fixed_seek.h"

#include "eely/base/base_utils.h"
#include "eely/base/bit_reader.h"
#include "eely/clip/clip_cooking_none_fixed.h"
#include "eely/clip/clip_cursor.h"
#include "eely/clip/clip_player_fixed_seek.h"
#include "eely/clip/clip_utils.h"
#include "eely/math/quantization.h"
#include "eely/math/transform.h"
#include "eely/skeleton/skeleton_utils.h"

#include <gsl/narrow>
#include <gsl/util>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace eely::internal {
namespace {
constexpr gsl::index seek_checkpoint_interval{32};

// Write one cooked key into the uint16_t stream.
// This is the same writer used by `clip_impl_fixed`, so an identical input
// produces an identical quantized stream.
void write_fixed_seek_key(const cooked_key& key,
                          const clip_metadata_fixed_seek& metadata,
                          std::vector<uint16_t>& out_data)
{
  uint16_t flags_and_joint_index{0};
  std::optional<uint16_t> time_s;
  std::optional<std::array<uint16_t, 3>> translation;
  std::optional<std::array<uint16_t, 4>> rotation;
  std::optional<std::array<uint16_t, 3>> scale;

  if (key.joint_index_changed) {
    flags_and_joint_index |= compression_key_flags::has_joint_index;

    static_assert(bits_joints_count <= 11);
    flags_and_joint_index |= gsl::narrow<uint16_t>(key.joint_index << 5);
  }

  if (key.time_s.has_value()) {
    flags_and_joint_index |= compression_key_flags::has_time;

    time_s = float_quantize({.value = key.time_s.value(),
                             .bits_count = 16,
                             .range_from = 0.0F,
                             .range_length = metadata.duration_s});
  }

  EXPECTS(key.translation.has_value() || key.rotation.has_value() || key.scale.has_value());

  auto joint_metadata_iter =
      std::find_if(metadata.joints_ranges.begin(), metadata.joints_ranges.end(),
                   [&key](const joint_range& j) { return j.joint_index == key.joint_index; });

  const joint_range* joint_range{
      joint_metadata_iter == metadata.joints_ranges.end() ? nullptr : &(*joint_metadata_iter)};

  if (key.translation.has_value()) {
    EXPECTS(joint_range != nullptr);

    flags_and_joint_index |= compression_key_flags::has_translation;

    const float3& t{key.translation.value()};

    float_quantize_params params{.bits_count = 16,
                                 .range_from = joint_range->range_translation_from,
                                 .range_length = joint_range->range_translation_length};

    translation = std::array<uint16_t, 3>{};

    params.value = t.x;
    translation.value()[0] = float_quantize(params);

    params.value = t.y;
    translation.value()[1] = float_quantize(params);

    params.value = t.z;
    translation.value()[2] = float_quantize(params);
  }

  if (key.rotation.has_value()) {
    flags_and_joint_index |= compression_key_flags::has_rotation;
    rotation = quaternion_quantize(key.rotation.value());
  }

  if (key.scale.has_value()) {
    EXPECTS(joint_range != nullptr);

    flags_and_joint_index |= compression_key_flags::has_scale;

    const float3& s{key.scale.value()};

    float_quantize_params params{.bits_count = 16,
                                 .range_from = joint_range->range_scale_from,
                                 .range_length = joint_range->range_scale_length};

    scale = std::array<uint16_t, 3>{};

    params.value = s.x;
    scale.value()[0] = float_quantize(params);

    params.value = s.y;
    scale.value()[1] = float_quantize(params);

    params.value = s.z;
    scale.value()[2] = float_quantize(params);
  }

  out_data.push_back(flags_and_joint_index);

  if (time_s.has_value()) {
    out_data.push_back(time_s.value());
  }

  if (translation.has_value()) {
    out_data.insert(out_data.end(), translation.value().begin(), translation.value().end());
  }

  if (rotation.has_value()) {
    out_data.insert(out_data.end(), rotation.value().begin(), rotation.value().end());
  }

  if (scale.has_value()) {
    out_data.insert(out_data.end(), scale.value().begin(), scale.value().end());
  }
}

// Number of uint16_t elements that follow the header of a record with these flags.
uint32_t record_payload_size(const uint16_t header)
{
  uint32_t size{0};

  if (has_flag(header, compression_key_flags::has_time)) {
    size += 1;
  }
  if (has_flag(header, compression_key_flags::has_translation)) {
    size += 3;
  }
  if (has_flag(header, compression_key_flags::has_rotation)) {
    size += 4;
  }
  if (has_flag(header, compression_key_flags::has_scale)) {
    size += 3;
  }

  return size;
}

// Store the current state of one component cursor into a checkpoint snapshot.
template <typename T>
void snapshot_component(const cursor_component<T>& component, fixed_seek_component_snapshot& out)
{
  out.left_time_s = component.left_time_s;
  out.right_time_s = component.right_time_s;

  if constexpr (std::is_same_v<T, quaternion>) {
    out.left_value[0] = component.left.x;
    out.left_value[1] = component.left.y;
    out.left_value[2] = component.left.z;
    out.left_value[3] = component.left.w;

    out.right_value[0] = component.right.x;
    out.right_value[1] = component.right.y;
    out.right_value[2] = component.right.z;
    out.right_value[3] = component.right.w;
  }
  else {
    out.left_value[0] = component.left.x;
    out.left_value[1] = component.left.y;
    out.left_value[2] = component.left.z;
    out.left_value[3] = 0.0F;

    out.right_value[0] = component.right.x;
    out.right_value[1] = component.right.y;
    out.right_value[2] = component.right.z;
    out.right_value[3] = 0.0F;
  }
}

// Capture the whole streaming decoder into a checkpoint positioned at `data_pos`.
fixed_seek_checkpoint make_checkpoint(const cursor& cursor,
                                      const uint32_t data_pos,
                                      const float need_time_s)
{
  fixed_seek_checkpoint checkpoint;
  checkpoint.need_time_s = need_time_s;
  checkpoint.data_pos = data_pos;
  checkpoint.last_data_time_s = cursor.last_data_time_s;
  checkpoint.last_data_joint_index =
      cursor.last_data_joint_index == std::numeric_limits<gsl::index>::max()
          ? fixed_seek_invalid_joint_index
          : gsl::narrow<uint32_t>(cursor.last_data_joint_index);

  checkpoint.components.reserve(cursor.translations.size() + cursor.rotations.size() +
                                 cursor.scales.size());

  for (const cursor_component<float3>& c : cursor.translations) {
    fixed_seek_component_snapshot& snapshot{checkpoint.components.emplace_back()};
    snapshot_component(c, snapshot);
  }

  for (const cursor_component<quaternion>& c : cursor.rotations) {
    fixed_seek_component_snapshot& snapshot{checkpoint.components.emplace_back()};
    snapshot_component(c, snapshot);
  }

  for (const cursor_component<float3>& c : cursor.scales) {
    fixed_seek_component_snapshot& snapshot{checkpoint.components.emplace_back()};
    snapshot_component(c, snapshot);
  }

  return checkpoint;
}

// Build checkpoints by fully decoding the stream once (allowed only while cooking).
// Mirrors the fixed player's decode loop so snapshots are genuine decoder states.
void build_checkpoints(const clip_metadata_fixed_seek& metadata,
                       const std::vector<uint16_t>& data,
                       std::vector<fixed_seek_checkpoint>& out_checkpoints,
                       uint32_t& out_record_count)
{
  using flags = compression_key_flags;

  cursor stream_cursor;
  cursor_init(stream_cursor, metadata.joints_components);

  const gsl::index data_size{std::ssize(data)};
  gsl::index data_pos{0};

  gsl::index cursor_translation_index{0};
  gsl::index cursor_rotation_index{0};
  gsl::index cursor_scale_index{0};
  gsl::index metadata_index{0};

  uint32_t record_count{0};

  // Empty decoder state, usable from the first play time onwards.
  out_checkpoints.push_back(make_checkpoint(
      stream_cursor, 0,
      0.0F));

  while (data_pos < data_size) {
    const gsl::index record_start{data_pos};
    const uint16_t header{data[data_pos]};

    const bool has_joint_index{has_flag(header, flags::has_joint_index)};
    const bool has_time{has_flag(header, flags::has_time)};
    const bool has_translation{has_flag(header, flags::has_translation)};
    const bool has_rotation{has_flag(header, flags::has_rotation)};
    const bool has_scale{has_flag(header, flags::has_scale)};

    EXPECTS(has_translation || has_rotation || has_scale);

    if (has_joint_index) {
      stream_cursor.last_data_joint_index = header >> 5;
    }

    // "Time to use" of this record: the smallest previous key time among the
    // components it carries (a first key contributes zero, matching cooking).
    // The record becomes necessary strictly after this time. It is read from
    // the component state before advancing, never from the record's own key.
    float need_time_s{std::numeric_limits<float>::infinity()};

    cursor_component<float3>* translation{nullptr};
    cursor_component<quaternion>* rotation{nullptr};
    cursor_component<float3>* scale{nullptr};

    if (has_translation) {
      translation = &get_by_joint_index(stream_cursor.translations, cursor_translation_index,
                                        stream_cursor.last_data_joint_index);
      need_time_s = std::min(need_time_s, translation->right_time_s < 0.0F
                                              ? 0.0F
                                              : translation->right_time_s);
    }

    if (has_rotation) {
      rotation = &get_by_joint_index(stream_cursor.rotations, cursor_rotation_index,
                                     stream_cursor.last_data_joint_index);
      need_time_s =
          std::min(need_time_s, rotation->right_time_s < 0.0F ? 0.0F : rotation->right_time_s);
    }

    if (has_scale) {
      scale = &get_by_joint_index(stream_cursor.scales, cursor_scale_index,
                                  stream_cursor.last_data_joint_index);
      need_time_s = std::min(need_time_s, scale->right_time_s < 0.0F ? 0.0F : scale->right_time_s);
    }

    EXPECTS(std::isfinite(need_time_s));

    // Snapshot before consuming this record, on every 32-record boundary.
    if (record_count > 0 && record_count % seek_checkpoint_interval == 0) {
      out_checkpoints.push_back(
          make_checkpoint(stream_cursor, gsl::narrow<uint32_t>(record_start), need_time_s));
    }

    ++data_pos;

    if (has_time) {
      stream_cursor.last_data_time_s =
          float_dequantize({.data = data[data_pos],
                            .bits_count = 16,
                            .range_from = 0.0F,
                            .range_length = metadata.duration_s});
      ++data_pos;
    }

    if (has_translation) {
      const joint_range& joint_metadata{get_by_joint_index(
          metadata.joints_ranges, metadata_index, stream_cursor.last_data_joint_index)};

      float_dequantize_params params{.bits_count = 16,
                                     .range_from = joint_metadata.range_translation_from,
                                     .range_length = joint_metadata.range_translation_length};

      params.data = data[data_pos + 0];
      const float x{float_dequantize(params)};

      params.data = data[data_pos + 1];
      const float y{float_dequantize(params)};

      params.data = data[data_pos + 2];
      const float z{float_dequantize(params)};

      data_pos += 3;

      cursor_component_advance(*translation, float3{x, y, z}, stream_cursor.last_data_time_s);
    }

    if (has_rotation) {
      const quaternion value{quaternion_dequantize(
          std::span<const uint16_t>{data.data() + data_pos, 4})};
      data_pos += 4;

      cursor_component_advance(*rotation, value, stream_cursor.last_data_time_s);
    }

    if (has_scale) {
      const joint_range& joint_metadata{get_by_joint_index(
          metadata.joints_ranges, metadata_index, stream_cursor.last_data_joint_index)};

      float_dequantize_params params{.bits_count = 16,
                                     .range_from = joint_metadata.range_scale_from,
                                     .range_length = joint_metadata.range_scale_length};

      params.data = data[data_pos + 0];
      const float x{float_dequantize(params)};

      params.data = data[data_pos + 1];
      const float y{float_dequantize(params)};

      params.data = data[data_pos + 2];
      const float z{float_dequantize(params)};

      data_pos += 3;

      cursor_component_advance(*scale, float3{x, y, z}, stream_cursor.last_data_time_s);
    }

    ++record_count;
  }

  out_record_count = record_count;
}
}  // namespace

clip_impl_fixed_seek::clip_impl_fixed_seek(bit_reader& reader)
{
  // Metadata (same layout as `clip_impl_fixed`)

  _metadata.duration_s = bit_reader_read<float>(reader);
  EXPECTS(_metadata.duration_s >= 0.0F);

  _metadata.is_additive = bit_reader_read<bool>(reader);

  auto metadata_joint_components_size{bit_reader_read<gsl::index>(reader, bits_joints_count)};

  _metadata.joints_components.resize(metadata_joint_components_size);
  for (gsl::index i{0}; i < metadata_joint_components_size; ++i) {
    joint_components j;
    j.joint_index = bit_reader_read<gsl::index>(reader, bits_joints_count);
    j.components = bit_reader_read<int>(reader, bits_transform_components);

    _metadata.joints_components[i] = j;
  }

  const auto metadata_joint_ranges_size{bit_reader_read<gsl::index>(reader, bits_joints_count)};
  _metadata.joints_ranges.resize(metadata_joint_ranges_size);
  for (gsl::index i{0}; i < metadata_joint_ranges_size; ++i) {
    joint_range j;

    j.joint_index = bit_reader_read<gsl::index>(reader, bits_joints_count);
    j.range_translation_from = bit_reader_read<float>(reader);
    j.range_translation_length = bit_reader_read<float>(reader);
    j.range_scale_from = bit_reader_read<float>(reader);
    j.range_scale_length = bit_reader_read<float>(reader);

    _metadata.joints_ranges[i] = j;
  }

  // Quantized stream (same layout as `clip_impl_fixed`)

  const auto data_size{bit_reader_read<gsl::index>(reader, 32)};
  EXPECTS(data_size > 0);

  _data.resize(data_size);
  for (gsl::index i{0}; i < data_size; ++i) {
    _data[i] = bit_reader_read<uint16_t>(reader);
  }

  // Seek index (field by field, no raw struct storage)

  _metadata.encoded_records =
      gsl::narrow<uint32_t>(bit_reader_read<gsl::index>(reader, 32));
  // Up to three component cursors per joint, so this needs more than joint bits.
  _metadata.component_count =
      gsl::narrow<uint32_t>(bit_reader_read<gsl::index>(reader, 16));

  const auto checkpoint_count{bit_reader_read<gsl::index>(reader, 32)};
  _metadata.checkpoints.resize(checkpoint_count);

  for (gsl::index cp_index{0}; cp_index < checkpoint_count; ++cp_index) {
    fixed_seek_checkpoint& checkpoint{_metadata.checkpoints[cp_index]};

    checkpoint.need_time_s = bit_reader_read<float>(reader);
    checkpoint.data_pos =
        gsl::narrow<uint32_t>(bit_reader_read<gsl::index>(reader, 32));
    checkpoint.last_data_time_s = bit_reader_read<float>(reader);
    checkpoint.last_data_joint_index =
        gsl::narrow<uint32_t>(bit_reader_read<gsl::index>(reader, bits_joints_count));

    checkpoint.components.resize(_metadata.component_count);
    for (gsl::index component_index{0}; component_index < _metadata.component_count;
         ++component_index) {
      fixed_seek_component_snapshot& component{checkpoint.components[component_index]};

      component.left_time_s = bit_reader_read<float>(reader);
      component.right_time_s = bit_reader_read<float>(reader);

      for (float& value : component.left_value) {
        value = bit_reader_read<float>(reader);
      }
      for (float& value : component.right_value) {
        value = bit_reader_read<float>(reader);
      }
    }
  }
}

clip_impl_fixed_seek::clip_impl_fixed_seek(const float duration_s,
                                           const std::vector<clip_uncooked_track>& tracks,
                                           const bool is_additive,
                                           const skeleton& skeleton)
{
  std::vector<clip_uncooked_track> reduced_tracks{remove_rest_pose_keys(tracks, skeleton)};

  // Metadata (identical inputs and rules as `clip_impl_fixed`)

  _metadata.duration_s = duration_s;
  _metadata.is_additive = is_additive;
  joint_components_collect(reduced_tracks, skeleton, _metadata.joints_components);

  // Ranges are collected from the original (unreduced) tracks, exactly like fixed.
  for (const clip_uncooked_track& track : tracks) {
    const std::optional<gsl::index> joint_index_opt{skeleton.get_joint_index(track.joint_id)};
    if (!joint_index_opt.has_value()) {
      continue;
    }

    const gsl::index joint_index{joint_index_opt.value()};

    float range_translation_from{std::numeric_limits<float>::max()};
    float range_translation_to{std::numeric_limits<float>::lowest()};
    float range_scale_from{std::numeric_limits<float>::max()};
    float range_scale_to{std::numeric_limits<float>::lowest()};

    bool write_metadata{false};

    for (const auto& [_, key] : track.keys) {
      if (key.translation.has_value()) {
        write_metadata = true;

        range_translation_from = std::min(
            {range_translation_from, key.translation->x, key.translation->y, key.translation->z});
        range_translation_to = std::max(
            {range_translation_to, key.translation->x, key.translation->y, key.translation->z});
      }

      if (key.scale.has_value()) {
        write_metadata = true;

        range_scale_from =
            std::min({range_scale_from, key.scale->x, key.scale->y, key.scale->z});
        range_scale_to = std::max({range_scale_to, key.scale->x, key.scale->y, key.scale->z});
      }
    }

    if (write_metadata) {
      _metadata.joints_ranges.push_back(
          {.joint_index = joint_index,
           .range_translation_from = range_translation_from,
           .range_translation_length = range_translation_to - range_translation_from,
           .range_scale_from = range_scale_from,
           .range_scale_length = range_scale_to - range_scale_from});
    }
  }

  std::sort(_metadata.joints_ranges.begin(), _metadata.joints_ranges.end(),
            [](const joint_range& a, const joint_range& b) {
              return a.joint_index < b.joint_index;
            });

  // Quantized stream (identical to fixed)

  const auto writer = [this](const cooked_key& key) {
    write_fixed_seek_key(key, _metadata, _data);
  };
  clip_cook(reduced_tracks, skeleton, writer);

  // Seek index

  build_checkpoints(_metadata, _data, _metadata.checkpoints, _metadata.encoded_records);

  cursor component_counter;
  cursor_init(component_counter, _metadata.joints_components);
  _metadata.component_count = gsl::narrow<uint32_t>(
      component_counter.translations.size() + component_counter.rotations.size() +
      component_counter.scales.size());

  for (fixed_seek_checkpoint& checkpoint : _metadata.checkpoints) {
    EXPECTS(std::ssize(checkpoint.components) == _metadata.component_count);
  }

  // Sanity: encoded record count must match a header-only parse of the stream.
  uint32_t parsed_records{0};
  gsl::index parse_pos{0};
  while (parse_pos < std::ssize(_data)) {
    const uint16_t header{_data[parse_pos]};
    parse_pos += 1 + gsl::narrow<gsl::index>(record_payload_size(header));
    ++parsed_records;
  }
  EXPECTS(parse_pos == std::ssize(_data));
  EXPECTS(parsed_records == _metadata.encoded_records);
}

void clip_impl_fixed_seek::serialize(bit_writer& writer) const
{
  // Metadata (same layout as `clip_impl_fixed`)

  bit_writer_write(writer, _metadata.duration_s);
  bit_writer_write(writer, _metadata.is_additive);

  bit_writer_write(writer, _metadata.joints_components.size(), bits_joints_count);
  for (const joint_components& j : _metadata.joints_components) {
    bit_writer_write(writer, j.joint_index, bits_joints_count);
    bit_writer_write(writer, j.components, bits_transform_components);
  }

  bit_writer_write(writer, _metadata.joints_ranges.size(), bits_joints_count);
  for (const joint_range& j : _metadata.joints_ranges) {
    bit_writer_write(writer, j.joint_index, bits_joints_count);

    bit_writer_write(writer, j.range_translation_from);
    bit_writer_write(writer, j.range_translation_length);
    bit_writer_write(writer, j.range_scale_from);
    bit_writer_write(writer, j.range_scale_length);
  }

  // Quantized stream (same layout as `clip_impl_fixed`)

  bit_writer_write(writer, _data.size(), 32);
  for (uint16_t d : _data) {
    bit_writer_write(writer, d);
  }

  // Seek index (field by field, no raw struct storage)

  bit_writer_write(writer, _metadata.encoded_records, 32);
  bit_writer_write(writer, _metadata.component_count, 16);

  bit_writer_write(writer, _metadata.checkpoints.size(), 32);
  for (const fixed_seek_checkpoint& checkpoint : _metadata.checkpoints) {
    bit_writer_write(writer, checkpoint.need_time_s);
    bit_writer_write(writer, checkpoint.data_pos, 32);
    bit_writer_write(writer, checkpoint.last_data_time_s);
    bit_writer_write(writer, checkpoint.last_data_joint_index, bits_joints_count);

    EXPECTS(std::ssize(checkpoint.components) == _metadata.component_count);
    for (const fixed_seek_component_snapshot& component : checkpoint.components) {
      bit_writer_write(writer, component.left_time_s);
      bit_writer_write(writer, component.right_time_s);

      for (float value : component.left_value) {
        bit_writer_write(writer, value);
      }
      for (float value : component.right_value) {
        bit_writer_write(writer, value);
      }
    }
  }
}

const clip_metadata_base* clip_impl_fixed_seek::get_metadata() const
{
  return &_metadata;
}

std::unique_ptr<clip_player_base> clip_impl_fixed_seek::create_player() const
{
  return std::make_unique<clip_player_fixed_seek>(_metadata, _data);
}

std::span<const uint16_t> clip_impl_fixed_seek::get_data() const
{
  return _data;
}
}  // namespace eely::internal

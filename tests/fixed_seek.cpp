#include "task_support/check.h"

#include "eely/anim_graph/anim_graph.h"
#include "eely/anim_graph/anim_graph_node_blend.h"
#include "eely/anim_graph/anim_graph_node_clip.h"
#include "eely/anim_graph/anim_graph_node_param.h"
#include "eely/anim_graph/anim_graph_node_sum.h"
#include "eely/anim_graph/anim_graph_player.h"
#include "eely/anim_graph/anim_graph_uncooked.h"
#include "eely/clip/clip.h"
#include "eely/clip/clip_impl_fixed.h"
#include "eely/clip/clip_impl_fixed_seek.h"
#include "eely/clip/clip_player_fixed_seek.h"
#include "eely/clip/clip_uncooked.h"
#include "eely/math/float3.h"
#include "eely/math/math_utils.h"
#include "eely/math/quaternion.h"
#include "eely/math/transform.h"
#include "eely/params/params.h"
#include "eely/project/axis_system.h"
#include "eely/project/measurement_unit.h"
#include "eely/project/project.h"
#include "eely/project/project_uncooked.h"
#include "eely/skeleton/skeleton.h"
#include "eely/skeleton/skeleton_pose.h"
#include "eely/skeleton/skeleton_uncooked.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <vector>

using namespace eely;
using namespace eely::internal;

namespace {
// Heap allocation counters. `play` must not allocate after construction.
std::size_t g_heap_allocations = 0;

bool float3_close(const float3& a, const float3& b, const float eps)
{
  return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps &&
         std::fabs(a.z - b.z) <= eps;
}

// Quaternion comparison that treats opposite quaternions as the same rotation.
bool quaternion_equivalent(const quaternion& a, const quaternion& b, const float eps)
{
  const float direct = std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z) +
                       std::fabs(a.w - b.w);
  if (direct <= eps) {
    return true;
  }

  const float negated = std::fabs(a.x + b.x) + std::fabs(a.y + b.y) + std::fabs(a.z + b.z) +
                        std::fabs(a.w + b.w);
  return negated <= eps;
}

bool transform_close(const transform& a, const transform& b, const float eps)
{
  return float3_close(a.translation, b.translation, eps) &&
         float3_close(a.scale, b.scale, eps) && quaternion_equivalent(a.rotation, b.rotation, eps);
}

long ceil_div(long a, long b)
{
  return a / b + (a % b != 0 ? 1 : 0);
}

// Dense, irregular, partial-TRS tracks with shared time thresholds across joints.
std::vector<clip_uncooked_track> make_motion_tracks(const skeleton_uncooked& skeleton,
                                                    std::uint32_t seed)
{
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> uni(0.0F, 1.0F);

  const gsl::index joints_count{std::ssize(skeleton.get_joints())};
  const float duration{20.0F};
  const int key_count{40};

  std::vector<clip_uncooked_track> tracks;
  tracks.reserve(joints_count);

  for (gsl::index j = 0; j < joints_count; ++j) {
    clip_uncooked_track track;
    track.joint_id = skeleton.get_joints()[j].id;

    for (int k = 0; k < key_count; ++k) {
      float time = duration * static_cast<float>(k) / static_cast<float>(key_count - 1);
      if (k > 0 && k < key_count - 1) {
        // Tiny jitter keeps most thresholds shared while staying strictly ordered.
        time += (uni(rng) - 0.5F) * 0.04F;
      }

      clip_uncooked_key key;

      // Partial components: not every joint animates every channel.
      if (j % 2 == 0 || k == 0 || k == key_count - 1) {
        key.translation = float3{uni(rng) * 3.0F, uni(rng) * 3.0F, uni(rng) * 3.0F};
      }

      key.rotation =
          quaternion_from_axis_angle(uni(rng), uni(rng), uni(rng), uni(rng) * 3.0F);

      if (j % 2 == 1 || k == 0 || k == key_count - 1) {
        // Deliberately non-uniform and non-unit scale.
        key.scale = float3{0.6F + uni(rng), 0.8F + uni(rng), 0.5F + uni(rng)};
      }

      track.keys[time] = key;
    }

    tracks.push_back(std::move(track));
  }

  return tracks;
}

void add_skeleton(project_uncooked& input, const char* id, gsl::index joints_count)
{
  auto& skeleton = input.add_resource<skeleton_uncooked>(id);
  for (gsl::index j = 0; j < joints_count; ++j) {
    skeleton_uncooked::joint joint;
    joint.id = std::string("j") + std::to_string(j);
    joint.parent_index = j == 0 ? std::nullopt : std::optional<gsl::index>{j - 1};
    joint.rest_pose_transform =
        transform{.translation = j == 0 ? float3{} : float3{0.0F, 1.0F, 0.0F},
                  .rotation = quaternion_from_axis_angle(0.0F, 1.0F, 0.0F, 0.15F),
                  .scale = float3::ones};
    skeleton.get_joints().push_back(joint);
  }
}

// Cook an uncooked project into a fresh byte buffer.
std::vector<std::byte> cook_to_buffer(const project_uncooked& input)
{
  std::vector<std::byte> buffer(16 * 1024 * 1024);
  std::span<std::byte> bytes{buffer};
  project::cook(input, bytes);
  return buffer;
}

// Compare every joint-space and object-space transform of two poses.
bool poses_match(const skeleton& skeleton,
                 const skeleton_pose& a,
                 const skeleton_pose& b,
                 float eps)
{
  for (gsl::index j = 0; j < skeleton.get_joints_count(); ++j) {
    if (!transform_close(a.get_transform_joint_space(j), b.get_transform_joint_space(j), eps)) {
      return false;
    }
    if (!transform_close(a.get_transform_object_space(j), b.get_transform_object_space(j), eps)) {
      return false;
    }
  }
  return true;
}
}  // namespace

// Replace global allocation operators so play-time heap use can be measured.
void* operator new(std::size_t size)
{
  ++g_heap_allocations;
  if (void* p = std::malloc(size)) {
    return p;
  }
  throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
  ++g_heap_allocations;
  if (void* p = std::malloc(size)) {
    return p;
  }
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept
{
  std::free(p);
}
void operator delete[](void* p) noexcept
{
  std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
  std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
  std::free(p);
}

// ---------------------------------------------------------------------------
// Group: checkpoints
// ---------------------------------------------------------------------------

static int check_checkpoint_layout_bounds()
{
  std::vector<std::byte> buffer;

  // Build and cook in an inner scope so uncooked data is gone before loading.
  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 8);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");

    auto tracks = make_motion_tracks(skeleton, 11);

    auto& clip = input.add_resource<clip_uncooked>("seek");
    clip.set_target_skeleton_id("rig");
    clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  const auto* clip_resource = cooked.get_resource<clip>("seek");
  TASK_CHECK(clip_resource != nullptr);

  auto player_owner = clip_resource->create_player();
  auto* player = dynamic_cast<clip_player_fixed_seek*>(player_owner.get());
  TASK_CHECK(player != nullptr);

  const clip_seek_layout layout = player->get_seek_layout();
  const long P = static_cast<long>(layout.encoded_records);
  const long C = static_cast<long>(layout.component_count);
  const long N = static_cast<long>(layout.checkpoint_count);

  // Dense clip must produce several checkpoints, and stay inside the budget.
  TASK_CHECK(P > 32);
  TASK_CHECK(N >= 2);
  TASK_CHECK(N <= ceil_div(P, 32) + 2);
  TASK_CHECK(C >= 1);
  TASK_CHECK(C <= 3 * skeleton->get_joints_count());

  // Every play restores exactly one checkpoint and respects the comparison cap.
  const long comparison_cap =
      static_cast<long>(std::ceil(std::log2(static_cast<double>(N) + 1.0))) + 1;

  skeleton_pose pose{*skeleton};
  for (int i = 0; i <= 50; ++i) {
    const float t = player->get_duration_s() * static_cast<float>(i) / 50.0F;
    player->play(t, pose);
    const clip_seek_stats& stats = player->get_last_seek_stats();
    TASK_CHECK(stats.restored_checkpoints == 1);
    TASK_CHECK(static_cast<long>(stats.checkpoint_comparisons) <= comparison_cap);
    TASK_CHECK(static_cast<long>(stats.decoded_records) <= 32 + 2 * C);
  }

  return 0;
}

static int check_checkpoint_survives_round_trip()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 5);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");

    auto& clip = input.add_resource<clip_uncooked>("seek");
    clip.set_target_skeleton_id("rig");
    clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip.set_tracks(make_motion_tracks(skeleton, 22));

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const auto* clip_resource = cooked.get_resource<clip>("seek");
  auto player_owner = clip_resource->create_player();
  auto* player = dynamic_cast<clip_player_fixed_seek*>(player_owner.get());
  TASK_CHECK(player != nullptr);

  const clip_seek_layout layout = player->get_seek_layout();

  // The serialized index must report real, positive sizes.
  TASK_CHECK(layout.encoded_records > 0);
  TASK_CHECK(layout.component_count > 0);
  TASK_CHECK(layout.checkpoint_count > 0);

  // A second player created from the reloaded clip reports the same layout,
  // proving the index (not just the stream) round-trips.
  auto second_owner = clip_resource->create_player();
  auto* second = dynamic_cast<clip_player_fixed_seek*>(second_owner.get());
  TASK_CHECK(second != nullptr);
  const clip_seek_layout second_layout = second->get_seek_layout();
  TASK_CHECK(second_layout.encoded_records == layout.encoded_records);
  TASK_CHECK(second_layout.component_count == layout.component_count);
  TASK_CHECK(second_layout.checkpoint_count == layout.checkpoint_count);

  return 0;
}

static int check_checkpoint_omitted_header_fields()
{
  // Single joint: after the first record the joint index never changes, and the
  // time field is only written on change. Snapshot restore must still carry the
  // omitted joint/time state correctly across reverse seeks.
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 1);

    auto& fixed_clip = input.add_resource<clip_uncooked>("fixed");
    fixed_clip.set_target_skeleton_id("rig");
    fixed_clip.set_compression_scheme(clip_compression_scheme::fixed);

    auto& seek_clip = input.add_resource<clip_uncooked>("seek");
    seek_clip.set_target_skeleton_id("rig");
    seek_clip.set_compression_scheme(clip_compression_scheme::fixed_seek);

    const std::vector<clip_uncooked_track> tracks{
        {.joint_id = "j0",
         .keys = {{0.0F, {.translation = float3{0, 0, 0}, .rotation = quaternion::identity}},
                  {1.0F, {.translation = float3{1, 0, 0},
                          .rotation = quaternion_from_axis_angle(0, 1, 0, 0.5F)}},
                  {2.0F, {.translation = float3{2, 0, 0},
                          .rotation = quaternion_from_axis_angle(0, 1, 0, 1.0F)}},
                  {3.0F, {.translation = float3{3, 0, 0},
                          .rotation = quaternion_from_axis_angle(0, 1, 0, 1.5F)}}}}};

    fixed_clip.set_tracks(tracks);
    seek_clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  auto fixed_player = cooked.get_resource<clip>("fixed")->create_player();
  auto seek_owner = cooked.get_resource<clip>("seek")->create_player();
  auto* seek_player = dynamic_cast<clip_player_fixed_seek*>(seek_owner.get());
  TASK_CHECK(seek_player != nullptr);

  skeleton_pose fixed_pose{*skeleton};
  skeleton_pose seek_pose{*skeleton};

  const float duration = seek_player->get_duration_s();
  const float times[] = {duration, 0.0F, duration, 1.5F, 0.5F, 0.0F, 2.5F, 3.0F, 3.0F};
  for (float t : times) {
    fixed_player->play(t, fixed_pose);
    seek_player->play(t, seek_pose);
    TASK_CHECK(poses_match(*skeleton, fixed_pose, seek_pose, 1e-5F));
  }

  return 0;
}

static int check_checkpoint_stream_identical_to_fixed()
{
  // Build both implementations from the same tracks and compare the raw
  // uint16_t streams word by word: fixed_seek must store the exact fixed stream.
  std::vector<std::byte> buffer;
  std::vector<clip_uncooked_track> tracks;
  constexpr float duration{20.0F};

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 6);
    tracks = make_motion_tracks(*input.get_resource<skeleton_uncooked>("rig"), 88);
    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  TASK_CHECK(skeleton != nullptr);

  clip_impl_fixed fixed_impl{duration, tracks, false, *skeleton};
  clip_impl_fixed_seek seek_impl{duration, tracks, false, *skeleton};

  const std::span<const uint16_t> fixed_data = fixed_impl.get_data();
  const std::span<const uint16_t> seek_data = seek_impl.get_data();

  TASK_CHECK(!fixed_data.empty());
  TASK_CHECK(fixed_data.size() == seek_data.size());
  for (std::size_t i = 0; i < fixed_data.size(); ++i) {
    TASK_CHECK(fixed_data[i] == seek_data[i]);
  }

  return 0;
}

// ---------------------------------------------------------------------------
// Group: seek_values
// ---------------------------------------------------------------------------

static int check_seek_matches_fixed_sampling()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 8);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");
    auto tracks = make_motion_tracks(skeleton, 33);

    auto& fixed_clip = input.add_resource<clip_uncooked>("fixed");
    fixed_clip.set_target_skeleton_id("rig");
    fixed_clip.set_compression_scheme(clip_compression_scheme::fixed);
    fixed_clip.set_tracks(tracks);

    auto& seek_clip = input.add_resource<clip_uncooked>("seek");
    seek_clip.set_target_skeleton_id("rig");
    seek_clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    seek_clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  auto fixed_player = cooked.get_resource<clip>("fixed")->create_player();
  auto seek_owner = cooked.get_resource<clip>("seek")->create_player();
  auto* seek_player = dynamic_cast<clip_player_fixed_seek*>(seek_owner.get());
  TASK_CHECK(seek_player != nullptr);

  const clip_seek_layout layout = seek_player->get_seek_layout();
  const long C = static_cast<long>(layout.component_count);

  skeleton_pose fixed_pose{*skeleton};
  skeleton_pose seek_pose{*skeleton};

  // End first, then reverse, repeats, far jumps and both endpoints.
  const float duration = seek_player->get_duration_s();
  std::vector<float> queries;
  queries.push_back(duration);
  for (int i = 40; i >= 0; --i) {
    queries.push_back(duration * static_cast<float>(i) / 40.0F);
  }
  queries.push_back(0.0F);
  queries.push_back(0.0F);
  queries.push_back(duration);
  queries.push_back(duration);
  for (int i = 0; i < 120; ++i) {
    queries.push_back(duration * (static_cast<float>((i * 37) % 101) / 101.0F));
  }

  for (float t : queries) {
    fixed_player->play(t, fixed_pose);
    seek_player->play(t, seek_pose);
    TASK_CHECK(poses_match(*skeleton, fixed_pose, seek_pose, 1e-5F));
    TASK_CHECK(static_cast<long>(seek_player->get_last_seek_stats().decoded_records) <=
               32 + 2 * C);
  }

  return 0;
}

static int check_seek_hand_calculated_keys()
{
  // Translation-only single joint with hand-computable quantization.
  // Range is [0, 4] over duration 4: keys x = 0, 4, 0 at t = 0, 2, 4.
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 1);

    const std::vector<clip_uncooked_track> tracks{
        {.joint_id = "j0",
         .keys = {{0.0F, {.translation = float3{0, 0, 0}}},
                  {2.0F, {.translation = float3{4, 0, 0}}},
                  {4.0F, {.translation = float3{0, 0, 0}}}}}};

    auto& fixed_clip = input.add_resource<clip_uncooked>("fixed");
    fixed_clip.set_target_skeleton_id("rig");
    fixed_clip.set_compression_scheme(clip_compression_scheme::fixed);
    fixed_clip.set_tracks(tracks);

    auto& seek_clip = input.add_resource<clip_uncooked>("seek");
    seek_clip.set_target_skeleton_id("rig");
    seek_clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    seek_clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  auto fixed_player = cooked.get_resource<clip>("fixed")->create_player();
  auto seek_owner = cooked.get_resource<clip>("seek")->create_player();
  auto* seek_player = dynamic_cast<clip_player_fixed_seek*>(seek_owner.get());
  TASK_CHECK(seek_player != nullptr);

  skeleton_pose fixed_pose{*skeleton};
  skeleton_pose seek_pose{*skeleton};

  // Hand-calculated x values (piecewise linear through the keys).
  struct sample {
    float time;
    float expected_x;
  };
  const sample samples[] = {{0.0F, 0.0F}, {1.0F, 2.0F}, {2.0F, 4.0F},
                            {3.0F, 2.0F}, {4.0F, 0.0F}};

  // First query lands at the very end: it must work without a forward warmup.
  seek_player->play(4.0F, seek_pose);
  TASK_CHECK(seek_player->get_last_seek_stats().decoded_records > 0);

  for (const sample& s : samples) {
    fixed_player->play(s.time, fixed_pose);
    seek_player->play(s.time, seek_pose);

    const float3& seek_translation = seek_pose.get_transform_joint_space(0).translation;
    const float3& fixed_translation = fixed_pose.get_transform_joint_space(0).translation;

    // Independent hand-calculated boundary value.
    TASK_CHECK(std::fabs(seek_translation.x - s.expected_x) < 1e-3F);
    // Both quantization paths must agree much more tightly than that.
    TASK_CHECK(std::fabs(seek_translation.x - fixed_translation.x) < 1e-6F);
  }

  return 0;
}

static int check_seek_reverse_repeat_zero_allocation()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 8);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");
    auto tracks = make_motion_tracks(skeleton, 44);

    auto& clip = input.add_resource<clip_uncooked>("seek");
    clip.set_target_skeleton_id("rig");
    clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  auto player_owner = cooked.get_resource<clip>("seek")->create_player();
  auto* player = dynamic_cast<clip_player_fixed_seek*>(player_owner.get());
  TASK_CHECK(player != nullptr);

  const clip_seek_layout layout = player->get_seek_layout();
  const long C = static_cast<long>(layout.component_count);
  const long N = static_cast<long>(layout.checkpoint_count);
  const long comparison_cap =
      static_cast<long>(std::ceil(std::log2(static_cast<double>(N) + 1.0))) + 1;

  skeleton_pose pose{*skeleton};

  // Warm up any one-time pose bookkeeping outside the measured window.
  player->play(0.0F, pose);

  const float duration = player->get_duration_s();
  const float query_times[] = {duration,       duration * 0.9F, duration * 0.1F,
                               duration * 0.5F, duration * 0.5F, 0.0F,
                               0.0F,            duration,        duration * 0.33F};

  for (float t : query_times) {
    const std::size_t before = g_heap_allocations;
    player->play(t, pose);
    const std::size_t after = g_heap_allocations;

    const clip_seek_stats& stats = player->get_last_seek_stats();
    TASK_CHECK(after == before);  // no heap allocation inside play
    TASK_CHECK(stats.restored_checkpoints == 1);
    TASK_CHECK(static_cast<long>(stats.decoded_records) <= 32 + 2 * C);
    TASK_CHECK(static_cast<long>(stats.checkpoint_comparisons) <= comparison_cap);
  }

  return 0;
}

static int check_seek_two_players_independent()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 6);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");
    auto tracks = make_motion_tracks(skeleton, 55);

    auto& clip = input.add_resource<clip_uncooked>("seek");
    clip.set_target_skeleton_id("rig");
    clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  const auto* clip_resource = cooked.get_resource<clip>("seek");

  auto owner_a = clip_resource->create_player();
  auto owner_b = clip_resource->create_player();
  auto* player_a = dynamic_cast<clip_player_fixed_seek*>(owner_a.get());
  auto* player_b = dynamic_cast<clip_player_fixed_seek*>(owner_b.get());
  TASK_CHECK(player_a != nullptr);
  TASK_CHECK(player_b != nullptr);

  skeleton_pose pose_a{*skeleton};
  skeleton_pose pose_b{*skeleton};
  skeleton_pose reference{*skeleton};

  const float duration = player_a->get_duration_s();

  // Interleave opposite-direction seeks on the shared cooked clip.
  player_a->play(duration, pose_a);
  player_b->play(0.0F, pose_b);
  player_a->play(duration * 0.25F, pose_a);
  player_b->play(duration * 0.75F, pose_b);
  player_a->play(duration * 0.25F, pose_a);
  player_b->play(duration * 0.75F, pose_b);

  // A fresh player at A's last time must equal A, proving B never polluted A.
  auto owner_c = clip_resource->create_player();
  owner_c->play(duration * 0.25F, reference);
  TASK_CHECK(poses_match(*skeleton, pose_a, reference, 1e-6F));

  owner_c->play(duration * 0.75F, reference);
  TASK_CHECK(poses_match(*skeleton, pose_b, reference, 1e-6F));

  return 0;
}

// ---------------------------------------------------------------------------
// Group: pipeline
// ---------------------------------------------------------------------------

static int check_pipeline_round_trip_two_players_after_release()
{
  std::vector<std::byte> buffer;

  // Uncooked resources are destroyed at the end of this scope.
  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 7);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");
    auto tracks = make_motion_tracks(skeleton, 66);

    auto& clip = input.add_resource<clip_uncooked>("seek");
    clip.set_target_skeleton_id("rig");
    clip.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip.set_tracks(tracks);

    buffer = cook_to_buffer(input);
  }

  // Only the cooked byte buffer survives; create two players from the loaded clip.
  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  const auto* clip_resource = cooked.get_resource<clip>("seek");
  TASK_CHECK(clip_resource != nullptr);

  auto owner_a = clip_resource->create_player();
  auto owner_b = clip_resource->create_player();
  TASK_CHECK(owner_a != nullptr && owner_b != nullptr);

  skeleton_pose pose_a{*skeleton};
  skeleton_pose pose_b{*skeleton};

  owner_a->play(clip_resource->get_duration_s(), pose_a);
  owner_b->play(0.0F, pose_b);
  owner_a->play(clip_resource->get_duration_s() * 0.3F, pose_a);
  owner_b->play(clip_resource->get_duration_s() * 0.7F, pose_b);

  TASK_CHECK(std::isfinite(pose_a.get_transform_object_space(0).translation.x));
  TASK_CHECK(std::isfinite(pose_b.get_transform_object_space(0).translation.x));

  return 0;
}

static int check_pipeline_graph_blend_and_additive()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 4);
    const auto& skeleton = *input.get_resource<skeleton_uncooked>("rig");

    auto motion_tracks = make_motion_tracks(skeleton, 77);

    // Two regular motion clips per scheme, carrying non-uniform scale and
    // non-trivial parent/child rotations.
    for (const char* suffix : std::array<const char*, 2>{"f", "s"}) {
      const auto scheme = suffix[0] == 'f' ? clip_compression_scheme::fixed
                                           : clip_compression_scheme::fixed_seek;
      for (int clip_index = 0; clip_index < 2; ++clip_index) {
        auto& clip = input.add_resource<clip_uncooked>(
            std::string("m") + std::to_string(clip_index) + suffix);
        clip.set_target_skeleton_id("rig");
        clip.set_compression_scheme(scheme);
        clip.set_tracks(motion_tracks);
      }
    }

    // Additive base/source use uniform scale (the additive diff path requires it).
    std::vector<clip_uncooked_track> base_tracks;
    std::vector<clip_uncooked_track> source_tracks;
    const float duration{20.0F};
    const int additive_keys{30};
    for (gsl::index j = 0; j < std::ssize(skeleton.get_joints()); ++j) {
      clip_uncooked_track base_track;
      clip_uncooked_track source_track;
      base_track.joint_id = skeleton.get_joints()[j].id;
      source_track.joint_id = skeleton.get_joints()[j].id;

      for (int k = 0; k < additive_keys; ++k) {
        const float time = duration * static_cast<float>(k) /
                          static_cast<float>(additive_keys - 1);

        clip_uncooked_key base_key;
        base_key.rotation = quaternion_from_axis_angle(0.0F, 1.0F, 0.0F, 0.2F + 0.02F * k);
        const float base_scale = 1.0F + 0.05F * static_cast<float>(j);
        base_key.scale = float3{base_scale, base_scale, base_scale};
        base_track.keys[time] = base_key;

        clip_uncooked_key source_key;
        source_key.rotation = quaternion_from_axis_angle(1.0F, 0.0F, 0.0F, 0.1F + 0.03F * k);
        const float source_scale = 1.0F + 0.08F * static_cast<float>(j);
        source_key.scale = float3{source_scale, source_scale, source_scale};
        if (k == 0 || k == additive_keys - 1) {
          source_key.translation = float3{0.1F * static_cast<float>(k), 0.0F, 0.0F};
        }
        source_track.keys[time] = source_key;
      }

      base_tracks.push_back(std::move(base_track));
      source_tracks.push_back(std::move(source_track));
    }

    auto& base_clip = input.add_resource<clip_uncooked>("base");
    base_clip.set_target_skeleton_id("rig");
    base_clip.set_compression_scheme(clip_compression_scheme::fixed);
    base_clip.set_tracks(base_tracks);

    auto& source_clip = input.add_resource<clip_uncooked>("src");
    source_clip.set_target_skeleton_id("rig");
    source_clip.set_compression_scheme(clip_compression_scheme::fixed);
    source_clip.set_tracks(source_tracks);

    auto& additive_fixed = input.add_resource<clip_additive_uncooked>("addf");
    additive_fixed.set_target_skeleton_id("rig");
    additive_fixed.set_base_clip_id("base");
    additive_fixed.set_source_clip_id("src");
    additive_fixed.set_compression_scheme(clip_compression_scheme::fixed);

    auto& additive_seek = input.add_resource<clip_additive_uncooked>("adds");
    additive_seek.set_target_skeleton_id("rig");
    additive_seek.set_base_clip_id("base");
    additive_seek.set_source_clip_id("src");
    additive_seek.set_compression_scheme(clip_compression_scheme::fixed_seek);

    // Two identical graphs that differ only in the compression scheme used.
    const auto build_graph = [&](const char* graph_id, bool seek) {
      auto& graph = input.add_resource<anim_graph_uncooked>(graph_id);
      graph.set_skeleton_id("rig");

      auto& clip_0 = graph.add_node<anim_graph_node_clip>();
      clip_0.set_clip_id(seek ? "m0s" : "m0f");

      auto& clip_1 = graph.add_node<anim_graph_node_clip>();
      clip_1.set_clip_id(seek ? "m1s" : "m1f");

      auto& factor_param = graph.add_node<anim_graph_node_param>();
      factor_param.set_param_id("weight");

      auto& blend = graph.add_node<anim_graph_node_blend>();
      blend.get_pose_nodes() = {{.id = clip_0.get_id(), .factor = 0.0F},
                                {.id = clip_1.get_id(), .factor = 1.0F}};
      blend.set_factor_node_id(factor_param.get_id());

      auto& additive_node = graph.add_node<anim_graph_node_clip>();
      additive_node.set_clip_id(seek ? "adds" : "addf");

      auto& sum = graph.add_node<anim_graph_node_sum>();
      sum.set_first_node_id(blend.get_id());
      sum.set_second_node_id(additive_node.get_id());

      graph.set_root_node_id(sum.get_id());
    };

    build_graph("graph_fixed", false);
    build_graph("graph_seek", true);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  const auto* graph_fixed = cooked.get_resource<anim_graph>("graph_fixed");
  const auto* graph_seek = cooked.get_resource<anim_graph>("graph_seek");
  TASK_CHECK(graph_fixed != nullptr && graph_seek != nullptr);

  anim_graph_player player_fixed{*graph_fixed};
  anim_graph_player player_seek{*graph_seek};

  skeleton_pose pose_fixed{*skeleton};
  skeleton_pose pose_seek{*skeleton};

  // Drive both graphs with identical phase steps and blend weights.
  const float weights[] = {0.0F, 0.25F, 0.5F, 0.75F, 1.0F};
  for (float weight : weights) {
    params parameters;
    parameters.get_value<float>("weight") = weight;

    for (int step = 0; step < 5; ++step) {
      player_fixed.play(0.1F, parameters, pose_fixed);
      player_seek.play(0.1F, parameters, pose_seek);
    }

    // Object-space tip must match through blend + additive + hierarchy.
    const gsl::index tip = skeleton->get_joints_count() - 1;
    TASK_CHECK(transform_close(pose_fixed.get_transform_object_space(tip),
                               pose_seek.get_transform_object_space(tip), 1e-5F));
    TASK_CHECK(transform_close(pose_fixed.get_transform_joint_space(tip),
                               pose_seek.get_transform_joint_space(tip), 1e-5F));
  }

  return 0;
}

static int check_pipeline_legacy_schemes_still_play()
{
  std::vector<std::byte> buffer;

  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};
    add_skeleton(input, "rig", 2);

    const auto add_legacy = [&](const char* id, clip_compression_scheme scheme) {
      auto& clip = input.add_resource<clip_uncooked>(id);
      clip.set_target_skeleton_id("rig");
      clip.set_compression_scheme(scheme);
      clip.set_tracks({
          {.joint_id = "j0",
           .keys = {{0.0F, {.translation = float3{0, 0, 0}, .rotation = quaternion::identity}},
                    {1.0F, {.translation = float3{2, 0, 0},
                            .rotation = quaternion_from_axis_angle(0, 1, 0, 1.0F)}}}},
      });
    };

    add_legacy("none", clip_compression_scheme::none);
    add_legacy("fixed", clip_compression_scheme::fixed);
    add_legacy("acl", clip_compression_scheme::acl);

    buffer = cook_to_buffer(input);
  }

  project cooked{std::span<std::byte>{buffer}};
  const eely::skeleton* skeleton = cooked.get_resource<eely::skeleton>("rig");
  skeleton_pose pose{*skeleton};

  for (const char* id : std::array<const char*, 3>{"none", "fixed", "acl"}) {
    const auto* clip_resource = cooked.get_resource<clip>(id);
    TASK_CHECK(clip_resource != nullptr);
    auto player = clip_resource->create_player();
    player->play(0.5F, pose);
    // Midpoint translation is about one unit for every legacy scheme.
    TASK_CHECK(std::fabs(pose.get_transform_object_space(0).translation.x - 1.0F) < 0.01F);
  }

  return 0;
}

extern const task_case task_cases[] = {
    {"checkpoints", "layout_bounds", check_checkpoint_layout_bounds},
    {"checkpoints", "round_trip", check_checkpoint_survives_round_trip},
    {"checkpoints", "omitted_header_fields", check_checkpoint_omitted_header_fields},
    {"checkpoints", "stream_identical_to_fixed", check_checkpoint_stream_identical_to_fixed},

    {"seek_values", "matches_fixed_sampling", check_seek_matches_fixed_sampling},
    {"seek_values", "hand_calculated_keys", check_seek_hand_calculated_keys},
    {"seek_values", "reverse_repeat_zero_allocation", check_seek_reverse_repeat_zero_allocation},
    {"seek_values", "two_players_independent", check_seek_two_players_independent},

    {"pipeline", "round_trip_two_players_after_release",
     check_pipeline_round_trip_two_players_after_release},
    {"pipeline", "graph_blend_and_additive", check_pipeline_graph_blend_and_additive},
    {"pipeline", "legacy_schemes_still_play", check_pipeline_legacy_schemes_still_play},
};

extern const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

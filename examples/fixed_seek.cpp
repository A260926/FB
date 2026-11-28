// Headless demonstration of `clip_compression_scheme::fixed_seek`.
//
// It cooks a long, irregular clip through the real production chain
// (`project::cook` -> binary load -> `clip::create_player`), releases the
// uncooked resources, then drives the seek player forwards and backwards and
// verifies the real seek statistics, index layout and object-space tip.
// On success it prints `FIXED_SEEK_DEMO_OK`.

#include "eely/clip/clip.h"
#include "eely/clip/clip_player_fixed_seek.h"
#include "eely/clip/clip_uncooked.h"
#include "eely/math/float3.h"
#include "eely/math/quaternion.h"
#include "eely/math/transform.h"
#include "eely/project/axis_system.h"
#include "eely/project/measurement_unit.h"
#include "eely/project/project.h"
#include "eely/project/project_uncooked.h"
#include "eely/skeleton/skeleton.h"
#include "eely/skeleton/skeleton_pose.h"
#include "eely/skeleton/skeleton_uncooked.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace eely;
using namespace eely::internal;

namespace {
void require(const bool condition, const char* message)
{
  if (!condition) {
    std::printf("FIXED_SEEK_DEMO_FAILED: %s\n", message);
    std::exit(1);
  }
}

bool float3_close(const float3& a, const float3& b, const float eps)
{
  return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps &&
         std::fabs(a.z - b.z) <= eps;
}
}  // namespace

int main()
{
  constexpr gsl::index joints_count{6};
  constexpr float duration{24.0F};
  constexpr int key_count{48};

  std::vector<std::byte> storage(16 * 1024 * 1024);

  // Cook in an inner scope so only the cooked bytes survive into playback.
  {
    project_uncooked input{measurement_unit::meters, axis_system::y_up_x_right_z_forward};

    auto& skel_uncooked = input.add_resource<skeleton_uncooked>("rig");
    for (gsl::index j = 0; j < joints_count; ++j) {
      skeleton_uncooked::joint joint;
      joint.id = std::string("j") + std::to_string(j);
      joint.parent_index = j == 0 ? std::nullopt : std::optional<gsl::index>{j - 1};
      joint.rest_pose_transform =
          transform{.translation = j == 0 ? float3{} : float3{0.0F, 1.0F, 0.0F},
                    .rotation = quaternion_from_axis_angle(0.0F, 1.0F, 0.0F, 0.2F)};
      skel_uncooked.get_joints().push_back(joint);
    }

    std::mt19937 rng(2026);
    std::uniform_real_distribution<float> uni(0.0F, 1.0F);

    std::vector<clip_uncooked_track> tracks;
    for (gsl::index j = 0; j < joints_count; ++j) {
      clip_uncooked_track track;
      track.joint_id = skel_uncooked.get_joints()[j].id;

      for (int k = 0; k < key_count; ++k) {
        float time = duration * static_cast<float>(k) / static_cast<float>(key_count - 1);
        if (k > 0 && k < key_count - 1) {
          time += (uni(rng) - 0.5F) * 0.04F;  // irregular, mostly shared thresholds
        }

        clip_uncooked_key key;
        if (j % 2 == 0 || k == 0 || k == key_count - 1) {
          key.translation = float3{uni(rng) * 3.0F, uni(rng) * 2.0F, uni(rng)};
        }
        key.rotation =
            quaternion_from_axis_angle(uni(rng), uni(rng), uni(rng), uni(rng) * 2.5F);
        if (j % 2 == 1 || k == 0 || k == key_count - 1) {
          key.scale = float3{0.7F + uni(rng), 0.9F + uni(rng), 0.6F + uni(rng)};
        }
        track.keys[time] = key;
      }

      tracks.push_back(std::move(track));
    }

    auto& clip_uncooked = input.add_resource<eely::clip_uncooked>("long_clip");
    clip_uncooked.set_target_skeleton_id("rig");
    clip_uncooked.set_compression_scheme(clip_compression_scheme::fixed_seek);
    clip_uncooked.set_tracks(tracks);

    std::span<std::byte> bytes{storage};
    project::cook(input, bytes);
  }

  // Binary round-trip: only the cooked buffer remains from here on.
  const project cooked{std::span<std::byte>{storage}};

  const skeleton* rig{cooked.get_resource<eely::skeleton>("rig")};
  const clip* clip_resource{cooked.get_resource<eely::clip>("long_clip")};
  require(rig != nullptr && clip_resource != nullptr, "resources missing after load");

  auto player_owner = clip_resource->create_player();
  auto* player = dynamic_cast<clip_player_fixed_seek*>(player_owner.get());
  require(player != nullptr, "fixed_seek player not created");

  const clip_seek_layout layout = player->get_seek_layout();
  require(layout.encoded_records > 0, "encoded record count must be positive");
  require(layout.component_count > 0, "component count must be positive");
  require(layout.checkpoint_count >= 2, "long clip must build several checkpoints");

  const long P = static_cast<long>(layout.encoded_records);
  const long C = static_cast<long>(layout.component_count);
  const long N = static_cast<long>(layout.checkpoint_count);
  const long checkpoint_budget = P / 32 + (P % 32 != 0 ? 1 : 0) + 2;
  const long comparison_budget =
      static_cast<long>(std::ceil(std::log2(static_cast<double>(N) + 1.0))) + 1;
  require(N <= checkpoint_budget, "checkpoint count exceeds ceil(P/32) + 2");

  skeleton_pose pose{*rig};
  const gsl::index tip{rig->get_joints_count() - 1};

  // First query lands at the very end, then reverse, repeat and far jumps.
  const float query_times[] = {duration,        duration * 0.95F, duration * 0.1F,
                               duration * 0.5F, duration * 0.5F, 0.0F,
                               duration,        duration * 0.33F};
  constexpr int query_count = static_cast<int>(sizeof(query_times) / sizeof(query_times[0]));

  std::size_t worst_decoded{0};
  std::size_t worst_comparisons{0};

  for (int i = 0; i < query_count; ++i) {
    const float time = query_times[i];
    player->play(time, pose);

    const clip_seek_stats& stats = player->get_last_seek_stats();
    require(stats.restored_checkpoints == 1, "exactly one checkpoint restored per play");
    require(static_cast<long>(stats.checkpoint_comparisons) <= comparison_budget,
            "checkpoint comparison budget exceeded");
    require(static_cast<long>(stats.decoded_records) <= 32 + 2 * C,
            "decoded record budget exceeded");

    worst_decoded = std::max(worst_decoded, stats.decoded_records);
    worst_comparisons = std::max(worst_comparisons, stats.checkpoint_comparisons);

    const transform& tip_object = pose.get_transform_object_space(tip);
    require(std::isfinite(tip_object.translation.x) && std::isfinite(tip_object.translation.y) &&
                std::isfinite(tip_object.translation.z),
            "object-space tip must be finite");
  }

  // Re-query the same time from different directions and confirm the tip is
  // stable across repeated, out-of-order seeks.
  player->play(duration, pose);
  player->play(duration * 0.25F, pose);
  const float3 tip_first = pose.get_transform_object_space(tip).translation;
  player->play(0.0F, pose);
  player->play(duration * 0.25F, pose);
  const float3 tip_repeated = pose.get_transform_object_space(tip).translation;
  require(float3_close(tip_first, tip_repeated, 1e-6F),
          "tip must be stable across repeated seeks");

  std::printf("FIXED_SEEK_STATS P=%ld C=%ld N=%ld worst_decoded=%zu worst_comparisons=%zu\n", P, C,
              N, worst_decoded, worst_comparisons);
  std::printf("FIXED_SEEK_DEMO_OK\n");
  return 0;
}

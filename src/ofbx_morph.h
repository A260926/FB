#pragma once
#include "ofbx.h"
#include <vector>
#include <cstddef>
namespace ofbx {
struct MorphKey { double time, percent, in_slope, out_slope; };
struct MorphChannelTrack { std::size_t channel; std::vector<MorphKey> keys; };
struct MorphBake {
 std::vector<DVec3> base_positions;
 std::vector<std::vector<DVec3>> targets;
 std::vector<double> times;
 std::vector<double> values, in_tangent, out_tangent;
};
void compileProgressiveMorph(const Geometry& geometry,
 const std::vector<MorphChannelTrack>& tracks, double begin, double end,
 std::size_t max_keys, MorphBake& out);
}

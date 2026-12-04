//
// # Yocto/SVGF: CPU temporally accumulated albedo-free wavelet filtering
//
// This module adds a self-maintained history denoiser for low-sample
// diffuse preview renders. It works entirely in linear space: per-frame
// radiance is converted to an albedo-free irradiance-like signal E = C /
// albedo, history is bilinearly reprojected with surface correspondence
// tests, temporal moments drive a short-history bootstrap variance, and
// an edge-aware a-trous wavelet filters E with variance propagated through
// the same weights. Albedo is multiplied back only for the displayed
// image. No OIDN or external denoising library is used.
//
// The public data layout and entry points follow task_support/svgf_contract.md.
//

#ifndef _YOCTO_SVGF_H_
#define _YOCTO_SVGF_H_

#include <cstdint>
#include <vector>

#include "yocto_trace.h"

// -----------------------------------------------------------------------------
// SVGF API
// -----------------------------------------------------------------------------
namespace yocto {

// Per-frame inputs to the SVGF filter. All arrays are indexed by
// j * width + i with pixel centers at integer (i, j) coordinates.
// `radiance` is the current frame's independent linear RGB sample mean,
// never an accumulated image. Background pixels use instance = -1.
struct svgf_frame {
  int                width = 0, height = 0;
  uint64_t           sequence = 0;
  bool               camera_cut = false;
  vector<vec3f>      radiance;
  vector<vec3f>      albedo;
  vector<vec3f>      normal;
  vector<float>      depth;
  vector<float>      previous_depth;
  vector<vec2f>      previous_pixel;
  vector<int>        instance;
};

// Filter parameters. All values are validated by svgf_filter::resolve.
struct svgf_settings {
  float alpha         = .2f;
  float moments_alpha = .2f;
  float depth_relative = .01f;
  float normal_cos    = .9f;
  float phi_luminance = 4;
  float phi_depth     = 1;
  int   iterations    = 3;  // a-trous layers, must be in [1, 5]
};

// Filter outputs. `image` is the last wavelet layer of E multiplied by the
// current albedo (alpha fixed to 1). `feedback` is always the first
// wavelet layer of E and is the source for the next frame's reprojection.
struct svgf_result {
  image_data      image;
  vector<vec3f>   feedback;
  vector<float>   moment1;
  vector<float>   moment2;
  vector<float>   variance;
  vector<int>     history_length;
};

// Stateful SVGF filter. One instance owns the per-pixel history snapshot;
// callers may freely mutate the frame or returned result afterwards.
class svgf_filter {
 public:
  svgf_result resolve(const svgf_frame& frame,
      const svgf_settings& settings = {});
  void reset();

 private:
  // Immutable snapshot of the previous successfully resolved frame: its
  // geometry channels plus the temporal-stage results that get bilinearly
  // reconstructed during reprojection.
  struct snapshot {
    int            width = 0, height = 0;
    uint64_t       sequence = 0;
    vector<int>    instance;
    vector<vec3f>  normal;
    vector<float>  depth;
    vector<vec3f>  feedback;
    vector<float>  moment1;
    vector<float>  moment2;
    vector<int>    history_length;
  };
  snapshot snap_;
  bool     has_history_ = false;
};

// Production adapter for static opaque matte triangle meshes with a moving
// pinhole perspective camera. The noisy color channel is produced by the
// original naive trace path with a fresh per-frame trace state seeded from
// `params.seed`; the geometry channel uses jitter-free pixel-center rays and
// the original camera/bvh/position/normal/material entry points. The same
// current world points are projected into `previous_camera` using the real
// camera projection (no fixed focal-length formula).
svgf_frame make_svgf_frame(const scene_data& scene,
    const trace_params& params, const camera_data& previous_camera,
    uint64_t sequence, bool camera_cut = false);

}  // namespace yocto

#endif

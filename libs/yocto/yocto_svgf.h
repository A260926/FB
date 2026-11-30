//
// # Yocto/SVGF: CPU low-sample diffuse denoising
//
// Yocto/SVGF is a small CPU spatiotemporal filter for low-sample diffuse
// previews. It is implemented in `yocto_svgf.h` and `yocto_svgf.cpp`.
//

#ifndef _YOCTO_SVGF_H_
#define _YOCTO_SVGF_H_

// -----------------------------------------------------------------------------
// INCLUDES
// -----------------------------------------------------------------------------

#include <cstdint>
#include <vector>

#include "yocto_image.h"
#include "yocto_math.h"
#include "yocto_scene.h"
#include "yocto_trace.h"

// -----------------------------------------------------------------------------
// USING DIRECTIVES
// -----------------------------------------------------------------------------
namespace yocto {

using std::vector;

}  // namespace yocto

// -----------------------------------------------------------------------------
// SVGF API
// -----------------------------------------------------------------------------
namespace yocto {

// Input frame for the SVGF filter. All per-pixel arrays have width*height
// entries. `radiance` is the independent linear RGB sample mean of the
// current frame. Background pixels have `instance == -1`. Valid surfaces have
// `instance >= 0`, a unit world-space geometric normal, and -Z camera depth.
// `previous_pixel` is in previous-image pixel-center index space (integer
// (i,j) is the center of pixel (i,j)); `previous_depth` is the -Z depth of the
// same world point in the previous camera. A previous_depth <= 0 (or a
// non-finite previous_pixel) means the sample cannot be reprojected.
struct svgf_frame {
  int              width        = 0;
  int              height       = 0;
  uint64_t         sequence     = 0;
  bool             camera_cut   = false;
  vector<vec3f>    radiance     = {};
  vector<vec3f>    albedo       = {};
  vector<vec3f>    normal       = {};
  vector<float>    depth        = {};
  vector<float>    previous_depth = {};
  vector<vec2f>    previous_pixel = {};
  vector<int>      instance     = {};
};

// Filter settings. `iterations` is the number of a-trous spatial layers.
struct svgf_settings {
  float alpha          = .2f;
  float moments_alpha  = .2f;
  float depth_relative = .01f;
  float normal_cos     = .9f;
  float phi_luminance  = 4;
  float phi_depth      = 1;
  int   iterations     = 3;
};

// Filter result. `image` is the last-layer irradiance multiplied by the
// current albedo with alpha 1. `feedback` is the first-layer irradiance
// (temporal stage), used as the next frame's reprojection source.
// `moment1`/`moment2`/`history_length` are the temporal stage results.
// `variance` is the last spatial layer's variance.
struct svgf_result {
  image_data    image          = {};
  vector<vec3f> feedback       = {};
  vector<float> moment1        = {};
  vector<float> moment2        = {};
  vector<float> variance       = {};
  vector<int>   history_length = {};
};

// Stateful CPU SVGF filter. History is kept per pixel and per instance.
class svgf_filter {
 public:
  svgf_result resolve(
      const svgf_frame& frame, const svgf_settings& settings = {});
  void reset();

 private:
  bool              has_history_ = false;
  int               width_       = 0;
  int               height_      = 0;
  uint64_t          sequence_    = 0;
  vector<vec3f>     history_feedback_     = {};
  vector<float>     history_moment1_      = {};
  vector<float>     history_moment2_      = {};
  vector<int>       history_length_       = {};
  vector<float>     history_depth_        = {};
  vector<vec3f>     history_normal_       = {};
  vector<int>       history_instance_     = {};
};

// Make an SVGF input frame from a scene, trace parameters, and the previous
// camera. The color channel uses the original naive path tracer with an
// independent seed per frame. Geometry is sampled with undithered pixel-center
// rays through the original camera and scene intersection functions. Only
// opaque matte triangle meshes, static geometry, and pinhole perspective
// cameras without aperture or orthographic projection are supported.
svgf_frame make_svgf_frame(const scene_data& scene, const trace_params& params,
    const camera_data& previous_camera, uint64_t sequence,
    bool camera_cut = false);

}  // namespace yocto

#endif

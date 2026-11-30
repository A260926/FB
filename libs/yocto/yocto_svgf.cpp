//
// # Yocto/SVGF: CPU low-sample diffuse denoising
//

#include "yocto_svgf.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "yocto_bvh.h"
#include "yocto_parallel.h"

// -----------------------------------------------------------------------------
// USING DIRECTIVES
// -----------------------------------------------------------------------------
namespace yocto {

using std::max;
using std::min;
using std::size_t;
using std::vector;

}  // namespace yocto

namespace yocto {

// -----------------------------------------------------------------------------
// SMALL HELPERS
// -----------------------------------------------------------------------------

static constexpr float svgf_epsilon = 1e-3f;

static float svgf_luminance(const vec3f& c) {
  return (c.x + 2 * c.y + c.z) / 4;
}

// Per-channel un-albedo: E = C / max(albedo, eps), no HDR clamp.
static vec3f svgf_unmodulate(const vec3f& c, const vec3f& albedo) {
  return {c.x / max(albedo.x, svgf_epsilon),
      c.y / max(albedo.y, svgf_epsilon),
      c.z / max(albedo.z, svgf_epsilon)};
}

static bool svgf_finite(float v) { return std::isfinite(v); }

static bool svgf_valid_color(const vec3f& c) {
  return svgf_finite(c.x) && svgf_finite(c.y) && svgf_finite(c.z) &&
         c.x >= 0 && c.y >= 0 && c.z >= 0;
}

// Relative depth tolerance used by both reprojection and bootstrap/spatial.
static float svgf_depth_tolerance(
    const svgf_settings& settings, float depth_a, float depth_b) {
  return max(1e-4f, settings.depth_relative * max(depth_a, depth_b));
}

// -----------------------------------------------------------------------------
// VALIDATION
// -----------------------------------------------------------------------------

static void svgf_check_settings(const svgf_settings& settings) {
  if (!svgf_finite(settings.alpha) || settings.alpha <= 0 ||
      settings.alpha > 1)
    throw std::invalid_argument("svgf: bad alpha");
  if (!svgf_finite(settings.moments_alpha) || settings.moments_alpha <= 0 ||
      settings.moments_alpha > 1)
    throw std::invalid_argument("svgf: bad moments_alpha");
  if (!svgf_finite(settings.depth_relative) || settings.depth_relative < 0)
    throw std::invalid_argument("svgf: bad depth_relative");
  if (!svgf_finite(settings.normal_cos) || settings.normal_cos < -1 ||
      settings.normal_cos > 1)
    throw std::invalid_argument("svgf: bad normal_cos");
  if (!svgf_finite(settings.phi_luminance) || settings.phi_luminance <= 0)
    throw std::invalid_argument("svgf: bad phi_luminance");
  if (!svgf_finite(settings.phi_depth) || settings.phi_depth <= 0)
    throw std::invalid_argument("svgf: bad phi_depth");
  if (settings.iterations < 1 || settings.iterations > 5)
    throw std::invalid_argument("svgf: bad iterations");
}

// Validate frame structure and per-pixel validity, before touching history.
static void svgf_check_frame(const svgf_frame& frame) {
  if (frame.width <= 0 || frame.height <= 0)
    throw std::invalid_argument("svgf: bad frame size");
  const size_t width  = (size_t)frame.width;
  const size_t height = (size_t)frame.height;
  if (width > (size_t)std::numeric_limits<int>::max() / height)
    throw std::invalid_argument("svgf: frame size overflow");
  const size_t count = width * height;
  const auto   need  = [&](size_t n) {
    if (n != count) throw std::invalid_argument("svgf: bad array size");
  };
  need(frame.radiance.size());
  need(frame.albedo.size());
  need(frame.normal.size());
  need(frame.depth.size());
  need(frame.previous_depth.size());
  need(frame.previous_pixel.size());
  need(frame.instance.size());
  for (size_t idx = 0; idx < count; idx++) {
    if (frame.instance[idx] < 0) continue;  // background: geometry ignored
    if (!svgf_valid_color(frame.radiance[idx]) ||
        !svgf_valid_color(frame.albedo[idx]))
      throw std::invalid_argument("svgf: bad radiance/albedo");
    auto normal = frame.normal[idx];
    if (!svgf_finite(normal.x) || !svgf_finite(normal.y) ||
        !svgf_finite(normal.z) || std::fabs(length(normal) - 1) > 1e-3f)
      throw std::invalid_argument("svgf: bad normal");
    auto depth = frame.depth[idx];
    if (!svgf_finite(depth) || depth <= 0)
      throw std::invalid_argument("svgf: bad depth");
  }
}

// ---------------------------------------------------------------------------
// TEMPORAL REPROJECTION
// ---------------------------------------------------------------------------

// Bilinear history reconstruction for one pixel. Each tap is rejected
// independently before the bilinear weights are renormalised.
struct svgf_reprojection {
  bool   any      = false;
  vec3f  feedback = {0, 0, 0};
  double moment1  = 0;
  double moment2  = 0;
  double length   = 0;
};

static svgf_reprojection svgf_reproject(const svgf_frame& frame,
    const svgf_settings& settings, size_t width, size_t height,
    const vector<vec3f>& hfb, const vector<float>& hm1,
    const vector<float>& hm2, const vector<int>& hln,
    const vector<float>& hdp, const vector<vec3f>& hnr,
    const vector<int>& hin, size_t idx) {
  auto result = svgf_reprojection{};
  const auto u  = frame.previous_pixel[idx].x;
  const auto v  = frame.previous_pixel[idx].y;
  const auto pd = frame.previous_depth[idx];
  if (!svgf_finite(u) || !svgf_finite(v) || !svgf_finite(pd) || pd <= 0)
    return result;
  const auto i0 = (int)std::floor(u);
  const auto j0 = (int)std::floor(v);
  const auto fx = u - (float)i0;
  const auto fy = v - (float)j0;
  const auto current_normal   = frame.normal[idx];
  const auto current_instance = frame.instance[idx];
  double     weight_sum       = 0;
  for (auto dj = 0; dj < 2; dj++) {
    for (auto di = 0; di < 2; di++) {
      const auto w = (di ? fx : 1 - fx) * (dj ? fy : 1 - fy);
      if (w <= 0) continue;
      const auto ti = i0 + di;
      const auto tj = j0 + dj;
      if (ti < 0 || tj < 0 || ti >= (int)width || tj >= (int)height) continue;
      const auto tidx = (size_t)tj * width + (size_t)ti;
      if (hin[tidx] != current_instance) continue;
      if (dot(current_normal, hnr[tidx]) < settings.normal_cos) continue;
      const auto old_depth = hdp[tidx];
      if (std::fabs(old_depth - pd) >
          svgf_depth_tolerance(settings, old_depth, pd))
        continue;
      weight_sum += w;
      result.feedback.x += w * (double)hfb[tidx].x;
      result.feedback.y += w * (double)hfb[tidx].y;
      result.feedback.z += w * (double)hfb[tidx].z;
      result.moment1 += w * (double)hm1[tidx];
      result.moment2 += w * (double)hm2[tidx];
      result.length += w * (double)hln[tidx];
      result.any = true;
    }
  }
  if (!result.any || weight_sum <= 0) return svgf_reprojection{};
  const auto inv = 1.0 / weight_sum;
  result.feedback = vec3f{(float)((double)result.feedback.x * inv),
      (float)((double)result.feedback.y * inv),
      (float)((double)result.feedback.z * inv)};
  result.moment1 *= inv;
  result.moment2 *= inv;
  result.length *= inv;
  return result;
}

// ---------------------------------------------------------------------------
// FILTER
// ---------------------------------------------------------------------------

static void svgf_allocate_result(svgf_result& result, size_t count) {
  result.feedback.assign(count, {0, 0, 0});
  result.moment1.assign(count, 0);
  result.moment2.assign(count, 0);
  result.variance.assign(count, 0);
  result.history_length.assign(count, 1);
}

static float svgf_kernel_weight(int di, int dj) {
  static constexpr int kernel[5] = {1, 4, 6, 4, 1};
  return (float)(kernel[di + 2] * kernel[dj + 2]);
}

svgf_result svgf_filter::resolve(
    const svgf_frame& frame, const svgf_settings& settings) {
  svgf_check_settings(settings);
  svgf_check_frame(frame);
  const size_t width  = (size_t)frame.width;
  const size_t height = (size_t)frame.height;
  const size_t count  = width * height;

  const bool contiguous = has_history_ && width_ == frame.width &&
                          height_ == frame.height && !frame.camera_cut &&
                          sequence_ != std::numeric_limits<uint64_t>::max() &&
                          frame.sequence == sequence_ + 1;

  // ---- temporal stage ------------------------------------------------------
  auto result         = svgf_result{};
  result.image.width  = frame.width;
  result.image.height = frame.height;
  result.image.linear = true;
  result.image.pixels.assign(count, {0, 0, 0, 1});
  svgf_allocate_result(result, count);

  auto layer_input = vector<vec3f>(count, {0, 0, 0});  // E_temporal
  auto var_input   = vector<float>(count, 0);          // bootstrap variance
  auto feedback_out = vector<vec3f>(count, {0, 0, 0}); // first spatial layer

  for (size_t idx = 0; idx < count; idx++) {
    if (frame.instance[idx] < 0) {
      // background: current color only, never filtered or accumulated
      auto c = frame.radiance[idx];
      result.image.pixels[idx] = {c.x, c.y, c.z, 1};
      feedback_out[idx]        = c;
      const auto y             = svgf_luminance(c);
      result.moment1[idx]      = y;
      result.moment2[idx]      = y * y;
      result.variance[idx]     = 0;
      result.history_length[idx] = 1;
      layer_input[idx]         = c;
      var_input[idx]           = 0;
      continue;
    }

    const vec3f e_cur = svgf_unmodulate(
        frame.radiance[idx], frame.albedo[idx]);

    auto reproj = svgf_reprojection{};
    if (contiguous)
      reproj = svgf_reproject(frame, settings, width, height,
          history_feedback_, history_moment1_, history_moment2_,
          history_length_, history_depth_, history_normal_,
          history_instance_, idx);

    vec3f  e_temporal;
    double m1, m2;
    int    length;
    if (reproj.any) {
      length = (int)std::min(
          32.0, std::max(1.0, std::floor(reproj.length) + 1.0));
      const float a = max(settings.alpha, 1.0f / (float)length);
      const float b = max(settings.moments_alpha, 1.0f / (float)length);
      e_temporal.x = (float)((1 - a) * (double)reproj.feedback.x +
                             (double)a * (double)e_cur.x);
      e_temporal.y = (float)((1 - a) * (double)reproj.feedback.y +
                             (double)a * (double)e_cur.y);
      e_temporal.z = (float)((1 - a) * (double)reproj.feedback.z +
                             (double)a * (double)e_cur.z);
      const double y = svgf_luminance(e_cur);
      m1             = (1 - b) * reproj.moment1 + b * y;
      m2             = (1 - b) * reproj.moment2 + b * y * y;
    } else {
      length    = 1;
      e_temporal = e_cur;
      const double y = svgf_luminance(e_cur);
      m1 = y;
      m2 = y * y;
    }
    auto v = (float)max(0.0, m2 - m1 * m1);

    // bootstrap variance from the current frame neighbourhood, short history
    if (length < 4) {
      const int  ci = (int)(idx % width);
      const int  cj = (int)(idx / width);
      const auto cn = frame.normal[idx];
      const auto cd = frame.depth[idx];
      double     sum = 0, sum_sq = 0;
      int        n = 0;
      for (int dj = -1; dj <= 1; dj++) {
        for (int di = -1; di <= 1; di++) {
          const int i = ci + di;
          const int j = cj + dj;
          if (i < 0 || j < 0 || i >= (int)width || j >= (int)height) continue;
          const size_t nidx = (size_t)j * width + (size_t)i;
          if (frame.instance[nidx] != frame.instance[idx]) continue;
          if (dot(cn, frame.normal[nidx]) < settings.normal_cos) continue;
          if (std::fabs(cd - frame.depth[nidx]) >
              svgf_depth_tolerance(settings, cd, frame.depth[nidx]))
            continue;
          const double y = svgf_luminance(
              svgf_unmodulate(frame.radiance[nidx], frame.albedo[nidx]));
          sum += y;
          sum_sq += y * y;
          n += 1;
        }
      }
      double variance = 0;
      if (n > 1) {
        const double mean = sum / n;
        variance          = sum_sq / n - mean * mean;
      }
      v = (float)max(0.0, variance * (4.0 / (double)length));
    }

    layer_input[idx]           = e_temporal;
    var_input[idx]             = v;
    result.moment1[idx]        = (float)m1;
    result.moment2[idx]        = (float)m2;
    result.history_length[idx] = length;
  }

  // ---- spatial stage -------------------------------------------------------
  auto e_layer = layer_input;
  auto v_layer = var_input;
  for (int iter = 1; iter <= settings.iterations; iter++) {
    const int step  = 1 << iter;
    auto      e_out = vector<vec3f>(count, {0, 0, 0});
    auto      v_out = vector<float>(count, 0);
    for (size_t idx = 0; idx < count; idx++) {
      if (frame.instance[idx] < 0) {
        e_out[idx] = e_layer[idx];
        v_out[idx] = 0;
        continue;
      }
      const int  ci = (int)(idx % width);
      const int  cj = (int)(idx / width);
      const auto ep = e_layer[idx];
      const auto vp = v_layer[idx];
      const auto dp = frame.depth[idx];
      const auto np = frame.normal[idx];
      const auto yp = svgf_luminance(ep);
      const double sigma_l = (double)settings.phi_luminance *
                                 std::sqrt((double)max(vp, 0.0f)) +
                             1e-4;
      const double sigma_d = (double)settings.phi_depth * (double)step + 1e-4;
      double       wsum    = 0;
      double       csum_x = 0, csum_y = 0, csum_z = 0;
      double       vsum = 0;
      for (int dj = -2; dj <= 2; dj++) {
        for (int di = -2; di <= 2; di++) {
          const int i = ci + di * step;
          const int j = cj + dj * step;
          if (i < 0 || j < 0 || i >= (int)width || j >= (int)height) continue;
          const size_t nidx = (size_t)j * width + (size_t)i;
          if (frame.instance[nidx] < 0) continue;
          if (frame.instance[nidx] != frame.instance[idx]) continue;
          if (dot(np, frame.normal[nidx]) < settings.normal_cos) continue;
          const double w_k = (double)svgf_kernel_weight(di, dj);
          const double yq  = svgf_luminance(e_layer[nidx]);
          const double wl  = std::exp(
              -std::fabs((double)yp - yq) / sigma_l);
          const double wd = std::exp(
              -std::fabs((double)dp - (double)frame.depth[nidx]) / sigma_d);
          const double w = w_k * wl * wd;
          if (!(w > 0) || !std::isfinite(w)) continue;
          wsum += w;
          csum_x += w * (double)e_layer[nidx].x;
          csum_y += w * (double)e_layer[nidx].y;
          csum_z += w * (double)e_layer[nidx].z;
          vsum += w * w * (double)max(v_layer[nidx], 0.0f);
        }
      }
      if (wsum <= 0) {
        e_out[idx] = ep;
        v_out[idx] = vp;
        continue;
      }
      e_out[idx] = vec3f{(float)(csum_x / wsum), (float)(csum_y / wsum),
          (float)(csum_z / wsum)};
      v_out[idx] = (float)(vsum / (wsum * wsum));
    }
    e_layer = std::move(e_out);
    v_layer = std::move(v_out);
    if (iter == 1) feedback_out = e_layer;
  }

  // final display: last-layer irradiance modulated by current albedo
  for (size_t idx = 0; idx < count; idx++) {
    if (frame.instance[idx] < 0) {
      auto c = frame.radiance[idx];
      result.image.pixels[idx] = {c.x, c.y, c.z, 1};
      continue;
    }
    auto c = e_layer[idx] * frame.albedo[idx];
    result.image.pixels[idx] = {c.x, c.y, c.z, 1};
  }
  result.feedback = feedback_out;
  result.variance = v_layer;

  // ---- commit history ------------------------------------------------------
  width_       = frame.width;
  height_      = frame.height;
  sequence_    = frame.sequence;
  has_history_ = true;
  history_feedback_ = result.feedback;
  history_moment1_  = result.moment1;
  history_moment2_  = result.moment2;
  history_length_   = result.history_length;
  history_depth_    = frame.depth;
  history_normal_   = frame.normal;
  history_instance_ = frame.instance;
  return result;
}

void svgf_filter::reset() {
  has_history_ = false;
  width_       = 0;
  height_      = 0;
  sequence_    = 0;
  history_feedback_.clear();
  history_moment1_.clear();
  history_moment2_.clear();
  history_length_.clear();
  history_depth_.clear();
  history_normal_.clear();
  history_instance_.clear();
}

}  // namespace yocto

// ---------------------------------------------------------------------------
// PRODUCTION ADAPTER
// ---------------------------------------------------------------------------
namespace yocto {

static void svgf_check_camera(const camera_data& camera) {
  const auto& f = camera.frame;
  for (auto axis : {f.x, f.y, f.z}) {
    if (!svgf_finite(axis.x) || !svgf_finite(axis.y) || !svgf_finite(axis.z))
      throw std::invalid_argument("svgf: bad camera frame");
    if (std::fabs(length(axis) - 1) > 1e-3f)
      throw std::invalid_argument("svgf: bad camera frame");
  }
  if (!svgf_finite(f.o.x) || !svgf_finite(f.o.y) || !svgf_finite(f.o.z))
    throw std::invalid_argument("svgf: bad camera frame");
  if (std::fabs(dot(f.x, f.y)) > 1e-3f || std::fabs(dot(f.x, f.z)) > 1e-3f ||
      std::fabs(dot(f.y, f.z)) > 1e-3f)
    throw std::invalid_argument("svgf: bad camera frame");
  if (!svgf_finite(camera.film) || camera.film <= 0)
    throw std::invalid_argument("svgf: bad camera film");
  if (!svgf_finite(camera.lens) || camera.lens <= 0)
    throw std::invalid_argument("svgf: bad camera lens");
  if (!svgf_finite(camera.aspect) || camera.aspect <= 0)
    throw std::invalid_argument("svgf: bad camera aspect");
  if (camera.aperture != 0)
    throw std::invalid_argument("svgf: aperture not supported");
  if (camera.orthographic)
    throw std::invalid_argument("svgf: orthographic not supported");
}

// Image size for a camera with the given aspect and resolution, matching
// make_trace_state.
static vec2i svgf_image_size(const camera_data& camera, int resolution) {
  if (camera.aspect >= 1)
    return {resolution, (int)std::round(resolution / camera.aspect)};
  return {(int)std::round(resolution * camera.aspect), resolution};
}

// Project a world point into a pinhole camera, returning pixel-center index
// space coordinates plus the -Z depth. Returns false if the point is behind
// the camera or projects outside the image.
static bool svgf_project(const camera_data& camera, const vec3f& position,
    const vec2i& size, vec2f& pixel, float& depth) {
  const auto camera_space = transform_point_inverse(camera.frame, position);
  const auto z            = -camera_space.z;  // -Z depth
  if (!svgf_finite(z) || z <= 0) return false;
  const auto film = camera.aspect >= 1
                        ? vec2f{camera.film, camera.film / camera.aspect}
                        : vec2f{camera.film * camera.aspect, camera.film};
  const auto ux = 0.5f + camera_space.x * camera.lens / (z * film.x);
  const auto uy = 0.5f - camera_space.y * camera.lens / (z * film.y);
  if (!svgf_finite(ux) || !svgf_finite(uy)) return false;
  if (ux < 0 || ux > 1 || uy < 0 || uy > 1) return false;
  pixel = vec2f{ux * (float)size.x - 0.5f, uy * (float)size.y - 0.5f};
  depth = z;
  return true;
}

svgf_frame make_svgf_frame(const scene_data& scene, const trace_params& params,
    const camera_data& previous_camera, uint64_t sequence, bool camera_cut) {
  if (params.resolution <= 0)
    throw std::invalid_argument("svgf: bad resolution");
  if (params.samples <= 0) throw std::invalid_argument("svgf: bad samples");
  if (params.bounces <= 0) throw std::invalid_argument("svgf: bad bounces");
  if (params.camera < 0 || (size_t)params.camera >= scene.cameras.size())
    throw std::invalid_argument("svgf: bad camera index");
  const auto& camera = scene.cameras[params.camera];
  svgf_check_camera(camera);
  svgf_check_camera(previous_camera);

  auto frame       = svgf_frame{};
  frame.sequence   = sequence;
  frame.camera_cut = camera_cut;

  const auto size = svgf_image_size(camera, params.resolution);
  frame.width     = size.x;
  frame.height    = size.y;
  if (frame.width <= 0 || frame.height <= 0)
    throw std::invalid_argument("svgf: bad image size");
  const size_t count = (size_t)frame.width * (size_t)frame.height;
  const auto   prev_size = svgf_image_size(previous_camera, params.resolution);

  frame.radiance.assign(count, {0, 0, 0});
  frame.albedo.assign(count, {1, 1, 1});
  frame.normal.assign(count, {0, 0, 0});
  frame.depth.assign(count, 0);
  frame.previous_depth.assign(count, -1);
  frame.previous_pixel.assign(count, {0, 0});
  frame.instance.assign(count, -1);

  // ---- color channel: original naive path tracer, independent per frame ----
  auto color_params    = params;
  color_params.sampler = trace_sampler_type::naive;
  auto raw             = trace_image(scene, color_params);
  if (raw.width != frame.width || raw.height != frame.height)
    throw std::invalid_argument("svgf: trace size mismatch");
  for (size_t idx = 0; idx < count; idx++) {
    auto c = raw.pixels[idx];
    if (!svgf_finite(c.x) || !svgf_finite(c.y) || !svgf_finite(c.z) ||
        !svgf_finite(c.w))
      throw std::invalid_argument("svgf: bad trace output");
    frame.radiance[idx] = {max(c.x, 0.0f), max(c.y, 0.0f), max(c.z, 0.0f)};
  }

  // ---- geometry channel: undithered pixel-center rays ----------------------
  auto bvh = make_scene_bvh(scene, false, params.noparallel);
  const auto geometry_sample = [&](int i, int j) {
    const size_t idx = (size_t)j * (size_t)frame.width + (size_t)i;
    const auto   uv  = vec2f{(i + 0.5f) / (float)frame.width,
        (j + 0.5f) / (float)frame.height};
    const auto   ray = eval_camera(camera, uv, {0, 0});
    const auto   hit = intersect_scene_bvh(bvh, scene, ray);
    if (!hit.hit) return;  // background
    auto&      instance = scene.instances[hit.instance];
    const auto position = eval_position(scene, instance, hit.element, hit.uv);
    auto       geo_normal = eval_element_normal(scene, instance, hit.element);
    if (length(geo_normal) <= 0) return;
    geo_normal              = normalize(geo_normal);
    const auto material     = eval_material(scene, instance, hit.element, hit.uv);
    const auto camera_space = transform_point_inverse(camera.frame, position);
    const auto depth        = -camera_space.z;
    if (!svgf_finite(depth) || depth <= 0) return;
    frame.instance[idx] = hit.instance;
    frame.albedo[idx]   = material.color;
    frame.normal[idx]   = geo_normal;
    frame.depth[idx]    = depth;
    vec2f prev_pixel;
    float prev_depth;
    if (svgf_project(
            previous_camera, position, prev_size, prev_pixel, prev_depth)) {
      frame.previous_pixel[idx] = prev_pixel;
      frame.previous_depth[idx] = prev_depth;
    } else {
      frame.previous_pixel[idx] = {0, 0};
      frame.previous_depth[idx] = -1;
    }
  };
  if (params.noparallel) {
    for (int j = 0; j < frame.height; j++)
      for (int i = 0; i < frame.width; i++) geometry_sample(i, j);
  } else {
    parallel_for(frame.width, frame.height, geometry_sample);
  }
  return frame;
}

}  // namespace yocto

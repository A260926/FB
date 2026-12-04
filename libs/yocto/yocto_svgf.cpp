//
// # Yocto/SVGF: CPU temporally accumulated albedo-free wavelet filtering
//
// Implementation of the contract in task_support/svgf_contract.md.
// All scalar statistics are accumulated in double and stored as float.
//

#include "yocto_svgf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

namespace yocto {

namespace {

using d3 = std::array<double, 3>;

inline double svgf_luma(const d3& c) {
  return (c[0] + 2.0 * c[1] + c[2]) / 4.0;
}
inline double svgf_luma(const vec3f& c) {
  return ((double)c.x + 2.0 * (double)c.y + (double)c.z) / 4.0;
}
inline double dot3d(const vec3f& a, const vec3f& b) {
  return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
}
inline bool finite3(const vec3f& v) {
  return std::isfinite((double)v.x) && std::isfinite((double)v.y) &&
         std::isfinite((double)v.z);
}

void require(bool cond, const char* message) {
  if (!cond) throw std::invalid_argument(std::string("svgf: ") + message);
}

// Validate the filter settings. Throws invalid_argument for illegal values.
void validate_settings(const svgf_settings& s) {
  require(std::isfinite((double)s.alpha) && s.alpha > 0.0f &&
              s.alpha <= 1.0f,
      "alpha must be finite and in (0, 1]");
  require(std::isfinite((double)s.moments_alpha) && s.moments_alpha > 0.0f &&
              s.moments_alpha <= 1.0f,
      "moments_alpha must be finite and in (0, 1]");
  require(std::isfinite((double)s.depth_relative) && s.depth_relative >= 0.0f,
      "depth_relative must be finite and non-negative");
  require(std::isfinite((double)s.normal_cos) && s.normal_cos >= -1.0f &&
              s.normal_cos <= 1.0f,
      "normal_cos must be finite and in [-1, 1]");
  require(std::isfinite((double)s.phi_luminance) && s.phi_luminance > 0.0f,
      "phi_luminance must be finite and positive");
  require(std::isfinite((double)s.phi_depth) && s.phi_depth > 0.0f,
      "phi_depth must be finite and positive");
  require(s.iterations >= 1 && s.iterations <= 5,
      "iterations must be in [1, 5]");
}

// Validate frame shape, array lengths and per-surface fields. Background
// pixels (instance == -1) have no geometry fields to check.
void validate_frame(const svgf_frame& f) {
  require(f.width > 0 && f.height > 0, "width and height must be positive");
  const size_t w = (size_t)f.width;
  const size_t h = (size_t)f.height;
  require(w <= (size_t)(~size_t(0)) / h, "width*height overflows size_t");
  const size_t n = w * h;
  require(f.radiance.size() == n, "radiance length does not match width*height");
  require(f.albedo.size() == n, "albedo length does not match width*height");
  require(f.normal.size() == n, "normal length does not match width*height");
  require(f.depth.size() == n, "depth length does not match width*height");
  require(f.previous_depth.size() == n,
      "previous_depth length does not match width*height");
  require(f.previous_pixel.size() == n,
      "previous_pixel length does not match width*height");
  require(f.instance.size() == n, "instance length does not match width*height");

  for (size_t i = 0; i < n; ++i) {
    const int inst = f.instance[i];
    require(inst == -1 || inst >= 0, "instance ids must be -1 (background) or >= 0");
    if (inst == -1) continue;  // background geometry fields are not checked

    const vec3f& c = f.radiance[i];
    require(finite3(c) && c.x >= 0.0f && c.y >= 0.0f && c.z >= 0.0f,
        "surface radiance must be finite and non-negative");
    const vec3f& a = f.albedo[i];
    require(finite3(a) && a.x >= 0.0f && a.y >= 0.0f && a.z >= 0.0f,
        "surface albedo must be finite and non-negative");
    require(std::isfinite((double)f.depth[i]) && f.depth[i] > 0.0f,
        "surface depth must be finite and positive");
    const vec3f& nm = f.normal[i];
    require(finite3(nm), "surface normal must be finite");
    const double nl2 = dot3d(nm, nm);
    require(nl2 > 0.0 && std::abs(std::sqrt(nl2) - 1.0) <= 1e-3,
        "surface normal must be a unit vector");
  }
}

// Inverse-project a world point into a pinhole camera's pixel-center index
// space. Returns the camera-space -Z depth (0 when the point is behind or on
// the camera plane, which means "no reuse" to the caller).
vec2f project_previous(const camera_data& cam, const vec3f& point, int width,
    int height, float& previous_depth) {
  const vec3f local = transform_point_inverse(cam.frame, point);
  if (!finite3(local) || local.z >= 0.0f) {
    previous_depth = 0.0f;
    return {0.0f, 0.0f};
  }
  const double depth = -(double)local.z;
  const vec2f film = cam.aspect >= 1.0f
                         ? vec2f{cam.film, cam.film / cam.aspect}
                         : vec2f{cam.film * cam.aspect, cam.film};
  // Inverse of eval_camera's q = {film.x*(0.5-u), film.y*(v-0.5), lens}.
  const double u = 0.5 - ((double)local.x / (double)local.z) *
                              (double)cam.lens / (double)film.x;
  const double v = 0.5 + ((double)local.y / (double)local.z) *
                              (double)cam.lens / (double)film.y;
  previous_depth = (float)depth;
  return {(float)(u * (double)width - 0.5),
      (float)(v * (double)height - 0.5)};
}

// Validate the cameras used by the production adapter.
void validate_camera(const camera_data& cam, const char* name) {
  require(std::isfinite((double)cam.film) && cam.film > 0.0f,
      "camera film must be finite and positive");
  require(std::isfinite((double)cam.lens) && cam.lens > 0.0f,
      "camera lens must be finite and positive");
  require(std::isfinite((double)cam.aspect) && cam.aspect > 0.0f,
      "camera aspect must be finite and positive");
  require(std::isfinite((double)cam.aperture), "camera aperture must be finite");
  require(cam.aperture == 0.0f, "camera aperture must be 0 for the SVGF adapter");
  require(!cam.orthographic, "orthographic cameras are not supported");
  require(finite3(cam.frame.x) && finite3(cam.frame.y) &&
              finite3(cam.frame.z) && finite3(cam.frame.o),
      "camera frame must be finite");
  const auto& fr = cam.frame;
  require(std::abs(dot3d(fr.x, fr.x) - 1.0) <= 1e-3 &&
              std::abs(dot3d(fr.y, fr.y) - 1.0) <= 1e-3 &&
              std::abs(dot3d(fr.z, fr.z) - 1.0) <= 1e-3,
      "camera frame axes must be unit");
  require(std::abs(dot3d(fr.x, fr.y)) <= 1e-3 &&
              std::abs(dot3d(fr.x, fr.z)) <= 1e-3 &&
              std::abs(dot3d(fr.y, fr.z)) <= 1e-3,
      "camera frame axes must be orthogonal");
  (void)name;
}

}  // namespace

// -----------------------------------------------------------------------------
// SVGF filter
// -----------------------------------------------------------------------------

svgf_result svgf_filter::resolve(
    const svgf_frame& frame, const svgf_settings& settings) {
  // All validation happens before any member state is touched, so a failed
  // resolve leaves the previous history intact.
  validate_settings(settings);
  validate_frame(frame);

  const int W = frame.width;
  const int H = frame.height;
  const size_t N = (size_t)W * (size_t)H;

  // History is reused only for a strictly contiguous sequence with the same
  // size and no camera cut. UINT64_MAX must not wrap into a valid adjacent id.
  const bool contiguous =
      has_history_ && snap_.width == W && snap_.height == H &&
      !frame.camera_cut &&
      snap_.sequence != std::numeric_limits<uint64_t>::max() &&
      frame.sequence == snap_.sequence + 1;

  // Current albedo-free signal E = C / max(albedo, 1e-3), computed in double.
  vector<d3> E(N), E_temporal(N);
  vector<double> moment1(N), moment2(N), variance_in(N);
  vector<int> history_length(N);
  for (size_t i = 0; i < N; ++i) {
    if (frame.instance[i] < 0) {
      E[i] = {(double)frame.radiance[i].x, (double)frame.radiance[i].y,
          (double)frame.radiance[i].z};
      E_temporal[i] = E[i];
      const double y = svgf_luma(frame.radiance[i]);
      moment1[i] = y;
      moment2[i] = y * y;
      variance_in[i] = 0.0;
      history_length[i] = 0;
      continue;
    }
    E[i] = {(double)frame.radiance[i].x /
                std::max((double)frame.albedo[i].x, 1e-3),
        (double)frame.radiance[i].y /
            std::max((double)frame.albedo[i].y, 1e-3),
        (double)frame.radiance[i].z /
            std::max((double)frame.albedo[i].z, 1e-3)};
  }

  // ---- Temporal accumulation with bilinear reprojection --------------------
  for (int j = 0; j < H; ++j) {
    for (int i = 0; i < W; ++i) {
      const size_t p = (size_t)j * W + i;
      if (frame.instance[p] < 0) continue;  // background bypasses history

      const double y_current = svgf_luma(E[p]);
      double hist_color[3] = {0.0, 0.0, 0.0};
      double hist_m1 = 0.0, hist_m2 = 0.0, hist_len = 0.0;
      double weight_sum = 0.0;

      const vec2f& pp = frame.previous_pixel[p];
      const double ppx = (double)pp.x;
      const double ppy = (double)pp.y;
      const double old_depth_here = (double)frame.previous_depth[p];
      const bool reprojection_usable =
          contiguous && std::isfinite(ppx) && std::isfinite(ppy) &&
          std::isfinite(old_depth_here) && old_depth_here > 0.0 &&
          // Keep the floor-to-int conversion in range; outside this band all
          // four bilinear taps are necessarily out of bounds.
          ppx >= -2.0 && ppx <= (double)W + 1.0 && ppy >= -2.0 &&
          ppy <= (double)H + 1.0;

      if (reprojection_usable) {
        const long x0 = (long)std::floor(ppx);
        const long y0 = (long)std::floor(ppy);
        const double fx = ppx - (double)x0;
        const double fy = ppy - (double)y0;
        // Raw bilinear weights for the four taps in (x,y) order.
        const double raw_w[4] = {(1.0 - fx) * (1.0 - fy),
            fx * (1.0 - fy), (1.0 - fx) * fy, fx * fy};
        const int tap_x[2] = {(int)x0, (int)(x0 + 1)};
        const int tap_y[2] = {(int)y0, (int)(y0 + 1)};

        int tap = 0;
        for (int ty = 0; ty < 2; ++ty) {
          for (int tx = 0; tx < 2; ++tx) {
            const double w = raw_w[tap++];
            if (w <= 0.0) continue;
            const int qx = tap_x[tx];
            const int qy = tap_y[ty];
            // Reject before interpolation: bounds first, then correspondence.
            if (qx < 0 || qx >= W || qy < 0 || qy >= H) continue;
            const size_t q = (size_t)qy * W + qx;
            if (snap_.instance[q] != frame.instance[p]) continue;
            if (dot3d(frame.normal[p], snap_.normal[q]) <
                (double)settings.normal_cos)
              continue;
            const double old_depth = (double)snap_.depth[q];
            const double depth_tol = std::max(1e-4,
                (double)settings.depth_relative *
                    std::max(old_depth, old_depth_here));
            if (!std::isfinite(old_depth) ||
                std::abs(old_depth - old_depth_here) > depth_tol)
              continue;

            // Keep the original bilinear weight; renormalize after rejection.
            weight_sum += w;
            for (int c = 0; c < 3; ++c)
              hist_color[c] += w * (double)snap_.feedback[q][c];
            hist_m1 += w * (double)snap_.moment1[q];
            hist_m2 += w * (double)snap_.moment2[q];
            hist_len += w * (double)snap_.history_length[q];
          }
        }
      }

      if (weight_sum > 0.0) {
        for (int c = 0; c < 3; ++c) hist_color[c] /= weight_sum;
        hist_m1 /= weight_sum;
        hist_m2 /= weight_sum;
        hist_len /= weight_sum;

        // Reconstructed history length: floor of the weighted length plus one,
        // capped at 32.
        int hlen = (int)std::floor(hist_len);
        hlen = std::max(1, hlen + 1);
        hlen = std::min(32, hlen);
        history_length[p] = hlen;

        const double a =
            std::max((double)settings.alpha, 1.0 / (double)hlen);
        const double b =
            std::max((double)settings.moments_alpha, 1.0 / (double)hlen);
        for (int c = 0; c < 3; ++c)
          E_temporal[p][c] =
              (1.0 - a) * hist_color[c] + a * E[p][c];
        moment1[p] = (1.0 - b) * hist_m1 + b * y_current;
        moment2[p] = (1.0 - b) * hist_m2 + b * y_current * y_current;
      } else {
        // No usable tap (or no history): start a fresh one-frame history.
        history_length[p] = 1;
        E_temporal[p] = E[p];
        moment1[p] = y_current;
        moment2[p] = y_current * y_current;
      }

      variance_in[p] = std::max(moment2[p] - moment1[p] * moment1[p], 0.0);

      // Short-history bootstrap: estimate spatial noise scale from the
      // current 3x3 same-surface neighborhood. This replaces only the wavelet
      // input variance; the temporal moments and E_temporal are untouched.
      if (history_length[p] < 4) {
        double ys[9];
        int count = 0;
        const int ci = i;
        const int cj = j;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int qx = ci + dx;
            const int qy = cj + dy;
            if (qx < 0 || qx >= W || qy < 0 || qy >= H) continue;
            const size_t q = (size_t)qy * W + qx;
            if (frame.instance[q] != frame.instance[p]) continue;
            if (dot3d(frame.normal[p], frame.normal[q]) <
                (double)settings.normal_cos)
              continue;
            const double dp = (double)frame.depth[p];
            const double dq = (double)frame.depth[q];
            const double depth_tol = std::max(1e-4,
                (double)settings.depth_relative * std::max(dp, dq));
            if (std::abs(dp - dq) > depth_tol) continue;
            ys[count++] = svgf_luma(E[q]);
          }
        }
        double mean = 0.0;
        for (int k = 0; k < count; ++k) mean += ys[k];
        mean /= (double)count;
        double population_variance = 0.0;
        for (int k = 0; k < count; ++k) {
          const double d = ys[k] - mean;
          population_variance += d * d;
        }
        population_variance /= (double)count;  // population variance
        variance_in[p] =
            population_variance * 4.0 / (double)history_length[p];
      }
    }
  }

  // ---- Edge-aware a-trous wavelet -----------------------------------------
  static const double kernel[5] = {1.0, 4.0, 6.0, 4.0, 1.0};

  vector<d3> layer_in = E_temporal;
  vector<d3> layer_out(N);
  vector<double> variance_layer_in = variance_in;
  vector<double> variance_layer_out(N);
  vector<d3> first_layer_energy;

  for (int k = 0; k < settings.iterations; ++k) {
    const int step = 1 << k;  // layer k uses stride 2^k
    const double depth_scale = (double)settings.phi_depth * (double)step;
    const double depth_epsilon_denom = depth_scale + 1e-4;

    for (int j = 0; j < H; ++j) {
      for (int i = 0; i < W; ++i) {
        const size_t p = (size_t)j * W + i;
        if (frame.instance[p] < 0) {
          // Background is passed through untouched and never participates.
          layer_out[p] = layer_in[p];
          variance_layer_out[p] = 0.0;
          continue;
        }

        const double y_center = svgf_luma(layer_in[p]);
        const double v_center = std::max(variance_layer_in[p], 0.0);
        const double luminance_denom =
            (double)settings.phi_luminance * std::sqrt(v_center) + 1e-4;

        double weight_sum = 0.0;
        double variance_sum = 0.0;
        d3 color_sum{0.0, 0.0, 0.0};

        for (int ty = -2; ty <= 2; ++ty) {
          for (int tx = -2; tx <= 2; ++tx) {
            const int qx = i + tx * step;
            const int qy = j + ty * step;
            // Out-of-image taps are skipped; edges are never clamped.
            if (qx < 0 || qx >= W || qy < 0 || qy >= H) continue;
            const size_t q = (size_t)qy * W + qx;
            if (frame.instance[q] < 0 ||
                frame.instance[q] != frame.instance[p])
              continue;
            if (dot3d(frame.normal[p], frame.normal[q]) <
                (double)settings.normal_cos)
              continue;

            const double kernel_weight =
                kernel[tx + 2] * kernel[ty + 2];
            const double y_tap = svgf_luma(layer_in[q]);
            const double luminance_weight =
                std::exp(-std::abs(y_center - y_tap) / luminance_denom);
            const double depth_delta =
                std::abs((double)frame.depth[p] - (double)frame.depth[q]);
            const double depth_weight =
                std::exp(-depth_delta / depth_epsilon_denom);
            const double w =
                kernel_weight * luminance_weight * depth_weight;
            if (!(w > 0.0) || !std::isfinite(w)) continue;

            weight_sum += w;
            for (int c = 0; c < 3; ++c)
              color_sum[c] += w * layer_in[q][c];
            // Variance propagates with squared weights, not linearly.
            variance_sum += w * w * variance_layer_in[q];
          }
        }

        // The center tap always contributes a positive finite weight.
        layer_out[p] = {color_sum[0] / weight_sum, color_sum[1] / weight_sum,
            color_sum[2] / weight_sum};
        variance_layer_out[p] =
            variance_sum / (weight_sum * weight_sum);
      }
    }

    if (k == 0) first_layer_energy = layer_out;  // feedback source
    layer_in.swap(layer_out);
    variance_layer_in.swap(variance_layer_out);
    // layer_out / variance_layer_out now hold the previous input buffers and
    // are overwritten completely on the next layer.
  }

  // ---- Assemble the result ------------------------------------------------
  svgf_result result;
  result.image.width = frame.width;
  result.image.height = frame.height;
  result.image.linear = true;
  result.image.pixels.assign(N, vec4f{0.0f, 0.0f, 0.0f, 1.0f});
  result.feedback.resize(N);
  result.moment1.resize(N);
  result.moment2.resize(N);
  result.variance.resize(N);
  result.history_length.resize(N);

  for (size_t i = 0; i < N; ++i) {
    if (frame.instance[i] < 0) {
      // Background returns the current color directly.
      result.image.pixels[i] = {frame.radiance[i].x, frame.radiance[i].y,
          frame.radiance[i].z, 1.0f};
      result.feedback[i] = frame.radiance[i];
      const double y = svgf_luma(frame.radiance[i]);
      result.moment1[i] = (float)y;
      result.moment2[i] = (float)(y * y);
      result.variance[i] = 0.0f;
      result.history_length[i] = 0;
      continue;
    }

    // Display: last layer E multiplied by the current albedo, alpha fixed 1.
    result.image.pixels[i] = {
        (float)(layer_in[i][0] * (double)frame.albedo[i].x),
        (float)(layer_in[i][1] * (double)frame.albedo[i].y),
        (float)(layer_in[i][2] * (double)frame.albedo[i].z), 1.0f};
    // Feedback is the FIRST layer E, never the final display image and never
    // multiplied by albedo.
    result.feedback[i] = {(float)first_layer_energy[i][0],
        (float)first_layer_energy[i][1], (float)first_layer_energy[i][2]};
    result.moment1[i] = (float)moment1[i];
    result.moment2[i] = (float)moment2[i];
    result.variance[i] = (float)std::max(variance_layer_in[i], 0.0);
    result.history_length[i] = history_length[i];
  }

  // ---- Commit the immutable snapshot only after full success --------------
  snap_.width = frame.width;
  snap_.height = frame.height;
  snap_.sequence = frame.sequence;
  snap_.instance = frame.instance;
  snap_.normal = frame.normal;
  snap_.depth = frame.depth;
  snap_.feedback = result.feedback;
  snap_.moment1 = result.moment1;
  snap_.moment2 = result.moment2;
  snap_.history_length = result.history_length;
  has_history_ = true;

  return result;
}

void svgf_filter::reset() {
  snap_ = snapshot{};
  has_history_ = false;
}

// -----------------------------------------------------------------------------
// Production adapter
// -----------------------------------------------------------------------------

svgf_frame make_svgf_frame(const scene_data& scene,
    const trace_params& params, const camera_data& previous_camera,
    uint64_t sequence, bool camera_cut) {
  require(params.camera >= 0 && params.camera < (int)scene.cameras.size(),
      "trace_params.camera must index a scene camera");
  require(params.resolution > 0, "trace_params.resolution must be positive");
  require(params.samples > 0, "trace_params.samples must be positive");
  require(params.bounces >= 0, "trace_params.bounces must be non-negative");
  const camera_data& current_camera = scene.cameras[params.camera];
  validate_camera(current_camera, "current");
  validate_camera(previous_camera, "previous");

  // Dimensions follow make_trace_state's resolution/aspect rule so the frame
  // grid matches the rendered state image.
  int width = 0, height = 0;
  if (current_camera.aspect >= 1.0f) {
    width = params.resolution;
    height = (int)std::round((double)params.resolution /
                             (double)current_camera.aspect);
  } else {
    height = params.resolution;
    width = (int)std::round((double)params.resolution *
                            (double)current_camera.aspect);
  }
  require(width > 0 && height > 0, "computed frame dimensions must be positive");
  const size_t n = (size_t)width * (size_t)height;

  // The noisy color channel always uses the original naive integrator with a
  // fresh state seeded by params.seed -- never an accumulated old state.
  trace_params render_params = params;
  render_params.sampler = trace_sampler_type::naive;
  render_params.embreebvh = false;  // use the in-tree CPU BVH
  trace_bvh bvh = make_trace_bvh(scene, render_params);
  trace_lights lights = make_trace_lights(scene, render_params);
  trace_state state = make_trace_state(scene, render_params);
  while (state.samples < render_params.samples)
    trace_samples(state, scene, bvh, lights, render_params);

  svgf_frame frame;
  frame.width = width;
  frame.height = height;
  frame.sequence = sequence;
  frame.camera_cut = camera_cut;
  frame.radiance.resize(n);
  frame.albedo.resize(n);
  frame.normal.resize(n);
  frame.depth.resize(n);
  frame.previous_depth.resize(n);
  frame.previous_pixel.resize(n);
  frame.instance.resize(n);

  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      const size_t p = (size_t)j * width + i;
      frame.radiance[p] = {state.image[p].x, state.image[p].y,
          state.image[p].z};

      // Jitter-free pixel-center ray through the real camera model.
      const vec2f uv{((float)i + 0.5f) / (float)width,
          ((float)j + 0.5f) / (float)height};
      const ray3f ray = eval_camera(current_camera, uv, {0.0f, 0.0f});
      const scene_intersection hit =
          intersect_scene_bvh(bvh.bvh, scene, ray);

      if (!hit.hit) {
        frame.instance[p] = -1;
        frame.albedo[p] = {1.0f, 1.0f, 1.0f};
        frame.normal[p] = {0.0f, 0.0f, 1.0f};
        frame.depth[p] = 0.0f;
        frame.previous_depth[p] = 0.0f;
        frame.previous_pixel[p] = {0.0f, 0.0f};
        continue;
      }

      const int instance_id = hit.instance;
      const instance_data& instance = scene.instances[instance_id];
      const vec3f position =
          eval_position(scene, instance, hit.element, hit.uv);
      // Geometric face normal (not a multi-sample or interpolated normal).
      const vec3f normal =
          eval_element_normal(scene, instance, hit.element);
      const vec3f current_local =
          transform_point_inverse(current_camera.frame, position);
      const float current_depth = (float)(-(double)current_local.z);
      const material_data& material = scene.materials[instance.material];

      frame.instance[p] = instance_id;
      frame.normal[p] = normal;
      frame.depth[p] = current_depth;
      frame.albedo[p] = material.color;

      // Project the same world point into the previous camera using its real
      // projection and aspect; points behind the old camera get depth <= 0.
      float previous_depth = 0.0f;
      frame.previous_pixel[p] = project_previous(
          previous_camera, position, width, height, previous_depth);
      frame.previous_depth[p] = previous_depth;
    }
  }

  return frame;
}

}  // namespace yocto

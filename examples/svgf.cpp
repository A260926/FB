//
// examples/svgf.cpp -- CPU SVGF low-sample preview demo.
//
// Generates a static opaque matte triangle scene with a moving pinhole
// perspective camera (two differently colored backdrop regions and a green
// foreground card), renders each frame with the original naive integrator at
// low spp through make_svgf_frame, accumulates history in one svgf_filter,
// and writes the last frame's raw noisy image and the filtered image as PPM
// (P6, 8-bit). All filtering math is linear; the PPM bytes are sRGB encoded
// only for display.
//
// Usage: svgf_example <output_directory>
//

#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

using namespace yocto;

namespace {

// Build the demo scene. Coordinates are in meters; the camera looks along
// its local -Z with an identity orientation and translates along x.
scene_data build_demo_scene() {
  scene_data scene;
  auto add_quad = [&](vec3f p00, vec3f p10, vec3f p11, vec3f p01,
                      vec3f color) {
    shape_data shape;
    shape.positions = {p00, p10, p11, p01};
    shape.triangles = {{0, 1, 2}, {0, 2, 3}};
    scene.shapes.push_back(shape);
    material_data material;
    material.type = material_type::matte;
    material.color = color;
    scene.materials.push_back(material);
    instance_data instance;
    instance.shape = (int)scene.shapes.size() - 1;
    instance.material = (int)scene.materials.size() - 1;
    scene.instances.push_back(instance);
  };

  // Two adjacent backdrop regions with distinct albedos (instance boundary).
  add_quad({-7, -4, 0}, {0, -4, 0}, {0, 4, 0}, {-7, 4, 0},
      {0.35f, 0.55f, 0.85f});  // blue left backdrop
  add_quad({0, -4, 0}, {7, -4, 0}, {7, 4, 0}, {0, 4, 0},
      {0.85f, 0.72f, 0.30f});  // warm yellow right backdrop
  // Opaque foreground occluder card.
  add_quad({-1.2f, -1.6f, 1.5f}, {1.6f, -1.6f, 1.5f},
      {1.6f, 1.6f, 1.5f}, {-1.2f, 1.6f, 1.5f},
      {0.20f, 0.62f, 0.38f});  // green card

  environment_data environment;
  environment.emission = {1.0f, 1.0f, 1.0f};
  scene.environments.push_back(environment);

  camera_data camera;
  camera.aspect = 1.0f;
  camera.film = 0.036f;
  camera.lens = 0.035f;
  camera.aperture = 0.0f;  // pinhole
  camera.orthographic = false;
  camera.frame = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.0f, 0.0f, 6.5f}};
  scene.cameras.push_back(camera);
  return scene;
}

camera_data camera_at(float cx) {
  camera_data camera;
  camera.aspect = 1.0f;
  camera.film = 0.036f;
  camera.lens = 0.035f;
  camera.aperture = 0.0f;
  camera.orthographic = false;
  camera.frame = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {cx, 0.0f, 6.5f}};
  return camera;
}

unsigned char linear_to_srgb_byte(float value) {
  double x = std::clamp((double)value, 0.0, 1.0);
  double encoded = (x <= 0.0031308)
                        ? 12.92 * x
                        : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
  int byte = (int)std::lround(encoded * 255.0);
  return (unsigned char)std::clamp(byte, 0, 255);
}

// Write an RGB float image (linear) as binary PPM (P6) with sRGB bytes.
bool write_ppm_p6(const std::string& path, int width, int height,
    const vector<vec3f>& linear) {
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (!file) return false;
  std::fprintf(file, "P6\n%d %d\n255\n", width, height);
  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      const vec3f& c = linear[(size_t)j * width + i];
      unsigned char rgb[3] = {linear_to_srgb_byte(c.x),
          linear_to_srgb_byte(c.y), linear_to_srgb_byte(c.z)};
      if (std::fwrite(rgb, 1, 3, file) != 3) {
        std::fclose(file);
        return false;
      }
    }
  }
  return std::fclose(file) == 0;
}

vector<vec3f> image_to_rgb(const image_data& image) {
  vector<vec3f> rgb(image.pixels.size());
  for (size_t i = 0; i < image.pixels.size(); ++i)
    rgb[i] = {image.pixels[i].x, image.pixels[i].y, image.pixels[i].z};
  return rgb;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc != 2) {
      std::fprintf(stderr, "usage: %s <output_directory>\n",
          argc > 0 ? argv[0] : "svgf_example");
      return 2;
    }
    const std::string output_dir = argv[1];
    std::filesystem::create_directories(output_dir);

    constexpr int kWidth = 64;
    constexpr int kFrames = 4;
    constexpr int kSamples = 4;

    scene_data scene = build_demo_scene();
    const vector<camera_data> cameras = {camera_at(-0.6f),
        camera_at(-0.2f), camera_at(0.2f), camera_at(0.6f)};

    trace_params params;
    params.resolution = kWidth;
    params.samples = kSamples;
    params.bounces = 3;
    params.noparallel = true;  // deterministic, single-threaded demo
    params.sampler = trace_sampler_type::naive;
    params.clamp = 100.0f;

    svgf_filter filter;
    svgf_frame last_frame;
    svgf_result last_result;
    for (int f = 0; f < kFrames; ++f) {
      scene.cameras[0] = cameras[f];  // current camera from the scene
      params.seed = 7000ull + (uint64_t)f * 131ull;  // independent per frame
      const camera_data& previous = cameras[f == 0 ? 0 : f - 1];
      svgf_frame frame = make_svgf_frame(
          scene, params, previous, (uint64_t)f, /*camera_cut=*/false);
      svgf_result result = filter.resolve(frame);
      std::printf("frame %d/%d: %dx%d samples=%d mean_history=%d\n", f + 1,
          kFrames, frame.width, frame.height, kSamples,
          result.history_length[frame.width * frame.height / 2]);
      last_frame = std::move(frame);
      last_result = std::move(result);
    }

    const std::string raw_path = output_dir + "/raw.ppm";
    const std::string filtered_path = output_dir + "/filtered.ppm";
    if (!write_ppm_p6(raw_path, kWidth, kWidth, last_frame.radiance)) {
      std::fprintf(stderr, "failed to write %s\n", raw_path.c_str());
      return 1;
    }
    vector<vec3f> filtered_rgb = image_to_rgb(last_result.image);
    if (!write_ppm_p6(filtered_path, kWidth, kWidth, filtered_rgb)) {
      std::fprintf(stderr, "failed to write %s\n", filtered_path.c_str());
      return 1;
    }
    std::printf("wrote %s and %s (%dx%d P6, linear filtering, sRGB bytes)\n",
        raw_path.c_str(), filtered_path.c_str(), kWidth, kWidth);
    std::printf("SVGF_DEMO_COMPLETE\n");
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "svgf example failed: %s\n", e.what());
    return 1;
  }
}

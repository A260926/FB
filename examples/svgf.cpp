//
// Example for the CPU SVGF denoiser.
//
// Generates a static diffuse scene with a moving camera, renders each frame
// with the naive path tracer at low sampling, filters it with the SVGF
// denoiser, and writes the raw and filtered previews as PPM images.
//

#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace yocto;

// Write a linear image as a P6 PPM, mapping linear values to 8-bit with a
// simple tone curve and gamma. The filter itself stays in the linear domain.
static bool write_ppm(const std::string& filename, const image_data& image) {
  auto file = fopen(filename.c_str(), "wb");
  if (!file) return false;
  fprintf(file, "P6\n%d %d\n255\n", image.width, image.height);
  for (const auto& pixel : image.pixels) {
    unsigned char bytes[3];
    for (int c = 0; c < 3; c++) {
      auto value = (double)max(pixel[c], 0.0f);
      value = value / (value + 1);
      value = std::pow(value, 1.0 / 2.2);
      bytes[c] = (unsigned char)min(255, (int)std::round(value * 255));
    }
    fwrite(bytes, 1, 3, file);
  }
  fclose(file);
  return true;
}

// Build a static scene of opaque matte triangle meshes: a floor, two coloured
// boxes, and a thin foreground occluder, lit by a constant environment.
static scene_data make_scene() {
  scene_data scene;
  camera_data camera;
  camera.orthographic = false;
  camera.aspect       = 1;
  camera.film         = .036f;
  camera.lens         = .050f;
  camera.aperture     = 0;
  camera.frame = lookat_frame({0, 0, 1.4f}, {0, 0, 0}, {0, 1, 0}, false);
  scene.cameras.push_back(camera);

  shape_data floor;
  floor.positions = {{-4, -4, 0}, {4, -4, 0}, {4, 4, 0}, {-4, 4, 0}};
  floor.triangles = {{0, 1, 2}, {0, 2, 3}};
  scene.shapes.push_back(floor);

  shape_data box;
  box.positions = {{-.3f, -.3f, 0}, {.3f, -.3f, 0}, {.3f, .3f, 0},
      {-.3f, .3f, 0}, {-.3f, -.3f, .6f}, {.3f, -.3f, .6f}, {.3f, .3f, .6f},
      {-.3f, .3f, .6f}};
  box.triangles = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5},
      {0, 5, 1}, {1, 5, 6}, {1, 6, 2}, {2, 6, 7}, {2, 7, 3}, {3, 7, 4},
      {3, 4, 0}};
  scene.shapes.push_back(box);

  shape_data wall;
  wall.positions = {{-.15f, -.6f, .3f}, {.15f, -.6f, .3f}, {.15f, .6f, .3f},
      {-.15f, .6f, .3f}};
  wall.triangles = {{0, 1, 2}, {0, 2, 3}};
  scene.shapes.push_back(wall);

  material_data mfloor;
  mfloor.type  = material_type::matte;
  mfloor.color = {.6f, .6f, .6f};
  scene.materials.push_back(mfloor);
  material_data mred;
  mred.type  = material_type::matte;
  mred.color = {.8f, .2f, .2f};
  scene.materials.push_back(mred);
  material_data mgrn;
  mgrn.type  = material_type::matte;
  mgrn.color = {.2f, .8f, .3f};
  scene.materials.push_back(mgrn);
  material_data mwall;
  mwall.type  = material_type::matte;
  mwall.color = {.3f, .3f, .8f};
  scene.materials.push_back(mwall);

  instance_data ins;
  ins.shape    = 0;
  ins.material = 0;
  scene.instances.push_back(ins);
  ins.shape    = 1;
  ins.material = 1;
  ins.frame.o  = {-.5f, 0, 0};
  scene.instances.push_back(ins);
  ins.shape    = 1;
  ins.material = 2;
  ins.frame.o  = {.5f, 0, 0};
  scene.instances.push_back(ins);
  ins.shape    = 2;
  ins.material = 3;
  scene.instances.push_back(ins);

  environment_data env;
  env.emission = {1, 1, 1};
  scene.environments.push_back(env);
  return scene;
}

int main(int argc, char** argv) {
  auto outdir = std::string{argc > 1 ? argv[1] : "."};
  auto scene  = make_scene();

  trace_params params;
  params.resolution = 48;
  params.samples    = 4;
  params.bounces    = 4;
  params.noparallel = true;
  params.seed       = 7;

  svgf_filter filter;
  auto        previous_camera = scene.cameras[0];
  image_data  raw_image       = {};
  image_data  filtered_image = {};
  const int   frames          = 4;
  for (int k = 0; k < frames; k++) {
    auto camera  = scene.cameras[0];
    camera.frame = lookat_frame({0.02f * k, 0, 1.4f},
        {0.02f * k, 0, 0}, {0, 1, 0}, false);
    scene.cameras[0] = camera;

    auto frame_params = params;
    frame_params.seed = params.seed + (uint64_t)k * 131;
    auto frame        = make_svgf_frame(
        scene, frame_params, previous_camera, (uint64_t)k, false);
    auto result = filter.resolve(frame);

    // keep the last frame's raw and filtered previews
    raw_image.width    = frame.width;
    raw_image.height   = frame.height;
    raw_image.linear   = true;
    raw_image.pixels.assign(frame.width * frame.height, {0, 0, 0, 1});
    for (size_t idx = 0; idx < frame.radiance.size(); idx++) {
      auto c                = frame.radiance[idx];
      raw_image.pixels[idx] = {c.x, c.y, c.z, 1};
    }
    filtered_image = result.image;

    previous_camera = camera;
  }

  if (!write_ppm(outdir + "/raw.ppm", raw_image) ||
      !write_ppm(outdir + "/filtered.ppm", filtered_image)) {
    fprintf(stderr, "failed to write images\n");
    return 1;
  }
  printf("SVGF_DEMO_COMPLETE\n");
  return 0;
}

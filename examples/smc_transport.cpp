//
// SMC transport example: runs the production SMCRenderer on a small room with
// two diffuse surfaces, a roughness-0 mirror, a small area light and an
// occluding box, and writes a linear PFM to <output-dir>/smc.pfm.
//

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

#include <yocto/yocto_smc.h>

using namespace yocto;

// Minimal Portable FloatMap (RGB, little-endian, rows bottom to top) writer.
// Yocto's own image IO recognizes .pfm as an HDR extension but does not
// implement the writer, so the example writes it directly.
static void save_pfm(const std::string& filename, const image_data& img) {
  auto fs = std::ofstream{filename, std::ios::binary};
  if (!fs) throw std::runtime_error{"cannot open " + filename};
  const uint16_t endian_probe = 1;
  const auto little_endian =
      *reinterpret_cast<const uint8_t*>(&endian_probe) == 1;
  fs << "PF\n" << img.width << " " << img.height << "\n"
     << (little_endian ? "-1.0\n" : "1.0\n");
  for (auto y = img.height - 1; y >= 0; y--) {
    for (auto x = 0; x < img.width; x++) {
      auto& p = img.pixels[(size_t)y * img.width + x];
      auto rgb = std::array<float, 3>{p.x, p.y, p.z};
      if (!little_endian) {
        for (auto& f : rgb) {
          auto bytes = std::array<uint8_t, 4>{};
          std::memcpy(bytes.data(), &f, 4);
          std::reverse(bytes.begin(), bytes.end());
          std::memcpy(&f, bytes.data(), 4);
        }
      }
      fs.write(reinterpret_cast<const char*>(rgb.data()),
          sizeof(float) * rgb.size());
    }
  }
  if (!fs) throw std::runtime_error{"cannot write " + filename};
}

static scene_data make_room() {
  auto scene = scene_data{};
  auto& cam  = scene.cameras.emplace_back();
  cam.frame  = frame3f{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1.1f, 3.9f}};
  cam.lens   = 0.035f;
  cam.film   = 0.024f;
  cam.aspect = 1;
  cam.focus  = 3.9f;

  auto add_mat = [&](vec3f color, vec3f emission = {0, 0, 0},
                     material_type type = material_type::matte) {
    auto& m   = scene.materials.emplace_back();
    m.color   = color;
    m.emission = emission;
    m.type    = type;
    m.roughness = type == material_type::reflective ? 0.0f : 1.0f;
    return (int)scene.materials.size() - 1;
  };
  auto wall_mat   = add_mat({0.7f, 0.7f, 0.7f});
  auto floor_mat  = add_mat({0.6f, 0.55f, 0.5f});
  auto mirror_mat = add_mat(
      {0.95f, 0.95f, 0.95f}, {0, 0, 0}, material_type::reflective);
  auto box_mat   = add_mat({0.55f, 0.3f, 0.2f});
  auto light_mat = add_mat({0, 0, 0}, {18, 14, 6});

  auto add_quad = [&](std::array<vec3f, 4> p, int mat) {
    auto& s        = scene.shapes.emplace_back();
    s.positions    = {p[0], p[1], p[2], p[3]};
    s.triangles    = {{0, 1, 2}, {2, 3, 0}};
    auto& in       = scene.instances.emplace_back();
    in.shape       = (int)scene.shapes.size() - 1;
    in.material    = mat;
  };
  add_quad({vec3f{-2, 0, 2}, {2, 0, 2}, {2, 0, -2}, {-2, 0, -2}}, floor_mat);
  add_quad({vec3f{-2, 2.4f, -2}, {2, 2.4f, -2}, {2, 2.4f, 2},
               {-2, 2.4f, 2}}, wall_mat);
  add_quad({vec3f{-2, 0, -2}, {2, 0, -2}, {2, 2.4f, -2}, {-2, 2.4f, -2}},
      wall_mat);
  add_quad({vec3f{2, 0, -2}, {2, 0, 2}, {2, 2.4f, 2}, {2, 2.4f, -2}}, wall_mat);
  add_quad({vec3f{-2, 0, 2}, {-2, 0, -2}, {-2, 2.4f, -2}, {-2, 2.4f, 2}},
      wall_mat);
  // small area light in the ceiling (about 2.5% of the ceiling area)
  add_quad({vec3f{-0.32f, 2.39f, 0.32f}, {-0.32f, 2.39f, -0.32f},
               {0.32f, 2.39f, -0.32f}, {0.32f, 2.39f, 0.32f}}, light_mat);
  add_quad({vec3f{-0.8f, 0.4f, -1.98f}, {0.8f, 0.4f, -1.98f},
               {0.8f, 1.7f, -1.98f}, {-0.8f, 1.7f, -1.98f}}, mirror_mat);

  auto& box     = scene.shapes.emplace_back();
  box.positions = {{0.2f, 0, 0.1f}, {0.8f, 0, 0.1f}, {0.8f, 0, -0.4f},
      {0.2f, 0, -0.4f}, {0.2f, 0.9f, 0.1f}, {0.8f, 0.9f, 0.1f},
      {0.8f, 0.9f, -0.4f}, {0.2f, 0.9f, -0.4f}};
  box.triangles = {{0, 1, 2}, {2, 3, 0}, {4, 5, 6}, {6, 7, 4}, {0, 1, 5},
      {5, 4, 0}, {1, 2, 6}, {6, 5, 1}, {2, 3, 7}, {7, 6, 2}, {3, 0, 4},
      {4, 7, 3}};
  auto& bin     = scene.instances.emplace_back();
  bin.shape     = (int)scene.shapes.size() - 1;
  bin.material  = box_mat;
  return scene;
}

int main(int argc, char** argv) {
  auto outdir = std::string{"."};
  if (argc > 1) outdir = argv[1];
  std::filesystem::create_directories(outdir);

  auto scene = make_room();

  auto params = smc_render_params{};
  params.width          = 32;
  params.height         = 32;
  params.population     = 256;
  params.max_bounces    = 4;
  params.epsilon        = 0.02;
  params.betas          = {0.0, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75,
      0.875, 1.0};
  params.moves          = 4;
  params.mutation_width = 0.1;
  params.seed           = 20240607;

  auto renderer  = SMCRenderer{scene, params};
  const auto populations = 4;
  for (auto round = 0; round < populations; round++) {
    auto status = smc_status::level_completed;
    while (status == smc_status::level_completed) status = renderer.advance();
    auto& snap = renderer.snapshot();
    std::cout << "population " << renderer.completed_populations()
              << " logZ=" << snap.log_partition_total
              << " accepts=" << snap.accepted_total << "/"
              << snap.proposals_total
              << " paths=" << renderer.path_evaluations() << "\n";
  }

  auto image = renderer.image_data_rgb();
  auto path  = (std::filesystem::path{outdir} / "smc.pfm").string();
  save_pfm(path, image);

  auto nonzero = 0;
  for (auto& c : image.pixels)
    if (c.x + c.y + c.z > 0) nonzero++;
  std::cout << "wrote " << path << " size=" << image.width << "x"
            << image.height << " nonzero=" << nonzero
            << " populations=" << renderer.completed_populations() << "\n";
  return nonzero > 0 ? 0 : 1;
}

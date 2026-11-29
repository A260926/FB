// Horizon AO example: builds a procedural ground-plane plus a thin
// occluding board, runs the real forward rasterizer with the horizon path
// enabled and writes the per-pixel occlusion (ao.ppm) and final shaded
// color (color.ppm) into the directory given on the command line.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "World.h"
#include "ForwardRasterizer.h"
#include "PERSPECTIVECAMERA.H"
#include "Material.h"
#include "DIRECTIONALLIGHT.H"
#include "HorizonAO.h"

namespace {

constexpr int WIDTH = 64;
constexpr int HEIGHT = 48;

struct ExampleRenderer : ForwardRasterizer {
  using ForwardRasterizer::ForwardRasterizer;
  const std::vector<RGBColor>& pixels() const { return m_pixels; }
};

GeometryObject* makeQuad(Material* material, double x0, double y0,
                         double x1, double y1, double z) {
  std::vector<Point3D> verts{
      Point3D(x0, y0, z), Point3D(x1, y0, z),
      Point3D(x1, y1, z), Point3D(x0, y1, z)};
  std::vector<RGBColor> colors(4, RGBColor(1, 1, 1));
  std::vector<uint32_t> indices{0, 1, 2, 0, 2, 3};
  return new GeometryObject(material, verts, colors, {}, indices);
}

void writePPM(const std::string& path, const std::vector<RGBColor>& pixels,
              int width, int height) {
  FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) {
    return;
  }
  std::fprintf(file, "P6\n%d %d\n255\n", width, height);
  for (const RGBColor& pixel : pixels) {
    const unsigned char rgb[3] = {
        static_cast<unsigned char>(std::min(1.0f, pixel.r) * 255),
        static_cast<unsigned char>(std::min(1.0f, pixel.g) * 255),
        static_cast<unsigned char>(std::min(1.0f, pixel.b) * 255)};
    std::fwrite(rgb, 1, 3, file);
  }
  std::fclose(file);
}

} // namespace

int main(int argc, char** argv) {
  const std::string output_dir = (argc > 1) ? argv[1] : ".";

  World world;
  ExampleRenderer renderer(&world);
  PerspectiveCamera camera({0, 0, 0}, {0, 0, 1}, HEIGHT, WIDTH, &renderer, 1,
                           100, 90);
  world.m_camera = &camera;

  FlatMaterial material(RGBColor(0.4f), RGBColor(0.0f), 1.0f);
  DirectionalLight light(RGBColor(1, 1, 1), Vector3D(0, 0, 1));
  world.m_lights = {&light};

  // Ground plane and a narrow board standing just in front of it, so the
  // board darkens the ambient contact region on the plane.
  GeometryObject* ground = makeQuad(&material, -16, -16, 16, 16, 10);
  GeometryObject* board = makeQuad(&material, -0.6, -10, 0.6, 10, 9);
  world.m_objects = {ground, board};

  horizon::Settings settings{4.0, 0.0, 12};
  renderer.setHorizon(&settings);
  renderer.render(true, false);

  const horizon::Result& result = renderer.horizonResult();
  std::vector<RGBColor> ao_grey(result.ao.size());
  for (std::size_t i = 0; i < result.ao.size(); ++i) {
    const float value = static_cast<float>(result.ao[i]);
    ao_grey[i] = RGBColor(value, value, value);
  }

  writePPM(output_dir + "/ao.ppm", ao_grey, WIDTH, HEIGHT);
  writePPM(output_dir + "/color.ppm", renderer.pixels(), WIDTH, HEIGHT);
  return 0;
}

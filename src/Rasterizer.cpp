#include "Rasterizer.h"
#include <cmath>
#include <stdexcept>
#include "OrthographicCamera.h"
#include "PERSPECTIVECAMERA.H"
#include "ForwardRasterizer.h"

Rasterizer::Rasterizer()
  : Renderer() {

}

Rasterizer::Rasterizer(const World* world)
  : Renderer(world) {

}

Rasterizer::~Rasterizer() {
}

void Rasterizer::setHorizon(const horizon::Settings* settings) {
  if (settings == nullptr) {
    m_horizon_enabled = false;
    return;
  }
  // Validate on entry so a bad configuration fails before rendering.
  if (!std::isfinite(settings->radius) || settings->radius <= 0.0 ||
      !std::isfinite(settings->bias) || settings->bias < 0.0 ||
      settings->directions < 4) {
    throw std::invalid_argument("Rasterizer::setHorizon: invalid horizon settings");
  }
  m_horizon_enabled = true;
  m_horizon_settings = *settings;
}

bool Rasterizer::horizonActive(const bool use_shade,
                               const bool use_shadow_maps) const {
  return m_horizon_enabled && use_shade && !use_shadow_maps &&
         dynamic_cast<const PerspectiveCamera*>(m_camera) != nullptr;
}

void Rasterizer::runHorizon() {
  m_horizon_result = horizon::evaluate(buildHorizonFrame(), *m_camera,
                                       m_horizon_settings, true);
}

horizon::Frame Rasterizer::buildHorizonFrame() const {
  const unsigned width = m_camera->get_width();
  const unsigned height = m_camera->get_height();
  horizon::Frame frame;
  frame.width = width;
  frame.height = height;
  frame.samples.resize(static_cast<std::size_t>(width) * height);
  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    horizon::Sample sample;
    sample.valid = m_horizon_valid[i] != 0;
    if (sample.valid) {
      sample.position = m_horizon_fragments[i].position;
      sample.normal = m_horizon_normals[i];
    }
    frame.samples[i] = sample;
  }
  return frame;
}

const RGBColor Rasterizer::applyHorizonAmbient(const RGBColor& shaded,
                                               const RGBColor& vertex_color,
                                               const double ao) const {
  // shaded = vertex_color * (0.1 + direct); replace 0.1 by 0.1 * ao while
  // leaving every other term and the original composition order untouched.
  const float ambient = 0.1f;
  RGBColor adjusted;
  adjusted.r = shaded.r - vertex_color.r * ambient * (1.0f - static_cast<float>(ao));
  adjusted.g = shaded.g - vertex_color.g * ambient * (1.0f - static_cast<float>(ao));
  adjusted.b = shaded.b - vertex_color.b * ambient * (1.0f - static_cast<float>(ao));
  return adjusted;
}

namespace {

Vertex3D interpolateVertex(const Vertex3D& s, const Vertex3D& e, double t,
                           const Vector3D& original_normal) {
  const Point3D position = s.position + (e.position - s.position) * t;
  const RGBColor color(
      s.color.r + static_cast<float>(t) * (e.color.r - s.color.r),
      s.color.g + static_cast<float>(t) * (e.color.g - s.color.g),
      s.color.b + static_cast<float>(t) * (e.color.b - s.color.b));
  const Vector2D texture_coords =
      s.texture_coords + (e.texture_coords - s.texture_coords) * t;
  return Vertex3D(position, color, texture_coords, original_normal);
}

// One Sutherland-Hodgman pass. keep_near selects the half space: true keeps
// z >= plane (near plane), false keeps z <= plane (far plane).
std::vector<Vertex3D> clipVerticesPlane(const Camera* camera,
                                        const std::vector<Vertex3D>& input,
                                        double plane,
                                        bool keep_near,
                                        const Vector3D& original_normal) {
  std::vector<Vertex3D> output;
  if (input.empty()) {
    return output;
  }
  const auto inside = [&](double z) {
    return keep_near ? (z >= plane) : (z <= plane);
  };
  output.reserve(input.size() + 1);
  for (std::size_t i = 0; i < input.size(); ++i) {
    const Vertex3D& s = input[i];
    const Vertex3D& e = input[(i + 1) % input.size()];
    const double zs = camera->viewTransform(s.position).z;
    const double ze = camera->viewTransform(e.position).z;
    const bool s_inside = inside(zs);
    const bool e_inside = inside(ze);
    if (e_inside) {
      if (!s_inside) {
        const double t = (plane - zs) / (ze - zs);
        output.push_back(interpolateVertex(s, e, t, original_normal));
      }
      output.push_back(e);
    } else if (s_inside) {
      const double t = (plane - zs) / (ze - zs);
      output.push_back(interpolateVertex(s, e, t, original_normal));
    }
  }
  return output;
}

} // namespace

std::vector<Triangle3D> Rasterizer::clipTriangleFrustum(
    const Triangle3D& triangle_world) const {
  std::vector<Vertex3D> vertices{triangle_world.v1, triangle_world.v2,
                                 triangle_world.v3};
  vertices = clipVerticesPlane(m_camera, vertices, m_camera->get_near_plane(),
                               true, triangle_world.normal);
  if (vertices.empty()) {
    return {};
  }
  vertices = clipVerticesPlane(m_camera, vertices, m_camera->get_far_plane(),
                               false, triangle_world.normal);
  if (vertices.size() < 3) {
    return {};
  }

  // Fan triangulation of the convex clipped polygon. Every produced
  // triangle keeps the original surface normal and interpolated material
  // attributes, so shading and depth still describe one surface.
  std::vector<Triangle3D> result;
  for (std::size_t i = 1; i + 1 < vertices.size(); ++i) {
    Triangle3D triangle(vertices[0], vertices[i], vertices[i + 1]);
    triangle.normal = triangle_world.normal;
    triangle.v1.normal = triangle_world.normal;
    triangle.v2.normal = triangle_world.normal;
    triangle.v3.normal = triangle_world.normal;
    result.push_back(triangle);
  }
  return result;
}


const Fragment Rasterizer::calculateFragmentAttributes(const Triangle3D& triangle_world, const Point3D& point_world, const Triangle2D& triangle_screen, const Point2D& pixel_screen, const Material& material) const {
  const Vector2D text_coords = calculateTextureCoords(triangle_world, point_world, triangle_screen, pixel_screen);
  const Fragment f {
    point_world,
    calculateColor(triangle_world, point_world),
    material.getDiffuseColor(text_coords), 
    material.getSpecularColor(text_coords),
    material.getNormal(triangle_world, text_coords)
  };
  
  return f;
}

// Calculate depth in screen space and then interpolate using inverse function (1/z) 
const double Rasterizer::calculateDepth(const Triangle3D& triangle_world, const Triangle2D& triangle_raster, const Point2D& pixel_raster) const {
  const Triangle3D triangle_camera = Triangle3D(
    Vertex3D (m_camera->viewTransform(triangle_world.v1.position), triangle_world.v1.color, triangle_world.v1.texture_coords, triangle_world.v1.normal),
    Vertex3D(m_camera->viewTransform(triangle_world.v2.position), triangle_world.v2.color, triangle_world.v2.texture_coords, triangle_world.v1.normal),
    Vertex3D(m_camera->viewTransform(triangle_world.v3.position), triangle_world.v3.color, triangle_world.v3.texture_coords, triangle_world.v1.normal)
  );

  // Calculate barycentric coords in camera space
  double u, v, w;
  triangle_raster.calculateBarycentricCoords(u, v, w, pixel_raster);
  // Interpolate Z in 3D using inverse function and barycentric coordinates in 2D
  const double depth = 1 / 
    (
      (1 / triangle_camera.v1.position.z) * u + 
      (1 / triangle_camera.v2.position.z) * v + 
      (1 / triangle_camera.v3.position.z) * w
    );
  return depth;
}

const Vector2D Rasterizer::calculateTextureCoords(const Triangle3D& triangle_world, const Point3D& pixel_world, const Triangle2D& triangle_camera, const Point2D& pixel_camera) const {
  // Calculate barycentric coords in screen space  (inverse linear)
  double u, v, w;
#ifdef _AFFINE_TEXTURES
  triangle_camera.calculateBarycentricCoords(u, v, w, pixel_camera);
#endif 
#ifdef _PERSPECTIVE_TEXTURES
  triangle_world.calculateBarycentricCoords(u, v, w, pixel_world);
#endif 

  const Vector2D texture_coords = 
    triangle_world.v1.texture_coords * u + 
    triangle_world.v2.texture_coords * v +
    triangle_world.v3.texture_coords * w;

  const Vector2D texture_coords_abs_screen {
    abs(texture_coords.x),
    abs(texture_coords.y)
  };

  return texture_coords_abs_screen;

  /*

  // Divide texture attribute at vertices by their z-coord
  Vector2D v1t = triangle_world.v1.texture_coords / abs(triangle_world.v1.position.z);
  Vector2D v2t = triangle_world.v2.texture_coords / abs(triangle_world.v2.position.z);
  Vector2D v3t = triangle_world.v3.texture_coords / abs(triangle_world.v3.position.z);

  float v1t_ = 1.0 / abs(triangle_world.v1.position.z);
  float v2t_ = 1.0 / abs(triangle_world.v2.position.z);
  float v3t_ = 1.0 / abs(triangle_world.v3.position.z);

  const Vector2D texture_coords2 =
    v1t * u +
    v2t * v +
    v3t * w;

  const float z = 1.0 / 
    (
      v1t_ * u +
      v2t_ * v +
      v3t_ * w
    );

  const Vector2D result = {
    texture_coords2.x * z,
    texture_coords2.y * z
  };

  return result;
  */
}

const RGBColor Rasterizer::calculateColor(const Triangle3D& triangle_world, const Point3D& point_world) const {
  // Calculate barycentric coords in camera space
  double u, v, w;
  triangle_world.calculateBarycentricCoords(u, v, w, point_world);
  const RGBColor new_color = triangle_world.v1.color * u + triangle_world.v2.color * v + triangle_world.v3.color * w;
  return new_color;
}

// World to raster/screen space
const Point2D Rasterizer::rasterize(const Point3D& point_world) const {
  const Point3D point_camera = m_camera->viewTransform(point_world);
  const Point2D point_ndc = m_camera->projectTransform(point_camera);
  //const Point2D point_ = m_camera->ndcTransform(point_ndc);
  const Point2D point_raster = m_camera->viewportTransform(point_ndc);  
  return point_raster;
}

// World to raster/screen space
const Triangle2D Rasterizer::rasterize(const Triangle3D& triangle_world) const {
  return Triangle2D(
    rasterize(triangle_world.v1.position),
    rasterize(triangle_world.v2.position),
    rasterize(triangle_world.v3.position)
  );
}


// Raster/screen space to world
const Point3D Rasterizer::unrasterize(const Point2D& point_raster, const double depth_from_camera) const {
  const Point2D point_ndc = m_camera->viewportTransformInv(point_raster);
  const Point3D point_camera = m_camera->projectTransformInv(point_ndc, depth_from_camera);
  const Point3D point_world= m_camera->viewTransformInv(point_camera);
  return point_world;
}

void Rasterizer::exportDepthBuffer(const std::vector<double>& depth_buffer, const std::string output_path, const uint16_t image_width, const uint16_t image_height) const {
  std::vector<RGBColor> depth_buffer_grey(image_height*image_width, RGBColor(1.0));
  for (int i = 0; i < depth_buffer.size(); ++i) {
    const double depth = depth_buffer[i];
    if (depth != m_camera->get_far_plane()) {
      // Convert depth in the range [near, far] to [0,1]
      const double slope = 1.0 / (m_camera->get_far_plane() - m_camera->get_near_plane());
      const double depth_normalized = slope * (depth - m_camera->get_near_plane());
      depth_buffer_grey[i] = RGBColor(depth_normalized);
    }

  }
  exportImage(depth_buffer_grey, output_path, image_width, image_height);
}

// Build a shadow map for each light
const void Rasterizer::createShadowMaps() {
  for (auto& light : m_world->m_lights) {
    ShadowMap * shadow_map = new ShadowMap(m_world, light);
    shadow_map->render();
    m_shadow_maps.push_back(shadow_map);
  }
}

// Calculate shadows using shadow maps
const double Rasterizer::shadowFactor(const Point3D& point_world) {
  double shadow = 0.0;         // No shadow
  for (auto& shadow_map : m_shadow_maps) {
    shadow += shadow_map->pointInShadow(point_world);
  }
  return shadow;
}

// Baseline builds compile this file without linking HorizonAO.cpp. This weak
// fallback keeps the unchanged renderer linkable; target builds link the
// strong definition in HorizonAO.cpp, which the linker prefers.
namespace horizon {
__attribute__((weak))
Result evaluate(const Frame&, const Camera&, const Settings&, bool) {
  throw std::runtime_error(
      "horizon::evaluate unavailable: HorizonAO.cpp was not linked");
}
} // namespace horizon
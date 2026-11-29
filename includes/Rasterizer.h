#ifndef RASTERIZER_H
#define RASTERIZER_H

#include <string>
#include <vector>
#include "Renderer.h"
#include "ShadowMap.h"
#include "HorizonAO.h"

class Rasterizer : public Renderer {
protected:
  std::vector<double> m_depth_buffer;
  std::vector<ShadowMap*> m_shadow_maps;

  // Horizon AO state. The settings are copied by setHorizon; the result is
  // owned here and replaced on every render that runs the horizon path.
  bool m_horizon_enabled = false;
  horizon::Settings m_horizon_settings {};
  horizon::Result m_horizon_result;
  // Winning-surface data captured during the geometry pass.
  std::vector<Vector3D> m_horizon_normals;
  std::vector<Fragment> m_horizon_fragments;
  std::vector<unsigned char> m_horizon_valid;
public:
  Rasterizer();
  Rasterizer(const World* world);
  ~Rasterizer();

  inline const std::vector<double> get_depth_buffer() const { return m_depth_buffer; }

  // Copies the horizon settings and enables the path. Passing nullptr
  // disables it; the retained result is replaced on the next render.
  void setHorizon(const horizon::Settings* settings);
  const horizon::Result& horizonResult() const { return m_horizon_result; }

protected:
  // True only when the horizon path may run for this render: enabled,
  // shaded, shadow maps off and a perspective camera.
  bool horizonActive(const bool use_shade, const bool use_shadow_maps) const;
  // Builds an immutable sampling frame from the final depth winners.
  horizon::Frame buildHorizonFrame() const;
  // Runs the evaluator and stores the result for this render only.
  void runHorizon();
  // Sutherland-Hodgman clip of a world triangle against the camera
  // near/far planes in camera space. Vertices crossing the near plane are
  // interpolated in world space before any projection, so position,
  // material attributes and depth always describe the same surface.
  std::vector<Triangle3D> clipTriangleFrustum(const Triangle3D& triangle_world) const;
  // Scales only the fixed 0.1 ambient term of a shaded fragment color;
  // the direct diffuse/specular terms keep their original composition.
  const RGBColor applyHorizonAmbient(const RGBColor& shaded,
                                     const RGBColor& vertex_color,
                                     double ao) const;

public:
  virtual void render(const bool use_shade = true, const bool use_shadow_maps = true) = 0;
  virtual void export_output(const std::string output_path) const = 0;

public:
  // Shadows
  const void createShadowMaps();
  const double shadowFactor(const Point3D& pixel_world);
  // Interpolations
  const double calculateDepth(const Triangle3D& triangle_world, const Triangle2D& triangle_camera, const Point2D& pixel_camera) const;
  //const Vector2D calculateTextureCoords(const Triangle3D& triangle_world, const Point3D& point_world) const;
  const Vector2D calculateTextureCoords(const Triangle3D& triangle_world, const Point3D& pixel_world, const Triangle2D& triangle_camera, const Point2D& pixel_camera) const;

  const RGBColor calculateColor(const Triangle3D& triangle_world, const Point3D& point_world) const;
  const Fragment calculateFragmentAttributes(const Triangle3D& triangle_world, const Point3D& point_world, const Triangle2D& triangle_screen, const Point2D& pixel_screen, const Material& material) const;

  // Transformations
  const Triangle2D rasterize(const Triangle3D& triangle_world) const;
  const Point2D rasterize(const Point3D& point) const;

  const Point3D unrasterize(const Point2D& point_raster, const double depth_from_camera) const;


  void exportDepthBuffer(const std::vector<double>& depth_buffer, const std::string output_path, const uint16_t image_width, const uint16_t image_height) const;
};

#endif /* RASTERIZER_H */


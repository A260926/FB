#include "ForwardRasterizer.h"

ForwardRasterizer::ForwardRasterizer(){
}

ForwardRasterizer::ForwardRasterizer(const World* world)
  : Rasterizer(world) {

}

ForwardRasterizer::~ForwardRasterizer() {
}


void ForwardRasterizer::render(const bool use_shade, const bool use_shadow_maps) {
  const uint16_t image_width = m_camera->get_width();
  const uint16_t image_height = m_camera->get_height();
  const uint32_t pixel_count = image_height * image_width;

  m_pixels = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);
  m_depth_buffer = std::vector<double>(pixel_count, m_camera->get_far_plane());

  // Per-render horizon state: never carry samples or results across frames.
  m_horizon_result = horizon::Result();
  m_horizon_normals.assign(pixel_count, Vector3D(0.0, 0.0, 0.0));
  m_horizon_fragments.assign(pixel_count, Fragment());
  m_horizon_valid.assign(pixel_count, 0);

  const bool horizon = horizonActive(use_shade, use_shadow_maps);

  if (use_shadow_maps) {
    this->createShadowMaps();
  }

  for (auto& object : m_world->m_objects) {
    const std::vector<Triangle3D> triangles = object->triangles();
    for (auto& source_triangle : triangles) {
      // Triangles crossing the near plane are clipped before projection so
      // position, material attributes and depth always belong to the same
      // surface. Outside the horizon path the original behaviour is kept.
      std::vector<Triangle3D> work_triangles;
      if (horizon) {
        work_triangles = clipTriangleFrustum(source_triangle);
        if (work_triangles.empty()) {
          continue;
        }
      } else {
        work_triangles.push_back(source_triangle);
      }

      for (const Triangle3D& triangle_world : work_triangles) {
        const Triangle2D triangle_raster = this->rasterize(triangle_world);
        const BoundingBox2D bbox_raster = triangle_raster.bbox();
        for (int32_t pixel_raster_x = bbox_raster.min.x; pixel_raster_x <= bbox_raster.max.x; ++pixel_raster_x) {
          for (int32_t pixel_raster_y = bbox_raster.min.y; pixel_raster_y <= bbox_raster.max.y; ++pixel_raster_y) {
            const Point2D pixel_raster = { (double)pixel_raster_x, (double)pixel_raster_y };
            if (triangle_raster.contains(pixel_raster)) {
              const double depth = calculateDepth(triangle_world, triangle_raster, pixel_raster);
              const Point3D pixel_world = unrasterize(pixel_raster, depth);
              if (m_camera->insideFrustrum(pixel_raster, depth)) {
                const uint32_t i = pixel_raster_y * image_width + pixel_raster_x;
                if (depth < m_depth_buffer[i]) {
                  const Fragment fragment = calculateFragmentAttributes(triangle_world, pixel_world, triangle_raster, pixel_raster, *object->material());
                  m_depth_buffer[i] = depth;
                  if (horizon) {
                    // Capture the final depth winner; shading runs once
                    // after the horizon result is available.
                    m_horizon_fragments[i] = fragment;
                    m_horizon_normals[i] = fragment.normal;
                    m_horizon_valid[i] = 1;
                  } else if (use_shade) {
                    const RGBColor object_color = Material::shade(m_world->m_lights, *m_world->m_camera, fragment);
                    const RGBColor shadow = shadowFactor(pixel_world);
                    m_pixels[i] = object_color - shadow;
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  if (!horizon) {
    return;
  }

  // One AO result for the geometry of this render; the frame captures only
  // surfaces that won the depth test.
  runHorizon();

  for (uint32_t i = 0; i < pixel_count; ++i) {
    if (m_horizon_valid[i] == 0) {
      m_pixels[i] = BACKGROUND_COLOR;
      continue;
    }
    const Fragment& fragment = m_horizon_fragments[i];
    RGBColor object_color = Material::shade(m_world->m_lights, *m_world->m_camera, fragment);
    // Only the fixed 0.1 ambient term is scaled; direct light, specular
    // highlights and the vertex-color composition order are preserved.
    object_color = applyHorizonAmbient(object_color, fragment.color,
                                       m_horizon_result.ao[i]);
    m_pixels[i] = object_color;
  }
}

void ForwardRasterizer::export_output(const std::string output_path) const {
  const uint16_t image_width = m_camera->get_width();
  const uint16_t image_height = m_camera->get_height();

  exportDepthBuffer(m_depth_buffer, "f_d_"+output_path, image_width, image_height);
  exportImage(m_pixels, "f_" + output_path, image_width, image_height);
}

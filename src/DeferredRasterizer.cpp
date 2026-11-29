#include "DeferredRasterizer.h"

DeferredRasterizer::DeferredRasterizer() {
}

DeferredRasterizer::DeferredRasterizer(const World* world)
  : Rasterizer(world) {

}

DeferredRasterizer::~DeferredRasterizer() {
}


void DeferredRasterizer::render(const bool use_shade, const bool use_shadow_maps) {
  const uint16_t image_width = m_camera->get_width();
  const uint16_t image_height = m_camera->get_height();
  const uint32_t pixel_count = image_height * image_width;

  m_pixels = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);
  m_depth_buffer = std::vector<double>(pixel_count, m_camera->get_far_plane());
  m_normal_buffer = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);
  m_color_buffer = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);
  m_diffuse_buffer = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);
  m_specular_buffer = std::vector<RGBColor>(pixel_count, BACKGROUND_COLOR);

  // Per-render horizon state: never carry samples or results across frames.
  m_horizon_result = horizon::Result();
  m_horizon_normals.assign(pixel_count, Vector3D(0.0, 0.0, 0.0));
  m_horizon_fragments.assign(pixel_count, Fragment());
  m_horizon_valid.assign(pixel_count, 0);

  const bool horizon = horizonActive(use_shade, use_shadow_maps);

  if (use_shadow_maps) {
    this->createShadowMaps();
  }

  // Render color, depth and normals
  for (auto& object : m_world->m_objects) {
    const std::vector<Triangle3D> triangles = object->triangles();
    for (auto& source_triangle : triangles) {
      // Near/far clipping happens before projection only on the horizon
      // path; the regular deferred path keeps its original behaviour.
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

                  //TODO: Use one-single buffer of fragment objects
                  m_depth_buffer[i] = depth;
                  m_normal_buffer[i] = (RGBColor) fragment.normal;
                  m_color_buffer[i] = fragment.color;
                  m_diffuse_buffer[i] = fragment.diffuse;
                  m_specular_buffer[i] = fragment.specular;
                  if (horizon) {
                    // Keep the world-space winning surface for the frame.
                    m_horizon_fragments[i] = fragment;
                    m_horizon_normals[i] = fragment.normal;
                    m_horizon_valid[i] = 1;
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  // One AO result shared by this renderer's lighting pass.
  if (horizon) {
    runHorizon();
  }

  // Calculate lighting only ONCE in screen space
  for (int x = 0; x < image_width; ++x) {
    for (int y = 0; y < image_height; ++y) {
      const uint32_t i = y * image_width + x;
      const double depth = m_depth_buffer[i];
      if (depth < m_camera->get_far_plane()) {
        const Point2D pixel_raster(x, y);
        const Point3D pixel_world = unrasterize(pixel_raster, m_depth_buffer[i]);

        Fragment fragment{
          pixel_world,
          m_color_buffer[i],
          m_diffuse_buffer[i],
          m_specular_buffer[i],
          (Vector3D)m_normal_buffer[i]
        };
        RGBColor object_color = Material::shade(m_world->m_lights, *m_world->m_camera, fragment);
        if (horizon) {
          // Scale only the 0.1 ambient term using the shared AO result.
          object_color = applyHorizonAmbient(object_color, fragment.color,
                                             m_horizon_result.ao[i]);
          m_pixels[i] = object_color;
        } else {
          const RGBColor shadow_factor = shadowFactor(fragment.position);
          m_pixels[i] = object_color - shadow_factor;
        }
      }
      else {
        m_pixels[i] = BACKGROUND_COLOR;
      }
    }
  }
}

void DeferredRasterizer::export_output(const std::string output_path) const {
  const uint16_t image_width = m_camera->get_width();
  const uint16_t image_height = m_camera->get_height();

  exportDepthBuffer(m_depth_buffer, "d_depth.bmp", image_width, image_height);
  exportImage(m_normal_buffer, "d_normals.bmp", image_width, image_height);
  exportImage(m_color_buffer, "d_colors.bmp", image_width, image_height);
  exportImage(m_diffuse_buffer, "d_diffuse.bmp", image_width, image_height);
  exportImage(m_specular_buffer, "d_specular.bmp", image_width, image_height);
  exportImage(m_pixels, "d_" + output_path, image_width, image_height);
}

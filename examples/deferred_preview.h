#pragma once

//! \file deferred_preview.h
//! Shared scene, camera and image code for the deferred-material preview.
//! The example program and the render test both use this header, so the
//! image the test checks is exactly the image the example writes.

#include <FastBVH.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>

namespace DeferredPreview {

using namespace FastBVH;

constexpr unsigned kWidth = 48;
constexpr unsigned kHeight = 32;

//! \brief A programmatic triangle in a two-layer material scene.
struct Triangle {
  Vector3<double> a;
  Vector3<double> b;
  Vector3<double> c;
  Vector3<double> normal;
  unsigned face = 0;
  //! Material zero is opaque; material one is hollow (transparent).
  unsigned material = 0;
};

//! Builds a right triangle spanning the rectangle corner (x0,y0) in the
//! plane z == z0.
inline Triangle makeTriangle(double x0, double y0, double x1, double y1, double z0, unsigned face, unsigned material) {
  Triangle tri;
  tri.a = Vector3<double>{x0, y0, z0};
  tri.b = Vector3<double>{x1, y0, z0};
  tri.c = Vector3<double>{x0, y1, z0};
  tri.normal = Vector3<double>{0, 0, 1};
  tri.face = face;
  tri.material = material;
  return tri;
}

//! \brief Möller–Trumbore intersection, the production intersector.
struct Intersector {
  Intersection<double, Triangle> operator()(const Triangle& tri, const Ray<double>& ray) const {
    const Vector3<double> e1 = tri.b - tri.a;
    const Vector3<double> e2 = tri.c - tri.a;
    const Vector3<double> p = cross(ray.d, e2);
    const double det = dot(e1, p);
    if (std::fabs(det) < 1e-15) {
      return Intersection<double, Triangle>();
    }
    const Vector3<double> s = ray.o - tri.a;
    const double inv = 1.0 / det;
    const double u = dot(s, p) * inv;
    if (u < 0.0 || u > 1.0) {
      return Intersection<double, Triangle>();
    }
    const Vector3<double> q = cross(s, e1);
    const double v = dot(ray.d, q) * inv;
    if (v < 0.0 || u + v > 1.0) {
      return Intersection<double, Triangle>();
    }
    const double t = dot(e2, q) * inv;

    Intersection<double, Triangle> hit;
    hit.t = t;
    hit.object = &tri;
    hit.normal = tri.normal;
    hit.uv[0] = u;
    hit.uv[1] = v;
    return hit;
  }
};

//! \brief Primitive-to-box converter.
struct Bounds {
  BBox<double> operator()(const Triangle& tri) const {
    BBox<double> box(tri.a);
    box.expandToInclude(tri.b);
    box.expandToInclude(tri.c);
    return box;
  }
};

//! \brief The material oracle used by the preview: material zero is opaque,
//! material one is hollow.  The deferred filter never decides on its own;
//! it hands every candidate to the caller.
struct DeferAll {
  FilterDecision operator()(const Intersection<double, Triangle>&) const { return FilterDecision::Defer; }
};

//! \brief The scene: a hollow front layer and an opaque back layer.
struct Scene {
  std::vector<Triangle> triangles;
  BVH<double, Triangle> bvh;

  Scene() : triangles(buildTriangles()), bvh(DefaultBuilder<double>()(triangles, Bounds{})) {}

  static std::vector<Triangle> buildTriangles() {
    std::vector<Triangle> tris;
    unsigned face = 0;
    // Back layer at z == 6 (farther from the camera), fully opaque.
    for (unsigned iy = 0; iy < 5; ++iy) {
      for (unsigned ix = 0; ix < 7; ++ix) {
        const double x0 = -7.0 + static_cast<double>(ix) * 2.0;
        const double y0 = -5.0 + static_cast<double>(iy) * 2.0;
        tris.push_back(makeTriangle(x0, y0, x0 + 1.6, y0 + 1.6, 6.0, face, 0));
        ++face;
      }
    }
    // Front layer at z == 8 (closer to the camera).  A checker of opaque and
    // hollow tiles, so the back layer shows through the hollow ones.
    for (unsigned iy = 0; iy < 4; ++iy) {
      for (unsigned ix = 0; ix < 6; ++ix) {
        const double x0 = -6.0 + static_cast<double>(ix) * 2.0;
        const double y0 = -4.0 + static_cast<double>(iy) * 2.0;
        const unsigned material = ((ix + iy) % 2 == 0) ? 0u : 1u;
        tris.push_back(makeTriangle(x0, y0, x0 + 1.9, y0 + 1.9, 8.0, face, material));
        ++face;
      }
    }
    return tris;
  }
};

//! \brief A primary ray for one pixel of the preview camera.
inline Ray<double> cameraRay(unsigned px, unsigned py) {
  const double aspect = static_cast<double>(kWidth) / static_cast<double>(kHeight);
  const double sx = (static_cast<double>(px) + 0.5) / static_cast<double>(kWidth) * 2.0 - 1.0;
  const double sy = 1.0 - (static_cast<double>(py) + 0.5) / static_cast<double>(kHeight) * 2.0;
  const Vector3<double> origin{0, 0, 12};
  const Vector3<double> direction = normalize(Vector3<double>{sx * aspect, sy, -1.6});
  return Ray<double>(origin, direction);
}

//! \brief The result of tracing one pixel: the winning face, or -1 for a
//! miss.
using Pixel = int;

//! \brief Runs the deferred query for one pixel.
//!
//! The filter defers every candidate; the caller then resolves each ticket
//! according to the material, rejecting hollow hits and accepting opaque
//! ones.  Rejecting a deferred hit resumes the geometry search.
inline Pixel traceDeferred(const BVH<double, Triangle>& bvh, const Ray<double>& ray) {
  DeferredTraverser<double, Triangle, Intersector, DeferAll> query(bvh, Intersector{}, DeferAll{}, ray, 0.0, 100.0);

  for (int guard = 0; guard < 100000; ++guard) {
    query.advance(8);

    const DeferredStatus status = query.status();
    if (status == DeferredStatus::Hit) {
      Intersection<double, Triangle> out;
      if (query.result(out)) {
        return static_cast<Pixel>(out.object->face);
      }
      return -1;
    }
    if (status == DeferredStatus::Miss) {
      return -1;
    }

    if (status == DeferredStatus::Waiting) {
      // Copy the records: resolving mutates the pending set.
      const std::vector<PendingHit<double, Triangle>> records = query.pending();
      bool resolved_any = false;
      for (std::size_t i = 0; i < records.size(); ++i) {
        const PendingHit<double, Triangle>& record = records[i];
        const bool opaque = record.intersection.object->material == 0u;
        if (query.resolve(record.ticket, opaque)) {
          resolved_any = true;
        }
      }
      if (!resolved_any) {
        return -1;
      }
      continue;
    }

    if (query.last_work() == 0) {
      return -1;
    }
  }
  return -1;
}

//! \brief The independent per-pixel reference: brute force over every
//! triangle with the same two-layer material rule.
inline Pixel traceReference(const std::vector<Triangle>& triangles, const Ray<double>& ray) {
  Intersection<double, Triangle> best;
  bool any = false;
  Intersector intersector;
  for (std::size_t i = 0; i < triangles.size(); ++i) {
    Intersection<double, Triangle> hit = intersector(triangles[i], ray);
    if (!hit) {
      continue;
    }
    if (hit.t < 0.0 || hit.t > 100.0) {
      continue;
    }
    if (triangles[i].material != 0u) {
      continue;
    }
    if (!any || hit.t < best.t) {
      best = hit;
      any = true;
    }
  }
  return any ? static_cast<Pixel>(best.object->face) : -1;
}

//! \brief Maps a winning face to a deterministic colour.
inline void pixelColor(Pixel face, unsigned char* rgb) {
  if (face < 0) {
    rgb[0] = 8;
    rgb[1] = 12;
    rgb[2] = 24;
    return;
  }
  const unsigned f = static_cast<unsigned>(face);
  rgb[0] = static_cast<unsigned char>((f * 37u) % 256u);
  rgb[1] = static_cast<unsigned char>((f * 71u) % 256u);
  rgb[2] = static_cast<unsigned char>((f * 113u) % 256u);
}

//! \brief Renders the scene with the deferred query into a face buffer.
inline std::vector<Pixel> renderDeferred(const BVH<double, Triangle>& bvh) {
  std::vector<Pixel> faces(static_cast<std::size_t>(kWidth) * kHeight, -1);
  for (unsigned py = 0; py < kHeight; ++py) {
    for (unsigned px = 0; px < kWidth; ++px) {
      faces[static_cast<std::size_t>(py) * kWidth + px] = traceDeferred(bvh, cameraRay(px, py));
    }
  }
  return faces;
}

//! \brief Renders the scene with the brute-force reference.
inline std::vector<Pixel> renderReference(const std::vector<Triangle>& triangles) {
  std::vector<Pixel> faces(static_cast<std::size_t>(kWidth) * kHeight, -1);
  for (unsigned py = 0; py < kHeight; ++py) {
    for (unsigned px = 0; px < kWidth; ++px) {
      faces[static_cast<std::size_t>(py) * kWidth + px] = traceReference(triangles, cameraRay(px, py));
    }
  }
  return faces;
}

//! \brief Writes a face buffer as a binary-free P3 PPM.
inline bool writePPM(const char* path, const std::vector<Pixel>& faces) {
  std::FILE* file = std::fopen(path, "wb");
  if (!file) {
    return false;
  }
  std::fprintf(file, "P3\n%u %u\n255\n", kWidth, kHeight);
  for (std::size_t i = 0; i < faces.size(); ++i) {
    unsigned char rgb[3];
    pixelColor(faces[i], rgb);
    std::fprintf(file, "%u %u %u\n", static_cast<unsigned>(rgb[0]), static_cast<unsigned>(rgb[1]),
                 static_cast<unsigned>(rgb[2]));
  }
  std::fclose(file);
  return true;
}

//! \brief Reads a P3 PPM produced by @ref writePPM back into a face-colour
//! buffer.  Returns false on any format problem or a size mismatch.
inline bool readPPM(const char* path, std::vector<unsigned char>& rgb) {
  std::FILE* file = std::fopen(path, "rb");
  if (!file) {
    return false;
  }
  char magic[3] = {0, 0, 0};
  unsigned width = 0;
  unsigned height = 0;
  unsigned maxval = 0;
  const int header = std::fscanf(file, "%2s %u %u %u", magic, &width, &height, &maxval);
  if (header != 4 || magic[0] != 'P' || magic[1] != '3' || width != kWidth || height != kHeight || maxval != 255u) {
    std::fclose(file);
    return false;
  }
  rgb.assign(static_cast<std::size_t>(width) * height * 3, 0);
  for (std::size_t i = 0; i < rgb.size(); ++i) {
    unsigned value = 0;
    if (std::fscanf(file, "%u", &value) != 1 || value > 255u) {
      std::fclose(file);
      return false;
    }
    rgb[i] = static_cast<unsigned char>(value);
  }
  std::fclose(file);
  return true;
}

//! \brief Convenience: the expected colour buffer for a face buffer.
inline std::vector<unsigned char> colorBuffer(const std::vector<Pixel>& faces) {
  std::vector<unsigned char> rgb(faces.size() * 3, 0);
  for (std::size_t i = 0; i < faces.size(); ++i) {
    pixelColor(faces[i], &rgb[i * 3]);
  }
  return rgb;
}

}  // namespace DeferredPreview

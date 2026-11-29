//! \file deferred_preview.cpp
//! Renders a small P3 PPM showing a two-layer hollow material resolved
//! through the deferred traversal API.
//!
//! Usage: deferred_preview <output.ppm>
//!
//! The scene has a hollow front layer (material one, transparent) over an
//! opaque back layer (material zero).  The filter defers every candidate and
//! the caller resolves each ticket from the material, so the geometry search
//! continues past rejected (transparent) hits.

#include "deferred_preview.h"

#include <cstdio>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
    return 2;
  }

  DeferredPreview::Scene scene;
  const std::vector<DeferredPreview::Pixel> faces = DeferredPreview::renderDeferred(scene.bvh);
  const std::vector<DeferredPreview::Pixel> reference = DeferredPreview::renderReference(scene.triangles);

  std::size_t mismatches = 0;
  std::size_t covered = 0;
  for (std::size_t i = 0; i < faces.size(); ++i) {
    if (faces[i] != reference[i]) {
      ++mismatches;
    }
    if (faces[i] >= 0) {
      ++covered;
    }
  }

  if (!DeferredPreview::writePPM(argv[1], faces)) {
    std::fprintf(stderr, "failed to write %s\n", argv[1]);
    return 1;
  }

  std::printf("DEFERRED_PREVIEW %ux%u covered=%lu mismatches=%lu\n", DeferredPreview::kWidth,
              DeferredPreview::kHeight, static_cast<unsigned long>(covered),
              static_cast<unsigned long>(mismatches));
  return mismatches == 0 ? 0 : 1;
}

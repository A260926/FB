/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Base/GLMInc.h"

namespace SoftGL {

/**
 * One thin-sheet layer record captured by RendererSoft::beginDistortionCapture().
 *
 * All colors are linear floating point (the RGBA8 attachment has already been
 * divided by 255).  `depth` is the window-space depth of the fragment.
 */
struct DistortionFragmentSoft {
  int x = 0;
  int y = 0;
  int sample = 0;

  uint64_t surfaceId = 0;
  float depth = 0.f;

  glm::vec3 localColor = glm::vec3(0.f);

  glm::vec2 transmissionOffset = glm::vec2(0.f);
  glm::vec2 reflectionOffset = glm::vec2(0.f);
  glm::vec3 transmissionWeight = glm::vec3(0.f);
  glm::vec3 reflectionWeight = glm::vec3(0.f);
};

/**
 * Immutable-by-convention snapshot produced by endDistortionCapture().
 *
 * It owns its background/depth plane and fragment records; clearing or
 * destroying the source framebuffer, or starting another capture, does not
 * mutate it.  `background` and `backgroundDepth` are stored per pixel sample in
 * row-major pixel order, with the sample index varying fastest:
 *   index = (y * width + x) * sampleCount + sample
 */
class DistortionCaptureSoft {
 public:
  int width = 0;
  int height = 0;
  int sampleCount = 1;

  std::vector<glm::vec3> background;
  std::vector<float> backgroundDepth;

  std::vector<DistortionFragmentSoft> fragments;

  inline size_t recordCount() const { return fragments.size(); }
};

/**
 * Result of resolveDistortion().
 *
 * `pixels` is row-major (y * width + x), linear glm::vec3 colors, not quantized.
 * `residual` is the actual infinity-norm residual max|A*x + b - x| over all
 * nodes/channels.  `errorBound` is residual / (1 - maxRowSum), i.e. a certified
 * bound on the per-channel absolute error of the solution.  `iterations` is the
 * number of relaxation sweeps performed.  On failure `pixels` is empty and
 * `errorBound` is positive infinity; no partial image is published.
 */
struct DistortionImageSoft {
  int width = 0;
  int height = 0;
  std::vector<glm::vec3> pixels;

  double residual = 0.0;
  double errorBound = 0.0;
  int iterations = 0;

  // Public diagnostics.
  size_t recordCount = 0;        // layer records that entered the graph
  size_t successorQueries = 0;   // in-bounds per-tap successor lookups
  size_t matrixNonZeros = 0;     // nonzeros of (I - A), including diagonal

  inline bool valid() const {
    return width > 0 && height > 0 && pixels.size() == (size_t) width * (size_t) height;
  }
};

/**
 * Resolve a captured layered surface.
 *
 * Each fragment samples four bilinearly weighted screen-space taps per branch
 * (transmission / reflection).  The tap successor relation is depth ordered
 * and fixed before solving, which yields one sparse linear system per channel.
 * The system is solved by Gauss-Seidel relaxation, whose fixed point is unique
 * because every row sum is at most 0.95.  The returned errorBound certifies the
 * accuracy of the published image.
 */
DistortionImageSoft resolveDistortion(const DistortionCaptureSoft &capture);

// Capture-side validation used by RendererSoft::endDistortionCapture().
bool validateDistortionCapture(const DistortionCaptureSoft &capture);

}

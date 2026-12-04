/*
 * SoftGLRender
 * Trimmed rational bicubic Bezier patch drawing (software backend).
 *
 * Direct ray/parameter-root evaluation of world-space rational bicubic
 * Bezier patches with cubic Bezier trim loops in the parameter domain.
 * See task_support/patch_contract.md for the interface and conventions.
 */

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "Base/GLMInc.h"

namespace SoftGL {

// One weighted control point of a rational bicubic Bezier patch.
struct PatchControlSoft {
  glm::dvec3 position;  // world space, finite, components in [-8, 8]
  double weight;        // positive homogeneous weight in [0.1, 10]
};

// One exact cubic Bezier curve segment in the patch UV domain.
struct TrimCurveSoft {
  std::array<glm::dvec2, 4> control;  // Bezier control points, inside [0,1]^2
};

// A closed loop of cubic trim curves (endpoint joined, last closes on first).
struct TrimLoopSoft {
  std::vector<TrimCurveSoft> curves;  // 1..32 curves
};

// A trimmed rational bicubic Bezier patch.
struct TrimmedPatchSoft {
  std::array<PatchControlSoft, 16> control;  // [4*j+i], U fastest
  std::vector<TrimLoopSoft> trims;           // <=16 loops, empty = whole square
  uint64_t id = 0;
};

// Numerical tolerances and budget for drawTrimmedPatches().
struct PatchOptionsSoft {
  double uvTolerance = 1e-7;        // terminal parameter-box size / trim boundary band
  double residualTolerance = 1e-8;  // NDC-space root residual target
  uint64_t maxBoxes = 200000;       // total parameter-box budget per call
};

// Real operation counters of one drawTrimmedPatches() call.
struct PatchDrawStatsSoft {
  uint64_t boxes = 0;        // parameter boxes visited (incl. trim distance work)
  uint64_t roots = 0;        // distinct geometric roots found, before trim
  uint64_t trimTests = 0;    // root-in-trim classification calls
  uint64_t shadedRoots = 0;  // actual fragment shader invocations
};

}

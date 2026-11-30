/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 * Trimmed rational bicubic Bezier patch drawing support.
 * See task_support/patch_contract.md for the interface contract.
 */

#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "Base/GLMInc.h"

namespace SoftGL {

struct PatchControlSoft {
  glm::dvec3 position;
  double weight;
};

struct TrimCurveSoft {
  std::array<glm::dvec2, 4> control;
};

struct TrimLoopSoft {
  std::vector<TrimCurveSoft> curves;
};

struct TrimmedPatchSoft {
  std::array<PatchControlSoft, 16> control;  // [4*j+i], U fastest
  std::vector<TrimLoopSoft> trims;
  uint64_t id;
};

struct PatchOptionsSoft {
  double uvTolerance = 1e-7;
  double residualTolerance = 1e-8;
  uint64_t maxBoxes = 200000;
};

struct PatchDrawStatsSoft {
  uint64_t boxes, roots, trimTests, shadedRoots;
};

}

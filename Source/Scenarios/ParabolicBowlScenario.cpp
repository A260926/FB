/**
 * @file
 * This file is part of SWE.
 *
 * @section LICENSE
 *
 * SWE is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "ParabolicBowlScenario.hpp"

#include <cmath>

namespace {
  constexpr double Gravity = 9.81;
  constexpr double Pi      = 3.14159265358979323846;
} // namespace

Scenarios::ParabolicBowlScenario::ParabolicBowlScenario(
  RealType h0, RealType a, RealType r0, RealType halfWidth, RealType periods
):
  h0_(h0),
  a_(a),
  r0_(r0),
  halfWidth_(halfWidth),
  periods_(periods) {
  omega_ = std::sqrt(8.0 * Gravity * h0_) / a_;
  A_     = (a_ * a_ - r0_ * r0_) / (a_ * a_ + r0_ * r0_);
}

double Scenarios::ParabolicBowlScenario::getPeriod() const { return 2.0 * Pi / omega_; }

RealType Scenarios::ParabolicBowlScenario::getBathymetry(RealType x, RealType y) const {
  double dx = x - halfWidth_, dy = y - halfWidth_;
  double r2 = dx * dx + dy * dy;
  return RealType(-h0_ * (1.0 - r2 / (a_ * a_)));
}

RealType Scenarios::ParabolicBowlScenario::getExactWaterHeight(RealType x, RealType y, double t) const {
  double dx = x - halfWidth_, dy = y - halfWidth_;
  double r2  = dx * dx + dy * dy;
  double c   = 1.0 - A_ * std::cos(omega_ * t);
  double eta = h0_ * (std::sqrt(1.0 - A_ * A_) / c - 1.0 - r2 / (a_ * a_) * ((1.0 - A_ * A_) / (c * c) - 1.0));
  double h   = eta - getBathymetry(x, y);
  return RealType(h > 0.0 ? h : 0.0);
}

RealType Scenarios::ParabolicBowlScenario::getWaterHeight(RealType x, RealType y) const {
  return getExactWaterHeight(x, y, 0.0);
}

RealType Scenarios::ParabolicBowlScenario::getVelocityU(RealType x, RealType y) const {
  // The basin starts at its maximal extent: zero velocity everywhere
  (void)x;
  (void)y;
  return RealType(0.0);
}

RealType Scenarios::ParabolicBowlScenario::getVelocityV(RealType x, RealType y) const {
  (void)x;
  (void)y;
  return RealType(0.0);
}

RealType Scenarios::ParabolicBowlScenario::getWaterHeightAtRest() const { return RealType(0.0); }

double Scenarios::ParabolicBowlScenario::getEndSimulationTime() const { return periods_ * getPeriod(); }

BoundaryType Scenarios::ParabolicBowlScenario::getBoundaryType([[maybe_unused]] BoundaryEdge edge) const {
  return BoundaryType::Wall;
}

RealType Scenarios::ParabolicBowlScenario::getBoundaryPos(BoundaryEdge edge) const {
  if (edge == BoundaryEdge::Left || edge == BoundaryEdge::Bottom) {
    return RealType(0.0);
  }
  return RealType(2.0 * halfWidth_);
}

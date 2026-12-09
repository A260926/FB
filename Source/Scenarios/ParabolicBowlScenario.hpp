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
 *
 * @section DESCRIPTION
 *
 * Thacker's axisymmetric oscillation in a paraboloid basin
 * (see the SWASHES collection of analytic solutions). The shoreline
 * moves back and forth over the dry slope of the bowl.
 */

#pragma once

#include "Scenario.hpp"

namespace Scenarios {

  class ParabolicBowlScenario: public Scenario {
  public:
    /**
     * @param h0 depth at the centre of the basin at rest
     * @param a  radius of the basin at the rest level
     * @param r0 shoreline radius where the initial surface meets the rest level
     * @param halfWidth half side length of the square domain (centred at halfWidth, halfWidth)
     */
    ParabolicBowlScenario(
      RealType h0 = 0.1, RealType a = 1.0, RealType r0 = 0.8, RealType halfWidth = 2.0, RealType periods = 1.0
    );
    ~ParabolicBowlScenario() override = default;

    RealType getWaterHeight(RealType x, RealType y) const override;
    RealType getVelocityU(RealType x, RealType y) const override;
    RealType getVelocityV(RealType x, RealType y) const override;
    RealType getBathymetry(RealType x, RealType y) const override;
    RealType getWaterHeightAtRest() const override;
    double   getEndSimulationTime() const override;

    BoundaryType getBoundaryType(BoundaryEdge edge) const override;
    RealType     getBoundaryPos(BoundaryEdge edge) const override;

    /// Analytic water depth at time t
    RealType getExactWaterHeight(RealType x, RealType y, double t) const;
    /// Oscillation period
    double getPeriod() const;

  private:
    RealType h0_, a_, r0_, halfWidth_, periods_;
    double   omega_, A_;
  };

} // namespace Scenarios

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
 * Single-block serial runner (no MPI). Prints a short diagnostic line per
 * checkpoint and optionally writes VTK files.
 */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>

#include "Blocks/Block.hpp"
#include "Scenarios/BathymetryDamBreakScenario.hpp"
#include "Scenarios/ParabolicBowlScenario.hpp"
#include "Scenarios/RadialDamBreakScenario.hpp"
#include "Scenarios/SeaAtRestScenario.hpp"
#include "Writers/Writer.hpp"

static void usage(const char* prog) {
  std::fprintf(
    stderr,
    "usage: %s [-s bowl|seaatrest|bathymetrydambreak|radialdambreak] [-x nx] [-y ny]\n"
    "          [-c checkpoints] [-e endtime] [-o vtkbasename]\n",
    prog
  );
}

int main(int argc, char** argv) {
  std::string scenarioName = "bowl";
  int         nx = 200, ny = 200, numCheckpoints = 8;
  double      endTime = -1.0;
  std::string outName;

  int opt;
  while ((opt = getopt(argc, argv, "s:x:y:c:e:o:h")) != -1) {
    switch (opt) {
    case 's': scenarioName = optarg; break;
    case 'x': nx = std::atoi(optarg); break;
    case 'y': ny = std::atoi(optarg); break;
    case 'c': numCheckpoints = std::atoi(optarg); break;
    case 'e': endTime = std::atof(optarg); break;
    case 'o': outName = optarg; break;
    default: usage(argv[0]); return opt == 'h' ? 0 : 1;
    }
  }
  if (nx <= 0 || ny <= 0 || numCheckpoints <= 0) {
    usage(argv[0]);
    return 1;
  }

  std::unique_ptr<Scenarios::Scenario> scenario;
  Scenarios::ParabolicBowlScenario*    bowl = nullptr;
  if (scenarioName == "bowl") {
    bowl = new Scenarios::ParabolicBowlScenario();
    scenario.reset(bowl);
  } else if (scenarioName == "seaatrest") {
    scenario = std::make_unique<Scenarios::SeaAtRestScenario>();
  } else if (scenarioName == "bathymetrydambreak") {
    scenario = std::make_unique<Scenarios::BathymetryDamBreakScenario>();
  } else if (scenarioName == "radialdambreak") {
    scenario = std::make_unique<Scenarios::RadialDamBreakScenario>();
  } else {
    usage(argv[0]);
    return 1;
  }
  if (endTime <= 0.0) {
    endTime = scenario->getEndSimulationTime();
  }

  const RealType x0 = scenario->getBoundaryPos(BoundaryEdge::Left);
  const RealType y0 = scenario->getBoundaryPos(BoundaryEdge::Bottom);
  const RealType dx = (scenario->getBoundaryPos(BoundaryEdge::Right) - x0) / nx;
  const RealType dy = (scenario->getBoundaryPos(BoundaryEdge::Top) - y0) / ny;

  std::unique_ptr<Blocks::Block> block(Blocks::Block::getBlockInstance(nx, ny, dx, dy));
  block->initialiseScenario(x0, y0, *scenario, false);

  std::shared_ptr<Writers::Writer> writer;
  if (!outName.empty()) {
    Writers::BoundarySize boundarySize = {{1, 1, 1, 1}};
    writer = Writers::Writer::createWriterInstance(
      outName, block->getBathymetry(), boundarySize, nx, ny, dx, dy, 0, 0, x0, y0, 0
    );
  }

  auto report = [&](double t, long steps) {
    const auto& h  = block->getWaterHeight();
    const auto& hu = block->getDischargeHu();
    const auto& hv = block->getDischargeHv();
    double      mass = 0.0, minH = 1e300, maxR = 0.0, err = 0.0, ref = 0.0, maxSpeed = 0.0;
    long        wet  = 0;
    for (int i = 1; i <= nx; i++) {
      for (int j = 1; j <= ny; j++) {
        const double x = x0 + (i - 0.5) * dx, y = y0 + (j - 0.5) * dy;
        mass += h[i][j];
        minH = std::fmin(minH, h[i][j]);
        if (h[i][j] > 0.0) {
          wet++;
          maxSpeed = std::fmax(maxSpeed, std::sqrt(hu[i][j] * hu[i][j] + hv[i][j] * hv[i][j]) / h[i][j]);
          if (bowl) {
            const double cx = 0.5 * (x0 + scenario->getBoundaryPos(BoundaryEdge::Right));
            const double cy = 0.5 * (y0 + scenario->getBoundaryPos(BoundaryEdge::Top));
            maxR            = std::fmax(maxR, std::hypot(x - cx, y - cy));
          }
        }
        if (bowl) {
          const double e = bowl->getExactWaterHeight(x, y, t);
          err += std::fabs(h[i][j] - e);
          ref += e;
        }
      }
    }
    std::printf(
      "t=%.6f steps=%ld mass=%.15e min_h=%.3e wet_cells=%ld max_speed=%.4e", t, steps, mass * dx * dy, minH, wet, maxSpeed
    );
    if (bowl) {
      std::printf(" shoreline_r=%.4f l1_rel_err=%.4e", maxR, err / ref);
    }
    std::printf("\n");
    if (writer) {
      writer->writeTimeStep(h, hu, hv, t);
    }
  };

  double t     = 0.0;
  long   steps = 0;
  report(t, steps);
  for (int cp = 1; cp <= numCheckpoints; cp++) {
    const double tCheck = endTime * cp / numCheckpoints;
    while (t < tCheck) {
      block->setGhostLayer();
      block->computeNumericalFluxes();
      RealType dt = block->getMaxTimeStep();
      if (t + dt > tCheck) {
        dt = RealType(tCheck - t);
      }
      block->updateUnknowns(dt);
      t += dt;
      steps++;
    }
    report(t, steps);
  }
  return 0;
}

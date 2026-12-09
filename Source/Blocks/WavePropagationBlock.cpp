/**
 * @file
 * This file is part of SWE.
 *
 * @author Alexander Breuer (breuera AT in.tum.de, http://www5.in.tum.de/wiki/index.php/Dipl.-Math._Alexander_Breuer)
 * @author Sebastian Rettenberger (rettenbs AT in.tum.de,
 * http://www5.in.tum.de/wiki/index.php/Sebastian_Rettenberger,_M.Sc.)
 * @author Michael Bader (bader AT in.tum.de, http://www5.in.tum.de/wiki/index.php/Michael_Bader)
 *
 * @section LICENSE
 *
 * SWE is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * SWE is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with SWE.  If not, see <http://www.gnu.org/licenses/>.
 *
 *
 * @section DESCRIPTION
 *
 * Implementation of Blocks::Block that uses solvers in the wave propagation formulation.
 */

#include "WavePropagationBlock.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

//! Water depth below which a cell is considered dry (its momentum is zeroed).
//! Cells thinner than this carry no physically relevant momentum; keeping
//! their (tiny) momentum would let the velocity hu/h blow up at the wet/dry
//! front and needlessly restrict the time step. The water height itself is
//! left untouched, so mass is still conserved exactly.
static constexpr RealType DryTolerance = RealType(1.0e-3);

Blocks::WavePropagationBlock::WavePropagationBlock(int nx, int ny, RealType dx, RealType dy): Block(nx, ny, dx, dy) {
  for (int k = 0; k < 2; k++) {
    hNetUpdates_[k].assign(nx + 2, RealType(0.0));
    huNetUpdates_[k].assign(nx + 2, RealType(0.0));
    hvNetUpdates_[k].assign(nx + 2, RealType(0.0));
  }
}

Blocks::WavePropagationBlock::WavePropagationBlock(
  int nx, int ny, RealType dx, RealType dy,
  Tools::Float2D<RealType>& h,
  Tools::Float2D<RealType>& hu,
  Tools::Float2D<RealType>& hv
):
  Block(nx, ny, dx, dy, h, hu, hv) {
  for (int k = 0; k < 2; k++) {
    hNetUpdates_[k].assign(nx + 2, RealType(0.0));
    huNetUpdates_[k].assign(nx + 2, RealType(0.0));
    hvNetUpdates_[k].assign(nx + 2, RealType(0.0));
  }
}

void Blocks::WavePropagationBlock::computeNumericalFluxes() {
  // Estimate the maximum wave speed from the cell states (CFL condition).
  // The estimate bounds the wave speeds of all edge Riemann problems:
  //  - wet/wet edges: |u| + sqrt(g*h) of either cell (Einfeldt speeds),
  //  - edges whose other side reconstructs to a dry state: the front of the
  //    dry-bed rarefaction fan moves with up to |u| + 2*sqrt(g*h).
  // (The solver evaluates the interface fluxes with the cell velocities, so
  // no reconstruction factor has to be applied here.)
  RealType maxWaveSpeed = RealType(0.0);

  for (int i = 1; i < nx_ + 1; i++) {
    for (int j = 1; j < ny_ + 1; j++) {
      const RealType h = h_[i][j];
      if (h <= RealType(0.0)) {
        continue; // dry cells carry no waves
      }

      const RealType gravity = wavePropagationSolver_.gravity();
      const RealType u       = wavePropagationSolver_.desingularizedVelocity(hu_[i][j], h);
      const RealType v       = wavePropagationSolver_.desingularizedVelocity(hv_[i][j], h);
      const RealType c       = std::sqrt(gravity * h);

      // Does any neighbour reconstruct to a dry state at the common edge
      // (eta_neighbour <= max(b, b_neighbour))? Then the wet/dry front may
      // move with up to |u| + 2*sqrt(g*h).
      const RealType b = b_[i][j];
      const bool     dryFront =
        (h_[i - 1][j] + b_[i - 1][j] <= std::max(b, b_[i - 1][j]))
        || (h_[i + 1][j] + b_[i + 1][j] <= std::max(b, b_[i + 1][j]))
        || (h_[i][j - 1] + b_[i][j - 1] <= std::max(b, b_[i][j - 1]))
        || (h_[i][j + 1] + b_[i][j + 1] <= std::max(b, b_[i][j + 1]));

      const RealType cellSpeed = std::max(std::fabs(u), std::fabs(v)) + (dryFront ? RealType(2.0) * c : c);
      maxWaveSpeed             = std::max(maxWaveSpeed, cellSpeed);
    }
  }

  if (maxWaveSpeed > RealType(0.00001)) {
    // Compute the time step width
    maxTimeStep_ = std::min(dx_ / maxWaveSpeed, dy_ / maxWaveSpeed);

    // Reduce maximum time step size by "safety factor"
    maxTimeStep_ *= RealType(0.45); // CFL-number = 0.45
  } else {
    // Might happen in dry cells
    maxTimeStep_ = std::numeric_limits<RealType>::max();
  }
}

void Blocks::WavePropagationBlock::accumulateXFluxes(int j, RealType dt, int cur) {
  const RealType dtdx = dt / dx_;

  std::vector<RealType>& accH  = hNetUpdates_[cur];
  std::vector<RealType>& accHu = huNetUpdates_[cur];

  // Vertical edges between cells (i-1,j) and (i,j)
  for (int i = 1; i < nx_ + 2; i++) {
    RealType maxEdgeSpeed    = RealType(0.0);
    RealType hUpdateLeft     = RealType(0.0);
    RealType hUpdateRight    = RealType(0.0);
    RealType huUpdateLeft    = RealType(0.0);
    RealType huUpdateRight   = RealType(0.0);

    wavePropagationSolver_.computeNetUpdates(
      h_[i - 1][j],
      h_[i][j],
      hu_[i - 1][j],
      hu_[i][j],
      b_[i - 1][j],
      b_[i][j],
      hUpdateLeft,
      hUpdateRight,
      huUpdateLeft,
      huUpdateRight,
      maxEdgeSpeed
    );

    accH[i - 1] += dtdx * hUpdateLeft;
    accH[i] += dtdx * hUpdateRight;
    accHu[i - 1] += dtdx * huUpdateLeft;
    accHu[i] += dtdx * huUpdateRight;
  }
}

void Blocks::WavePropagationBlock::accumulateYFluxes(int j, RealType dt, int cur, int nxt) {
  const RealType dtdy = dt / dy_;

  std::vector<RealType>& accHBelow  = hNetUpdates_[cur];
  std::vector<RealType>& accHvBelow = hvNetUpdates_[cur];
  std::vector<RealType>& accHAbove  = hNetUpdates_[nxt];
  std::vector<RealType>& accHvAbove = hvNetUpdates_[nxt];

  // Horizontal edges between cells (i,j) and (i,j+1)
  for (int i = 1; i < nx_ + 1; i++) {
    RealType maxEdgeSpeed   = RealType(0.0);
    RealType hUpdateBelow   = RealType(0.0);
    RealType hUpdateAbove   = RealType(0.0);
    RealType hvUpdateBelow  = RealType(0.0);
    RealType hvUpdateAbove  = RealType(0.0);

    wavePropagationSolver_.computeNetUpdates(
      h_[i][j],
      h_[i][j + 1],
      hv_[i][j],
      hv_[i][j + 1],
      b_[i][j],
      b_[i][j + 1],
      hUpdateBelow,
      hUpdateAbove,
      hvUpdateBelow,
      hvUpdateAbove,
      maxEdgeSpeed
    );

    accHBelow[i] += dtdy * hUpdateBelow;
    accHvBelow[i] += dtdy * hvUpdateBelow;
    accHAbove[i] += dtdy * hUpdateAbove;
    accHvAbove[i] += dtdy * hvUpdateAbove;
  }
}

void Blocks::WavePropagationBlock::updateUnknowns(RealType dt) {
  // Zero the rolling row buffers
  for (int k = 0; k < 2; k++) {
    std::fill(hNetUpdates_[k].begin(), hNetUpdates_[k].end(), RealType(0.0));
    std::fill(huNetUpdates_[k].begin(), huNetUpdates_[k].end(), RealType(0.0));
    std::fill(hvNetUpdates_[k].begin(), hvNetUpdates_[k].end(), RealType(0.0));
  }

  int cur = 0;
  int nxt = 1;

  // Horizontal edges between the ghost row 0 and the first row; the
  // ghost-row contributions (buffer "nxt") are discarded afterwards.
  accumulateYFluxes(0, dt, nxt, cur);
  std::fill(hNetUpdates_[nxt].begin(), hNetUpdates_[nxt].end(), RealType(0.0));
  std::fill(huNetUpdates_[nxt].begin(), huNetUpdates_[nxt].end(), RealType(0.0));
  std::fill(hvNetUpdates_[nxt].begin(), hvNetUpdates_[nxt].end(), RealType(0.0));

  // Sweep over the rows: all fluxes are computed from the old cell states
  // (a row is updated only after all its edge contributions are complete),
  // hence this is exactly the classic explicit Euler update.
  for (int j = 1; j < ny_ + 1; j++) {
    accumulateXFluxes(j, dt, cur);
    accumulateYFluxes(j, dt, cur, nxt);

    // Update cell averages of row j with the accumulated net-updates
    for (int i = 1; i < nx_ + 1; i++) {
      h_[i][j] -= hNetUpdates_[cur][i];
      hu_[i][j] -= huNetUpdates_[cur][i];
      hv_[i][j] -= hvNetUpdates_[cur][i];

      if (h_[i][j] < 0) {
        // The scheme is positivity preserving; this can only trigger at
        // round-off level. Zero (tiny) negative depths.
        h_[i][j] = hu_[i][j] = hv_[i][j] = RealType(0.0);
      } else if (h_[i][j] < DryTolerance) {
        hu_[i][j] = hv_[i][j] = RealType(0.0); // No water, no speed!
      } else {
        // Cap the Froude number of the cell state: on draining cells the
        // velocity hu/h would otherwise be amplified without bound (mass
        // leaves faster than momentum) and the spurious momentum would be
        // cascaded into the wet domain. Physical fronts stay far below the
        // cap, so only the spurious states are limited.
        const RealType qMax = wavePropagationSolver_.maxStateVelocity(h_[i][j]) * h_[i][j];
        const RealType q2   = hu_[i][j] * hu_[i][j] + hv_[i][j] * hv_[i][j];
        if (q2 > qMax * qMax) {
          const RealType scale = qMax / std::sqrt(q2);
          hu_[i][j] *= scale;
          hv_[i][j] *= scale;
        }
      }
    }

    // Recycle the current buffer for the next row
    std::fill(hNetUpdates_[cur].begin(), hNetUpdates_[cur].end(), RealType(0.0));
    std::fill(huNetUpdates_[cur].begin(), huNetUpdates_[cur].end(), RealType(0.0));
    std::fill(hvNetUpdates_[cur].begin(), hvNetUpdates_[cur].end(), RealType(0.0));
    std::swap(cur, nxt);
  }
}

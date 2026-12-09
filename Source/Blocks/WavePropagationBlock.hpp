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

#pragma once

#include <vector>

#include "Block.hpp"

#ifdef WITH_SOLVER_HYBRID
#include "HybridSolver.hpp"
#elif defined(WITH_SOLVER_FWAVE)
#include "FWaveSolver.hpp"
#elif defined(WITH_SOLVER_AUGRIE)
#include "AugRieSolver.hpp"
#else
#warning WavePropagationBlock should only be used with Riemann solvers (FWave, AugRie or Hybrid)
#endif

namespace Blocks {

  /**
   * Blocks::WavePropagationBlock is an implementation of the Blocks::Block abstract class.
   * It uses a wave propagation solver which is defined with the pre-compiler flag WITH_SOLVER_ (see above).
   *
   * Possible wave propagation solvers are:
   *  F-Wave, Approximate Augmented Riemann, Hybrid (f-wave + augmented).
   *  (details can be found in the corresponding source files)
   *
   * Memory layout: the block only stores the four unknown arrays inherited
   * from Blocks::Block (h, hu, hv, b). The edge net-updates are not stored
   * for the whole grid; instead, updateUnknowns() recomputes them row by row
   * and accumulates them in two rolling row buffers (see updateUnknowns).
   */
  class WavePropagationBlock: public Block {
  private:
#ifdef WITH_SOLVER_HYBRID
    //! Hybrid solver (f-wave + augmented)
    Solvers::HybridSolver<RealType> wavePropagationSolver_;
#elif defined(WITH_SOLVER_FWAVE)
    //! F-wave Riemann solver
    Solvers::FWaveSolver<RealType> wavePropagationSolver_;
#elif defined(WITH_SOLVER_AUGRIE)
    //! Approximate Augmented Riemann solver
    Solvers::AugRieSolver<RealType> wavePropagationSolver_;
#endif

    //! Rolling row buffers (current/next row) for the accumulated net-updates
    //! of the water height; indexed [rowBuffer][column], size nx_+2 each.
    std::vector<RealType> hNetUpdates_[2];
    //! Rolling row buffers for the accumulated net-updates of the x-momentum.
    std::vector<RealType> huNetUpdates_[2];
    //! Rolling row buffers for the accumulated net-updates of the y-momentum.
    std::vector<RealType> hvNetUpdates_[2];

    /**
     * Computes the net-updates of all vertical (x-direction) edges of grid
     * row j and accumulates them (scaled with dt/dx) into the given row buffer.
     *
     * @param j grid row whose edges are processed.
     * @param dt time step width.
     * @param cur index (0/1) of the row buffer that accumulates row j.
     */
    void accumulateXFluxes(int j, RealType dt, int cur);

    /**
     * Computes the net-updates of all horizontal (y-direction) edges between
     * grid rows j and j+1 and accumulates them (scaled with dt/dy) into the
     * given row buffers.
     *
     * @param j grid row; edges between rows j and j+1 are processed.
     * @param dt time step width.
     * @param cur index (0/1) of the row buffer that accumulates row j.
     * @param nxt index (0/1) of the row buffer that accumulates row j+1.
     */
    void accumulateYFluxes(int j, RealType dt, int cur, int nxt);

  public:
    /**
     * Constructor of a Blocks::WavePropagationBlock.
     *
     * Allocates the variables for the simulation:
     *   unknowns h,hu,hv,b are defined on grid indices [0,..,nx+1]*[0,..,ny+1] (-> Abstract class Blocks::Block)
     *     -> computational domain is [1,..,nx]*[1,..,ny]
     *     -> plus ghost cell layer
     *
     *   net-updates are only kept in two rolling row buffers of size nx+2
     *   (see updateUnknowns), not for the whole grid.
     */
    WavePropagationBlock(int nx, int ny, RealType dx, RealType dy);
    WavePropagationBlock(
      int nx, int ny, RealType dx, RealType dy,
      Tools::Float2D<RealType>& h,
      Tools::Float2D<RealType>& hu,
      Tools::Float2D<RealType>& hv
    );
    ~WavePropagationBlock() override = default;

    /**
     * Updates the member variable #maxTimestep with the maximum allowed time
     * step size (CFL condition, estimated from the cell states).
     *
     * The actual edge fluxes are computed inside updateUnknowns() (fused with
     * the conservative update to keep the memory footprint small); the
     * calling convention computeNumericalFluxes() -> getMaxTimeStep() ->
     * updateUnknowns(dt) is unchanged.
     */
    void computeNumericalFluxes() override;

    /**
     * Updates the unknowns with the net-updates of all edges.
     *
     * The net-updates are computed row by row from the current (old) cell
     * states and accumulated in two rolling row buffers; each row is updated
     * as soon as all its edge contributions are complete. This is exactly
     * equivalent to the classic "compute all net-updates, then update"
     * formulation, but needs only O(nx) instead of O(nx*ny) extra memory.
     *
     * @param dt time step width used in the update.
     */
    void updateUnknowns(RealType dt) override;
  };

} // namespace Blocks
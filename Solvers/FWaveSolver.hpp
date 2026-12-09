/**
 * FWaveSolver.hpp
 *
 * Well-balanced wave propagation solver for the shallow water equations.
 *
 * The solver combines
 *  - the hydrostatic reconstruction of Audusse et al. ("A fast and stable
 *    well-balanced scheme with hydrostatic reconstruction for shallow water
 *    flows", SIAM J. Sci. Comput. 25(6), 2004), which makes the scheme
 *    exactly well-balanced for "lake at rest" states (including dry cells
 *    above the water level) and allows the shoreline to move over dry bed,
 *  - an HLL numerical flux with Einfeldt/Roe wave-speed estimates in the
 *    wet-wet case and the exact dry-bed rarefaction speeds when one side is
 *    dry, which makes the scheme positivity preserving (non-negative water
 *    depths) under the usual CFL condition,
 *  - a desingularised velocity evaluation for (nearly) dry cells, so that
 *    tiny puddles neither produce huge velocities nor divisions by zero.
 *
 * The public interface (constructor, computeNetUpdates) is unchanged; the
 * net updates returned for an edge are defined exactly as before: the cell
 * update is Q -= dt/dx * (net update of the edge).
 *
 * (Main) Literature:
 *
 *   @article{audusse2004,
 *            author={E. Audusse and F. Bouchut and M.-O. Bristeau and R. Klein and B. Perthame},
 *            title={A fast and stable well-balanced scheme with hydrostatic reconstruction for
 *                   shallow water flows},
 *            journal={SIAM Journal on Scientific Computing}, volume={25}, number={6},
 *            pages={2050--2065}, year={2004}}
 *
 *   @article{einfeldt1988,
 *            author={B. Einfeldt}, title={On Godunov-type methods for gas dynamics},
 *            journal={SIAM Journal on Numerical Analysis}, volume={25}, number={2},
 *            pages={294--318}, year={1988}}
 *
 *   @book{leveque2002finite,
 *         Author={LeVeque, R. J.}, Publisher={Cambridge University Press},
 *         Title={Finite Volume Methods for Hyperbolic Problems}, Year={2002}}
 */

#pragma once

#include <algorithm>
#include <cmath>

#include "WavePropagationSolver.hpp"

namespace Solvers {

  /**
   * Well-balanced HLL solver for the shallow water equations with
   * hydrostatic reconstruction (keeps the historical class name and the
   * interface of the former f-Wave solver).
   *
   * T should be double or float.
   */
  template <class T>
  class FWaveSolver: public WavePropagationSolver<T> {
  private:
    // Use nondependent names (template base class)
    using WavePropagationSolver<T>::dryTol_;
    using WavePropagationSolver<T>::gravity_;
    using WavePropagationSolver<T>::zeroTol_;

    //! Desingularisation parameter for the velocity computation; velocities
    //! of cells thinner than this (the wet/dry front film) are smoothly
    //! damped to zero, which keeps spurious front velocities small.
    static constexpr T velocityEps_ = static_cast<T>(1.0e-4);
    //! Upper bound for the Froude number |u|/sqrt(g*h) of the velocity used
    //! in the flux computation. Physical fronts of the targeted flows stay
    //! well below this value; the cap only tames spurious velocities that
    //! draining cells (h -> 0) would otherwise amplify without bound.
    static constexpr T froudeCap_ = static_cast<T>(5.0);

  public:
    /**
     * Compute a desingularised, Froude-capped velocity u ~ q/h:
     * smoothly tends to zero for vanishing water depth (no division by
     * zero) and is bounded by froudeCap_ * sqrt(g*h), so that nearly-dry
     * cells cannot dominate the CFL condition.
     *
     * @param q momentum (discharge) of the cell.
     * @param h water depth of the cell (non-negative).
     */
    T desingularizedVelocity(const T& q, const T& h) const {
      T u = q * h / (h * h + velocityEps_ * velocityEps_);
      T uMax = froudeCap_ * std::sqrt(gravity_ * h);
      if (u > uMax) {
        u = uMax;
      } else if (u < -uMax) {
        u = -uMax;
      }
      return u;
    }

  private:
    /**
     * Compute the HLL flux between the reconstructed left and right states.
     *
     * @param hLeft water depth of the reconstructed left state.
     * @param hRight water depth of the reconstructed right state.
     * @param qLeft momentum of the reconstructed left state.
     * @param qRight momentum of the reconstructed right state.
     * @param uLeft velocity of the left cell (desingularised).
     * @param uRight velocity of the right cell (desingularised).
     * @param o_fluxH will be set to: flux of the water depth.
     * @param o_fluxHu will be set to: flux of the momentum.
     * @param o_maxWaveSpeed will be set to: maximum wave speed (for the CFL condition).
     */
    void computeHllFlux(
      const T& hLeft,
      const T& hRight,
      const T& qLeft,
      const T& qRight,
      const T& uLeft,
      const T& uRight,
      T&       o_fluxH,
      T&       o_fluxHu,
      T&       o_maxWaveSpeed
    ) const {
      o_fluxH        = T(0.0);
      o_fluxHu       = T(0.0);
      o_maxWaveSpeed = T(0.0);

      // Both reconstructed states are dry: no water, no flux.
      if (hLeft == T(0.0) && hRight == T(0.0)) {
        return;
      }

      T cLeft  = std::sqrt(gravity_ * hLeft);
      T cRight = std::sqrt(gravity_ * hRight);

      // Wave-speed estimates (Einfeldt); dry-bed states use the exact
      // speeds of the dry-bed Riemann problem (required for positivity).
      T speedLeft, speedRight;
      if (hLeft == T(0.0)) {
        speedLeft  = uRight - T(2.0) * cRight;
        speedRight = uRight + cRight;
      } else if (hRight == T(0.0)) {
        speedLeft  = uLeft - cLeft;
        speedRight = uLeft + T(2.0) * cLeft;
      } else {
        T sqrtLeft  = std::sqrt(hLeft);
        T sqrtRight = std::sqrt(hRight);
        T uRoe      = (uLeft * sqrtLeft + uRight * sqrtRight) / (sqrtLeft + sqrtRight);
        T cRoe      = std::sqrt(gravity_ * T(0.5) * (hLeft + hRight));
        speedLeft   = std::min(uLeft - cLeft, uRoe - cRoe);
        speedRight  = std::max(uRight + cRight, uRoe + cRoe);
      }

      o_maxWaveSpeed = std::max(std::fabs(speedLeft), std::fabs(speedRight));

      // Physical fluxes of the left and right states.
      T fluxHLeft  = qLeft;
      T fluxHuLeft = uLeft * qLeft + T(0.5) * gravity_ * hLeft * hLeft;
      T fluxHRight  = qRight;
      T fluxHuRight = uRight * qRight + T(0.5) * gravity_ * hRight * hRight;

      if (speedLeft >= T(0.0)) { // Supersonic flow to the right
        o_fluxH  = fluxHLeft;
        o_fluxHu = fluxHuLeft;
      } else if (speedRight <= T(0.0)) { // Supersonic flow to the left
        o_fluxH  = fluxHRight;
        o_fluxHu = fluxHuRight;
      } else { // Subsonic flow: HLL middle state (speedRight - speedLeft > 0 here)
        T oneDivSpeedDif = T(1.0) / (speedRight - speedLeft);
        o_fluxH =
          (speedRight * fluxHLeft - speedLeft * fluxHRight + speedLeft * speedRight * (hRight - hLeft))
          * oneDivSpeedDif;
        o_fluxHu =
          (speedRight * fluxHuLeft - speedLeft * fluxHuRight + speedLeft * speedRight * (qRight - qLeft))
          * oneDivSpeedDif;
      }
    }

  private:
    /**
     * Legacy hook of the abstract base class. The hydrostatic reconstruction
     * handles wet and dry edges uniformly inside computeNetUpdates, so there
     * is no separate wet/dry state to determine anymore.
     */
    void determineWetDryState() override {}

  public:
    /**
     * Constructor of the solver with optional parameters.
     *
     * @param dryTolerance numerical definition of "dry".
     * @param gravity gravity constant.
     * @param zeroTolerance numerical definition of zero.
     */
    FWaveSolver(
      T dryTolerance  = static_cast<T>(0.01),
      T gravity       = static_cast<T>(9.81),
      T zeroTolerance = static_cast<T>(0.000000001)
    ):
      WavePropagationSolver<T>(dryTolerance, gravity, zeroTolerance) {}

    ~FWaveSolver() override = default;

    /**
     * Returns the gravity constant used by the solver (e.g. for CFL estimates).
     */
    T gravity() const { return gravity_; }

    /**
     * Maximum magnitude of the velocity a cell state may carry (Froude cap
     * froudeCap_ * sqrt(g*h)); used by the wave propagation block to limit
     * spurious momenta of (nearly) dry cells.
     */
    T maxStateVelocity(const T& h) const { return froudeCap_ * std::sqrt(gravity_ * h); }

    /**
     * Compute net updates for the cell on the left/right side of the edge.
     *
     * The edge states are preprocessed with the hydrostatic reconstruction:
     * with the interface bathymetry b* = max(bLeft, bRight), the reconstructed
     * depths are h* = max(0, h + b - b*). The HLL flux of the reconstructed
     * states is combined with the hydrostatic source-term correction
     * (g/2)(h*^2 - h^2), which makes the scheme exactly well-balanced for
     * "lake at rest" (h + b = const, q = 0), also in the presence of dry
     * cells, and positivity preserving for the water depth.
     *
     * @param hLeft height on the left side of the edge.
     * @param hRight height on the right side of the edge.
     * @param huLeft momentum on the left side of the edge.
     * @param huRight momentum on the right side of the edge.
     * @param bLeft bathymetry on the left side of the edge.
     * @param bRight bathymetry on the right side of the edge.
     *
     * @param o_hUpdateLeft will be set to: Net-update for the height of the cell on the left side of the edge.
     * @param o_hUpdateRight will be set to: Net-update for the height of the cell on the right side of the edge.
     * @param o_huUpdateLeft will be set to: Net-update for the momentum of the cell on the left side of the edge.
     * @param o_huUpdateRight will be set to: Net-update for the momentum of the cell on the right side of the edge.
     * @param o_maxWaveSpeed will be set to: Maximum (linearized) wave speed -> Should be used in the CFL-condition.
     */
    void computeNetUpdates(
      const T& hLeft,
      const T& hRight,
      const T& huLeft,
      const T& huRight,
      const T& bLeft,
      const T& bRight,
      T&       o_hUpdateLeft,
      T&       o_hUpdateRight,
      T&       o_huUpdateLeft,
      T&       o_huUpdateRight,
      T&       o_maxWaveSpeed
    ) override {
      // Hydrostatic reconstruction of the edge states
      T bStar  = std::max(bLeft, bRight);
      T hLeftStar  = std::max(T(0.0), hLeft + bLeft - bStar);
      T hRightStar = std::max(T(0.0), hRight + bRight - bStar);

      // The interface states carry the *cell* velocities (desingularised):
      // reconstructing the momentum as q* = h*·u instead of keeping q avoids
      // spuriously large interface velocities u* = q/h* (with h* << h) at
      // the wet/dry front, which would otherwise dominate the CFL condition.
      T uLeft  = desingularizedVelocity(huLeft, hLeft);
      T uRight = desingularizedVelocity(huRight, hRight);
      T qLeft  = hLeftStar * uLeft;
      T qRight = hRightStar * uRight;

      // HLL flux between the reconstructed states
      T fluxH, fluxHu;
      computeHllFlux(hLeftStar, hRightStar, qLeft, qRight, uLeft, uRight, fluxH, fluxHu, o_maxWaveSpeed);

      // Net updates: flux difference plus hydrostatic source-term correction
      // (momentum only; the water depth equation carries no source term, so
      // the depth updates of the two cells exactly cancel each other).
      o_hUpdateLeft  = fluxH;
      o_huUpdateLeft = fluxHu - T(0.5) * gravity_ * (hLeftStar * hLeftStar - hLeft * hLeft);

      o_hUpdateRight  = -fluxH;
      o_huUpdateRight = -fluxHu + T(0.5) * gravity_ * (hRightStar * hRightStar - hRight * hRight);
    }
  };

} // namespace Solvers

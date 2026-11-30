#ifndef POLAR_INVERSE_HPP_
#define POLAR_INVERSE_HPP_

// Joint damped Gauss-Newton inversion for the volumetric tensor texture.
// All six tensor entries at every grid node are unknowns of one global
// problem with a graph-Laplacian spatial regularizer and a prior toward
// the initial field. The normal operator is applied matrix-free with
// the production Jv/J^T operators and solved by conjugate gradients.

#include "transport.hpp"

#include <cstddef>
#include <vector>

namespace polar {

struct FitOptions {
  std::size_t steps_per_cell{2};
  std::size_t max_iterations{20};
  std::size_t cg_iterations{128};
  std::size_t step_halvings{20};
  double lambda{0.0};
  double mu{1e-6};
  double gradient_tolerance{1e-7};
  double cg_relative_tolerance{1e-9};
  double armijo{1e-4};
};

struct FitResult {
  TensorTexture texture;
  bool converged{false};
  std::vector<double> objective;
  std::size_t accepted_steps{0};
  double gradient_inf{0.0};
  double normal_residual{0.0};
  // Gradient infinity norm at the initial field and after every
  // accepted step (parallel to objective). Additional bookkeeping
  // beyond the contract's required members.
  std::vector<double> gradient_history;

  FitResult(const TensorTexture& initial)
      : texture(initial), objective(), accepted_steps(0),
        gradient_inf(0.0), normal_residual(0.0) {}
};

// Validate solver options against the contract. Throws
// std::invalid_argument on any invalid entry.
void ValidateFitOptions(const FitOptions& options);

// Run the full joint inversion. The scene, observations and the initial
// texture are never modified. The returned texture owns its own copy of
// the fitted node data.
FitResult SolveInverse(const Scene& scene,
                       const TensorTexture& initial,
                       const std::vector<Observation>& observations,
                       const FitOptions& options);

} // namespace polar

#endif // POLAR_INVERSE_HPP_

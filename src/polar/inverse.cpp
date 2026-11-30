#include "inverse.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace polar {

namespace {

bool finite_tensor_vector(const std::vector<Tensor>& v) {
  for (const Tensor& t : v) {
    for (double x : t) {
      if (!std::isfinite(x)) return false;
    }
  }
  return true;
}

// Flatten node tensors to a parameter vector (six doubles per node,
// node index outer and tensor component inner).
std::vector<double> flatten(const std::vector<Tensor>& nodes) {
  std::vector<double> out(nodes.size() * 6);
  for (std::size_t p = 0; p < nodes.size(); ++p) {
    for (int c = 0; c < 6; ++c) out[p * 6 + c] = nodes[p][c];
  }
  return out;
}

std::vector<Tensor> unflatten(const std::vector<double>& x) {
  std::vector<Tensor> out(x.size() / 6);
  for (std::size_t p = 0; p < out.size(); ++p) {
    for (int c = 0; c < 6; ++c) out[p][c] = x[p * 6 + c];
  }
  return out;
}

double inf_norm(const std::vector<double>& x) {
  double m = 0.0;
  for (double v : x) m = std::max(m, std::abs(v));
  return m;
}

double dot(const std::vector<double>& a, const std::vector<double>& b) {
  double s = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) s += a[i] * b[i];
  return s;
}

// Build the unordered adjacency of grid vertices (one entry per
// adjacent x/y/z pair, counted once).
std::vector<std::vector<std::size_t>>
build_adjacency(const TensorTexture& texture) {
  const auto& dims = texture.dimensions();
  const std::size_t nx = dims[0], ny = dims[1], nz = dims[2];
  std::vector<std::vector<std::size_t>> neighbors(nx * ny * nz);
  for (std::size_t iz = 0; iz < nz; ++iz) {
    for (std::size_t iy = 0; iy < ny; ++iy) {
      for (std::size_t ix = 0; ix < nx; ++ix) {
        const std::size_t p = texture.index(ix, iy, iz);
        if (ix + 1 < nx) {
          const std::size_t q = texture.index(ix + 1, iy, iz);
          neighbors[p].push_back(q);
          neighbors[q].push_back(p);
        }
        if (iy + 1 < ny) {
          const std::size_t q = texture.index(ix, iy + 1, iz);
          neighbors[p].push_back(q);
          neighbors[q].push_back(p);
        }
        if (iz + 1 < nz) {
          const std::size_t q = texture.index(ix, iy, iz + 1);
          neighbors[p].push_back(q);
          neighbors[q].push_back(p);
        }
      }
    }
  }
  return neighbors;
}

double spatial_penalty(const std::vector<Tensor>& nodes,
                       const std::vector<std::vector<std::size_t>>& neighbors,
                       double lambda) {
  if (lambda == 0.0) return 0.0;
  double sum = 0.0;
  for (std::size_t p = 0; p < nodes.size(); ++p) {
    for (std::size_t q : neighbors[p]) {
      if (q <= p) continue; // every unordered edge once
      for (int c = 0; c < 6; ++c) {
        const double d = nodes[p][c] - nodes[q][c];
        sum += d * d;
      }
    }
  }
  return 0.5 * lambda * sum;
}

double prior_penalty(const std::vector<Tensor>& nodes,
                     const std::vector<Tensor>& initial,
                     double mu) {
  double sum = 0.0;
  for (std::size_t p = 0; p < nodes.size(); ++p) {
    for (int c = 0; c < 6; ++c) {
      const double d = nodes[p][c] - initial[p][c];
      sum += d * d;
    }
  }
  return 0.5 * mu * sum;
}

// Full production objective: data term through the real forward map
// plus both regularizers. Never uses the quadratic model as the loss.
struct ObjectiveBreakdown {
  double total;
  double data;
  double spatial;
  double prior;
};

ObjectiveBreakdown
evaluate_objective(const Scene& scene, const TensorTexture& field,
                   const std::vector<Observation>& observations,
                   const std::vector<Tensor>& initial_nodes,
                   const std::vector<std::vector<std::size_t>>& neighbors,
                   const FitOptions& options) {
  Linearization lin = Linearization::Build(scene, field, observations,
                                           options.steps_per_cell);
  double data = 0.0;
  for (std::size_t i = 0; i < observations.size(); ++i) {
    const double residual = lin.values[i] - observations[i].target;
    data += 0.5 * observations[i].weight * residual * residual;
  }
  const double spatial =
      spatial_penalty(field.data(), neighbors, options.lambda);
  const double prior = prior_penalty(field.data(), initial_nodes,
                                     options.mu);
  return {data + spatial + prior, data, spatial, prior};
}

// Full gradient of E at the field held by `lin`, including both
// regularizers. Returns a flattened parameter-space vector.
std::vector<double>
evaluate_gradient(const Linearization& lin,
                  const std::vector<Observation>& observations,
                  const std::vector<Tensor>& field_nodes,
                  const std::vector<Tensor>& initial_nodes,
                  const std::vector<std::vector<std::size_t>>& neighbors,
                  const FitOptions& options) {
  std::vector<double> residual_weight(observations.size());
  for (std::size_t i = 0; i < observations.size(); ++i) {
    residual_weight[i] =
        observations[i].weight * (lin.values[i] - observations[i].target);
  }
  std::vector<Tensor> grad_nodes = lin.Vjp(residual_weight);
  // Componentwise graph-Laplacian spatial term.
  if (options.lambda != 0.0) {
    for (std::size_t p = 0; p < grad_nodes.size(); ++p) {
      for (std::size_t q : neighbors[p]) {
        for (int c = 0; c < 6; ++c) {
          grad_nodes[p][c] +=
              options.lambda * (field_nodes[p][c] - field_nodes[q][c]);
        }
      }
    }
  }
  // Prior toward the initial field.
  for (std::size_t p = 0; p < grad_nodes.size(); ++p) {
    for (int c = 0; c < 6; ++c) {
      grad_nodes[p][c] +=
          options.mu * (field_nodes[p][c] - initial_nodes[p][c]);
    }
  }
  return flatten(grad_nodes);
}

// Matrix-free normal operator
//   H = J^T W J + lambda L + mu I
// applied to one flattened parameter vector. Neither the
// observation-by-parameter Jacobian nor a parameter-square matrix is
// formed.
std::vector<double>
apply_normal(const Linearization& lin,
             const std::vector<Observation>& observations,
             const std::vector<std::vector<std::size_t>>& neighbors,
             const FitOptions& options,
             const std::vector<double>& x) {
  const std::vector<Tensor> direction = unflatten(x);
  std::vector<double> jv = lin.Jvp(direction);
  for (std::size_t i = 0; i < jv.size(); ++i) {
    jv[i] *= observations[i].weight;
  }
  std::vector<Tensor> h_nodes = lin.Vjp(jv);
  for (std::size_t p = 0; p < h_nodes.size(); ++p) {
    for (std::size_t q : neighbors[p]) {
      for (int c = 0; c < 6; ++c) {
        h_nodes[p][c] +=
            options.lambda * (direction[p][c] - direction[q][c]);
      }
    }
    for (int c = 0; c < 6; ++c) {
      h_nodes[p][c] += options.mu * direction[p][c];
    }
  }
  return flatten(h_nodes);
}

// Conjugate-gradient solve of H delta = rhs. Reports whether the
// relative residual tolerance was met within the iteration budget and
// returns the actual final residual norm.
struct CgResult {
  std::vector<double> delta;
  bool met_tolerance;
  double residual_norm;
};

CgResult conjugate_gradients(
    const Linearization& lin,
    const std::vector<Observation>& observations,
    const std::vector<std::vector<std::size_t>>& neighbors,
    const FitOptions& options,
    const std::vector<double>& rhs) {
  const std::size_t n = rhs.size();
  std::vector<double> delta(n, 0.0);
  std::vector<double> residual = rhs; // r = rhs - H*0
  std::vector<double> search = residual;
  double rr = dot(residual, residual);
  const double rr0 = rr;
  const double target_sq =
      options.cg_relative_tolerance * options.cg_relative_tolerance * rr0;
  bool met = rr <= target_sq;
  std::size_t iteration = 0;
  while (!met && iteration < options.cg_iterations) {
    const std::vector<double> h_search =
        apply_normal(lin, observations, neighbors, options, search);
    const double denom = dot(search, h_search);
    if (!std::isfinite(denom) || denom <= 0.0) break;
    const double alpha = rr / denom;
    for (std::size_t i = 0; i < n; ++i) {
      delta[i] += alpha * search[i];
      residual[i] -= alpha * h_search[i];
    }
    const double rr_new = dot(residual, residual);
    if (!std::isfinite(rr_new)) break;
    const double beta = rr_new / rr;
    for (std::size_t i = 0; i < n; ++i) {
      search[i] = residual[i] + beta * search[i];
    }
    rr = rr_new;
    ++iteration;
    met = rr <= target_sq;
  }
  return {delta, met, std::sqrt(std::max(0.0, rr))};
}

} // namespace

void ValidateFitOptions(const FitOptions& options) {
  if (options.steps_per_cell < 1 || options.max_iterations < 1 ||
      options.cg_iterations < 1) {
    throw std::invalid_argument(
        "FitOptions: steps_per_cell, max_iterations and cg_iterations "
        "must be at least one");
  }
  auto positive_finite = [](double x) {
    return std::isfinite(x) && x > 0.0;
  };
  if (!positive_finite(options.mu) ||
      !positive_finite(options.gradient_tolerance) ||
      !positive_finite(options.cg_relative_tolerance)) {
    throw std::invalid_argument(
        "FitOptions: mu and tolerances must be positive and finite");
  }
  if (!std::isfinite(options.lambda) || options.lambda < 0.0) {
    throw std::invalid_argument(
        "FitOptions: lambda must be finite and nonnegative");
  }
  if (!(std::isfinite(options.armijo) && options.armijo > 0.0 &&
        options.armijo < 1.0)) {
    throw std::invalid_argument(
        "FitOptions: armijo must lie in the open interval (0, 1)");
  }
}

FitResult SolveInverse(const Scene& scene,
                       const TensorTexture& initial,
                       const std::vector<Observation>& observations,
                       const FitOptions& options) {
  ValidateFitOptions(options);
  for (const Observation& obs : observations) ValidateObservation(obs);

  const auto neighbors = build_adjacency(initial);
  const std::vector<Tensor> initial_nodes = initial.data();
  std::vector<Tensor> current_nodes = initial_nodes;

  auto make_texture = [&](const std::vector<Tensor>& nodes) {
    return TensorTexture(initial.dimensions(), initial.lo(),
                         initial.hi(), nodes);
  };

  FitResult result(initial);
  TensorTexture field = make_texture(current_nodes);

  // Initial objective and gradient, both recomputed from production.
  ObjectiveBreakdown energy = evaluate_objective(
      scene, field, observations, initial_nodes, neighbors, options);
  Linearization lin = Linearization::Build(scene, field, observations,
                                           options.steps_per_cell);
  std::vector<double> gradient = evaluate_gradient(
      lin, observations, current_nodes, initial_nodes, neighbors, options);

  if (!std::isfinite(energy.total) || !finite_tensor_vector(current_nodes) ||
      !std::all_of(gradient.begin(), gradient.end(),
                   [](double x) { return std::isfinite(x); })) {
    result.converged = false;
    result.gradient_inf = inf_norm(gradient);
    result.normal_residual = 0.0;
    result.texture = make_texture(current_nodes);
    return result;
  }
  result.objective.push_back(energy.total);

  double gradient_inf = inf_norm(gradient);
  result.gradient_history.push_back(gradient_inf);
  if (gradient_inf <= options.gradient_tolerance) {
    result.converged = true;
    result.gradient_inf = gradient_inf;
    result.normal_residual = 0.0;
    result.accepted_steps = 0;
    return result;
  }

  for (std::size_t outer = 0; outer < options.max_iterations; ++outer) {
    // Solve the damped Gauss-Newton normal equations matrix-free.
    std::vector<double> rhs = gradient;
    for (double& v : rhs) v = -v;
    CgResult cg = conjugate_gradients(lin, observations, neighbors,
                                      options, rhs);
    // Actual residual of the last attempted linear solve, measured
    // before any backtracking scales the direction.
    const double grad_norm = std::sqrt(std::max(0.0, dot(gradient, gradient)));
    const std::vector<double> h_delta =
        apply_normal(lin, observations, neighbors, options, cg.delta);
    std::vector<double> normal_resid(h_delta.size());
    for (std::size_t i = 0; i < h_delta.size(); ++i) {
      normal_resid[i] = h_delta[i] + gradient[i];
    }
    result.normal_residual =
        std::sqrt(std::max(0.0, dot(normal_resid, normal_resid))) /
        std::max(1.0, grad_norm);

    if (!cg.met_tolerance) {
      // CG budget exhausted: keep the last accepted field.
      result.converged = false;
      result.gradient_inf = gradient_inf;
      result.accepted_steps = result.objective.size() - 1;
      result.texture = make_texture(current_nodes);
      return result;
    }

    const double directional = dot(gradient, cg.delta);
    bool accepted = false;
    double t = 1.0;
    for (std::size_t halving = 0;
         halving <= options.step_halvings; ++halving) {
      std::vector<Tensor> trial_nodes(current_nodes.size());
      for (std::size_t p = 0; p < trial_nodes.size(); ++p) {
        for (int c = 0; c < 6; ++c) {
          trial_nodes[p][c] =
              current_nodes[p][c] + t * cg.delta[p * 6 + c];
        }
      }
      if (!finite_tensor_vector(trial_nodes)) {
        t *= 0.5;
        continue;
      }
      TensorTexture trial_field = make_texture(trial_nodes);
      ObjectiveBreakdown trial_energy;
      Linearization trial_lin;
      try {
        trial_energy = evaluate_objective(
            scene, trial_field, observations, initial_nodes, neighbors,
            options);
        trial_lin = Linearization::Build(scene, trial_field, observations,
                                         options.steps_per_cell);
      } catch (...) {
        t *= 0.5;
        continue;
      }
      if (!std::isfinite(trial_energy.total)) {
        t *= 0.5;
        continue;
      }
      const double threshold =
          energy.total + options.armijo * t * directional;
      if (trial_energy.total <= threshold) {
        current_nodes = std::move(trial_nodes);
        field = std::move(trial_field);
        lin = std::move(trial_lin);
        energy = trial_energy;
        gradient = evaluate_gradient(lin, observations, current_nodes,
                                     initial_nodes, neighbors, options);
        gradient_inf = inf_norm(gradient);
        result.objective.push_back(energy.total);
        result.gradient_history.push_back(gradient_inf);
        accepted = true;
        break;
      }
      t *= 0.5;
    }

    if (!accepted) {
      result.converged = false;
      result.gradient_inf = gradient_inf;
      result.accepted_steps = result.objective.size() - 1;
      result.texture = make_texture(current_nodes);
      return result;
    }

    // A non-finite recomputed gradient is a failed solve: never report
    // convergence or publish NaNs; keep the last finite accepted field.
    const bool gradient_finite =
        std::all_of(gradient.begin(), gradient.end(),
                    [](double x) { return std::isfinite(x); });
    if (!gradient_finite) {
      result.converged = false;
      result.gradient_inf = std::numeric_limits<double>::infinity();
      result.accepted_steps = result.objective.size() - 1;
      result.texture = make_texture(current_nodes);
      return result;
    }

    // Convergence is declared only from the recomputed gradient.
    if (gradient_inf <= options.gradient_tolerance) {
      result.converged = true;
      result.gradient_inf = gradient_inf;
      result.accepted_steps = result.objective.size() - 1;
      result.texture = make_texture(current_nodes);
      return result;
    }
  }

  // Outer iteration budget exhausted without convergence.
  result.converged = false;
  result.gradient_inf = gradient_inf;
  result.accepted_steps = result.objective.size() - 1;
  result.texture = make_texture(current_nodes);
  return result;
}

} // namespace polar

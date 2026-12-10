// Numerically stable scaling forward-backward kernels for hmmlearn.
//
// The classical scaling recursion works in linear probability space and is
// fast (O(T * N^2) multiply-adds per pass), but it assumes that the frame
// emission probabilities stay in the representable range.  A few corrupted
// frames (spikes, constant drop-out frames, glitches that look like later
// states in a left-right model) can make the emission probabilities of every
// reachable state underflow to zero, or make the per-frame scaling factors
// overflow in the backward pass.  The naive implementation then either raises
// "forward pass failed with underflow" or produces inf/NaN lattices and
// NaN sufficient statistics.
//
// The kernels below keep the scaling structure and its speed, but:
//
//   * emissions are consumed in log space and each frame is shifted by its
//     own maximum log-emission before exponentiation, so every frame has a
//     shifted probability row whose maximum is exactly 1; the removed offset
//     is added back to the log-likelihood;
//   * the forward lattice is the usual sum-normalized filtering distribution
//     F_t(i) = P(q_t = i | O_0..O_t) (rows sum to 1);
//   * the backward lattice is a sum-normalized backward message
//     G_t(i) = beta_t(i) / sum_k beta_t(k), which stays in [0, 1] and can
//     never overflow;
//   * the state posteriors are row-normalized F_t * G_t and the transition
//     sufficient statistics are obtained by normalizing the bounded
//     per-frame joint matrix F_t(i) * A(i,j) * b_{t+1}(j) * G_{t+1}(j);
//     the per-frame normalization removes the arbitrary scaling of the
//     normalized messages, so the accumulated matrix is exactly
//     sum_t xi_t(i, j) -- the same statistic the log implementation computes;
//   * a log-sum-exp fallback is used for the rare frame where the shifted
//     probability row still vanishes (dynamic range beyond ~745 log units
//     inside the reachable support).
//
// This header has no pybind11/numpy dependency so the kernels can be tested
// (and benchmarked) with a plain C++ driver.
#ifndef HMMLEARN_HMM_KERNELS_HPP
#define HMMLEARN_HMM_KERNELS_HPP

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace hmmlearn_kernels {

using index_t = std::ptrdiff_t;

inline double logaddexp(double a, double b)
{
    const double neg_inf = -std::numeric_limits<double>::infinity();
    return a == neg_inf ? b
         : b == neg_inf ? a
         : std::max(a, b) + std::log1p(std::exp(-std::abs(b - a)));
}

inline double logsumexp(const double* v, index_t n)
{
    double max = v[0];
    for (index_t i = 1; i < n; ++i) {
        max = std::max(max, v[i]);
    }
    if (std::isinf(max) && max > 0) {
        return max;
    }
    if (max == -std::numeric_limits<double>::infinity()) {
        return max;
    }
    double acc = 0.;
    for (index_t i = 0; i < n; ++i) {
        acc += std::exp(v[i] - max);
    }
    return std::log(acc) + max;
}

// Stable forward pass in the scaling convention.
//
// startprob : (nc,) initial state probabilities (nonnegative, sums to 1)
// transmat  : (nc, nc) row-major transition probabilities (rows sum to 1)
// log_frameprob : (ns, nc) row-major log emission densities
// fwdlattice : (ns, nc) output, sum-normalized forward lattice F
// log_scales : (ns,) optional output, per-frame log row sums log S_t
//
// Returns the log-likelihood of the sequence, log P(O).
inline double robust_forward(
    const double* startprob,
    const double* transmat,
    const double* log_frameprob,
    index_t ns, index_t nc,
    double* fwdlattice,
    double* log_scales)
{
    const double neg_inf = -std::numeric_limits<double>::infinity();
    std::vector<double> w(nc);
    std::vector<double> g(nc);
    std::vector<double> z(nc);

    double log_prob = 0.;

    for (index_t t = 0; t < ns; ++t) {
        const double* log_row = log_frameprob + t * nc;
        double* fwd_row = fwdlattice + t * nc;

        // Predicted state distribution before the frame emission:
        // w_j = pi_j for t == 0, else sum_i F_{t-1}(i) A(i, j).
        // This is the only O(N^2) part and stays in linear probability
        // space; F is a normalized distribution so its entries are bounded.
        if (t == 0) {
            for (index_t j = 0; j < nc; ++j) {
                w[j] = startprob[j];
            }
        } else {
            const double* prev_row = fwdlattice + (t - 1) * nc;
            for (index_t j = 0; j < nc; ++j) {
                double acc = 0.;
                const double* col = transmat + j;
                for (index_t i = 0; i < nc; ++i) {
                    acc += prev_row[i] * col[i * nc];
                }
                w[j] = acc;
            }
        }

        // Stable row normalization.  Combine the predicted weight and the
        // raw log-emission in log space so that no emission probability can
        // underflow before it is multiplied by a tiny but possibly
        // consequential prediction weight (a glitch can make a negligible
        // state the dominant one on the next frame).  The max-shift
        // softmax is O(N) per frame; the expensive transition combination
        // above remains O(N^2) multiply-adds.
        double row_max = neg_inf;
        for (index_t j = 0; j < nc; ++j) {
            if (w[j] > 0. && std::isfinite(w[j])
                && std::isfinite(log_row[j])) {
                g[j] = std::log(w[j]) + log_row[j];
            } else if (w[j] > 0. && std::isfinite(w[j])
                       && log_row[j] == neg_inf) {
                g[j] = neg_inf;
            } else {
                g[j] = neg_inf;
            }
            row_max = std::max(row_max, g[j]);
        }

        if (row_max == neg_inf) {
            // Every term is exactly zero (e.g. a symbol no state can emit).
            // The log implementation reports -inf here; keep the lattice
            // finite and normalized instead of producing NaN.
            for (index_t j = 0; j < nc; ++j) {
                fwd_row[j] = 1. / nc;
            }
            if (log_scales != nullptr) {
                log_scales[t] = neg_inf;
            }
            log_prob = neg_inf;
            continue;
        }

        double z_sum = 0.;
        for (index_t j = 0; j < nc; ++j) {
            z[j] = (g[j] == neg_inf) ? 0. : std::exp(g[j] - row_max);
            z_sum += z[j];
        }
        double log_scale = row_max + std::log(z_sum);
        for (index_t j = 0; j < nc; ++j) {
            fwd_row[j] = z[j] / z_sum;
        }
        if (log_scales != nullptr) {
            log_scales[t] = log_scale;
        }
        log_prob += log_scale;
    }

    return log_prob;
}

// Stable normalized backward messages G.
//
// G[ns-1, i] = 1 (the raw terminal beta is 1 for every state; the common
// constant is immaterial because every earlier row is normalized).  For
// t = ns-2 .. 0 the raw message h_t(i) = sum_j A(i,j) b_{t+1}(j) G_{t+1}(j)
// is normalized to sum to 1 over i, yielding G_t(i) = beta_t(i) /
// sum_k beta_t(k).  Per-frame emission shifts cancel in this normalization.
inline void robust_backward(
    const double* transmat,
    const double* log_frameprob,
    index_t ns, index_t nc,
    double* bwdlattice)
{
    const double neg_inf = -std::numeric_limits<double>::infinity();
    std::vector<double> shifted(nc);
    std::vector<double> h(nc);
    std::vector<double> log_h(nc);
    std::vector<double> buf(nc);

    for (index_t j = 0; j < nc; ++j) {
        bwdlattice[(ns - 1) * nc + j] = 1.;
    }

    for (index_t t = ns - 2; t >= 0; --t) {
        const double* log_next = log_frameprob + (t + 1) * nc;
        const double* next_row = bwdlattice + (t + 1) * nc;
        double* cur_row = bwdlattice + t * nc;

        double frame_max = neg_inf;
        for (index_t j = 0; j < nc; ++j) {
            frame_max = std::max(frame_max, log_next[j]);
        }
        bool frame_finite = std::isfinite(frame_max);
        for (index_t j = 0; j < nc; ++j) {
            shifted[j] = (frame_finite && std::isfinite(log_next[j]))
                         ? std::exp(log_next[j] - frame_max) : 0.;
        }

        double h_sum = 0.;
        for (index_t i = 0; i < nc; ++i) {
            double acc = 0.;
            const double* row = transmat + i * nc;
            for (index_t j = 0; j < nc; ++j) {
                acc += row[j] * shifted[j] * next_row[j];
            }
            h[i] = acc;
            h_sum += acc;
        }

        double max_h = 0.;
        for (index_t i = 0; i < nc; ++i) {
            max_h = std::max(max_h, h[i]);
        }
        if (h_sum > 0. && std::isfinite(h_sum)
            && max_h > 0. && std::isfinite(max_h)) {
            double scaled_sum = 0.;
            for (index_t i = 0; i < nc; ++i) {
                cur_row[i] = h[i] / max_h;
                scaled_sum += cur_row[i];
            }
            double inv_scaled_sum = 1. / scaled_sum;  // in [1, nc]
            for (index_t i = 0; i < nc; ++i) {
                cur_row[i] *= inv_scaled_sum;
            }
        } else {
            // Log-space fallback for a vanishing shifted row.
            double row_max = neg_inf;
            for (index_t i = 0; i < nc; ++i) {
                for (index_t j = 0; j < nc; ++j) {
                    double log_a = (transmat[i * nc + j] > 0.)
                                   ? std::log(transmat[i * nc + j])
                                   : neg_inf;
                    double log_g = (next_row[j] > 0.)
                                   ? std::log(next_row[j]) : neg_inf;
                    buf[j] = log_a + log_next[j] + log_g;
                }
                log_h[i] = logsumexp(buf.data(), nc);
                row_max = std::max(row_max, log_h[i]);
            }
            if (row_max == neg_inf) {
                for (index_t i = 0; i < nc; ++i) {
                    cur_row[i] = 1. / nc;
                }
                continue;
            }
            double z_sum = 0.;
            for (index_t i = 0; i < nc; ++i) {
                h[i] = (log_h[i] == neg_inf)
                       ? 0. : std::exp(log_h[i] - row_max);
                z_sum += h[i];
            }
            for (index_t i = 0; i < nc; ++i) {
                cur_row[i] = h[i] / z_sum;
            }
        }
    }
}

// Accumulate the expected transition counts sum_{t=0}^{ns-2} xi_t(i, j).
//
// For each transition frame the bounded joint matrix
//   X(i, j) = F_t(i) A(i,j) p_{t+1}(j) G_{t+1}(j)
// is proportional to xi_t(i, j) with a factor that is constant across
// (i, j), so normalizing X by its total recovers xi_t exactly.  The
// normalized matrices are summed in linear space (the same accumulation
// order as the classical scaling xi kernel).
inline void robust_xi_sum(
    const double* fwdlattice,
    const double* transmat,
    const double* log_frameprob,
    const double* bwdlattice,
    index_t ns, index_t nc,
    double* xi_sum)
{
    const double neg_inf = -std::numeric_limits<double>::infinity();
    std::vector<double> shifted(nc);
    std::vector<double> x(nc * nc);
    std::vector<double> q(nc * nc);
    std::vector<double> z(nc * nc);

    std::fill(xi_sum, xi_sum + nc * nc, 0.);

    for (index_t t = 0; t < ns - 1; ++t) {
        const double* fwd_row = fwdlattice + t * nc;
        const double* log_next = log_frameprob + (t + 1) * nc;
        const double* bwd_next = bwdlattice + (t + 1) * nc;

        double frame_max = neg_inf;
        for (index_t j = 0; j < nc; ++j) {
            frame_max = std::max(frame_max, log_next[j]);
        }
        bool frame_finite = std::isfinite(frame_max);
        for (index_t j = 0; j < nc; ++j) {
            shifted[j] = (frame_finite && std::isfinite(log_next[j]))
                         ? std::exp(log_next[j] - frame_max) : 0.;
        }

        double total = 0.;
        for (index_t i = 0; i < nc; ++i) {
            const double* a_row = transmat + i * nc;
            for (index_t j = 0; j < nc; ++j) {
                double value = fwd_row[i] * a_row[j]
                               * shifted[j] * bwd_next[j];
                x[i * nc + j] = value;
                total += value;
            }
        }

        double max_x = 0.;
        for (index_t ij = 0; ij < nc * nc; ++ij) {
            max_x = std::max(max_x, x[ij]);
        }
        if (total > 0. && std::isfinite(total)
            && max_x > 0. && std::isfinite(max_x)) {
            double scaled_sum = 0.;
            for (index_t ij = 0; ij < nc * nc; ++ij) {
                x[ij] /= max_x;
                scaled_sum += x[ij];
            }
            double inv_scaled_sum = 1. / scaled_sum;  // in [1, nc^2]
            for (index_t ij = 0; ij < nc * nc; ++ij) {
                xi_sum[ij] += x[ij] * inv_scaled_sum;
            }
        } else {
            // Log-space fallback: build the unnormalized log joint and
            // normalize the whole (nc, nc) matrix with logsumexp.
            double q_max = neg_inf;
            for (index_t i = 0; i < nc; ++i) {
                for (index_t j = 0; j < nc; ++j) {
                    double log_a = (transmat[i * nc + j] > 0.)
                                   ? std::log(transmat[i * nc + j])
                                   : neg_inf;
                    double log_f = (fwd_row[i] > 0.)
                                   ? std::log(fwd_row[i]) : neg_inf;
                    double log_g = (bwd_next[j] > 0.)
                                   ? std::log(bwd_next[j]) : neg_inf;
                    q[i * nc + j] = log_f + log_a
                                    + log_next[j] + log_g;
                    q_max = std::max(q_max, q[i * nc + j]);
                }
            }
            if (q_max == neg_inf) {
                continue;
            }
            double z_sum = 0.;
            for (index_t ij = 0; ij < nc * nc; ++ij) {
                z[ij] = (q[ij] == neg_inf) ? 0.
                                          : std::exp(q[ij] - q_max);
                z_sum += z[ij];
            }
            for (index_t ij = 0; ij < nc * nc; ++ij) {
                xi_sum[ij] += z[ij] / z_sum;
            }
        }
    }
}

// Row-normalized posterior gamma_t(i) = F_t(i) G_t(i) / sum_k F_t(k) G_t(k).
// Rows that carry no mass (only possible for an impossible frame) are left
// as zero instead of producing NaN.
inline void robust_posteriors(
    const double* fwdlattice,
    const double* bwdlattice,
    index_t ns, index_t nc,
    double* posteriors)
{
    for (index_t t = 0; t < ns; ++t) {
        const double* f = fwdlattice + t * nc;
        const double* g = bwdlattice + t * nc;
        double* p = posteriors + t * nc;
        double row_sum = 0.;
        double max_p = 0.;
        for (index_t i = 0; i < nc; ++i) {
            p[i] = f[i] * g[i];
            row_sum += p[i];
            max_p = std::max(max_p, p[i]);
        }
        if (row_sum > 0. && std::isfinite(row_sum)
            && max_p > 0. && std::isfinite(max_p)) {
            // Max-scaled normalization to avoid 1/row_sum overflow.
            double scaled_sum = 0.;
            for (index_t i = 0; i < nc; ++i) {
                p[i] /= max_p;
                scaled_sum += p[i];
            }
            double inv_scaled_sum = 1. / scaled_sum;  // in [1, nc]
            for (index_t i = 0; i < nc; ++i) {
                p[i] *= inv_scaled_sum;
            }
        } else {
            for (index_t i = 0; i < nc; ++i) {
                p[i] = 0.;
            }
        }
    }
}

}  // namespace hmmlearn_kernels

#endif  // HMMLEARN_HMM_KERNELS_HPP

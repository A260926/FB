#pragma once

#include <tuple>
#include <cmath>
#include <limits>
#include <algorithm>
#include <numeric>
#include <cstddef>
#include <cstdint>

#if defined(_OPENMP) && !defined(CTC_DISABLE_OMP)
#include <omp.h>
#endif

#include "ctc_helper.h"


namespace ctc_cpu_detail {

// Log-probabilities below this floor are treated as -infinity inside the
// lattice.  The real sharp-output regime has per-event log-gaps of at most a
// few 1e5 (and the high-precision reference works at that scale); the floor
// sits many orders of magnitude beyond that so genuine cases are untouched
// while inputs like -1e30 (which make a required label impossible) propagate
// as true -inf and yield an infinite loss instead of the spurious fixed
// penalty -log(FLT_MIN) ~= 87.336 that the old float probability clamp
// produced.
template<typename Acc>
inline Acc log_floor_value() { return static_cast<Acc>(-1.0e12); }

// log(a + b) in log space.  When |a-b| is large the log1p(exp(-|a-b|))
// correction is negligible and the transcendental pair can be skipped.  In
// sharp late-training outputs almost every DP merge has hugely unequal
// predecessors, so this turns the hot loop into plain comparisons.  The
// cutoff is tighter for float where the correction would vanish in the
// arithmetic anyway.
template<typename Acc>
inline Acc log_add(Acc a, Acc b) {
    const Acc neg_inf = -std::numeric_limits<Acc>::infinity();
    if (a == neg_inf) return b;
    if (b == neg_inf) return a;
    Acc hi = a > b ? a : b;
    Acc d = a - b;
    if (d < 0) d = -d;
    // Skipping the correction below the cutoff is exact to far better than
    // the required 1e-4 loss tolerance (at the double cutoff the omitted term
    // is < 2e-8 per merge; for float it vanishes in the arithmetic).
    const Acc skip_cut = sizeof(Acc) >= sizeof(double) ? Acc(18.0) : Acc(20.0);
    if (d > skip_cut) return hi;
    return hi + std::log1p(std::exp(-d));
}

// Byte layout of one example's private workspace region.  Every offset is
// aligned to the natural alignment of the array it points at.
template<typename Acc>
struct RegionLayout {
    std::size_t logp_off;    // maxT * A Acc  (log-softmax table)
    std::size_t prob_off;    // maxT * A Acc  (softmax probabilities)
    std::size_t alpha_off;   // maxT * S Acc  (forward log-alphas)
    std::size_t beta0_off;   // S Acc         (backward column ping)
    std::size_t beta1_off;   // S Acc         (backward column pong)
    std::size_t out_off;     // A Acc         (per-symbol accumulation)
    std::size_t labels_off;  // S ints        (labels with blanks)
    std::size_t bytes;

    RegionLayout(int alphabet_size, int T, int S) {
        std::size_t off = 0;
        auto reserve = [&off](std::size_t nbytes, std::size_t align) -> std::size_t {
            off = (off + align - 1) & ~(align - 1);
            std::size_t start = off;
            off += nbytes;
            return start;
        };
        logp_off   = reserve(static_cast<std::size_t>(T) * alphabet_size * sizeof(Acc),
                             alignof(Acc));
        prob_off   = reserve(static_cast<std::size_t>(T) * alphabet_size * sizeof(Acc),
                             alignof(Acc));
        alpha_off  = reserve(static_cast<std::size_t>(T) * S * sizeof(Acc),
                             alignof(Acc));
        beta0_off  = reserve(static_cast<std::size_t>(S) * sizeof(Acc),
                             alignof(Acc));
        beta1_off  = reserve(static_cast<std::size_t>(S) * sizeof(Acc),
                             alignof(Acc));
        out_off    = reserve(static_cast<std::size_t>(alphabet_size) * sizeof(Acc),
                             alignof(Acc));
        labels_off = reserve(static_cast<std::size_t>(S) * sizeof(int),
                             alignof(int));
        off = (off + 7) & ~static_cast<std::size_t>(7);
        bytes = off;
    }
};

// Workspace required for the whole minibatch: one independent region per
// example, sized for the largest T/L in the batch.  Acc follows the public
// dtype (float for compute_ctc_loss, double for compute_ctc_loss_double).
template<typename Acc>
inline std::size_t workspace_bytes(int alphabet_size, int minibatch,
                                   const int* label_lengths,
                                   const int* input_lengths) {
    int maxL = 0;
    int maxT = 0;
    for (int mb = 0; mb < minibatch; ++mb) {
        maxL = std::max(maxL, label_lengths[mb]);
        maxT = std::max(maxT, input_lengths[mb]);
    }
    const int maxS = 2 * maxL + 1;
    return RegionLayout<Acc>(alphabet_size, maxT, maxS).bytes *
           static_cast<std::size_t>(minibatch);
}

// Runs the CTC forward/backward for one example.  ProbT is the public dtype
// (float/double) of the caller's arrays; Acc is the internal accumulation
// precision.  Both public entry points instantiate Acc=double so the float
// API matches a high-precision reference; the ProbT template only controls
// the storage dtype of activations/gradients/costs.
// `activations`/`gradients` use the public (t, n, p) layout with stride
// (minibatch * A, A, 1); `mb` selects this example.  When `need_grad` is
// false `gradients` may be null and only the loss is produced -- the exact
// same forward math is used for both calls.
template<typename ProbT, typename Acc = ProbT>
ctcStatus_t run_example(const ProbT* const activations,
                        ProbT* gradients,
                        ProbT& cost,
                        const int* const labels,
                        int L, int T, int mb, int minibatch,
                        int alphabet_size, int blank_label,
                        void* const region,
                        bool need_grad) {
    const int A = alphabet_size;
    const int S = 2 * L + 1; // expanded label sequence with blanks
    const Acc neg_inf = -std::numeric_limits<Acc>::infinity();
    const Acc log_floor = log_floor_value<Acc>();

    const RegionLayout<Acc> lay(A, T, S);
    char* const base = static_cast<char*>(region);
    Acc* const logp  = reinterpret_cast<Acc*>(base + lay.logp_off);
    Acc* const probs = reinterpret_cast<Acc*>(base + lay.prob_off);
    Acc* const alpha = reinterpret_cast<Acc*>(base + lay.alpha_off);
    Acc* const betaA = reinterpret_cast<Acc*>(base + lay.beta0_off);
    Acc* const betaB = reinterpret_cast<Acc*>(base + lay.beta1_off);
    Acc* const out   = reinterpret_cast<Acc*>(base + lay.out_off);
    int* const y     = reinterpret_cast<int*>(base + lay.labels_off);

    // Expanded target: blank, label[0], blank, label[1], ..., label[L-1], blank.
    for (int i = 0; i < L; ++i) {
        y[2 * i]     = blank_label;
        y[2 * i + 1] = labels[i];
    }
    y[S - 1] = blank_label;

    // ---- Stable log-softmax straight from the raw logits -------------------
    // The old pipeline rounded softmax probabilities to float and clamped
    // every underflowed value to FLT_MIN, so each event with a logit gap
    // beyond ~87 contributed the fixed penalty -log(FLT_MIN) ~= 87.336 and
    // the loss collapsed to an integer multiple of 87.3 for sharp outputs.
    // Here the normalization is done in log space and the true (large)
    // log-gaps survive.
    for (int t = 0; t < T; ++t) {
        const ProbT* const zt =
            activations + static_cast<std::size_t>(t * minibatch + mb) * A;

        Acc m = neg_inf;
        for (int a = 0; a < A; ++a)
            m = std::max(m, static_cast<Acc>(zt[a]));

        Acc denom = Acc(0);
        Acc* const p_t = probs + static_cast<std::size_t>(t) * A;
        if (need_grad) {
            for (int a = 0; a < A; ++a) {
                const Acc e = std::exp(static_cast<Acc>(zt[a]) - m);
                p_t[a] = e;
                denom += e;
            }
        } else {
            // Loss-only calls never need the softmax probabilities themselves.
            for (int a = 0; a < A; ++a)
                denom += std::exp(static_cast<Acc>(zt[a]) - m);
        }
        const Acc log_norm = m + std::log(denom);

        Acc* const lp_t = logp + static_cast<std::size_t>(t) * A;
        for (int a = 0; a < A; ++a) {
            const Acc v = static_cast<Acc>(zt[a]) - log_norm;
            lp_t[a] = (v < log_floor) ? neg_inf : v;
            if (need_grad) p_t[a] = p_t[a] / denom; // softmax probability
        }
    }

    // ---- Forward log-alphas ----------------------------------------------
    // alpha[t][s] is the log-sum of prefix probabilities ending in expanded
    // state s at time t, including the emission at t.  All S states are
    // visited; unreachable ones stay at -inf.
    Acc* const row0 = alpha;
    for (int s = 0; s < S; ++s) row0[s] = neg_inf;
    row0[0] = logp[y[0]]; // y[0] is the leading blank
    if (S > 1) row0[1] = logp[y[1]]; // y[1] is the first real label

    for (int t = 1; t < T; ++t) {
        const Acc* const prev = alpha + static_cast<std::size_t>(t - 1) * S;
        Acc* const cur = alpha + static_cast<std::size_t>(t) * S;
        const Acc* const lp_t = logp + static_cast<std::size_t>(t) * A;

        for (int s = 0; s < S; ++s) {
            Acc pred = prev[s]; // stay in the same state
            if (s > 0)
                pred = log_add(pred, prev[s - 1]); // advance one state

            // Advance two states (over the interleaved blank) only when the
            // two real labels around that blank differ (CTC repeat rule).
            if (s >= 2 && y[s] != blank_label && s != 1 &&
                y[s] != y[s - 2]) {
                pred = log_add(pred, prev[s - 2]);
            }

            cur[s] = pred + lp_t[y[s]];
        }
    }

    // The sequence may terminate in the last real-label state or the final
    // trailing-blank state.  S == 1 only happens for an empty transcript,
    // where the single state is the blank.
    const Acc log_partition = (S == 1)
        ? alpha[static_cast<std::size_t>(T - 1) * S]
        : log_add(alpha[static_cast<std::size_t>(T - 1) * S + (S - 2)],
                  alpha[static_cast<std::size_t>(T - 1) * S + (S - 1)]);

    if (!std::isfinite(log_partition)) {
        // No alignment has non-negligible probability (e.g. a required label
        // with -1e30 logits on every frame).  Report an infinite cost and
        // return the softmax probabilities as gradients -- never NaN.
        cost = static_cast<ProbT>(std::numeric_limits<Acc>::infinity());
        if (need_grad && gradients != nullptr) {
            for (int t = 0; t < T; ++t) {
                const Acc* const p_t = probs + static_cast<std::size_t>(t) * A;
                ProbT* const g =
                    gradients + static_cast<std::size_t>(t * minibatch + mb) * A;
                for (int a = 0; a < A; ++a)
                    g[a] = static_cast<ProbT>(p_t[a]);
            }
        }
        return CTC_STATUS_SUCCESS;
    }

    cost = static_cast<ProbT>(-log_partition);

    if (!need_grad || gradients == nullptr)
        return CTC_STATUS_SUCCESS;

    // ---- Backward log-betas and gradients --------------------------------
    // beta[t][s] is the folded suffix log-probability: it includes the
    // emission of state s at time t (mirroring alpha).  The double counting
    // of the t emission in alpha+beta is removed once per symbol through
    // the "- log p_t(a)" term in the gradient formula below.
    Acc* beta_next = betaA;
    Acc* beta_cur = betaB;
    for (int s = 0; s < S; ++s) beta_next[s] = neg_inf;
    if (S == 1) {
        beta_next[0] = logp[static_cast<std::size_t>(T - 1) * A + y[0]];
    } else {
        beta_next[S - 2] = logp[static_cast<std::size_t>(T - 1) * A + y[S - 2]];
        beta_next[S - 1] = logp[static_cast<std::size_t>(T - 1) * A + y[S - 1]];
    }

    auto accumulate_gradients = [&](int t, const Acc* beta) {
        for (int a = 0; a < A; ++a) out[a] = neg_inf;

        const Acc* const alpha_row =
            alpha + static_cast<std::size_t>(t) * S;
        for (int s = 0; s < S; ++s) {
            const Acc joint_raw = alpha_row[s] + beta[s];
            out[y[s]] = log_add(out[y[s]], joint_raw);
        }

        const Acc* const lp_t = logp + static_cast<std::size_t>(t) * A;
        const Acc* const p_t = probs + static_cast<std::size_t>(t) * A;
        ProbT* const grad_row =
            gradients + static_cast<std::size_t>(t * minibatch + mb) * A;

        for (int a = 0; a < A; ++a) {
            const Acc p = p_t[a]; // softmax probability
            Acc g;
            if (out[a] == neg_inf) {
                // Symbol a never occurs in the target lattice at this frame.
                g = p;
            } else {
                // Posterior emission probability of symbol a at frame t:
                //   exp(out[a] - log p_t(a) - log Z)
                Acc log_posterior = out[a] - lp_t[a] - log_partition;
                if (log_posterior > Acc(0)) log_posterior = Acc(0); // rounding guard
                Acc posterior = std::exp(log_posterior);
                if (posterior > Acc(1)) posterior = Acc(1);
                // d(-log Z)/d logit(t,a) = softmax(t,a) - P(emit a at t).
                g = p - posterior;
            }
            grad_row[a] = static_cast<ProbT>(g);
        }
    };

    accumulate_gradients(T - 1, beta_next);

    for (int t = T - 2; t >= 0; --t) {
        const Acc* const lp_t = logp + static_cast<std::size_t>(t) * A;

        for (int s = 0; s < S; ++s) {
            Acc successor = beta_next[s]; // stay
            if (s + 1 < S)
                successor = log_add(successor, beta_next[s + 1]); // advance
            if (s + 2 < S && y[s] != blank_label && y[s] != y[s + 2])
                successor = log_add(successor, beta_next[s + 2]); // skip blank

            beta_cur[s] = successor + lp_t[y[s]];
        }

        std::swap(beta_next, beta_cur);
        accumulate_gradients(t, beta_next);
    }

    return CTC_STATUS_SUCCESS;
}

} // namespace ctc_cpu_detail


template<typename ProbT>
class CpuCTC {
public:
    // Noncopyable
    CpuCTC(int alphabet_size, int minibatch, void* workspace, int num_threads,
           int blank_label) :
            alphabet_size_(alphabet_size), minibatch_(minibatch),
            num_threads_(num_threads), blank_label_(blank_label),
            workspace_(workspace) {
#if defined(_OPENMP) && !defined(CTC_DISABLE_OMP)
        if (num_threads > 0) {
            omp_set_num_threads(num_threads);
        } else {
            num_threads_ = omp_get_max_threads();
        }
#endif
    };

    CpuCTC(const CpuCTC&) = delete;
    CpuCTC& operator=(const CpuCTC&) = delete;

    ctcStatus_t cost_and_grad(const ProbT* const activations,
                              ProbT *grads,
                              ProbT* costs,
                              const int* const flat_labels,
                              const int* const label_lengths,
                              const int* const input_lengths);

    ctcStatus_t score_forward(const ProbT* const activations,
                              ProbT* costs,
                              const int* const flat_labels,
                              const int* const label_lengths,
                              const int* const input_lengths);

private:
    int alphabet_size_; // Number of characters plus blank
    int minibatch_;
    int num_threads_;
    int blank_label_;
    void* workspace_;
};


template<typename ProbT>
ctcStatus_t
CpuCTC<ProbT>::cost_and_grad(const ProbT* const activations,
                             ProbT *grads,
                             ProbT *costs,
                             const int* const flat_labels,
                             const int* const label_lengths,
                             const int* const input_lengths) {
    if (activations == nullptr ||
        grads == nullptr ||
        costs == nullptr ||
        flat_labels == nullptr ||
        label_lengths == nullptr ||
        input_lengths == nullptr ||
        workspace_ == nullptr ||
        alphabet_size_ <= 0 ||
        minibatch_ <= 0)
        return CTC_STATUS_INVALID_VALUE;

    int maxT = 0;
    int maxL = 0;
    for (int mb = 0; mb < minibatch_; ++mb) {
        maxT = std::max(maxT, input_lengths[mb]);
        maxL = std::max(maxL, label_lengths[mb]);
    }
    // Every kernel instantiation accumulates in double, so stride regions by
    // the double layout (the float API writes float caller arrays only).
    const std::size_t region_bytes =
        ctc_cpu_detail::RegionLayout<double>(alphabet_size_, maxT, 2 * maxL + 1).bytes;

#if defined(_OPENMP) && !defined(CTC_DISABLE_OMP)
#pragma omp parallel for
#endif
    for (int mb = 0; mb < minibatch_; ++mb) {
        const int T = input_lengths[mb]; // Length of utterance (time)
        const int L = label_lengths[mb]; // Number of labels in transcription

        const int label_offset =
            std::accumulate(label_lengths, label_lengths + mb, 0);

        void* const region =
            static_cast<char*>(workspace_) +
            static_cast<std::size_t>(mb) * region_bytes;

        // The public float API still accumulates the lattice in double: the
        // acceptance bar is a 1e-4 relative loss against a high-precision
        // reference even for small/ordinary losses, and the log-space fast
        // path keeps the double kernel well inside the CPU budget.  The
        // double API naturally uses double as well.
        ctc_cpu_detail::run_example<ProbT, double>(
            activations, grads, costs[mb],
            flat_labels + label_offset, L, T, mb, minibatch_,
            alphabet_size_, blank_label_, region, /*need_grad=*/true);
    }

    return CTC_STATUS_SUCCESS;
}

template<typename ProbT>
ctcStatus_t CpuCTC<ProbT>::score_forward(const ProbT* const activations,
                                         ProbT* costs,
                                         const int* const flat_labels,
                                         const int* const label_lengths,
                                         const int* const input_lengths) {
    if (activations == nullptr ||
        costs == nullptr ||
        flat_labels == nullptr ||
        label_lengths == nullptr ||
        input_lengths == nullptr ||
        workspace_ == nullptr ||
        alphabet_size_ <= 0 ||
        minibatch_ <= 0)
        return CTC_STATUS_INVALID_VALUE;

    int maxT = 0;
    int maxL = 0;
    for (int mb = 0; mb < minibatch_; ++mb) {
        maxT = std::max(maxT, input_lengths[mb]);
        maxL = std::max(maxL, label_lengths[mb]);
    }
    // Regions are stride-sized for the double layout (see cost_and_grad).
    const std::size_t region_bytes =
        ctc_cpu_detail::RegionLayout<double>(alphabet_size_, maxT, 2 * maxL + 1).bytes;
#if defined(_OPENMP) && !defined(CTC_DISABLE_OMP)
#pragma omp parallel for
#endif
    for (int mb = 0; mb < minibatch_; ++mb) {
        const int T = input_lengths[mb];
        const int L = label_lengths[mb];

        const int label_offset =
            std::accumulate(label_lengths, label_lengths + mb, 0);

        void* const region =
            static_cast<char*>(workspace_) +
            static_cast<std::size_t>(mb) * region_bytes;

        ctc_cpu_detail::run_example<ProbT, double>(
            activations, /*gradients=*/nullptr, costs[mb],
            flat_labels + label_offset, L, T, mb, minibatch_,
            alphabet_size_, blank_label_, region, /*need_grad=*/false);
    }

    return CTC_STATUS_SUCCESS;
}

#pragma once

#include <tuple>
#include <cmath>
#include <limits>
#include <algorithm>
#include <numeric>
#include <vector>

#if !defined(CTC_DISABLE_OMP) && !defined(APPLE)
#include <omp.h>
#endif

#include "ctc_helper.h"

namespace ctc_helper {

// log(exp(x) + exp(y)) is evaluated as max(x, y) + log1p(exp(-|x - y|)).
// The transcendental is replaced by a lookup table: log1p(exp(-a)) is smooth
// and sampled on [0, 16) at 1/1024.  Interpolating in double and rounding
// once gives a maximum error of ~5e-7 in the float result, below the float
// rounding of the values it is added to.
static const int log_plus_table_size = 16384;
static const float log_plus_cutoff = 16.0f;
static const double log_plus_table_step = 1.0 / 1024.0;

inline const float* log_plus_table() {
    static const std::vector<float> table = []() {
        std::vector<float> values(log_plus_table_size + 1);
        for (int i = 0; i <= log_plus_table_size; ++i) {
            values[i] = static_cast<float>(std::log1p(
                std::exp(-static_cast<double>(i) * log_plus_table_step)));
        }
        return values;
    }();
    return table.data();
}

inline float log_plus_fast(const float* table, float x, float y) {
    // -infinity needs no explicit special case: -inf - -inf produces NaN, and
    // the non-finite branch below then returns max(x, y) (which is -infinity
    // if both are), exactly like the branchy definition.
    float d = x - y;
    float a = std::fabs(d);
    if (!(a < log_plus_cutoff)) return x < y ? y : x; // also handles NaN
    double scaled = static_cast<double>(a) / log_plus_table_step;
    int i = static_cast<int>(scaled);
    double frac = scaled - static_cast<double>(i);
    double correction = static_cast<double>(table[i]) +
                        frac * (static_cast<double>(table[i + 1]) -
                                static_cast<double>(table[i]));
    return static_cast<float>(static_cast<double>(x < y ? y : x) + correction);
}

inline double log_plus_reference(double x, double y) {
    if (x == -INFINITY) return y;
    if (y == -INFINITY) return x;
    return std::log1p(std::exp(-std::fabs(x - y))) + (x < y ? y : x);
}

// Precision-dispatching log-sum-exp.  Float uses the lookup table above; the
// double instantiation stays exact.
template<typename ProbT> struct log_plus_op;

template<> struct log_plus_op<float> {
    const float* table;
    log_plus_op() : table(log_plus_table()) {}
    inline float operator()(float x, float y) const {
        return log_plus_fast(table, x, y);
    }
};

template<> struct log_plus_op<double> {
    inline double operator()(double x, double y) const {
        return log_plus_reference(x, y);
    }
};

}

template<typename ProbT>
class CpuCTC {
public:
    // Noncopyable
    CpuCTC(int alphabet_size, int minibatch, void* workspace, int num_threads,
           int blank_label) :
            alphabet_size_(alphabet_size), minibatch_(minibatch),
            num_threads_(num_threads), workspace_(workspace),
            blank_label_(blank_label),
            log_plus_() {
#if defined(CTC_DISABLE_OMP) || defined(APPLE)
#else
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

    class CpuCTC_metadata {

    private:
        int setup_labels(const int* const labels, int blank_label, int L, int S);

    public:
        CpuCTC_metadata(int L, int S, int T, int mb, int alphabet_size,
                        void* workspace, size_t bytes_used, int blank_label,
                        const int* const labels);

        ProbT* alphas;
        ProbT* betas;
        int* labels_w_blanks;
        int* e_inc;
        int* s_inc;
        ProbT* output;
        int repeats;
    };

    int alphabet_size_; // Number of characters plus blank
    int minibatch_;
    int num_threads_;
    int blank_label_;
    void* workspace_;
    ctc_helper::log_plus_op<ProbT> log_plus_;

    // Computes log-probabilities (activation - log_sum_exp(activation)) for
    // every frame.  Nothing is exponentiated into the probability domain, so
    // arbitrarily sharp activations keep full accuracy.
    void softmax_log(const ProbT* const activations, ProbT* log_probs,
                     const int* const input_lengths);

    std::tuple<ProbT, bool>
            cost_and_grad_kernel(ProbT *grad, const ProbT* const log_probs,
                                 const int* const labels, int T, int L,
                                 int mb, size_t bytes_used);

    ProbT compute_alphas(const ProbT* log_probs, int repeats, int S, int T,
                         const int* const e_inc,
                         const int* const s_inc,
                         const int* const labels,
                         ProbT* alphas);

    ProbT compute_betas_and_grad(ProbT* grad, const ProbT* const log_probs,
                                 ProbT log_partition, int repeats,
                                 int S, int T, const int* const e_inc,
                                 const int* const s_inc,
                                 const int* const labels,
                                 ProbT* alphas,
                                 ProbT* betas,
                                 ProbT* output);
};

template<typename ProbT>
CpuCTC<ProbT>::CpuCTC_metadata::CpuCTC_metadata(int L, int S, int T, int mb,
                                                int alphabet_size,
                                                void* workspace, size_t bytes_used,
                                                int blank_label,
                                                const int* const labels) {

    alphas = reinterpret_cast<ProbT *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(ProbT) * S * T;
    std::fill(alphas, alphas + S * T, ctc_helper::neg_inf<ProbT>());
    betas = reinterpret_cast<ProbT *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(ProbT) * S;
    std::fill(betas, betas + S, ctc_helper::neg_inf<ProbT>());
    labels_w_blanks = reinterpret_cast<int *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(int) * S;
    e_inc = reinterpret_cast<int *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(int) * S;
    s_inc = reinterpret_cast<int *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(int) * S;
    output = reinterpret_cast<ProbT *>(static_cast<char *>(workspace) + bytes_used);
    bytes_used += sizeof(ProbT) * alphabet_size;

    repeats = setup_labels(labels, blank_label, L, S);
}

template<typename ProbT>
int CpuCTC<ProbT>::CpuCTC_metadata::setup_labels(const int* const labels,
                                                 int blank_label, int L, int S) {
    int e_counter = 0;
    int s_counter = 0;

    s_inc[s_counter++] = 1;

    int repeats = 0;

    for (int i = 1; i < L; ++i) {
        if (labels[i-1] == labels[i]) {
            s_inc[s_counter++] = 1;
            s_inc[s_counter++] = 1;
            e_inc[e_counter++] = 1;
            e_inc[e_counter++] = 1;
            ++repeats;
        }
        else {
            s_inc[s_counter++] = 2;
            e_inc[e_counter++] = 2;
        }
    }
    e_inc[e_counter++] = 1;

    for (int i = 0; i < L; ++i) {
        labels_w_blanks[2 * i] = blank_label;
        labels_w_blanks[2 * i + 1] = labels[i];
    }
    labels_w_blanks[S - 1] = blank_label;

    return repeats;
}

template<typename ProbT>
void
CpuCTC<ProbT>::softmax_log(const ProbT* const activations, ProbT* log_probs,
                           const int* const input_lengths) {
    const int stride = alphabet_size_ * minibatch_;
    const int alphabet_size = alphabet_size_;

#pragma omp parallel for
    for (int mb = 0; mb < minibatch_; ++mb) {
        const ProbT* act_mb = activations + mb * alphabet_size;
        ProbT* logp_mb = log_probs + mb * alphabet_size;
        for(int c = 0; c < input_lengths[mb]; ++c) {
            const ProbT* act = act_mb + c * stride;
            ProbT* logp = logp_mb + c * stride;

            // First pass: the maximum over the alphabet is also used to
            // normalise; the shifted exponentials are kept for the sum.
            ProbT max_activation = -std::numeric_limits<ProbT>::infinity();
            for(int r = 0; r < alphabet_size; ++r)
                max_activation = std::max(max_activation, act[r]);

            if (!(max_activation > -std::numeric_limits<ProbT>::infinity())) {
                // all activations are -inf (or NaN): every symbol has zero
                // probability, i.e. an infinite negative log-probability.
                for(int r = 0; r < alphabet_size; ++r)
                    logp[r] = ctc_helper::neg_inf<ProbT>();
                continue;
            }

            ProbT denom = ProbT(0.);
            for(int r = 0; r < alphabet_size; ++r) {
                logp[r] = static_cast<ProbT>(act[r] - max_activation);
                denom += static_cast<ProbT>(std::exp(logp[r]));
            }

            ProbT log_z = static_cast<ProbT>(max_activation + std::log(denom));
            for(int r = 0; r < alphabet_size; ++r) {
                // Keep the result in log space.  Converting a zero probability
                // back to a log probability (via log(FLT_MIN) or similar) adds
                // spurious mass to unreachable states and destroys the loss and
                // gradient for sharp activations.  Only the conventional
                // "impossible" sentinel (-1e30, used e.g. by a hard mask) is
                // mapped to -infinity.
                if (static_cast<double>(act[r]) <= ctc_helper::impossible_logit)
                    logp[r] = ctc_helper::neg_inf<ProbT>();
                else
                    logp[r] = static_cast<ProbT>(act[r] - log_z);
            }
        }
    }
}

template<typename ProbT>
std::tuple<ProbT, bool>
CpuCTC<ProbT>::cost_and_grad_kernel(ProbT *grad, const ProbT* const log_probs,
                                    const int* const labels,
                                    int T, int L, int mb, size_t bytes_used) {

    const int S = 2*L + 1; // Number of labels with blanks

    CpuCTC_metadata ctcm(L, S, T, mb, alphabet_size_, workspace_, bytes_used, blank_label_, labels);

    bool over_threshold = false;

    if (L + ctcm.repeats > T) {
        return std::make_tuple(ProbT(0), over_threshold); // TODO, not right to return 0
    }

    ProbT llForward = compute_alphas(log_probs, ctcm.repeats, S, T, ctcm.e_inc,
                                     ctcm.s_inc, ctcm.labels_w_blanks,
                                     ctcm.alphas);

    ProbT llBackward = compute_betas_and_grad(grad, log_probs, llForward, ctcm.repeats,
                                              S, T, ctcm.e_inc, ctcm.s_inc,
                                              ctcm.labels_w_blanks,
                                              ctcm.alphas,
                                              ctcm.betas,
                                              ctcm.output);

    ProbT diff = std::abs(llForward - llBackward);
    if (diff > ctc_helper::threshold) {
        over_threshold = true;
    }

    return std::make_tuple(-llForward, over_threshold);
}

// Computes forward probabilities in log space.
template<typename ProbT>
ProbT CpuCTC<ProbT>::compute_alphas(const ProbT* log_probs, int repeats, int S, int T,
                                    const int* const e_inc,
                                    const int* const s_inc,
                                    const int* const labels,
                                    ProbT* alphas) {
    int start =  (((S /2) + repeats - T) < 0) ? 0 : 1,
            end = S > 1 ? 2 : 1;
    const int stride = alphabet_size_ * minibatch_;

    for (int i = start; i < end; ++i) {
        alphas[i] = log_probs[labels[i]];
    }

    for(int t = 1; t < T; ++t) {
        int remain = (S / 2) + repeats - (T - t);
        if(remain >= 0)
            start += s_inc[remain];
        if(t <= (S / 2) + repeats)
            end += e_inc[t - 1];
        int startloop = start;
        int idx1 = t * S, idx2 = (t - 1) * S;
        const ProbT* logp = log_probs + t * stride;

        if (start == 0) {
            alphas[idx1] = alphas[idx2] + logp[blank_label_];
            startloop += 1;
        }

        for(int i = startloop; i < end; ++i) {
            ProbT prev_sum = log_plus_(alphas[i + idx2], alphas[(i-1) + idx2]);

            // Skip two if not on blank and not on repeat.
            if (labels[i] != blank_label_ && i != 1 && labels[i] != labels[i-2])
                prev_sum = log_plus_(prev_sum, alphas[(i-2) + idx2]);

            alphas[i + idx1] = prev_sum + logp[labels[i]];
        }
    }

    ProbT loglike = ctc_helper::neg_inf<ProbT>();
    for(int i = start; i < end; ++i) {
        loglike = log_plus_(loglike, alphas[i + (T - 1) * S]);
    }

    return loglike;
}

// Starting from T, we sweep backward over the alpha array computing one column
// of betas as we go.  At each position we can update product alpha * beta and then
// sum into the gradient associated with each label.
// NOTE computes gradient w.r.t UNNORMALIZED final layer activations.
template<typename ProbT>
ProbT CpuCTC<ProbT>::compute_betas_and_grad(ProbT* grad, const ProbT* const log_probs,
                                            ProbT log_partition, int repeats,
                                            int S, int T, const int* const e_inc,
                                            const int* const s_inc,
                                            const int* const labels,
                                            ProbT* alphas,
                                            ProbT* betas,
                                            ProbT* output) {
    int start = S > 1 ? (S - 2) : 0,
            end = (T > (S / 2) + repeats) ? S : S-1;
    const int stride = alphabet_size_ * minibatch_;
    const ProbT neg_inf = ctc_helper::neg_inf<ProbT>();

    std::fill(output, output + alphabet_size_, neg_inf);

    //set the starting values in the beta column at the very right edge
    const ProbT* logp_end = log_probs + (T - 1) * stride;
    for (int i = start; i < end; ++i) {
        betas[i] = logp_end[labels[i]];

        //compute alpha * beta in log space at this position in (S, T) space
        alphas[i + (T - 1) * S] += betas[i];

        //update the gradient associated with this label
        //essentially performing a reduce-by-key in a sequential manner
        output[labels[i]] =
                log_plus_(alphas[i + (T - 1) * S], output[labels[i]]);
    }

    //update the gradient wrt to each unique label
    for (int i = 0; i < alphabet_size_; ++i) {
        int idx3 = (T - 1) * stride + i;

        if (output[i] == neg_inf || logp_end[i] == neg_inf ||
            log_partition == neg_inf) {
            grad[idx3] = std::exp(logp_end[i]);
        } else {
            ProbT exponent = output[i] - logp_end[i] - log_partition;
            if (exponent > ProbT(0)) exponent = ProbT(0);
            grad[idx3] = std::exp(logp_end[i]) - std::exp(exponent);
        }
    }

    //loop from the second to last column all the way to the left
    for(int t = T - 2; t >= 0; --t) {
        int remain = (S / 2) + repeats - (T - t);
        if(remain >= -1)
            start -= s_inc[remain + 1];
        if(t < (S / 2) + repeats)
            end -= e_inc[t];

        int endloop = end == S ? end - 1 : end;
        int idx1 = t * S, idx3 = t * stride;
        const ProbT* logp = log_probs + idx3;

        std::fill(output, output + alphabet_size_, neg_inf);

        for(int i = start; i < endloop; ++i) {
            ProbT next_sum = log_plus_(betas[i], betas[(i+1)]);
            // Skip two if not on blank and not on repeat.
            if (labels[i] != blank_label_ && i != (S-2) && labels[i] != labels[i+2]){
                next_sum = log_plus_(next_sum, betas[(i+2)]);
            }
            betas[i] = next_sum + logp[labels[i]];

            //compute alpha * beta in log space
            alphas[i + idx1] += betas[i];

            //update the gradient associated with this label
            output[labels[i]] =
                    log_plus_(alphas[i + idx1], output[labels[i]]);
        }

        if (end == S) {
            betas[(S-1)] = betas[(S-1)] + logp[blank_label_];
            alphas[(S-1) + idx1] += betas[(S-1)];

            output[labels[S-1]] =
                    log_plus_(alphas[S-1 + idx1], output[labels[S-1]]);
        }

        //go over the unique labels and compute the final grad
        // wrt to each one at this time step
        for (int i = 0; i < alphabet_size_; ++i) {
            const ProbT lp = logp[i];

            if (output[i] == neg_inf || lp == neg_inf ||
                log_partition == neg_inf) {
                grad[idx3 + i] = std::exp(lp);
            } else {
                ProbT exponent = output[i] - lp - log_partition;
                if (exponent > ProbT(0)) exponent = ProbT(0);
                grad[idx3 + i] = std::exp(lp) - std::exp(exponent);
            }
        }
    }

    ProbT loglike = ctc_helper::neg_inf<ProbT>();
    for(int i = start; i < end; ++i) {
        loglike = log_plus_(loglike, betas[i]);
    }

    return loglike;
}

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
        input_lengths == nullptr
        )
        return CTC_STATUS_INVALID_VALUE;

    ProbT* log_probs = static_cast<ProbT *>(workspace_);

    int maxT = *std::max_element(input_lengths, input_lengths + minibatch_);

    size_t bytes_used = sizeof(ProbT) * minibatch_ * alphabet_size_ * maxT;

    //per minibatch memory
    size_t per_minibatch_bytes = 0;

    int maxL = *std::max_element(label_lengths, label_lengths + minibatch_);;
    int maxS = 2 * maxL + 1;

    //output
    per_minibatch_bytes += sizeof(ProbT) * alphabet_size_;

    //alphas
    per_minibatch_bytes += sizeof(ProbT) * maxS * maxT;

    //betas
    per_minibatch_bytes += sizeof(ProbT) * maxS;

    //labels w/blanks, e_inc, s_inc
    per_minibatch_bytes += 3 * sizeof(int) * maxS;

    softmax_log(activations, log_probs, input_lengths);

#pragma omp parallel for
    for (int mb = 0; mb < minibatch_; ++mb) {
        const int T = input_lengths[mb]; // Length of utterance (time)
        const int L = label_lengths[mb]; // Number of labels in transcription

        bool mb_status;

        std::tie(costs[mb], mb_status) =
                cost_and_grad_kernel(grads + mb * alphabet_size_,
                                     log_probs + mb * alphabet_size_,
                                     flat_labels + std::accumulate(label_lengths, label_lengths + mb, 0),
                                     T, L, mb,
                                     bytes_used + mb * per_minibatch_bytes);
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
        input_lengths == nullptr
        )
        return CTC_STATUS_INVALID_VALUE;

    ProbT* log_probs = static_cast<ProbT *>(workspace_);

    int maxT = *std::max_element(input_lengths, input_lengths + minibatch_);

    size_t bytes_used = sizeof(ProbT) * minibatch_ * alphabet_size_ * maxT;

    //per minibatch memory
    size_t per_minibatch_bytes = 0;

    int maxL = *std::max_element(label_lengths, label_lengths + minibatch_);
    int maxS = 2 * maxL + 1;

    //output
    per_minibatch_bytes += sizeof(ProbT) * alphabet_size_;

    //alphas
    per_minibatch_bytes += sizeof(ProbT) * maxS * maxT;

    //betas
    per_minibatch_bytes += sizeof(ProbT) * maxS;

    //labels w/blanks, e_inc, s_inc
    per_minibatch_bytes += 3 * sizeof(int) * maxS;

    softmax_log(activations, log_probs, input_lengths);

#pragma omp parallel for
    for (int mb = 0; mb < minibatch_; ++mb) {
        const int T = input_lengths[mb]; // Length of utterance (time)
        const int L = label_lengths[mb]; // Number of labels in transcription
        const int S = 2*L + 1; // Number of labels with blanks

        CpuCTC_metadata ctcm(L, S, T, mb, alphabet_size_, workspace_,
                             bytes_used + mb * per_minibatch_bytes, blank_label_,
                             flat_labels + std::accumulate(label_lengths, label_lengths + mb, 0));


        if (L + ctcm.repeats > T)
            costs[mb] = ProbT(0);
        else {
            costs[mb] = -compute_alphas(log_probs + mb * alphabet_size_, ctcm.repeats, S, T,
                                        ctcm.e_inc, ctcm.s_inc, ctcm.labels_w_blanks,
                                        ctcm.alphas);
        }

    }

    return CTC_STATUS_SUCCESS;
}

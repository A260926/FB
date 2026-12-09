#ifndef PYEMD_EMD_FAST_HPP
#define PYEMD_EMD_FAST_HPP

// Fast path for pyemd's EMD scoring.
//
// The original implementation (emd_hat_impl.hpp + min_cost_flow.hpp) is a
// faithful, general EMD-HAT solver built on std::vector<std::list<...>>
// adjacency and a list-based successive-shortest-path min-cost flow. For the
// retrieval workloads the histograms are either sparse (a few dozen populated
// bins out of a large grid) or dense but small (8x8..11x11 grids), and the
// per-call cost is dominated by:
//   * converting the full N x N distance matrix through the Cython/vector
//     boundary (Python-level element conversion),
//   * scaling and copying full N x N matrices even when almost all bins have
//     zero mass,
//   * the cache-unfriendly std::list graph and the per-augmentation work in
//     min_cost_flow.hpp.
//
// This header keeps the exact EMD-HAT formulation and the exact
// double -> int64 quantization of the original double specialization, but:
//   * consumes the NumPy arrays directly through raw pointers (no conversion),
//   * compresses the problem to the bins that carry mass in either histogram
//     (plus the bin pair attaining the global max distance, so the scaling
//     normalization and the max-cost threshold are identical to the full
//     problem),
//   * builds flat adjacency and solves the same integer min-cost flow with an
//     early-stopped array Dijkstra and the same Johnson-style reduced-cost
//     update as the original solver.
//
// Distance values are the same optimal value of the quantized EMD-HAT problem
// and the same de-normalization arithmetic as the original path; flow matrices
// use the same orientation and the same transform_flow_to_regular()
// post-processing. Degenerate / out-of-contract inputs are delegated to the
// untouched original implementation.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>

#include "emd_hat.hpp"
#include "flow_utils.hpp"

namespace pyemd_fast {

using ll = long long;
using node_t = int;

static constexpr double MULT_FACTOR = 1000000.0;

struct Arc {
    node_t to;
    ll cost;
};

// Flat residual min-cost flow for the EMD-HAT integer network.
//
// `bal[u]` is the node balance (>0 supply, <0 demand). `adj[u]` holds the
// directed arcs of the reduced EMD-HAT graph; the original transportation arcs
// are uncapacitated (only residual reverse arcs carry capacity equal to the
// flow sent). Returns the minimum total cost. When `arc_flow` is non-null it
// is sized like `adj` and receives the net flow on every original arc.
//
// The shortest-path / reduced-cost update mirrors min_cost_flow.hpp: Dijkstra
// stops as soon as a demand node is finalized, and the node potentials are
// advanced by the finalized shortest distances shifted by the target distance
// (equivalent to the original per-edge reduced-cost update).
inline ll solve_min_cost_flow(std::vector<ll> bal,
                             const std::vector<std::vector<Arc> >& adj,
                             std::vector<std::vector<ll> >* arc_flow) {
    const node_t V = static_cast<node_t>(bal.size());
    const ll INF_CAP = (1LL << 60);
    const ll INF_DIST = std::numeric_limits<ll>::max() / 4;

    struct REdge {
        node_t to;
        int rev;
        ll cap;
        ll cost;
        node_t orig_u;
        int orig_idx;
        bool is_reverse;
    };

    std::vector<std::vector<REdge> > g(V);
    if (arc_flow != nullptr) {
        arc_flow->assign(V, std::vector<ll>());
        for (node_t u = 0; u < V; ++u) {
            (*arc_flow)[u].assign(adj[u].size(), 0);
            g[u].reserve(adj[u].size() * 2 + 1);
        }
    } else {
        for (node_t u = 0; u < V; ++u) g[u].reserve(adj[u].size() * 2 + 1);
    }

    for (node_t u = 0; u < V; ++u) {
        for (int ai = 0; ai < static_cast<int>(adj[u].size()); ++ai) {
            const node_t v = adj[u][ai].to;
            const ll c = adj[u][ai].cost;
            const int fu = static_cast<int>(g[u].size());
            const int fv = static_cast<int>(g[v].size());
            g[u].push_back(REdge{v, fv, INF_CAP, c, u, ai, false});
            g[v].push_back(REdge{u, fu, 0, -c, u, ai, true});
        }
    }

    std::vector<ll> potential(V, 0);
    std::vector<ll> dist(V);
    std::vector<ll> final_dist(V, 0);
    std::vector<char> done(V, 0);
    std::vector<node_t> prev_v(V, -1);
    std::vector<int> prev_e(V, -1);

    ll total_cost = 0;

#ifdef EMD_FAST_PROFILE
    long long prof_iters = 0, prof_scan = 0, prof_relax = 0;
    double prof_dijk_ms = 0.0;
#endif

    for (int iteration = 0; iteration < 1000000; ++iteration) {
#ifdef EMD_FAST_PROFILE
        ++prof_iters;
        auto _tp0 = std::chrono::steady_clock::now();
#endif
        // Largest remaining supply, first tie wins (same selection as the
        // original min_cost_flow loop).
        node_t s = -1;
        ll best_supply = 0;
        for (node_t u = 0; u < V; ++u) {
            if (bal[u] > best_supply) {
                best_supply = bal[u];
                s = u;
            }
        }
        if (s == -1) break;

        std::fill(dist.begin(), dist.end(), INF_DIST);
        std::fill(done.begin(), done.end(), 0);
        dist[s] = 0;

        // Array Dijkstra with early stop at the first finalized demand. The
        // network has only a few hundred nodes; linear min-selection over the
        // contiguous distance array is cheaper here than a heap.
        node_t t = -1;
        ll d_target = 0;
        for (int step = 0; step < V; ++step) {
            node_t u = -1;
            ll du = INF_DIST;
            for (node_t v = 0; v < V; ++v) {
                if (!done[v] && dist[v] < du) {
                    du = dist[v];
                    u = v;
                }
#ifdef EMD_FAST_PROFILE
                ++prof_scan;
#endif
            }
            if (u == -1) break;
            done[u] = 1;
            final_dist[u] = du;
            if (bal[u] < 0) {
                t = u;
                d_target = du;
                break;
            }
            for (int ei = 0; ei < static_cast<int>(g[u].size()); ++ei) {
                const REdge& e = g[u][ei];
                if (e.cap <= 0) continue;
#ifdef EMD_FAST_PROFILE
                ++prof_relax;
#endif
                const ll reduced_cost = e.cost + potential[u] - potential[e.to];
                const ll nd = du + reduced_cost;
                if (nd < dist[e.to]) {
                    dist[e.to] = nd;
                    prev_v[e.to] = u;
                    prev_e[e.to] = ei;
                }
            }
        }
#ifdef EMD_FAST_PROFILE
        auto _tp1 = std::chrono::steady_clock::now();
        prof_dijk_ms += std::chrono::duration<double, std::milli>(_tp1 - _tp0).count();
#endif

        if (t == -1) {
            // The EMD-HAT network is strongly connected through the
            // threshold/artificial arcs; defensive stop.
            break;
        }

        // Potential update equivalent to the original solver's reduced-cost
        // refresh: only finalized nodes contribute, shifted by d_target.
        for (node_t u = 0; u < V; ++u) {
            if (done[u]) potential[u] += final_dist[u] - d_target;
        }

        // Bottleneck along the predecessor path (forward arcs have infinite
        // residual capacity; reverse arcs carry the current flow). Unlike the
        // original's source-mass-only delta, cap the augmentation by the
        // target demand as well: this is still a correct SSP and moves bulk.
        ll add = std::min(best_supply, -bal[t]);
        bool path_ok = true;
        for (node_t v = t; v != s; v = prev_v[v]) {
            const node_t u = prev_v[v];
            if (u < 0 || prev_e[v] < 0) { path_ok = false; break; }
            add = std::min(add, g[u][prev_e[v]].cap);
        }
        if (!path_ok || add <= 0) break;

        for (node_t v = t; v != s; v = prev_v[v]) {
            const node_t u = prev_v[v];
            const int ei = prev_e[v];
            REdge& e = g[u][ei];
            e.cap -= add;
            g[v][e.rev].cap += add;
            if (arc_flow != nullptr) {
                if (e.is_reverse) {
                    (*arc_flow)[e.orig_u][e.orig_idx] -= add;
                } else {
                    (*arc_flow)[u][e.orig_idx] += add;
                }
            }
            total_cost += e.cost * add;
            bal[u] -= add;
            bal[v] += add;
        }
    }

#ifdef EMD_FAST_PROFILE
    size_t arc_total = 0;
    for (const auto& a : adj) arc_total += a.size();
    std::fprintf(stderr, "[fast-mcf] V=%d arcs=%zu iters=%lld scan=%lld relax=%lld "
                 "dijk=%.4fms cost=%lld\n",
                 V, arc_total, prof_iters, prof_scan, prof_relax,
                 prof_dijk_ms, (long long)total_cost);
#endif

    return total_cost;
}

// Exact delegation to the original implementation for inputs outside the
// fast path's well-formed assumptions.
inline double emd_fast_original(const double* P, const double* Q, int N,
                               const double* C, int ld,
                               double extra_mass_penalty,
                               double* Fout) {
    std::vector<double> Pv(P, P + N);
    std::vector<double> Qv(Q, Q + N);
    std::vector<std::vector<double> > Cv(N, std::vector<double>(N, 0.0));
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < N; ++j) {
            Cv[i][j] = C[static_cast<size_t>(i) * ld + j];
        }
    }
    if (Fout != nullptr) {
        std::pair<double, std::vector<std::vector<double> > > res =
            emd_hat_gd_metric_double_with_flow_wrapper(Pv, Qv, Cv,
                                                      extra_mass_penalty);
        for (int i = 0; i < N; ++i) {
            for (int j = 0; j < N; ++j) {
                Fout[static_cast<size_t>(i) * N + j] = res.second[i][j];
            }
        }
        return res.first;
    }
    return emd_hat_gd_metric_double(Pv, Qv, Cv, extra_mass_penalty);
}

// Main entry. P, Q are length N float64 histograms; C is an ld-strided
// row-major matrix (only the top-left N x N submatrix is used, matching the
// original wrapper which bounds the EMD size by the histogram length).
// When Fout is non-null it must point to N*N doubles; on return it holds the
// regular (WITHOUT_EXTRA_MASS_FLOW) flow in original bin orientation.
inline double emd_fast_double(const double* P, const double* Q, int N,
                             const double* C, int ld,
                             double extra_mass_penalty,
                             double* Fout) {
#ifdef EMD_FAST_PROFILE
    auto _g_t0 = std::chrono::steady_clock::now();
#endif
    if (N <= 0 || C == nullptr || P == nullptr || Q == nullptr || ld < N) {
        return emd_fast_original(P, Q, N > 0 ? N : 0, C, ld,
                                 extra_mass_penalty, Fout);
    }

    // ---- Context quantities computed exactly like the double specialization
    //      of emd_hat_impl.hpp (same summation/scan order). The inner scan is
    //      a plain contiguous walk so the compiler can vectorize it. ----
    double sumP = 0.0;
    double sumQ = 0.0;
    double maxC = C[0];
    double minC = C[0];
    int r_max = 0;
    int c_max = 0;
    if (ld == N) {
        // Common case: dense square matrix, one contiguous walk.
        const double* p = C;
        for (int i = 0; i < N; ++i) {
            sumP += P[i];
            sumQ += Q[i];
            for (int j = 0; j < N; ++j) {
                const double v = p[j];
                if (v > maxC) { maxC = v; r_max = i; c_max = j; }
                if (v < minC) minC = v;
            }
            p += N;
        }
    } else {
        for (int i = 0; i < N; ++i) {
            sumP += P[i];
            sumQ += Q[i];
            const double* row = C + static_cast<size_t>(i) * ld;
            for (int j = 0; j < N; ++j) {
                const double v = row[j];
                if (v > maxC) { maxC = v; r_max = i; c_max = j; }
                if (v < minC) minC = v;
            }
        }
    }

    const bool non_finite = !std::isfinite(maxC) || !std::isfinite(minC)
                            || !std::isfinite(sumP) || !std::isfinite(sumQ);
#ifdef EMD_FAST_PROFILE
    auto _g_t1 = std::chrono::steady_clock::now();
#endif

    const double maxSum = std::max(sumP, sumQ);
    const double minSum = std::min(sumP, sumQ);

    // Degenerate / out-of-contract cases keep the original code path.
    if (non_finite || maxC <= 0.0 || minC < 0.0 || sumP <= 0.0 || sumQ <= 0.0
        || maxSum <= 0.0) {
        return emd_fast_original(P, Q, N, C, ld, extra_mass_penalty, Fout);
    }

    // ---- Active-bin compression plus max-distance anchors. ----
    std::vector<int> idx;
    idx.reserve(N);
    for (int i = 0; i < N; ++i) {
        if (P[i] != 0.0 || Q[i] != 0.0) idx.push_back(i);
    }
    // The argmax pair makes the reduced matrix's max equal to the full
    // N x N max, so CnormFactor and the integer max-cost threshold match.
    const int anchor_a = r_max;
    const int anchor_b = c_max;
    bool has_a = false, has_b = false;
    for (int i : idx) {
        if (i == anchor_a) has_a = true;
        if (i == anchor_b) has_b = true;
    }
    if (!has_a) idx.push_back(anchor_a);
    if (!has_b && anchor_b != anchor_a) idx.push_back(anchor_b);
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    const int K = static_cast<int>(idx.size());

    std::vector<double> P0(K), Q0(K);
    std::vector<double> diag_double(K, 0.0);
    for (int k = 0; k < K; ++k) {
        P0[k] = P[idx[k]];
        Q0[k] = Q[idx[k]];
    }

    // ---- Metric diagonal pre-flow (same as emd_hat_gd_metric::operator()).
    std::vector<double> Pp = P0;
    std::vector<double> Qq = Q0;
    for (int k = 0; k < K; ++k) {
        if (Pp[k] < Qq[k]) {
            diag_double[k] = Pp[k];
            Qq[k] -= Pp[k];
            Pp[k] = 0.0;
        } else {
            diag_double[k] = Qq[k];
            Pp[k] -= Qq[k];
            Qq[k] = 0.0;
        }
    }

    // ---- Double -> int64 quantization with the full-context factors. ----
    const double pq_factor = MULT_FACTOR / maxSum;
    const double c_factor = MULT_FACTOR / maxC;

    std::vector<ll> iPOrig(K), iQOrig(K);
    std::vector<ll> iP(K), iQ(K);
    std::vector<std::vector<ll> > iC(K, std::vector<ll>(K, 0));
    std::vector<std::vector<ll> > iF;
    if (Fout != nullptr) {
        iF.assign(K, std::vector<ll>(K, 0));
    }

    for (int k = 0; k < K; ++k) {
        iPOrig[k] = static_cast<ll>(std::floor(P0[k] * pq_factor + 0.5));
        iQOrig[k] = static_cast<ll>(std::floor(Q0[k] * pq_factor + 0.5));
        iP[k] = static_cast<ll>(std::floor(Pp[k] * pq_factor + 0.5));
        iQ[k] = static_cast<ll>(std::floor(Qq[k] * pq_factor + 0.5));
        if (Fout != nullptr) {
            iF[k][k] = static_cast<ll>(std::floor(diag_double[k] * pq_factor + 0.5));
        }
        const size_t row = static_cast<size_t>(idx[k]) * ld;
        for (int l = 0; l < K; ++l) {
            iC[k][l] = static_cast<ll>(
                std::floor(C[row + idx[l]] * c_factor + 0.5));
        }
    }
#ifdef EMD_FAST_PROFILE
    auto _g_t2 = std::chrono::steady_clock::now();
#endif

    // ---- Integer EMD-HAT network (ported from emd_hat_impl.hpp). ----
    ll sum_p = 0;
    ll sum_q = 0;
    for (int k = 0; k < K; ++k) { sum_p += iP[k]; sum_q += iQ[k]; }

    bool need_swap = false;
    std::vector<ll> netP;
    std::vector<ll> netQ;
    std::vector<std::vector<ll> > Cmat;
    ll abs_diff;
    if (sum_q > sum_p) {
        need_swap = true;
        netP = std::move(iQ);
        netQ = std::move(iP);
        Cmat.assign(K, std::vector<ll>(K, 0));
        for (int i = 0; i < K; ++i)
            for (int j = 0; j < K; ++j)
                Cmat[i][j] = iC[j][i];  // transpose
        abs_diff = sum_q - sum_p;
    } else {
        netP = std::move(iP);
        netQ = std::move(iQ);
        Cmat = std::move(iC);
        abs_diff = sum_p - sum_q;
    }

    const node_t THRESHOLD_NODE = 2 * K;
    const node_t ARTIFICIAL_NODE = 2 * K + 1;
    const node_t B_SIZE = 2 * K + 2;

    std::vector<ll> b(B_SIZE, 0);
    for (int i = 0; i < K; ++i) b[i] = netP[i];
    for (int i = 0; i < K; ++i) b[K + i] = netQ[i];
    b[THRESHOLD_NODE] = -abs_diff;
    b[ARTIFICIAL_NODE] = 0;

    ll max_c_int = 0;
    for (int i = 0; i < K; ++i) {
        for (int j = 0; j < K; ++j) {
            if (Cmat[i][j] > max_c_int) max_c_int = Cmat[i][j];
        }
    }

    // Regular source->sink edges (edges at exactly max cost are replaced by
    // the threshold routing, as in the original).
    std::vector<std::vector<Arc> > c(B_SIZE);
    for (int i = 0; i < K; ++i) c[i].reserve(K + 4);
    c[THRESHOLD_NODE].reserve(K + 2);
    c[ARTIFICIAL_NODE].reserve(B_SIZE + 2);
    std::vector<char> in_source_set(B_SIZE, 0);
    std::vector<char> in_sink_set(B_SIZE, 0);
    for (int i = 0; i < K; ++i) {
        if (b[i] == 0) continue;
        for (int j = 0; j < K; ++j) {
            if (b[K + j] == 0) continue;
            if (Cmat[i][j] == max_c_int) continue;
            c[i].push_back(Arc{K + j, Cmat[i][j]});
            in_source_set[i] = 1;
            in_sink_set[K + j] = 1;
        }
    }

    // Sinks carry negative balance.
    for (int i = K; i < 2 * K; ++i) b[i] = -b[i];

    // Threshold node arcs (costs reversed relative to the paper, matching the
    // original implementation's balance convention).
    for (int i = 0; i < K; ++i) {
        c[i].push_back(Arc{THRESHOLD_NODE, 0});
    }
    for (int j = 0; j < K; ++j) {
        c[THRESHOLD_NODE].push_back(Arc{K + j, max_c_int});
    }

    // Artificial arcs guarantee connectivity; their cost is above max.
    for (node_t i = 0; i < ARTIFICIAL_NODE; ++i) {
        c[i].push_back(Arc{ARTIFICIAL_NODE, max_c_int + 1});
        c[ARTIFICIAL_NODE].push_back(Arc{i, max_c_int + 1});
    }

    // Remove zero-balance nodes and nodes connected only to the threshold
    // vertex; fold their balance into the threshold node.
    const int REMOVE_FLAG = -1;
    std::vector<int> new_names(B_SIZE, REMOVE_FLAG);
    std::vector<int> old_names;
    old_names.reserve(B_SIZE);
    int current_name = 0;
    ll pre_flow_cost = 0;
    for (int i = 0; i < 2 * K; ++i) {
        if (b[i] != 0) {
            if (in_source_set[i] || in_sink_set[i]) {
                new_names[i] = current_name;
                old_names.push_back(i);
                ++current_name;
            } else {
                if (i >= K) {  // isolated sink
                    pre_flow_cost -= b[i] * max_c_int;
                }
                b[THRESHOLD_NODE] += b[i];
            }
        }
    }
    new_names[THRESHOLD_NODE] = current_name;
    old_names.push_back(THRESHOLD_NODE);
    ++current_name;
    new_names[ARTIFICIAL_NODE] = current_name;
    old_names.push_back(ARTIFICIAL_NODE);
    ++current_name;

    const int N_NEW = current_name;
    std::vector<ll> bb(N_NEW, 0);
    {
        int j = 0;
        for (int i = 0; i < B_SIZE; ++i) {
            if (new_names[i] != REMOVE_FLAG) {
                bb[j++] = b[i];
            }
        }
    }

    std::vector<std::vector<Arc> > cc(N_NEW);
    for (int i = 0; i < B_SIZE; ++i) {
        if (new_names[i] == REMOVE_FLAG) continue;
        for (const Arc& a : c[i]) {
            if (new_names[a.to] != REMOVE_FLAG) {
                cc[new_names[i]].push_back(Arc{new_names[a.to], a.cost});
            }
        }
    }
#ifdef EMD_FAST_PROFILE
    auto _g_t3 = std::chrono::steady_clock::now();
#endif

    std::vector<std::vector<ll> > arc_flow;
    const ll mcf_dist = solve_min_cost_flow(bb, cc,
                                          Fout != nullptr ? &arc_flow : nullptr);
    const ll int_dist = pre_flow_cost + mcf_dist;

    // ---- De-normalize exactly like the double specialization. ----
    double dist = static_cast<double>(int_dist);
    dist /= pq_factor;
    dist /= c_factor;

    double penalty = extra_mass_penalty;
    if (penalty == -1.0) penalty = maxC;
    dist += (maxSum - minSum) * penalty;

    // ---- Optional regular flow in original N x N orientation. ----
    if (Fout != nullptr) {
        std::fill(Fout, Fout + static_cast<size_t>(N) * N, 0.0);

        // Map solved bin-to-bin arc flows back to compressed orientation.
        for (node_t u = 0; u < N_NEW; ++u) {
            for (int ai = 0; ai < static_cast<int>(cc[u].size()); ++ai) {
                const ll f = arc_flow[u][ai];
                if (f == 0) continue;
                const node_t ou = old_names[u];
                const node_t ov = old_names[cc[u][ai].to];
                // Only regular source-bin -> sink-bin arcs belong to F.
                if (!(ou >= 0 && ou < K && ov >= K && ov < 2 * K)) continue;
                const int i_s = ou;
                const int j_s = ov - K;
                if (need_swap) {
                    iF[j_s][i_s] += f;
                } else {
                    iF[i_s][j_s] += f;
                }
            }
        }

        // Fill the mass routed through the implicit extra-mass/threshold
        // channel with the same greedy transform as the original flow path.
        transform_flow_to_regular<ll>(iF, iPOrig, iQOrig);

        for (int k = 0; k < K; ++k) {
            const int orig_i = idx[k];
            for (int l = 0; l < K; ++l) {
                const int orig_j = idx[l];
                Fout[static_cast<size_t>(orig_i) * N + orig_j] =
                    static_cast<double>(iF[k][l]) / pq_factor;
            }
        }
    }

#ifdef EMD_FAST_PROFILE
    auto _g_t4 = std::chrono::steady_clock::now();
    auto _ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    std::fprintf(stderr,
                 "[fast-call] N=%d K=%d scan=%.4f setup_scale=%.4f "
                 "netbuild=%.4f solve_total=%.4f total=%.4f\n",
                 N, K, _ms(_g_t0, _g_t1), _ms(_g_t1, _g_t2),
                 _ms(_g_t2, _g_t3), _ms(_g_t3, _g_t4), _ms(_g_t0, _g_t4));
#endif

    return dist;
}

}  // namespace pyemd_fast

// Entry point consumed by the Cython wrapper (declared in emd.pyx).
inline double emd_fast_double(const double* P, const double* Q, int N,
                             const double* C, int ld,
                             double extra_mass_penalty,
                             double* Fout) {
    return pyemd_fast::emd_fast_double(P, Q, N, C, ld, extra_mass_penalty,
                                       Fout);
}

#endif  // PYEMD_EMD_FAST_HPP

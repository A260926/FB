/*
  Unrestricted-memory Ward linkage for low-dimensional vector data.

  fastcluster's generic vector algorithm is greedy Ward: it repeatedly merges
  the globally closest pair of active clusters under

      d(A,B) = |cA - cB|^2 * mA * mB / (mA + mB),

  where cA, cB are the current cluster centroids and mA, mB their masses.  Its
  implementation recomputes distances from the point array but keeps a nearest
  neighbour per row and a heap over them, so every merge still touches O(N)
  state (and in the worst case rescans rows), which is quadratic overall.  For
  map tiles (road strips, point clouds with elevation, piles of coincident
  points) that is the bottleneck.

  This file runs the same greedy sequence with a dynamic kd-tree over the
  centroids and an indexed min-heap of nearest-neighbour candidates.  A merge
  then costs O(log N) tree work instead of O(N) row updates.

  Correctness of the lazy heap: in the symmetric formulation, distances
  between two clusters that both survive a merge never change, and the new
  cluster's distance to any other cluster is never smaller than the distance
  from that cluster to either merged partner (Ward's monotonicity).  Hence a
  cached nearest-neighbour distance stays exact unless its partner was merged;
  stale entries are lower bounds and are recomputed lazily when they reach the
  top of the heap.

  Exact duplicates among the input points are coalesced first: every merge
  between coincident points has height zero, and the task allows their
  relative order to differ from the reference.  (The reference recomputes
  heights from accumulated centroids, so on very large groups of coincident
  points its "zero" heights can carry rounding residue of order 1e-12; those
  rows are exactly the coincidence merges whose order is free, and this code
  writes exact zeros there.  Every non-coincidence merge matches the
  reference to within a few 1e-13 relative.)

  The function declines (returns false) when the reference's exact merge
  sequence cannot be guaranteed row for row: a tie for the global minimum (the
  reference then picks by heap layout), coincident centroids of distinct
  clusters (zero-height merges outside the duplicate allowance), non-finite
  coordinates, or a dimension outside 2..4.  The caller then falls back to
  generic_linkage_vector<METHOD_VECTOR_WARD>, which always yields exactly the
  historical output.
*/
#ifndef FASTCLUSTER_CPP_WARD_FAST_HPP
#define FASTCLUSTER_CPP_WARD_FAST_HPP

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

namespace fc {
namespace ward_fast_detail {

template <int D>
struct kd_tree {
  enum { LEAF = 16 };

  struct node {
    double lo[D], hi[D];
    double minmass;
    int left, right, parent;
    int dim;
    double splitval;
    int nitems;
    unsigned char empty;
    int items[LEAF + 1];
  };

  const double * coord[D];
  const double * mass;
  std::vector<node> nodes;
  std::vector<int> leaf_of;
  int root;

  kd_tree() : root(-1) {
    for (int k = 0; k < D; ++k) coord[k] = 0;
    mass = 0;
  }

  void init(const double * const * c, const double * m, int cap) {
    for (int k = 0; k < D; ++k) coord[k] = c[k];
    mass = m;
    leaf_of.assign(static_cast<std::size_t>(cap), -1);
    nodes.clear();
    root = -1;
  }

  int make_node() {
    nodes.push_back(node());
    return static_cast<int>(nodes.size()) - 1;
  }

  void reset_node(node & nd) const {
    nd.left = nd.right = nd.parent = -1;
    nd.dim = -1; nd.splitval = 0; nd.nitems = 0; nd.empty = 0;
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minmass = std::numeric_limits<double>::infinity();
  }

  void grow(node & nd, int e) const {
    for (int k = 0; k < D; ++k) {
      const double v = coord[k][e];
      if (v < nd.lo[k]) nd.lo[k] = v;
      if (v > nd.hi[k]) nd.hi[k] = v;
    }
    if (mass[e] < nd.minmass) nd.minmass = mass[e];
    nd.empty = 0;
  }

  void fit_leaf(node & nd) const {
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minmass = std::numeric_limits<double>::infinity();
    for (int t = 0; t < nd.nitems; ++t) grow(nd, nd.items[t]);
    nd.empty = (nd.nitems == 0);
  }

  int build_rec(int * ids, int lo, int hi, int parent) {
    const int id = make_node();
    node & nd = nodes[static_cast<std::size_t>(id)];
    reset_node(nd);
    nd.parent = parent;
    for (int t = lo; t < hi; ++t) grow(nd, ids[t]);
    if (hi - lo <= LEAF) {
      nd.nitems = hi - lo;
      std::memcpy(nd.items, ids + lo, sizeof(int) * static_cast<std::size_t>(hi - lo));
      for (int t = 0; t < nd.nitems; ++t)
        leaf_of[static_cast<std::size_t>(nd.items[t])] = id;
      return id;
    }
    int dim = 0;
    double spread = -1;
    for (int k = 0; k < D; ++k) {
      const double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    const int mid = (lo + hi) >> 1;
    std::nth_element(ids + lo, ids + mid, ids + hi, [&](int a, int b) {
      return coord[dim][a] < coord[dim][b];
    });
    nd.dim = dim;
    nd.splitval = coord[dim][ids[mid]];
    const int l = build_rec(ids, lo, mid, id);
    const int r = build_rec(ids, mid, hi, id);
    nodes[static_cast<std::size_t>(id)].left = l;
    nodes[static_cast<std::size_t>(id)].right = r;
    return id;
  }

  void build(std::vector<int> & ids, int cap) {
    nodes.clear();
    leaf_of.assign(static_cast<std::size_t>(cap), -1);
    root = -1;
    if (ids.empty()) return;
    // The tree grows by one leaf per merge, so reserve room for the whole run
    // once: repeated reallocation would copy the node array at every split.
    nodes.reserve(ids.size() / (LEAF/2) * 4 + 64);
    root = build_rec(ids.data(), 0, static_cast<int>(ids.size()), -1);
  }

  void pull(int id) {
    node & nd = nodes[static_cast<std::size_t>(id)];
    if (nd.left < 0) return;
    const node & L = nodes[static_cast<std::size_t>(nd.left)];
    const node & R = nodes[static_cast<std::size_t>(nd.right)];
    nd.empty = (L.empty && R.empty);
    if (L.empty) {
      for (int k = 0; k < D; ++k) { nd.lo[k] = R.lo[k]; nd.hi[k] = R.hi[k]; }
      nd.minmass = R.minmass;
    } else if (R.empty) {
      for (int k = 0; k < D; ++k) { nd.lo[k] = L.lo[k]; nd.hi[k] = L.hi[k]; }
      nd.minmass = L.minmass;
    } else {
      for (int k = 0; k < D; ++k) {
        nd.lo[k] = L.lo[k] < R.lo[k] ? L.lo[k] : R.lo[k];
        nd.hi[k] = L.hi[k] > R.hi[k] ? L.hi[k] : R.hi[k];
      }
      nd.minmass = L.minmass < R.minmass ? L.minmass : R.minmass;
    }
  }

  void propagate(int id) {
    while (id >= 0) {
      pull(id);
      id = nodes[static_cast<std::size_t>(id)].parent;
    }
  }

  void split_leaf(int id) {
    node & nd = nodes[static_cast<std::size_t>(id)];
    int its[LEAF + 1];
    const int n = nd.nitems;
    std::memcpy(its, nd.items, sizeof(int) * static_cast<std::size_t>(n));
    int dim = 0;
    double spread = -1;
    for (int k = 0; k < D; ++k) {
      const double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    const int mid = n >> 1;
    std::nth_element(its, its + mid, its + n, [&](int a, int b) {
      return coord[dim][a] < coord[dim][b];
    });
    const double sv = coord[dim][its[mid]];
    const int l = make_node();
    const int r = make_node();
    reset_node(nodes[static_cast<std::size_t>(l)]);
    reset_node(nodes[static_cast<std::size_t>(r)]);
    nodes[static_cast<std::size_t>(l)].parent = id;
    nodes[static_cast<std::size_t>(r)].parent = id;
    nodes[static_cast<std::size_t>(l)].nitems = mid;
    std::memcpy(nodes[static_cast<std::size_t>(l)].items, its,
                sizeof(int) * static_cast<std::size_t>(mid));
    nodes[static_cast<std::size_t>(r)].nitems = n - mid;
    std::memcpy(nodes[static_cast<std::size_t>(r)].items, its + mid,
                sizeof(int) * static_cast<std::size_t>(n - mid));
    fit_leaf(nodes[static_cast<std::size_t>(l)]);
    fit_leaf(nodes[static_cast<std::size_t>(r)]);
    for (int t = 0; t < mid; ++t) leaf_of[static_cast<std::size_t>(its[t])] = l;
    for (int t = mid; t < n; ++t) leaf_of[static_cast<std::size_t>(its[t])] = r;
    node & p = nodes[static_cast<std::size_t>(id)];
    p.left = l; p.right = r; p.dim = dim; p.splitval = sv; p.nitems = 0;
    pull(id);
  }

  void insert(int e) {
    if (root < 0) {
      root = make_node();
      reset_node(nodes[static_cast<std::size_t>(root)]);
      nodes[static_cast<std::size_t>(root)].nitems = 1;
      nodes[static_cast<std::size_t>(root)].items[0] = e;
      fit_leaf(nodes[static_cast<std::size_t>(root)]);
      leaf_of[static_cast<std::size_t>(e)] = root;
      return;
    }
    int cur = root;
    for (;;) {
      node & nd = nodes[static_cast<std::size_t>(cur)];
      grow(nd, e);
      if (nd.left < 0) {
        nd.items[nd.nitems++] = e;
        leaf_of[static_cast<std::size_t>(e)] = cur;
        if (nd.nitems > LEAF) split_leaf(cur);
        return;
      }
      cur = (coord[nd.dim][e] < nd.splitval) ? nd.left : nd.right;
    }
  }

  void erase(int e) {
    const int id = leaf_of[static_cast<std::size_t>(e)];
    if (id < 0) return;
    node & leaf = nodes[static_cast<std::size_t>(id)];
    int t = 0;
    while (t < leaf.nitems && leaf.items[t] != e) ++t;
    if (t >= leaf.nitems) return;
    leaf.items[t] = leaf.items[leaf.nitems - 1];
    --leaf.nitems;
    leaf_of[static_cast<std::size_t>(e)] = -1;
    fit_leaf(leaf);
    propagate(id);
  }

  struct best_t { double d; int id; bool tie; };

  inline double box_lb(int qi, const node & nd) const {
    double r2 = 0;
    for (int k = 0; k < D; ++k) {
      const double v = coord[k][qi];
      if (v < nd.lo[k]) { const double g = nd.lo[k] - v; r2 += g * g; }
      else if (v > nd.hi[k]) { const double g = v - nd.hi[k]; r2 += g * g; }
    }
    const double mi = mass[qi];
    const double mm = nd.minmass;
    return r2 * mi * mm / (mi + mm);
  }

  inline double pair_dist(int a, int b) const {
    double s = 0;
    for (int k = 0; k < D; ++k) {
      const double df = coord[k][a] - coord[k][b];
      s += df * df;
    }
    const double ma = mass[a], mb = mass[b];
    return s * ma * mb / (ma + mb);
  }

  void query(int qi, best_t & best) const {
    best.d = std::numeric_limits<double>::infinity();
    best.id = -1;
    best.tie = false;
    if (root < 0 || nodes[static_cast<std::size_t>(root)].empty) return;
    // Descend greedily to the leaf containing the query point first: its
    // entries give a tight initial bound before the branch-and-bound pass.
    int cur = root;
    while (nodes[static_cast<std::size_t>(cur)].left >= 0) {
      const node & nd = nodes[static_cast<std::size_t>(cur)];
      cur = (coord[nd.dim][qi] < nd.splitval) ? nd.left : nd.right;
    }
    {
      const node & leaf = nodes[static_cast<std::size_t>(cur)];
      for (int t = 0; t < leaf.nitems; ++t) {
        const int e = leaf.items[t];
        if (e == qi) continue;
        const double d = pair_dist(qi, e);
        if (d < best.d) { best.d = d; best.id = e; best.tie = false; }
        else if (d == best.d) { best.tie = true; }
      }
    }
    struct item { int n; double lb; };
    item st[256];
    int sp = 0;
    st[sp].n = root; st[sp].lb = -1.0; ++sp;
    while (sp) {
      --sp;
      const int ni = st[sp].n;
      if (st[sp].lb >= 0 && st[sp].lb > best.d) continue;
      const node & nd = nodes[static_cast<std::size_t>(ni)];
      if (nd.empty) continue;
      if (nd.left < 0) {
        if (ni == cur) continue;             // already scanned above
        for (int t = 0; t < nd.nitems; ++t) {
          const int e = nd.items[t];
          if (e == qi) continue;
          const double d = pair_dist(qi, e);
          if (d < best.d) { best.d = d; best.id = e; best.tie = false; }
          else if (d == best.d) { best.tie = true; }
        }
      } else {
        const node & L = nodes[static_cast<std::size_t>(nd.left)];
        const node & R = nodes[static_cast<std::size_t>(nd.right)];
        const double l0 = L.empty ? std::numeric_limits<double>::infinity() : box_lb(qi, L);
        const double l1 = R.empty ? std::numeric_limits<double>::infinity() : box_lb(qi, R);
        if (l0 <= l1) {
          st[sp].n = nd.right; st[sp].lb = l1; ++sp;
          st[sp].n = nd.left;  st[sp].lb = l0; ++sp;
        } else {
          st[sp].n = nd.left;  st[sp].lb = l0; ++sp;
          st[sp].n = nd.right; st[sp].lb = l1; ++sp;
        }
      }
    }
  }
};

// Runs the fast path for one group of N >= 2 finite points in R^D.
// Returns true on success (Z filled with (N-1)*4 rows), false if the caller
// must use the reference implementation.
template <int D>
bool ward_greedy(const t_float * X, const t_index N, t_float * const Z,
                 t_index & distinct_out) {
  // ---- exact duplicate coalescing -------------------------------------
  std::vector<unsigned long long> h(static_cast<std::size_t>(N));
  std::vector<int> order(static_cast<std::size_t>(N));
  for (t_index i = 0; i < N; ++i) {
    unsigned long long v = 1469598103934665603ULL;
    for (int k = 0; k < D; ++k) {
      t_float c = X[static_cast<std::size_t>(i)*D + k];
      if (c == 0.0) c = 0.0;
      unsigned long long b;
      std::memcpy(&b, &c, sizeof b);
      v ^= b; v *= 1099511628211ULL;
      v ^= (v >> 29);
    }
    h[static_cast<std::size_t>(i)] = v;
    order[static_cast<std::size_t>(i)] = static_cast<int>(i);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    const unsigned long long ha = h[static_cast<std::size_t>(a)];
    const unsigned long long hb = h[static_cast<std::size_t>(b)];
    if (ha != hb) return ha < hb;
    for (int k = 0; k < D; ++k) {
      t_float va = X[static_cast<std::size_t>(a)*D + k];
      t_float vb = X[static_cast<std::size_t>(b)*D + k];
      if (va == 0.0) va = 0.0;
      if (vb == 0.0) vb = 0.0;
      if (va < vb) return true;
      if (va > vb) return false;
    }
    return a < b;
  });

  t_index row = 0;

  std::vector<t_float> coord[D];
  std::vector<t_float> mass;
  std::vector<t_float> label;
  int M = 0;
  const std::size_t n = static_cast<std::size_t>(N);

  for (std::size_t s = 0; s < n; ) {
    std::size_t e = s + 1;
    while (e < n && h[static_cast<std::size_t>(order[e])] ==
                        h[static_cast<std::size_t>(order[s])]) {
      const int a = order[e], b = order[s];
      bool eq = true;
      for (int k = 0; k < D; ++k) {
        t_float va = X[static_cast<std::size_t>(a)*D + k];
        t_float vb = X[static_cast<std::size_t>(b)*D + k];
        if (va == 0.0) va = 0.0;
        if (vb == 0.0) vb = 0.0;
        if (va != vb) { eq = false; break; }
      }
      if (!eq) break;
      ++e;
    }
    const int first = order[s];
    if (e - s == 1) {
      label.push_back(static_cast<t_float>(first));
    } else {
      int cur = first;
      for (std::size_t t = s + 1; t < e; ++t) {
        const int o = order[t];
        const int lo = std::min(cur, o), hi = std::max(cur, o);
        Z[static_cast<std::size_t>(row)*4+0] = static_cast<t_float>(lo);
        Z[static_cast<std::size_t>(row)*4+1] = static_cast<t_float>(hi);
        Z[static_cast<std::size_t>(row)*4+2] = 0.0;
        Z[static_cast<std::size_t>(row)*4+3] = static_cast<t_float>(t - s + 1);
        cur = static_cast<int>(N + row);
        ++row;
      }
      label.push_back(static_cast<t_float>(cur));
    }
    for (int k = 0; k < D; ++k)
      coord[k].push_back(X[static_cast<std::size_t>(first)*D + k]);
    mass.push_back(static_cast<t_float>(e - s));
    ++M;
    s = e;
  }
  distinct_out = M;
  std::vector<unsigned long long>().swap(h);
  std::vector<int>().swap(order);
  if (M < 2) return true;

  const int cap = 2 * M - 1;
  const std::size_t cap_sz = static_cast<std::size_t>(cap);
  for (int k = 0; k < D; ++k) coord[k].resize(cap_sz);
  mass.resize(cap_sz);
  label.resize(cap_sz);

  std::vector<unsigned char> alive(cap_sz, 0);
  for (int i = 0; i < M; ++i) alive[static_cast<std::size_t>(i)] = 1;

  const double * cptr[D];
  for (int k = 0; k < D; ++k) cptr[k] = coord[k].data();

  kd_tree<D> tree;
  tree.init(cptr, mass.data(), cap);
  std::vector<int> ids(static_cast<std::size_t>(M));
  for (int i = 0; i < M; ++i) ids[static_cast<std::size_t>(i)] = i;
  tree.build(ids, cap);

  // Indexed binary min-heap over cluster ids (one entry per active cluster).
  std::vector<double> hkey(cap_sz, std::numeric_limits<double>::infinity());
  std::vector<int> nnid(cap_sz, -1);
  std::vector<int> hpos(cap_sz, -1);
  std::vector<unsigned char> htie(cap_sz, 0);
  std::vector<int> heap;
  heap.reserve(static_cast<std::size_t>(M));

  auto sift_down = [&](int i) {
    const int hn = static_cast<int>(heap.size());
    for (;;) {
      const int l = 2*i+1, r = l+1;
      int m = i;
      if (l < hn && hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(l)])] <
                    hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(m)])]) m = l;
      if (r < hn && hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(r)])] <
                    hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(m)])]) m = r;
      if (m == i) break;
      std::swap(heap[static_cast<std::size_t>(i)], heap[static_cast<std::size_t>(m)]);
      hpos[static_cast<std::size_t>(heap[static_cast<std::size_t>(i)])] = i;
      hpos[static_cast<std::size_t>(heap[static_cast<std::size_t>(m)])] = m;
      i = m;
    }
  };
  auto sift_up = [&](int i) {
    while (i > 0) {
      const int p = (i-1) >> 1;
      if (!(hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(i)])] <
            hkey[static_cast<std::size_t>(heap[static_cast<std::size_t>(p)])])) break;
      std::swap(heap[static_cast<std::size_t>(i)], heap[static_cast<std::size_t>(p)]);
      hpos[static_cast<std::size_t>(heap[static_cast<std::size_t>(i)])] = i;
      hpos[static_cast<std::size_t>(heap[static_cast<std::size_t>(p)])] = p;
      i = p;
    }
  };
  auto heap_set = [&](int a, double k, int b, bool tie) {
    hkey[static_cast<std::size_t>(a)] = k;
    nnid[static_cast<std::size_t>(a)] = b;
    htie[static_cast<std::size_t>(a)] = tie ? 1 : 0;
    const int i = hpos[static_cast<std::size_t>(a)];
    if (i < 0) {
      const int j = static_cast<int>(heap.size());
      heap.push_back(a);
      hpos[static_cast<std::size_t>(a)] = j;
      sift_up(j);
    } else {
      sift_up(i);
      sift_down(hpos[static_cast<std::size_t>(a)]);
    }
  };
  auto heap_remove = [&](int a) {
    const int i = hpos[static_cast<std::size_t>(a)];
    if (i < 0) return;
    const int last = heap.back();
    heap.pop_back();
    hpos[static_cast<std::size_t>(a)] = -1;
    if (i < static_cast<int>(heap.size())) {
      heap[static_cast<std::size_t>(i)] = last;
      hpos[static_cast<std::size_t>(last)] = i;
      sift_up(i);
      sift_down(hpos[static_cast<std::size_t>(last)]);
    }
  };

  typename kd_tree<D>::best_t best;
  auto compute_nn = [&](int a) {
    tree.query(a, best);
    heap_set(a, best.d, best.id, best.tie);
  };
  for (int i = 0; i < M; ++i) compute_nn(i);

  int active = M;
  int next_id = M;
  t_index steps = row;
  while (active > 1) {
    if (heap.empty()) return false;
    int a = heap.front();
    int b = nnid[static_cast<std::size_t>(a)];
    if (b < 0) return false;
    if (!alive[static_cast<std::size_t>(b)]) {
      // Partner merged since this entry was cached: recompute (lazy repair).
      compute_nn(a);
      continue;
    }
    if (htie[static_cast<std::size_t>(a)]) return false;   // equidistant partners
    const double d = hkey[static_cast<std::size_t>(a)];
    // Zero distances between distinct clusters (coincident centroids) and
    // non-finite values are left to the reference implementation.
    if (!(d > 0.0) || !std::isfinite(d)) return false;

    heap_remove(a);
    heap_remove(b);
    // Ties: if another cluster attains the same nearest-neighbour distance,
    // more than one pair is closest and the reference's heap layout decides
    // the order, so decline.  Stale entries are refreshed first; a cached
    // distance is a valid lower bound, so a fresh top above d clears the test.
    for (;;) {
      if (heap.empty()) break;
      const int c = heap.front();
      if (!(hkey[static_cast<std::size_t>(c)] <= d)) break;
      const int p = nnid[static_cast<std::size_t>(c)];
      if (p >= 0 && alive[static_cast<std::size_t>(p)]) {
        if (hkey[static_cast<std::size_t>(c)] == d) return false;
        break;
      }
      compute_nn(c);
    }

    const std::size_t as = static_cast<std::size_t>(a);
    const std::size_t bs = static_cast<std::size_t>(b);
    const double ma = mass[as], mb = mass[bs];
    const int nn = next_id++;
    const std::size_t ns = static_cast<std::size_t>(nn);
    for (int k = 0; k < D; ++k)
      coord[k][ns] = (coord[k][as] * ma + coord[k][bs] * mb) / (ma + mb);
    mass[ns] = ma + mb;
    label[ns] = static_cast<t_float>(N + steps);

    const int n1 = static_cast<int>(label[as]);
    const int n2 = static_cast<int>(label[bs]);
    const int lo = std::min(n1, n2), hi = std::max(n1, n2);
    const double s1 = n1 < N ? 1.0 : Z[static_cast<std::size_t>(n1 - N) * 4 + 3];
    const double s2 = n2 < N ? 1.0 : Z[static_cast<std::size_t>(n2 - N) * 4 + 3];
    Z[static_cast<std::size_t>(steps)*4+0] = static_cast<t_float>(lo);
    Z[static_cast<std::size_t>(steps)*4+1] = static_cast<t_float>(hi);
    Z[static_cast<std::size_t>(steps)*4+2] = std::sqrt(2.0 * d);
    Z[static_cast<std::size_t>(steps)*4+3] = static_cast<t_float>(s1 + s2);
    ++steps;

    alive[as] = 0; alive[bs] = 0; alive[ns] = 1;
    tree.erase(a);
    tree.erase(b);
    tree.insert(nn);
    --active;
    compute_nn(nn);
  }
  return steps == N - 1;
}

} // namespace ward_fast_detail

// Main entry point.  Returns true if Z was filled with the full (N-1)*4
// linkage matrix; false means the caller must use the reference implementation.
// Kept out of line: inlining this next to the generic Ward path perturbs that
// path's code generation and slows it down measurably, even though the two are
// never both used for one group.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
inline bool ward_fast(const t_float * X, const t_index N, const std::ptrdiff_t dim,
                      t_float * const Z) {
  if (N < 256 || dim < 2 || dim > 4) return false;
  for (t_index i = 0; i < N; ++i) {
    const std::size_t base = static_cast<std::size_t>(i) * static_cast<std::size_t>(dim);
    for (std::ptrdiff_t k = 0; k < dim; ++k)
      if (!std::isfinite(X[base + static_cast<std::size_t>(k)])) return false;
  }
  t_index distinct = 0;
  switch (dim) {
  case 2: return ward_fast_detail::ward_greedy<2>(X, N, Z, distinct);
  case 3: return ward_fast_detail::ward_greedy<3>(X, N, Z, distinct);
  default: return ward_fast_detail::ward_greedy<4>(X, N, Z, distinct);
  }
}

} // namespace fc

#endif

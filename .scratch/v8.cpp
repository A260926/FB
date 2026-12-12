// v8: exact greedy Ward for low-dim vector data.
//  - coalesce exact duplicates (all zero-height merges first, equivalent)
//  - global min-heap of per-cluster nearest-neighbor candidates, lazily validated
//  - NN queries answered by a kd-tree rebuilt in epochs (snapshot + pending list)
//  - duplicate-row rows in heap are validated by recompute-on-demand
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <queue>
#include <unordered_map>
#include <vector>

namespace wf {

static long long g_queries = 0, g_evals = 0, g_recomputes = 0, g_rebuilds = 0;

template <int D>
struct kd_tree {
  struct node {
    double lo[D], hi[D];
    double minsz;
    int left, right;
    int start, end;
    int splitdim;
    double splitval;
  };
  const double * ep;
  const double * em;
  const unsigned char * ealive;
  int leafsize;
  std::vector<node> nodes;
  std::vector<int> perm;
  int root;

  kd_tree() : ep(0), em(0), ealive(0), leafsize(16), root(-1) {}
  void set_data(const double * p, const double * m, const unsigned char * a) {
    ep = p; em = m; ealive = a;
  }
  int build_rec(int * ids, int lo, int hi) {
    int id = (int)nodes.size();
    nodes.push_back(node());
    node & nd = nodes[id];
    nd.left = nd.right = -1; nd.splitdim = -1; nd.splitval = 0;
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minsz = std::numeric_limits<double>::infinity();
    for (int t = lo; t < hi; ++t) {
      int e = ids[t];
      const double * p = ep + (size_t)e*D;
      for (int k = 0; k < D; ++k) {
        if (p[k] < nd.lo[k]) nd.lo[k] = p[k];
        if (p[k] > nd.hi[k]) nd.hi[k] = p[k];
      }
      if (em[e] < nd.minsz) nd.minsz = em[e];
    }
    if (hi - lo <= leafsize) { nd.start = lo; nd.end = hi; return id; }
    int dim = 0; double spread = -1;
    for (int k = 0; k < D; ++k) {
      double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    int mid = (lo + hi) >> 1;
    std::nth_element(ids + lo, ids + mid, ids + hi, [&](int a, int b) {
      return ep[(size_t)a*D + dim] < ep[(size_t)b*D + dim];
    });
    nd.splitdim = dim;
    nd.splitval = ep[(size_t)ids[mid]*D + dim];
    int l = build_rec(ids, lo, mid);
    int r = build_rec(ids, mid, hi);
    nodes[id].left = l; nodes[id].right = r;
    return id;
  }
  void build(const std::vector<int> & ids) {
    ++g_rebuilds;
    nodes.clear(); perm = ids; root = -1;
    if (perm.empty()) return;
    nodes.reserve((size_t)perm.size()/leafsize*2 + 8);
    root = build_rec(perm.data(), 0, (int)perm.size());
  }
  struct best_t { double d; int id; };
  inline double box_lb(const double * p, double m, const node & nd) const {
    double r2 = 0;
    for (int k = 0; k < D; ++k) {
      double v = p[k];
      if (v < nd.lo[k]) { double g = nd.lo[k] - v; r2 += g*g; }
      else if (v > nd.hi[k]) { double g = v - nd.hi[k]; r2 += g*g; }
    }
    double mm = nd.minsz;
    return r2 * m * mm / (m + mm);
  }
  void query(const double * p, double m, int self, best_t & best) const {
    ++g_queries;
    best.d = std::numeric_limits<double>::infinity();
    best.id = -1;
    if (root < 0) return;
    struct item { int n; double lb; };
    item st[1024];
    int sp = 0;
    st[sp].n = root; st[sp].lb = -1.0; ++sp;
    while (sp) {
      --sp;
      int ni = st[sp].n;
      if (st[sp].lb >= 0 && st[sp].lb > best.d) continue;
      const node & nd = nodes[ni];
      if (nd.left < 0) {
        for (int t = nd.start; t < nd.end; ++t) {
          int e = perm[t];
          if (!ealive[e] || e == self) continue;
          ++g_evals;
          const double * q = ep + (size_t)e*D;
          double s = 0;
          for (int k = 0; k < D; ++k) { double df = p[k] - q[k]; s += df*df; }
          double d = s * m * em[e] / (m + em[e]);
          if (d < best.d || (d == best.d && (best.id < 0 || e < best.id))) {
            best.d = d; best.id = e;
          }
        }
      } else {
        double l0 = box_lb(p, m, nodes[nd.left]);
        double l1 = box_lb(p, m, nodes[nd.right]);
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

template <int D>
static void ward_greedy(const double * X, int N, std::vector<double> & Z,
                        int & distinct_out) {
  typedef std::vector<long long> key_t;
  struct key_hash {
    size_t operator()(const key_t & k) const {
      size_t h = 1469598103934665603ULL;
      for (long long v : k) { h ^= (size_t)v; h *= 1099511628211ULL; }
      return h;
    }
  };
  // ---- exact duplicate coalescing --------------------------------------
  std::unordered_map<key_t, int, key_hash> uniq;
  std::vector<double> pos, mass;
  std::vector<std::vector<int>> members;
  uniq.reserve((size_t)N);
  key_t key((size_t)D);
  for (int i = 0; i < N; ++i) {
    for (int d = 0; d < D; ++d) {
      double v = X[(size_t)i*D + d];
      if (v == 0.0) v = 0.0;
      long long b; std::memcpy(&b, &v, sizeof b);
      key[(size_t)d] = b;
    }
    auto it = uniq.find(key);
    if (it == uniq.end()) {
      int id = (int)mass.size();
      uniq.emplace(key, id);
      for (int d = 0; d < D; ++d) pos.push_back(X[(size_t)i*D + d]);
      mass.push_back(1.0);
      members.push_back(std::vector<int>(1, i));
    } else {
      mass[(size_t)it->second] += 1.0;
      members[(size_t)it->second].push_back(i);
    }
  }
  int M = (int)mass.size();
  distinct_out = M;
  Z.clear(); Z.reserve((size_t)(N-1)*4);
  std::vector<double> label((size_t)(2*M + 1), 0.0);
  int row = 0;
  for (int g = 0; g < M; ++g) {
    const std::vector<int> & mem = members[(size_t)g];
    if (mem.size() < 2) { label[(size_t)g] = mem[0]; continue; }
    int cur = mem[0];
    for (size_t t = 1; t < mem.size(); ++t) {
      int o = mem[t];
      int lo = std::min(cur, o), hi = std::max(cur, o);
      Z.push_back((double)lo); Z.push_back((double)hi);
      Z.push_back(0.0); Z.push_back((double)(t + 1));
      cur = N + row; ++row;
    }
    label[(size_t)g] = cur;
  }
  if (M < 2) return;

  const int cap = 2*M - 1;
  std::vector<double> cpos((size_t)cap*D);
  std::vector<double> cmass((size_t)cap, 0.0);
  std::vector<unsigned char> alive((size_t)cap, 0);
  for (int i = 0; i < M; ++i) {
    for (int d = 0; d < D; ++d) cpos[(size_t)i*D + d] = pos[(size_t)i*D + d];
    cmass[(size_t)i] = mass[(size_t)i];
    alive[(size_t)i] = 1;
  }

  std::vector<int> snap, pending;
  snap.reserve(M); pending.reserve(64);
  for (int i = 0; i < M; ++i) snap.push_back(i);

  kd_tree<D> tree;
  tree.set_data(cpos.data(), cmass.data(), alive.data());
  tree.build(snap);

  // Best known NN per cluster. Each live cluster's entry is (dist, partner).
  std::vector<double> nn_d((size_t)cap, std::numeric_limits<double>::infinity());
  std::vector<int> nn_id((size_t)cap, -1);
  // Heap of candidate pairs; stale entries are skipped when their cached value
  // no longer equals nn_d[cluster] or the partner died.
  struct hent { double d; int a, b; };
  struct hcmp { bool operator()(const hent & x, const hent & y) const {
    if (x.d != y.d) return x.d > y.d;
    if (x.a != y.a) return x.a > y.a;
    return x.b > y.b;
  } };
  std::priority_queue<hent, std::vector<hent>, hcmp> heap;

  typename kd_tree<D>::best_t tb;
  auto compute_nn = [&](int a) -> void {
    ++g_recomputes;
    const double * pa = cpos.data() + (size_t)a*D;
    double ma = cmass[(size_t)a];
    tree.query(pa, ma, a, tb);
    double bd = tb.d; int bid = tb.id;
    for (int e : pending) {
      if (!alive[(size_t)e] || e == a) continue;
      const double * q = cpos.data() + (size_t)e*D;
      double s = 0;
      for (int k = 0; k < D; ++k) { double df = pa[k]-q[k]; s += df*df; }
      double d = s*ma*cmass[(size_t)e]/(ma+cmass[(size_t)e]);
      if (d < bd || (d == bd && (bid < 0 || e < bid))) { bd = d; bid = e; }
    }
    nn_d[(size_t)a] = bd; nn_id[(size_t)a] = bid;
    if (bid >= 0) heap.push({bd, a, bid});
  };

  for (int i = 0; i < M; ++i) compute_nn(i);
  int active = M, next_id = M;
  while (active > 1) {
    if (heap.empty()) { std::fprintf(stderr, "heap empty (active=%d)\n", active); std::abort(); }
    hent e = heap.top(); heap.pop();
    if (!alive[(size_t)e.a]) continue;
    if (nn_id[(size_t)e.a] != e.b || nn_d[(size_t)e.a] != e.d) continue;  // superseded
    if (!alive[(size_t)e.b]) { compute_nn(e.a); continue; }
    int a = e.a, b = e.b;
    if (a > b) std::swap(a, b);           // canonical: cluster with smaller id first
    double ma = cmass[(size_t)a], mb = cmass[(size_t)b];
    double w1 = ma/(ma+mb), w2 = mb/(ma+mb);
    int nn = next_id++;
    double * np = cpos.data() + (size_t)nn*D;
    const double * pa = cpos.data() + (size_t)a*D;
    const double * pb = cpos.data() + (size_t)b*D;
    for (int d = 0; d < D; ++d) np[d] = pa[d]*w1 + pb[d]*w2;
    cmass[(size_t)nn] = ma + mb;
    int n1 = (int)label[(size_t)a], n2 = (int)label[(size_t)b];
    int lo = std::min(n1,n2), hi = std::max(n1,n2);
    double s1 = n1 < N ? 1.0 : Z[(size_t)(n1-N)*4+3];
    double s2 = n2 < N ? 1.0 : Z[(size_t)(n2-N)*4+3];
    Z.push_back((double)lo); Z.push_back((double)hi);
    Z.push_back(std::sqrt(2.0*e.d)); Z.push_back(s1+s2);
    label[(size_t)nn] = N + row; ++row;
    alive[(size_t)a] = 0; alive[(size_t)b] = 0; alive[(size_t)nn] = 1;
    pending.push_back(nn);
    --active;
    compute_nn(nn);
    const int limit = std::max(32, active/8);
    if ((int)pending.size() > limit) {
      snap.clear();
      for (int t = 0; t < cap; ++t) if (alive[(size_t)t]) snap.push_back(t);
      tree.build(snap);
      pending.clear();
    }
  }
}

} // namespace wf

int main(int argc, char ** argv) {
  if (argc < 4) { std::fprintf(stderr, "usage: v8 <csv> <dim> <out>\n"); return 2; }
  int dim = std::atoi(argv[2]);
  FILE * f = std::fopen(argv[1], "r");
  if (!f) { std::perror("open"); return 2; }
  std::vector<double> X; X.reserve(1<<20);
  {
    char line[1<<16];
    while (std::fgets(line, sizeof line, f)) {
      char * p = std::strchr(line, ',');
      if (!p) continue;
      ++p;
      for (int k = 0; k < dim; ++k) {
        char * e; double v = std::strtod(p, &e);
        if (e == p) break;
        X.push_back(v); p = e; if (*p == ',') ++p;
      }
    }
    std::fclose(f);
  }
  int n = (int)(X.size()/dim);
  auto t0 = std::chrono::steady_clock::now();
  std::vector<double> Z;
  int nd = 0;
  if (dim == 2) wf::ward_greedy<2>(X.data(), n, Z, nd);
  else if (dim == 3) wf::ward_greedy<3>(X.data(), n, Z, nd);
  else if (dim == 4) wf::ward_greedy<4>(X.data(), n, Z, nd);
  else if (dim == 5) wf::ward_greedy<5>(X.data(), n, Z, nd);
  else { std::fprintf(stderr, "unsupported dim\n"); return 2; }
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o = std::fopen(argv[3], "w");
  for (int t = 0; t < n-1; ++t)
    std::fprintf(o, "%.0f %.0f %.17g %.0f\n", Z[(size_t)t*4], Z[(size_t)t*4+1], Z[(size_t)t*4+2], Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr, "v8 n=%d dim=%d distinct=%d time=%.4f q=%lld eval=%lld recompute=%lld rebuild=%lld\n", n, dim, nd, dt, wf::g_queries, wf::g_evals, wf::g_recomputes, wf::g_rebuilds);
  return 0;
}

// v7: exact Ward for low-dimensional vector data via NN-chain + kd-tree.
// Prototype harness: reads "<group>,x0,..." CSV, writes SciPy linkage rows.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace wf {

template <int D>
struct kd_tree {
  struct node {
    double lo[D], hi[D];
    double minsz;
    int left, right;
    int start, end;     // leaf range in perm (snapshot order)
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
    best.d = std::numeric_limits<double>::infinity();
    best.id = -1;
    if (root < 0) return;
    struct item { int n; double lb; };
    item st[512];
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
static void ward_chain(const double * X, int N, std::vector<double> & Z, int & distinct_out) {
  typedef std::vector<long long> key_t;
  struct key_hash {
    size_t operator()(const key_t & k) const {
      size_t h = 1469598103934665603ULL;
      for (long long v : k) { h ^= (size_t)v; h *= 1099511628211ULL; }
      return h;
    }
  };
  // ---- duplicate coalescing -------------------------------------------
  std::unordered_map<key_t, int, key_hash> uniq;
  std::vector<double> pos;
  std::vector<double> mass;
  std::vector<std::vector<int>> members;
  uniq.reserve((size_t)N);
  key_t key((size_t)D);
  for (int i = 0; i < N; ++i) {
    for (int d = 0; d < D; ++d) {
      double v = X[(size_t)i*D + d];
      if (v == 0.0) v = 0.0;               // canonicalise -0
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

  Z.clear();
  Z.reserve((size_t)(N-1)*4);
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

  // ---- cluster state ----------------------------------------------------
  const int cap = 2*M - 1;
  std::vector<double> cpos((size_t)cap*D);
  std::vector<double> cmass((size_t)cap, 0.0);
  std::vector<unsigned char> alive((size_t)cap, 0);
  for (int i = 0; i < M; ++i) {
    for (int d = 0; d < D; ++d) cpos[(size_t)i*D + d] = pos[(size_t)i*D + d];
    cmass[(size_t)i] = mass[(size_t)i];
    alive[(size_t)i] = 1;
  }

  std::vector<int> snap;          // ids in tree snapshot
  std::vector<int> pending;       // ids added since last build
  snap.reserve(M); pending.reserve(64);
  for (int i = 0; i < M; ++i) snap.push_back(i);

  kd_tree<D> tree;
  tree.set_data(cpos.data(), cmass.data(), alive.data());
  tree.build(snap);

  std::vector<int> chain;
  chain.reserve(1024);
  typename kd_tree<D>::best_t treebest;

  int active = M;
  int next_id = M;
  int start = 0;
  auto exact_nn = [&](int a) -> int {
    const double * pa = cpos.data() + (size_t)a*D;
    double ma = cmass[(size_t)a];
    tree.query(pa, ma, a, treebest);
    double bd = treebest.d;
    int bid = treebest.id;
    for (int e : pending) {
      if (!alive[(size_t)e] || e == a) continue;
      const double * q = cpos.data() + (size_t)e*D;
      double s = 0;
      for (int k = 0; k < D; ++k) { double df = pa[k] - q[k]; s += df*df; }
      double d = s * ma * cmass[(size_t)e] / (ma + cmass[(size_t)e]);
      if (d < bd || (d == bd && (bid < 0 || e < bid))) { bd = d; bid = e; }
    }
    return bid;
  };

  while (active > 1) {
    while (start < cap && !alive[(size_t)start]) ++start;
    if (chain.empty()) chain.push_back(start);
    int a = chain.back();
    int b = exact_nn(a);
    if (b < 0) { std::fprintf(stderr, "NN failure (active=%d)\n", active); std::abort(); }
    if (chain.size() >= 2 && b == chain[chain.size()-2]) {
      int i = a, j = b;
      double mi = cmass[(size_t)i], mj = cmass[(size_t)j];
      double w1 = mi/(mi+mj), w2 = mj/(mi+mj);
      int nn = next_id++;
      double * np = cpos.data() + (size_t)nn*D;
      const double * pi = cpos.data() + (size_t)i*D;
      const double * pj = cpos.data() + (size_t)j*D;
      for (int d = 0; d < D; ++d) np[d] = pi[d]*w1 + pj[d]*w2;
      cmass[(size_t)nn] = mi + mj;
      // distance of the merged pair
      double s = 0;
      for (int d = 0; d < D; ++d) { double df = pi[d] - pj[d]; s += df*df; }
      double dist = s * mi * mj / (mi + mj);
      double h = std::sqrt(2.0 * dist);
      int n1 = (int)label[(size_t)i], n2 = (int)label[(size_t)j];
      int lo = std::min(n1, n2), hi = std::max(n1, n2);
      double s1 = n1 < N ? 1.0 : Z[(size_t)(n1-N)*4+3];
      double s2 = n2 < N ? 1.0 : Z[(size_t)(n2-N)*4+3];
      Z.push_back((double)lo); Z.push_back((double)hi);
      Z.push_back(h); Z.push_back(s1+s2);
      label[(size_t)nn] = N + row; ++row;
      alive[(size_t)i] = 0; alive[(size_t)j] = 0; alive[(size_t)nn] = 1;
      pending.push_back(nn);
      --active;
      chain.resize(chain.size() - 2);
      const int limit = std::max(32, active/8);
      if ((int)pending.size() > limit) {
        snap.clear();
        for (int t = 0; t < cap; ++t) if (alive[(size_t)t]) snap.push_back(t);
        tree.build(snap);
        pending.clear();
      }
      if (!chain.empty() && !alive[(size_t)chain.back()]) chain.clear();
    } else {
      chain.push_back(b);
      if (chain.size() > (size_t)4*M + 64) {
        std::fprintf(stderr, "chain runaway\n"); std::abort();
      }
    }
  }
}

} // namespace wf

int main(int argc, char ** argv) {
  if (argc < 4) { std::fprintf(stderr, "usage: v7 <csv> <dim> <out>\n"); return 2; }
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
  if (dim == 2) wf::ward_chain<2>(X.data(), n, Z, nd);
  else if (dim == 3) wf::ward_chain<3>(X.data(), n, Z, nd);
  else if (dim == 4) wf::ward_chain<4>(X.data(), n, Z, nd);
  else if (dim == 5) wf::ward_chain<5>(X.data(), n, Z, nd);
  else { std::fprintf(stderr, "unsupported dim\n"); return 2; }
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o = std::fopen(argv[3], "w");
  for (int t = 0; t < n-1; ++t)
    std::fprintf(o, "%.0f %.0f %.17g %.0f\n", Z[(size_t)t*4], Z[(size_t)t*4+1], Z[(size_t)t*4+2], Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr, "v7 n=%d dim=%d distinct=%d time=%.4f\n", n, dim, nd, dt);
  return 0;
}

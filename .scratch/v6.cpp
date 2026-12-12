// v6: exact Ward for low-dimensional vector data via NN-chain + dynamic kd-tree.
// Prototype harness: reads "<group>,x0,..." CSV, writes SciPy linkage rows.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace wf {

typedef int idx;

static inline bool tree_stale(int dead, int active) {
  return dead > 64 + active/2;
}

template <int D>
struct kd_tree {
  struct node {
    double lo[D], hi[D];
    double minsz;      // min cluster mass in subtree
    int left, right;   // -1 for leaf
    int start, end;    // leaf range in perm
    double splitval;
    int splitdim;
  };

  // Entries are addressed by cluster id (0 .. cap-1).
  const double * ep;   // cap*D positions
  const double * em;   // cap masses
  const unsigned char * ealive;
  int cap;

  std::vector<node> nodes;
  std::vector<int> perm;
  int root;
  int leafsize;

  kd_tree() : ep(0), em(0), ealive(0), cap(0), root(-1), leafsize(16) {}

  void set_data(const double * p, const double * m, const unsigned char * a, int c) {
    ep = p; em = m; ealive = a; cap = c;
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
    if (hi - lo <= leafsize) {
      nd.start = lo; nd.end = hi;
      return id;
    }
    int dim = 0; double spread = -1;
    for (int k = 0; k < D; ++k) {
      double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    int mid = (lo + hi) >> 1;
    std::nth_element(ids + lo, ids + mid, ids + hi, [&](int a, int b) {
      return ep[(size_t)a*D + dim] < ep[(size_t)b*D + dim];
    });
    nodes[id].splitdim = dim;
    nodes[id].splitval = ep[(size_t)ids[mid]*D + dim];
    int l = build_rec(ids, lo, mid);
    int r = build_rec(ids, mid, hi);
    nodes[id].left = l; nodes[id].right = r;
    return id;
  }

  void rebuild(const std::vector<int> & alive_ids) {
    nodes.clear();
    perm.assign(alive_ids.begin(), alive_ids.end());
    root = -1;
    if (perm.empty()) return;
    // reserve a full binary tree's nodes to avoid repeated reallocation
    nodes.reserve((size_t)perm.size()/leafsize*2 + 8);
    std::vector<int> ids(perm);
    root = build_rec(ids.data(), 0, (int)ids.size());
    perm.swap(ids);
  }

  void insert(int e) {
    if (root < 0) {
      nodes.clear();
      node nd;
      nd.left = nd.right = -1; nd.splitdim = -1; nd.splitval = 0;
      for (int k = 0; k < D; ++k) { nd.lo[k] = ep[(size_t)e*D+k]; nd.hi[k] = ep[(size_t)e*D+k]; }
      nd.minsz = em[e];
      nd.start = 0; nd.end = 1;
      nodes.push_back(nd);
      perm.assign(1, e);
      root = 0;
      return;
    }
    const double * p = ep + (size_t)e*D;
    int cur = root;
    // Expand boxes along the path, then insert into leaf.
    std::vector<int> path;
    path.reserve(48);
    while (true) {
      node & nd = nodes[cur];
      for (int k = 0; k < D; ++k) {
        if (p[k] < nd.lo[k]) nd.lo[k] = p[k];
        if (p[k] > nd.hi[k]) nd.hi[k] = p[k];
      }
      if (em[e] < nd.minsz) nd.minsz = em[e];
      if (nd.left < 0) {
        // leaf: append to perm's leaf range
        // Inserting into the middle of perm requires shifting; instead append at end
        // and extend the leaf's [start,end) to cover the appended element.
        if (nd.end == (int)perm.size()) {
          perm.push_back(e);
          nd.end = (int)perm.size();
        } else {
          perm.insert(perm.begin() + nd.end, e);
          nd.end += 1;
          // fix ranges of subsequent leaves
          // (rare path; handled by rebuild threshold)
          for (size_t t = 0; t < nodes.size(); ++t) {
            node & o = nodes[t];
            if (o.left < 0 && o.start >= nd.end) { o.start += 1; o.end += 1; }
          }
        }
        if (nd.end - nd.start > 2*leafsize) split_leaf(cur);
        return;
      }
      cur = (p[nd.splitdim] < nd.splitval) ? nd.left : nd.right;
    }
  }

  void split_leaf(int id) {
    node & nd = nodes[id];
    int * ids = perm.data() + nd.start;
    int n = nd.end - nd.start;
    int dim = 0; double spread = -1;
    for (int k = 0; k < D; ++k) {
      double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    int mid = n >> 1;
    std::nth_element(ids, ids + mid, ids + n, [&](int a, int b) {
      return ep[(size_t)a*D + dim] < ep[(size_t)b*D + dim];
    });
    double sv = ep[(size_t)ids[mid]*D + dim];
    int l = (int)nodes.size(); nodes.push_back(node());
    int r = (int)nodes.size(); nodes.push_back(node());
    for (int t = 0; t < 2; ++t) {
      node & c = nodes[l + t];
      c.left = c.right = -1; c.splitdim = -1; c.splitval = 0;
      for (int k = 0; k < D; ++k) { c.lo[k] = 1e300; c.hi[k] = -1e300; }
      c.minsz = std::numeric_limits<double>::infinity();
    }
    nodes[l].start = nd.start; nodes[l].end = nd.start + mid;
    nodes[r].start = nd.start + mid; nodes[r].end = nd.end;
    for (int t = 0; t < 2; ++t) {
      node & c = nodes[l + t];
      for (int i = c.start; i < c.end; ++i) {
        int e = perm[i];
        const double * p = ep + (size_t)e*D;
        for (int k = 0; k < D; ++k) {
          if (p[k] < c.lo[k]) c.lo[k] = p[k];
          if (p[k] > c.hi[k]) c.hi[k] = p[k];
        }
        if (em[e] < c.minsz) c.minsz = em[e];
      }
    }
    nd.left = l; nd.right = r; nd.splitdim = dim; nd.splitval = sv;
    nd.minsz = std::min(nodes[l].minsz, nodes[r].minsz);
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
    item st[256];
    int sp = 0;
    st[sp].n = root; st[sp].lb = -1; ++sp;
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
          if (d < best.d || (d == best.d && (best.id < 0 || e < best.id))) { best.d = d; best.id = e; }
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
static void ward_chain(const double * X, int N, std::vector<double> & Z,
                       int & distinct_out, double & t_coalesce, double & t_build,
                       double & t_loop) {
  // ---- coalesce exact duplicates ----------------------------------------
  typedef std::vector<long long> key_t;
  struct key_hash {
    size_t operator()(const key_t & k) const {
      size_t h = 1469598103934665603ULL;
      for (long long v : k) { h ^= (size_t)v; h *= 1099511628211ULL; }
      return h;
    }
  };
  std::unordered_map<key_t, int, key_hash> uniq;
  std::vector<double> pos;      // distinct centroids
  std::vector<double> mass;     // distinct masses
  std::vector<std::vector<int>> members;
  uniq.reserve((size_t)N*2);
  key_t key((size_t)D);
  for (int i = 0; i < N; ++i) {
    for (int d = 0; d < D; ++d) {
      double v = X[(size_t)i*D + d];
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
  std::vector<double> label((size_t)2*M + 2);
  int row = 0;
  // zero-height merges inside duplicate groups, chained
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

  // ---- cluster state -----------------------------------------------------
  int cap = 2*M - 1;                       // cluster ids: 0..M-1 originals, then new
  std::vector<double> cpos((size_t)cap*D);
  std::vector<double> cmass((size_t)cap);
  std::vector<unsigned char> alive((size_t)cap, 0);
  for (int i = 0; i < M; ++i) {
    for (int d = 0; d < D; ++d) cpos[(size_t)i*D + d] = pos[(size_t)i*D + d];
    cmass[(size_t)i] = mass[(size_t)i];
    alive[(size_t)i] = 1;
  }
  std::vector<int> alive_ids; alive_ids.reserve(M);
  for (int i = 0; i < M; ++i) alive_ids.push_back(i);

  kd_tree<D> tree;
  tree.set_data(cpos.data(), cmass.data(), alive.data(), cap);
  alive_ids.clear();
  for (int i = 0; i < M; ++i) if (alive[i]) alive_ids.push_back(i);
  tree.rebuild(alive_ids);

  // ---- NN chain ----------------------------------------------------------
  int active = M;
  int next_id = M;
  int dead = 0;
  std::vector<int> chain;
  chain.reserve(1024);
  typename kd_tree<D>::best_t best;

  // start pointer: lowest active id
  int start = 0;
  int merges_left = M - 1;
  (void)merges_left;
  while (active > 1) {
    while (start < cap && !alive[start]) ++start;
    if (chain.empty()) chain.push_back(start);
    int a = chain.back();
    tree.query(cpos.data() + (size_t)a*D, cmass[a], a, best);
    int b = best.id;
    if (b < 0) { std::fprintf(stderr, "NN failure\n"); std::abort(); }
    if (chain.size() >= 2 && b == chain[chain.size()-2]) {
      // merge a and b
      int i = a, j = b;
      double mi = cmass[i], mj = cmass[j];
      double w1 = mi/(mi+mj), w2 = mj/(mi+mj);
      int nn = next_id++;
      double * np = cpos.data() + (size_t)nn*D;
      const double * pi = cpos.data() + (size_t)i*D;
      const double * pj = cpos.data() + (size_t)j*D;
      for (int d = 0; d < D; ++d) np[d] = pi[d]*w1 + pj[d]*w2;
      cmass[(size_t)nn] = mi + mj;
      double h = std::sqrt(2.0 * best.d);
      int n1 = (int)label[(size_t)i], n2 = (int)label[(size_t)j];
      int lo = std::min(n1, n2), hi = std::max(n1, n2);
      double s1 = n1 < N ? 1.0 : Z[(size_t)(n1-N)*4+3];
      double s2 = n2 < N ? 1.0 : Z[(size_t)(n2-N)*4+3];
      Z.push_back((double)lo); Z.push_back((double)hi);
      Z.push_back(h); Z.push_back(s1+s2);
      label[(size_t)nn] = N + row; ++row;
      alive[(size_t)i] = 0; alive[(size_t)j] = 0; alive[(size_t)nn] = 1;
      dead += 2;
      tree.insert(nn);
      --active;
      chain.resize(chain.size() - 2);
      if (!chain.empty() && !alive[chain.back()]) chain.clear();
      if (tree_stale(dead, active)) {
        alive_ids.clear();
        for (int t = 0; t < cap; ++t) if (alive[t]) alive_ids.push_back(t);
        tree.rebuild(alive_ids);
        dead = 0;
      }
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
  if (argc < 4) { std::fprintf(stderr, "usage: v6 <csv> <dim> <out>\n"); return 2; }
  int dim = std::atoi(argv[2]);
  FILE * f = std::fopen(argv[1], "r");
  if (!f) { std::perror("open"); return 2; }
  std::vector<double> X; X.reserve(1<<20);
  {
    char line[1<<16];
    int n = 0;
    while (std::fgets(line, sizeof line, f)) {
      char * p = std::strchr(line, ',');
      if (!p) continue;
      ++p;
      for (int k = 0; k < dim; ++k) {
        char * e; double v = std::strtod(p, &e);
        if (e == p) break;
        X.push_back(v); p = e; if (*p == ',') ++p;
      }
      ++n;
      if (argc > 4) {}
    }
    std::fclose(f);
  }
  int n = (int)(X.size()/dim);
  auto t0 = std::chrono::steady_clock::now();
  std::vector<double> Z;
  int nd = 0; double tc = 0, tb = 0, tl = 0;
  if (dim == 2) wf::ward_chain<2>(X.data(), n, Z, nd, tc, tb, tl);
  else if (dim == 3) wf::ward_chain<3>(X.data(), n, Z, nd, tc, tb, tl);
  else { std::fprintf(stderr, "unsupported dim\n"); return 2; }
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o = std::fopen(argv[3], "w");
  for (int t = 0; t < n-1; ++t)
    std::fprintf(o, "%.0f %.0f %.17g %.0f\n", Z[(size_t)t*4], Z[(size_t)t*4+1], Z[(size_t)t*4+2], Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr, "v6 n=%d dim=%d distinct=%d time=%.4f\n", n, dim, nd, dt);
  return 0;
}

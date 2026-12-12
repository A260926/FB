// v9: exact greedy Ward for low-dimensional vector data.
//  - exact duplicate coalescing (zero-height merges may be reordered, as allowed)
//  - one dynamic kd-tree over active cluster centroids (insertion + lazy deletion)
//  - indexed min-heap of per-cluster nearest-neighbour lower bounds
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace wf {

static long long g_q = 0, g_eval = 0, g_rebuild = 0, g_ins = 0;

template <int D>
struct dyn_kd {
  struct node {
    double lo[D], hi[D];
    double minsz;
    int left, right;      // -1 leaf
    int dim;
    double val;
    std::vector<int> items;   // leaf only
  };
  const double * ep;
  const double * em;
  const unsigned char * ealive;
  int leafmax;
  std::vector<node> nodes;
  int root;

  dyn_kd() : ep(0), em(0), ealive(0), leafmax(16), root(-1) {}
  void set_data(const double * p, const double * m, const unsigned char * a) {
    ep = p; em = m; ealive = a;
  }

  int new_leaf() {
    int id = (int)nodes.size();
    nodes.push_back(node());
    node & nd = nodes[id];
    nd.left = nd.right = -1; nd.dim = -1; nd.val = 0;
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minsz = std::numeric_limits<double>::infinity();
    return id;
  }
  void fit(node & nd, const std::vector<int> & its) const {
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minsz = std::numeric_limits<double>::infinity();
    for (int e : its) {
      const double * p = ep + (size_t)e*D;
      for (int k = 0; k < D; ++k) {
        if (p[k] < nd.lo[k]) nd.lo[k] = p[k];
        if (p[k] > nd.hi[k]) nd.hi[k] = p[k];
      }
      if (em[e] < nd.minsz) nd.minsz = em[e];
    }
  }

  void clear() { nodes.clear(); root = -1; }

  // full rebuild over the given ids (all alive)
  int build_rec(std::vector<int> & ids, int lo, int hi) {
    int id = new_leaf();
    node & nd = nodes[id];
    for (int t = lo; t < hi; ++t) {
      int e = ids[t];
      const double * p = ep + (size_t)e*D;
      for (int k = 0; k < D; ++k) {
        if (p[k] < nd.lo[k]) nd.lo[k] = p[k];
        if (p[k] > nd.hi[k]) nd.hi[k] = p[k];
      }
      if (em[e] < nd.minsz) nd.minsz = em[e];
    }
    if (hi - lo <= leafmax) { nd.items.assign(ids.begin()+lo, ids.begin()+hi); return id; }
    int dim = 0; double spread = -1;
    for (int k = 0; k < D; ++k) {
      double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    int mid = (lo + hi) >> 1;
    std::nth_element(ids.begin()+lo, ids.begin()+mid, ids.begin()+hi,
                     [&](int a, int b) { return ep[(size_t)a*D+dim] < ep[(size_t)b*D+dim]; });
    nd.dim = dim;
    nd.val = ep[(size_t)ids[mid]*D + dim];
    int l = build_rec(ids, lo, mid);
    int r = build_rec(ids, mid, hi);
    nodes[id].left = l; nodes[id].right = r;
    return id;
  }
  void rebuild(const std::vector<int> & ids) {
    ++g_rebuild;
    clear();
    if (ids.empty()) return;
    std::vector<int> tmp(ids);
    root = build_rec(tmp, 0, (int)tmp.size());
  }

  void split_leaf(int id) {
    node & nd = nodes[id];
    std::vector<int> its;
    its.swap(nd.items);
    int n = (int)its.size();
    int dim = 0; double spread = -1;
    for (int k = 0; k < D; ++k) {
      double s = nd.hi[k] - nd.lo[k];
      if (s > spread) { spread = s; dim = k; }
    }
    int mid = n >> 1;
    std::nth_element(its.begin(), its.begin()+mid, its.end(),
                     [&](int a, int b) { return ep[(size_t)a*D+dim] < ep[(size_t)b*D+dim]; });
    double sv = ep[(size_t)its[mid]*D + dim];
    int l = new_leaf(), r = new_leaf();
    nodes[l].items.assign(its.begin(), its.begin()+mid);
    nodes[r].items.assign(its.begin()+mid, its.end());
    fit(nodes[l], nodes[l].items);
    fit(nodes[r], nodes[r].items);
    node & p = nodes[id];
    p.left = l; p.right = r; p.dim = dim; p.val = sv;
    p.minsz = std::min(nodes[l].minsz, nodes[r].minsz);
    p.items.clear();
    // note: p.lo/hi are a superset of the children's boxes (valid pruner)
  }

  void insert(int e) {
    ++g_ins;
    if (root < 0) { root = new_leaf(); nodes[root].items.push_back(e); fit(nodes[root], nodes[root].items); return; }
    const double * p = ep + (size_t)e*D;
    int cur = root;
    while (true) {
      node & nd = nodes[cur];
      for (int k = 0; k < D; ++k) {
        if (p[k] < nd.lo[k]) nd.lo[k] = p[k];
        if (p[k] > nd.hi[k]) nd.hi[k] = p[k];
      }
      if (em[e] < nd.minsz) nd.minsz = em[e];
      if (nd.left < 0) {
        nd.items.push_back(e);
        if ((int)nd.items.size() > 2*leafmax) split_leaf(cur);
        return;
      }
      cur = (p[nd.dim] < nd.val) ? nd.left : nd.right;
    }
  }

  struct best_t { double d; int id; };
  inline double box_lb(const double * p, double m, const node & nd) const {
    double r2 = 0;
    for (int k = 0; k < D; ++k) {
      double v = p[k];
      if (v < nd.lo[k]) { double g = nd.lo[k]-v; r2 += g*g; }
      else if (v > nd.hi[k]) { double g = v-nd.hi[k]; r2 += g*g; }
    }
    double mm = nd.minsz;
    return r2 * m * mm / (m + mm);
  }
  void query(const double * p, double m, int self, best_t & best) const {
    ++g_q;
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
        for (int e : nd.items) {
          if (!ealive[e] || e == self) continue;
          ++g_eval;
          const double * q = ep + (size_t)e*D;
          double s = 0;
          for (int k = 0; k < D; ++k) { double df = p[k]-q[k]; s += df*df; }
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
static void ward_greedy(const double * X, int N, std::vector<double> & Z, int & distinct_out) {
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
      Z.push_back(0.0); Z.push_back((double)(t+1));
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
    for (int d = 0; d < D; ++d) cpos[(size_t)i*D+d] = pos[(size_t)i*D+d];
    cmass[(size_t)i] = mass[(size_t)i];
    alive[(size_t)i] = 1;
  }

  dyn_kd<D> tree;
  tree.set_data(cpos.data(), cmass.data(), alive.data());
  {
    std::vector<int> ids;
    ids.reserve(M);
    for (int i = 0; i < M; ++i) ids.push_back(i);
    tree.rebuild(ids);
  }

  // ---- indexed min-heap over clusters ----------------------------------
  // key[a] = cached distance to nn_id[a] (a lower bound for a's true NN)
  std::vector<double> key_((size_t)cap, std::numeric_limits<double>::infinity());
  std::vector<int> nn_id((size_t)cap, -1);
  std::vector<int> hpos((size_t)cap, -1);  // position in heap, -1 absent
  std::vector<int> heap;                   // cluster ids
  heap.reserve(M);

  auto sift_down = [&](int i) {
    int n = (int)heap.size();
    while (true) {
      int l = 2*i+1, r = l+1, s = i;
      if (l < n && key_[(size_t)heap[l]] < key_[(size_t)heap[s]]) s = l;
      if (r < n && key_[(size_t)heap[r]] < key_[(size_t)heap[s]]) s = r;
      if (s == i) break;
      std::swap(heap[i], heap[s]);
      hpos[(size_t)heap[i]] = i; hpos[(size_t)heap[s]] = s;
      i = s;
    }
  };
  auto sift_up = [&](int i) {
    while (i > 0) {
      int p = (i-1)>>1;
      if (!(key_[(size_t)heap[i]] < key_[(size_t)heap[p]])) break;
      std::swap(heap[i], heap[p]);
      hpos[(size_t)heap[i]] = i; hpos[(size_t)heap[p]] = p;
      i = p;
    }
  };
  auto heap_set = [&](int a, double k, int b) {
    key_[(size_t)a] = k; nn_id[(size_t)a] = b;
    int i = hpos[(size_t)a];
    if (i < 0) {
      i = (int)heap.size();
      heap.push_back(a); hpos[(size_t)a] = i;
      sift_up(i);
    } else {
      sift_up(i);
      sift_down(hpos[(size_t)a]);
    }
  };

  typename dyn_kd<D>::best_t tb;
  auto compute_nn = [&](int a) {
    tree.query(cpos.data() + (size_t)a*D, cmass[(size_t)a], a, tb);
    heap_set(a, tb.d, tb.id);
  };
  for (int i = 0; i < M; ++i) compute_nn(i);

  int active = M, next_id = M, dead = 0;
  int dead_limit = std::max(1024, M/2);
  while (active > 1) {
    if (heap.empty()) { std::fprintf(stderr, "heap empty\n"); std::abort(); }
    int a = heap[0];
    int b = nn_id[(size_t)a];
    if (!alive[(size_t)b]) { compute_nn(a); continue; }
    // pop a
    {
      int last = heap.back(); heap.pop_back();
      hpos[(size_t)a] = -1;
      if (!heap.empty()) {
        heap[0] = last; hpos[(size_t)last] = 0;
        sift_down(0);
      }
    }
    if (!alive[(size_t)a]) continue;
    // merge a, b (order irrelevant for the arithmetic used below)
    double ma = cmass[(size_t)a], mb = cmass[(size_t)b];
    int nn = next_id++;
    double * np = cpos.data() + (size_t)nn*D;
    const double * pa = cpos.data() + (size_t)a*D;
    const double * pb = cpos.data() + (size_t)b*D;
    for (int d = 0; d < D; ++d)
      np[d] = (pa[d]*ma + pb[d]*mb) / (ma + mb);
    cmass[(size_t)nn] = ma + mb;

    double s = 0;
    for (int d = 0; d < D; ++d) { double df = pa[d]-pb[d]; s += df*df; }
    double dist = s*ma*mb/(ma+mb);
    double h = std::sqrt(2.0*dist);

    int n1 = (int)label[(size_t)a], n2 = (int)label[(size_t)b];
    int lo = std::min(n1, n2), hi = std::max(n1, n2);
    double s1 = n1 < N ? 1.0 : Z[(size_t)(n1-N)*4+3];
    double s2 = n2 < N ? 1.0 : Z[(size_t)(n2-N)*4+3];
    Z.push_back((double)lo); Z.push_back((double)hi);
    Z.push_back(h); Z.push_back(s1+s2);
    label[(size_t)nn] = N + row; ++row;

    alive[(size_t)a] = 0; alive[(size_t)b] = 0; alive[(size_t)nn] = 1;
    dead += 2;
    ++active;
    active -= 2;
    tree.insert(nn);
    compute_nn(nn);
    if (dead > dead_limit) {
      std::vector<int> ids;
      ids.reserve(active);
      for (int t = 0; t < cap; ++t) if (alive[(size_t)t]) ids.push_back(t);
      tree.rebuild(ids);
      dead = 0;
      dead_limit = std::max(1024, active/2);
    }
  }
}

} // namespace wf

int main(int argc, char ** argv) {
  if (argc < 4) { std::fprintf(stderr, "usage: v9 <csv> <dim> <out>\n"); return 2; }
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
  std::fprintf(stderr, "v9 n=%d dim=%d distinct=%d time=%.4f q=%lld eval=%lld ins=%lld rebuild=%lld\n",
               n, dim, nd, dt, wf::g_q, wf::g_eval, wf::g_ins, wf::g_rebuild);
  return 0;
}

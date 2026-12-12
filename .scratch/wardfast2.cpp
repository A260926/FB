// Prototype 2: exact greedy Ward on vector data with dynamic kd-tree NN search.
// Mirrors fastcluster's generic_linkage_vector<METHOD_VECTOR_WARD>: at every step
// merge the globally nearest pair; only rows i<j are considered and the merged
// cluster lives in row j.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <queue>
#include <string>
#include <vector>

static long long g_queries = 0, g_visits = 0, g_leafevals = 0, g_rebuilds = 0, g_invalid = 0;
static int g_leafcap = 8, g_leafmax = 24;
static bool g_verify = false;

template <int D>
struct Kd {
  struct Entry {
    double pos[D];
    double mass;
    int row;
    bool alive;
  };
  struct Node {
    double lo[D], hi[D];
    double minmass;
    int left, right, splitdim;
    std::vector<int> items;   // leaf only
  };
  std::vector<Entry> E;
  std::vector<Node> N;
  int root = -1;
  int live = 0;
  int dead = 0;

  int add_entry(const double * p, double m, int row) {
    Entry e;
    for (int k = 0; k < D; ++k) e.pos[k] = p[k];
    e.mass = m; e.row = row; e.alive = true;
    E.push_back(e);
    return (int)E.size()-1;
  }

  void bbox_from_items(Node & nd, const std::vector<int> & it) const {
    for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
    nd.minmass = std::numeric_limits<double>::infinity();
    for (int id : it) {
      const Entry & e = E[id];
      for (int k = 0; k < D; ++k) {
        if (e.pos[k] < nd.lo[k]) nd.lo[k] = e.pos[k];
        if (e.pos[k] > nd.hi[k]) nd.hi[k] = e.pos[k];
      }
      if (e.mass < nd.minmass) nd.minmass = e.mass;
    }
  }

  int build_rec(std::vector<int> & ids, int lo, int hi) {
    int id = (int)N.size();
    N.push_back(Node());
    {
      Node & nd = N[id];
      for (int k = 0; k < D; ++k) { nd.lo[k] = 1e300; nd.hi[k] = -1e300; }
      nd.minmass = std::numeric_limits<double>::infinity();
      nd.left = nd.right = -1; nd.splitdim = -1;
      for (int t = lo; t < hi; ++t) {
        const Entry & e = E[ids[t]];
        for (int k = 0; k < D; ++k) {
          if (e.pos[k] < nd.lo[k]) nd.lo[k] = e.pos[k];
          if (e.pos[k] > nd.hi[k]) nd.hi[k] = e.pos[k];
        }
        if (e.mass < nd.minmass) nd.minmass = e.mass;
      }
    }
    if (hi - lo <= g_leafcap) {
      N[id].items.assign(ids.begin()+lo, ids.begin()+hi);
      return id;
    }
    int dim = 0; double best = -1;
    for (int k = 0; k < D; ++k) {
      double s = N[id].hi[k]-N[id].lo[k];
      if (s > best) { best = s; dim = k; }
    }
    int mid = (lo+hi)>>1;
    std::nth_element(ids.begin()+lo, ids.begin()+mid, ids.begin()+hi,
                     [&](int a, int b){ return E[a].pos[dim] < E[b].pos[dim]; });
    int l = build_rec(ids, lo, mid);
    int r = build_rec(ids, mid, hi);
    N[id].left = l; N[id].right = r; N[id].splitdim = dim;
    return id;
  }

  void rebuild() {
    ++g_rebuilds;
    std::vector<int> ids;
    ids.reserve(live);
    for (int i = 0; i < (int)E.size(); ++i) if (E[i].alive) ids.push_back(i);
    N.clear(); root = -1; dead = 0;
    if (ids.empty()) return;
    root = build_rec(ids, 0, (int)ids.size());
  }

  // insert live entry; update bboxes along path
  void insert(int eid) {
    if (root < 0) {
      root = (int)N.size(); N.push_back(Node());
      N[root].items.push_back(eid);
      bbox_from_items(N[root], N[root].items);
      return;
    }
    int cur = root;
    std::vector<int> path;
    while (true) {
      Node & nd = N[cur];
      const Entry & e = E[eid];
      for (int k = 0; k < D; ++k) {
        if (e.pos[k] < nd.lo[k]) nd.lo[k] = e.pos[k];
        if (e.pos[k] > nd.hi[k]) nd.hi[k] = e.pos[k];
      }
      if (e.mass < nd.minmass) nd.minmass = e.mass;
      if (nd.left < 0) {
        nd.items.push_back(eid);
        if ((int)nd.items.size() > g_leafmax) split_leaf(cur);
        return;
      }
      double splitval = 0.5*(nd.lo[nd.splitdim]+nd.hi[nd.splitdim]);
      cur = (e.pos[nd.splitdim] < splitval) ? nd.left : nd.right;
    }
  }

  void split_leaf(int id) {
    Node & nd = N[id];
    std::vector<int> its = nd.items;
    nd.items.clear();
    int dim = 0; double best = -1;
    for (int k = 0; k < D; ++k) { double s = nd.hi[k]-nd.lo[k]; if (s>best){best=s;dim=k;} }
    int mid = (int)its.size()/2;
    std::nth_element(its.begin(), its.begin()+mid, its.end(),
                     [&](int a,int b){ return E[a].pos[dim] < E[b].pos[dim]; });
    std::vector<int> lits(its.begin(), its.begin()+mid), rits(its.begin()+mid, its.end());
    int l = (int)N.size(); N.push_back(Node()); N[l].items = lits; bbox_from_items(N[l], lits);
    int r = (int)N.size(); N.push_back(Node()); N[r].items = rits; bbox_from_items(N[r], rits);
    Node & nn = N[id];
    nn.left = l; nn.right = r; nn.splitdim = dim;
    nn.minmass = std::min(N[l].minmass, N[r].minmass);
  }

  struct Best { double d; int row; };

  inline void child_lb(const Entry & q, const Node & c, double & out) const {
    double r2 = 0;
    for (int k = 0; k < D; ++k) {
      double v = q.pos[k];
      if (v < c.lo[k]) { double g = c.lo[k]-v; r2 += g*g; }
      else if (v > c.hi[k]) { double g = v-c.hi[k]; r2 += g*g; }
    }
    double mi = q.mass, mm = c.minmass;
    out = r2 * mi * mm / (mi + mm);
  }

  // nearest entry with row > rowlimit, alive, row != self; tie -> smallest row
  void query(const Entry & q, int rowlimit, Best & best) const {
    ++g_queries;
    best.d = std::numeric_limits<double>::infinity();
    best.row = std::numeric_limits<int>::max();
    if (root < 0) return;
    struct Item { int node; double lb; };
    Item st[1024];
    int sp = 0;
    st[sp].node = root; st[sp].lb = -1.0; ++sp;
    while (sp) {
      --sp;
      int nid = st[sp].node;
      if (st[sp].lb >= 0 && st[sp].lb > best.d) continue;
      ++g_visits;
      const Node & nd = N[nid];
      if (nd.left < 0) {
        for (int eid : nd.items) {
          const Entry & e = E[eid];
          if (!e.alive || e.row <= rowlimit) continue;
          ++g_leafevals;
          double sum = 0;
          for (int k = 0; k < D; ++k) { double df = q.pos[k]-e.pos[k]; sum += df*df; }
          double mi = q.mass, mj = e.mass;
          double d = sum*mi*mj/(mi+mj);
          if (d < best.d || (d == best.d && e.row < best.row)) { best.d = d; best.row = e.row; }
        }
      } else {
        double lb0, lb1;
        child_lb(q, N[nd.left], lb0);
        child_lb(q, N[nd.right], lb1);
        if (lb0 <= lb1) {
          st[sp].node = nd.right; st[sp].lb = lb1; ++sp;
          st[sp].node = nd.left; st[sp].lb = lb0; ++sp;
        } else {
          st[sp].node = nd.left; st[sp].lb = lb0; ++sp;
          st[sp].node = nd.right; st[sp].lb = lb1; ++sp;
        }
      }
    }
  }
};

template <int D>
static void ward_fast(const double * X, int N, std::vector<double> & Z) {
  typedef Kd<D> Tree;
  Tree T;
  T.E.reserve((size_t)2*N);
  std::vector<int> eid((size_t)2*N, -1);
  std::vector<double> pos((size_t)2*N*D);
  std::vector<double> mass((size_t)2*N, 1.0);
  std::vector<char> active((size_t)2*N, 0);
  std::vector<int> ver((size_t)2*N, 0);
  std::vector<int> row_repr((size_t)2*N, 0);
  for (int i = 0; i < N; ++i) {
    double * p = &pos[(size_t)i*D];
    for (int k = 0; k < D; ++k) p[k] = X[(size_t)i*D+k];
    active[i] = 1; row_repr[i] = i;
    eid[i] = T.add_entry(p, 1.0, i);
  }
  T.live = N;
  T.rebuild();
  int active_count = N;

  struct HE {
    double val;
    int row, nn, vr, vnn;
  };
  struct Cmp { bool operator()(const HE & a, const HE & b) const {
    if (a.val != b.val) return a.val > b.val;
    if (a.row != b.row) return a.row > b.row;
    return a.nn > b.nn;
  } };
  std::priority_queue<HE, std::vector<HE>, Cmp> heap;

  typename Tree::Best best;
  for (int i = 0; i < N-1; ++i) {
    const typename Tree::Entry & q = T.E[eid[i]];
    T.query(q, i, best);
    heap.push({best.d, i, best.row, 0, 0});
  }

  Z.assign((size_t)(N-1)*4, 0.0);
  int merged = 0;
  while (active_count > 1) {
    HE ent = heap.top(); heap.pop();
    if (!active[ent.row]) continue;
    if (ent.vr != ver[ent.row]) { ++g_invalid; continue; }
    // Any row whose nearest neighbor changed upstream gets a fresh heap entry,
    // but old entries stay; keep the entry live and simply recompute it if the
    // recorded partner has been invalidated or re-merged since.
    if (ent.nn < 0 || !active[ent.nn]) {
      ++g_invalid;
      const typename Tree::Entry & q = T.E[eid[ent.row]];
      T.query(q, ent.row, best);
      heap.push({best.d, ent.row, best.row, ver[ent.row], best.row<0?0:ver[best.row]});
      continue;
    }
    // If the partner's own row has since been updated (version bumped) but the
    // partner is still active, the value in ent.val may be stale. Recompute
    // exactly if our stored value is not the pair distance for this version.
    if (ent.vnn != ver[ent.nn]) {
      ++g_invalid;
      const typename Tree::Entry & q = T.E[eid[ent.row]];
      T.query(q, ent.row, best);
      heap.push({best.d, ent.row, best.row, ver[ent.row], best.row<0?0:ver[best.row]});
      continue;
    }
    int i = ent.row, j = ent.nn;
    double mi = mass[i], mj = mass[j];
    double w1 = mi/(mi+mj), w2 = mj/(mi+mj);
    double * pi = &pos[(size_t)i*D], * pj = &pos[(size_t)j*D];
    for (int k = 0; k < D; ++k) pj[k] = pi[k]*w1 + pj[k]*w2;
    mass[j] = mi+mj;
    ++ver[j];
    double h = std::sqrt(2*ent.val);
    int n1 = row_repr[i], n2 = row_repr[j];
    double s1 = n1 < N ? 1.0 : Z[(size_t)(n1-N)*4+3];
    double s2 = n2 < N ? 1.0 : Z[(size_t)(n2-N)*4+3];
    int lo = n1<n2?n1:n2, hi = n1<n2?n2:n1;
    Z[(size_t)merged*4+0] = lo;
    Z[(size_t)merged*4+1] = hi;
    Z[(size_t)merged*4+2] = h;
    Z[(size_t)merged*4+3] = s1+s2;
    row_repr[j] = N+merged;
    row_repr[i] = -1;
    ++merged;

    active[i] = 0;
    T.E[eid[i]].alive = false; T.live--;
    T.E[eid[j]].alive = false; T.live--;
    active[j] = 1;
    eid[j] = T.add_entry(pj, mass[j], j);
    T.insert(eid[j]); T.live++;
    T.dead += 2;
    active_count--;

    if (j < N-1) {
      const typename Tree::Entry & q2 = T.E[eid[j]];
      T.query(q2, j, best);
      heap.push({best.d, j, best.row, ver[j], best.row<0?0:ver[best.row]});
    }
    if (T.dead > 64 + T.live/2) T.rebuild();
  }
}

static void read_csv(const char * fn, int dim, std::vector<double> & X, int & n) {
  FILE * f = std::fopen(fn, "r");
  if (!f) { std::perror("open"); std::exit(2); }
  char line[65536];
  n = 0;
  while (std::fgets(line, sizeof line, f)) {
    char * p = std::strchr(line, ',');
    if (!p) continue;
    ++p;
    for (int k = 0; k < dim; ++k) {
      char * e; double v = std::strtod(p, &e);
      if (e == p) break;
      X.push_back(v); p = e; if (*p==',') ++p;
    }
    ++n;
  }
  std::fclose(f);
}

int main(int argc, char ** argv) {
  if (argc < 4) { std::fprintf(stderr, "usage: wardfast <csv> <dim> <out>\n"); return 2; }
  int dim = std::atoi(argv[2]);
  if (getenv("LEAFCAP")) g_leafcap = std::atoi(getenv("LEAFCAP"));
  if (getenv("LEAFMAX")) g_leafmax = std::atoi(getenv("LEAFMAX"));
  std::vector<double> X; int n;
  read_csv(argv[1], dim, X, n);
  auto t0 = std::chrono::steady_clock::now();
  std::vector<double> Z;
  switch (dim) {
    case 2: ward_fast<2>(X.data(), n, Z); break;
    case 3: ward_fast<3>(X.data(), n, Z); break;
    case 4: ward_fast<4>(X.data(), n, Z); break;
    case 5: ward_fast<5>(X.data(), n, Z); break;
    case 6: ward_fast<6>(X.data(), n, Z); break;
    default: std::fprintf(stderr, "unsupported dim\n"); return 2;
  }
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o = std::fopen(argv[3], "w");
  for (int t = 0; t < n-1; ++t)
    std::fprintf(o, "%.0f %.0f %.17g %.0f\n", Z[(size_t)t*4], Z[(size_t)t*4+1], Z[(size_t)t*4+2], Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr, "n=%d dim=%d time=%.3f q=%lld visit=%lld eval=%lld rebuild=%lld invalid=%lld\n",
               n, dim, dt, g_queries, g_visits, g_leafevals, g_rebuilds, g_invalid);
  return 0;
}

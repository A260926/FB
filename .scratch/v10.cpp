// v10: optimized exact greedy Ward for low-dimensional vector data.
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

static long long g_q = 0, g_eval = 0, g_rebuild = 0;

#ifndef LEAFMAX_V
#define LEAFMAX_V 32
#endif
template <int D>
struct dyn_kd {
  static const int LEAFMAX = LEAFMAX_V;
  struct node {
    double lo[D], hi[D];
    double minsz;
    int left, right;
    int dim;
    double val;
    int nitems;
    int items[LEAFMAX];
  };

  // SoA coordinates, by cluster id.
  const double * cd[D];
  const double * cm;
  const unsigned char * alive;
  std::vector<node> nodes;
  int root;

  dyn_kd() : root(-1) { for (int k=0;k<D;++k) cd[k]=0; cm=0; alive=0; }

  void set_data(const double * const * coords, const double * mass, const unsigned char * a) {
    for (int k=0;k<D;++k) cd[k]=coords[k];
    cm = mass; alive = a;
  }

  int make_node() {
    int id=(int)nodes.size();
    nodes.push_back(node());
    node & nd=nodes[id];
    nd.left=nd.right=-1; nd.dim=-1; nd.val=0; nd.nitems=0;
    for (int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minsz=std::numeric_limits<double>::infinity();
    return id;
  }
  inline void grow(node & nd, int e) const {
    for (int k=0;k<D;++k){double v=cd[k][e]; if(v<nd.lo[k])nd.lo[k]=v; if(v>nd.hi[k])nd.hi[k]=v;}
    if (cm[e]<nd.minsz) nd.minsz=cm[e];
  }
  void fit(node & nd, const int * its, int n) const {
    for (int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minsz=std::numeric_limits<double>::infinity();
    for (int t=0;t<n;++t) grow(nd, its[t]);
  }

  int build_rec(int * ids, int lo, int hi) {
    int id=make_node();
    node & nd=nodes[id];
    for (int t=lo;t<hi;++t) grow(nd, ids[t]);
    if (hi-lo<=LEAFMAX) {
      nd.nitems=hi-lo;
      std::memcpy(nd.items, ids+lo, sizeof(int)*(size_t)(hi-lo));
      return id;
    }
    int dim=0; double spread=-1;
    for (int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k]; if(s>spread){spread=s;dim=k;}}
    int mid=(lo+hi)>>1;
    std::nth_element(ids+lo, ids+mid, ids+hi,
                     [&](int a,int b){return cd[dim][a]<cd[dim][b];});
    nd.dim=dim; nd.val=cd[dim][ids[mid]];
    int l=build_rec(ids,lo,mid);
    int r=build_rec(ids,mid,hi);
    nodes[id].left=l; nodes[id].right=r;
    return id;
  }
  void rebuild(const std::vector<int> & ids) {
    ++g_rebuild;
    nodes.clear(); root=-1;
    if (ids.empty()) return;
    nodes.reserve((size_t)ids.size()/ (LEAFMAX/2) * 2 + 8);
    std::vector<int> tmp(ids);
    root=build_rec(tmp.data(),0,(int)tmp.size());
  }

  void split_leaf(int id) {
    node & nd=nodes[id];
    int its[2*LEAFMAX];
    int n=nd.nitems;
    std::memcpy(its, nd.items, sizeof(int)*(size_t)n);
    int dim=0; double spread=-1;
    for (int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k]; if(s>spread){spread=s;dim=k;}}
    int mid=n>>1;
    std::nth_element(its, its+mid, its+n,
                     [&](int a,int b){return cd[dim][a]<cd[dim][b];});
    double sv=cd[dim][its[mid]];
    int l=make_node(), r=make_node();
    nodes[l].nitems=mid; std::memcpy(nodes[l].items, its, sizeof(int)*(size_t)mid);
    nodes[r].nitems=n-mid; std::memcpy(nodes[r].items, its+mid, sizeof(int)*(size_t)(n-mid));
    fit(nodes[l], nodes[l].items, nodes[l].nitems);
    fit(nodes[r], nodes[r].items, nodes[r].nitems);
    node & p=nodes[id];
    p.left=l; p.right=r; p.dim=dim; p.val=sv; p.nitems=0;
    p.minsz=std::min(nodes[l].minsz,nodes[r].minsz);
  }

  void insert(int e) {
    if (root<0) {
      root=make_node();
      nodes[root].items[0]=e; nodes[root].nitems=1; fit(nodes[root], nodes[root].items, 1);
      return;
    }
    int cur=root;
    while (true) {
      node & nd=nodes[cur];
      grow(nd, e);
      if (nd.left<0) {
        nd.items[nd.nitems++] = e;
        if (nd.nitems > LEAFMAX) split_leaf(cur);
        return;
      }
      cur = (cd[nd.dim][e] < nd.val) ? nd.left : nd.right;
    }
  }

  struct best_t { double d; int id; };
  inline double box_lb(int qi, const node & nd) const {
    double r2=0;
    for (int k=0;k<D;++k) {
      double v=cd[k][qi];
      if (v<nd.lo[k]) { double g=nd.lo[k]-v; r2+=g*g; }
      else if (v>nd.hi[k]) { double g=v-nd.hi[k]; r2+=g*g; }
    }
    double mi=cm[qi], mm=nd.minsz;
    return r2*mi*mm/(mi+mm);
  }
  inline double pt_dist(int a,int b) const {
    double s=0;
    for (int k=0;k<D;++k){double df=cd[k][a]-cd[k][b]; s+=df*df;}
    double ma=cm[a], mb=cm[b];
    return s*ma*mb/(ma+mb);
  }
  void query(int qi, best_t & best) const {
    ++g_q;
    best.d=std::numeric_limits<double>::infinity();
    best.id=-1;
    if (root<0) return;
    struct item { int n; double lb; };
    item st[512];
    int sp=0;
    st[sp].n=root; st[sp].lb=-1.0; ++sp;
    while (sp) {
      --sp;
      int ni=st[sp].n;
      if (st[sp].lb>=0 && st[sp].lb>best.d) continue;
      const node & nd=nodes[ni];
      if (nd.left<0) {
        int n=nd.nitems;
        for (int t=0;t<n;++t) {
          int e=nd.items[t];
          if (!alive[e] || e==qi) continue;
          ++g_eval;
          double d=pt_dist(qi,e);
          if (d<best.d || (d==best.d && (best.id<0 || e<best.id))) {best.d=d;best.id=e;}
        }
      } else {
        double l0=box_lb(qi,nodes[nd.left]);
        double l1=box_lb(qi,nodes[nd.right]);
        if (l0<=l1) {
          st[sp].n=nd.right; st[sp].lb=l1; ++sp;
          st[sp].n=nd.left;  st[sp].lb=l0; ++sp;
        } else {
          st[sp].n=nd.left;  st[sp].lb=l0; ++sp;
          st[sp].n=nd.right; st[sp].lb=l1; ++sp;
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
      size_t h=1469598103934665603ULL;
      for (long long v:k){h^=(size_t)v;h*=1099511628211ULL;}
      return h;
    }
  };
  std::unordered_map<key_t,int,key_hash> uniq;
  std::vector<std::vector<int>> members;
  uniq.reserve((size_t)N);
  key_t key((size_t)D);
  for (int i=0;i<N;++i) {
    for (int d=0;d<D;++d) {
      double v=X[(size_t)i*D+d];
      long long b; std::memcpy(&b,&v,sizeof b); key[(size_t)d]=b;
    }
    auto it=uniq.find(key);
    if (it==uniq.end()) {
      uniq.emplace(key,(int)members.size());
      members.push_back(std::vector<int>(1,i));
    } else members[(size_t)it->second].push_back(i);
  }
  int M=(int)members.size();
  distinct_out=M;

  Z.clear(); Z.reserve((size_t)(N-1)*4);
  std::vector<double> label((size_t)(2*M+1),0.0);
  int row=0;
  for (int g=0;g<M;++g) {
    const std::vector<int> & mem=members[(size_t)g];
    if (mem.size()<2) {label[(size_t)g]=mem[0];continue;}
    int cur=mem[0];
    for (size_t t=1;t<mem.size();++t) {
      int o=mem[t];
      int lo=std::min(cur,o),hi=std::max(cur,o);
      Z.push_back((double)lo); Z.push_back((double)hi);
      Z.push_back(0.0); Z.push_back((double)(t+1));
      cur=N+row; ++row;
    }
    label[(size_t)g]=cur;
  }
  if (M<2) return;

  const int cap=2*M-1;
  std::vector<double> coord[D];
  for (int k=0;k<D;++k) coord[k].assign((size_t)cap,0.0);
  std::vector<double> cmass((size_t)cap,0.0);
  std::vector<unsigned char> alive((size_t)cap,0);
  for (int g=0;g<M;++g) {
    int first=members[(size_t)g][0];
    for (int k=0;k<D;++k) coord[k][(size_t)g]=X[(size_t)first*D+k];
    cmass[(size_t)g]=(double)members[(size_t)g].size();
    alive[(size_t)g]=1;
  }
  members.clear(); members.shrink_to_fit();

  const double * cptr[D];
  for (int k=0;k<D;++k) cptr[k]=coord[k].data();
  dyn_kd<D> tree;
  tree.set_data(cptr, cmass.data(), alive.data());
  std::vector<int> ids((size_t)M);
  for (int i=0;i<M;++i) ids[(size_t)i]=i;
  tree.rebuild(ids);

  std::vector<double> key_((size_t)cap, std::numeric_limits<double>::infinity());
  std::vector<int> nn_id((size_t)cap,-1);
  std::vector<int> hpos((size_t)cap,-1);
  std::vector<int> heap; heap.reserve((size_t)M);

  auto sift_down=[&](int i){
    int n=(int)heap.size();
    while (true) {
      int l=2*i+1,r=l+1,s=i;
      if (l<n && key_[(size_t)heap[l]]<key_[(size_t)heap[s]]) s=l;
      if (r<n && key_[(size_t)heap[r]]<key_[(size_t)heap[s]]) s=r;
      if (s==i) break;
      std::swap(heap[i],heap[s]);
      hpos[(size_t)heap[i]]=i; hpos[(size_t)heap[s]]=s;
      i=s;
    }
  };
  auto sift_up=[&](int i){
    while (i>0) {
      int p=(i-1)>>1;
      if (!(key_[(size_t)heap[i]]<key_[(size_t)heap[p]])) break;
      std::swap(heap[i],heap[p]);
      hpos[(size_t)heap[i]]=i; hpos[(size_t)heap[p]]=p;
      i=p;
    }
  };
  auto heap_set=[&](int a,double k,int b){
    key_[(size_t)a]=k; nn_id[(size_t)a]=b;
    int i=hpos[(size_t)a];
    if (i<0) { i=(int)heap.size(); heap.push_back(a); hpos[(size_t)a]=i; sift_up(i); }
    else { sift_up(i); sift_down(hpos[(size_t)a]); }
  };
  typename dyn_kd<D>::best_t tb;
  auto compute_nn=[&](int a){ tree.query(a,tb); heap_set(a,tb.d,tb.id); };
  for (int i=0;i<M;++i) compute_nn(i);

  int active=M, next_id=M, dead=0;
  int dead_limit=std::max(1024,M/2);
  double * last_row = Z.data();  // not used; placeholder
  (void)last_row;
  while (active>1) {
    int a=heap[0];
    int b=nn_id[(size_t)a];
    if (!alive[(size_t)b]) { compute_nn(a); continue; }
    {
      int last=heap.back(); heap.pop_back(); hpos[(size_t)a]=-1;
      if (!heap.empty()) { heap[0]=last; hpos[(size_t)last]=0; sift_down(0); }
    }
    if (!alive[(size_t)a]) continue;
    double ma=cmass[(size_t)a], mb=cmass[(size_t)b];
    int nn=next_id++;
    for (int k=0;k<D;++k)
      coord[k][(size_t)nn]=(coord[k][(size_t)a]*ma + coord[k][(size_t)b]*mb)/(ma+mb);
    cmass[(size_t)nn]=ma+mb;
    double s=0;
    for (int k=0;k<D;++k){double df=coord[k][(size_t)a]-coord[k][(size_t)b]; s+=df*df;}
    double dist=s*ma*mb/(ma+mb);
    int n1=(int)label[(size_t)a], n2=(int)label[(size_t)b];
    int lo=std::min(n1,n2),hi=std::max(n1,n2);
    double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
    double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
    Z.push_back((double)lo); Z.push_back((double)hi);
    Z.push_back(std::sqrt(2.0*dist)); Z.push_back(s1+s2);
    label[(size_t)nn]=N+row; ++row;
    alive[(size_t)a]=0; alive[(size_t)b]=0; alive[(size_t)nn]=1;
    dead+=2; active-=1;
    tree.insert(nn);
    compute_nn(nn);
    if (dead>dead_limit) {
      ids.clear();
      for (int t=0;t<cap;++t) if (alive[(size_t)t]) ids.push_back(t);
      tree.rebuild(ids);
      dead=0; dead_limit=std::max(1024,active/2);
    }
  }
}

} // namespace wf

int main(int argc, char ** argv) {
  if (argc<4) { std::fprintf(stderr,"usage: v10 <csv> <dim> <out>\n"); return 2; }
  int dim=std::atoi(argv[2]);
  FILE * f=std::fopen(argv[1],"r");
  if (!f) { std::perror("open"); return 2; }
  std::vector<double> X; X.reserve(1<<20);
  {
    char line[1<<16];
    while (std::fgets(line,sizeof line,f)) {
      char * p=std::strchr(line,',');
      if (!p) continue;
      ++p;
      for (int k=0;k<dim;++k) {
        char * e; double v=std::strtod(p,&e);
        if (e==p) break;
        X.push_back(v); p=e; if (*p==',') ++p;
      }
    }
    std::fclose(f);
  }
  int n=(int)(X.size()/dim);
  auto t0=std::chrono::steady_clock::now();
  std::vector<double> Z;
  int nd=0;
  if (dim==2) wf::ward_greedy<2>(X.data(),n,Z,nd);
  else if (dim==3) wf::ward_greedy<3>(X.data(),n,Z,nd);
  else if (dim==4) wf::ward_greedy<4>(X.data(),n,Z,nd);
  else { std::fprintf(stderr,"unsupported dim\n"); return 2; }
  double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o=std::fopen(argv[3],"w");
  for (int t=0;t<n-1;++t)
    std::fprintf(o,"%.0f %.0f %.17g %.0f\n",Z[(size_t)t*4],Z[(size_t)t*4+1],Z[(size_t)t*4+2],Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr,"v10 n=%d dim=%d distinct=%d time=%.4f q=%lld eval=%lld rebuild=%lld\n",
               n,dim,nd,dt,wf::g_q,wf::g_eval,wf::g_rebuild);
  return 0;
}

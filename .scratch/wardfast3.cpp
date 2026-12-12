// Prototype 3: Ward on 2D/3D points via exact NN-chain + kd-tree, with exact
// duplicate coalescing. Intended for the fc_batch "stored data" path.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

static long long g_q = 0, g_visit = 0, g_eval = 0, g_rebuild = 0;

template <int D>
struct Kd {
  struct Entry {
    double pos[D];
    double mass;
    int id;        // stable logical id
    bool alive;
  };
  struct Node {
    double lo[D], hi[D];
    double minmass;
    int left, right, splitdim;
    std::vector<int> items;
  };
  std::vector<Entry> E;
  std::vector<Node> N;
  int root = -1;
  int live = 0, dead = 0;
  int leafcap = 8, leafmax = 32;

  int add(const double * p, double m, int id) {
    Entry e;
    for (int k = 0; k < D; ++k) e.pos[k] = p[k];
    e.mass = m; e.id = id; e.alive = true;
    E.push_back(e); return (int)E.size()-1;
  }
  void bbox(Node & nd, const std::vector<int> & it) const {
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
  int build(std::vector<int> & ids, int lo, int hi) {
    int id = (int)N.size(); N.push_back(Node());
    {
      Node & nd = N[id];
      for (int k = 0; k < D; ++k) { nd.lo[k]=1e300; nd.hi[k]=-1e300; }
      nd.minmass = std::numeric_limits<double>::infinity();
      nd.left=nd.right=-1; nd.splitdim=-1;
      for (int t=lo;t<hi;++t) {
        const Entry & e = E[ids[t]];
        for (int k=0;k<D;++k) {
          if (e.pos[k]<nd.lo[k]) nd.lo[k]=e.pos[k];
          if (e.pos[k]>nd.hi[k]) nd.hi[k]=e.pos[k];
        }
        if (e.mass<nd.minmass) nd.minmass=e.mass;
      }
    }
    if (hi-lo <= leafcap) { N[id].items.assign(ids.begin()+lo, ids.begin()+hi); return id; }
    int dim=0; double sp=-1;
    for (int k=0;k<D;++k){ double s=N[id].hi[k]-N[id].lo[k]; if(s>sp){sp=s;dim=k;} }
    int mid=(lo+hi)>>1;
    std::nth_element(ids.begin()+lo, ids.begin()+mid, ids.begin()+hi,
                     [&](int a,int b){ return E[a].pos[dim] < E[b].pos[dim]; });
    int l=build(ids,lo,mid); int r=build(ids,mid,hi);
    N[id].left=l; N[id].right=r; N[id].splitdim=dim;
    return id;
  }
  void rebuild() {
    ++g_rebuild;
    std::vector<int> ids; ids.reserve(live);
    for (int i=0;i<(int)E.size();++i) if (E[i].alive) ids.push_back(i);
    N.clear(); root=-1; dead=0;
    if (!ids.empty()) root=build(ids,0,(int)ids.size());
  }
  void insert(int eid) {
    if (root<0) {
      root=(int)N.size(); N.push_back(Node());
      N[root].items.push_back(eid); bbox(N[root],N[root].items); return;
    }
    int cur=root;
    while (true) {
      Node & nd=N[cur]; const Entry & e=E[eid];
      for (int k=0;k<D;++k){
        if(e.pos[k]<nd.lo[k]) nd.lo[k]=e.pos[k];
        if(e.pos[k]>nd.hi[k]) nd.hi[k]=e.pos[k];
      }
      if (e.mass<nd.minmass) nd.minmass=e.mass;
      if (nd.left<0) {
        nd.items.push_back(eid);
        if ((int)nd.items.size()>leafmax) split_leaf(cur);
        return;
      }
      double sv=0.5*(nd.lo[nd.splitdim]+nd.hi[nd.splitdim]);
      cur=(e.pos[nd.splitdim]<sv)?nd.left:nd.right;
    }
  }
  void split_leaf(int id) {
    Node & nd=N[id];
    std::vector<int> its=nd.items; nd.items.clear();
    int dim=0; double sp=-1;
    for(int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k]; if(s>sp){sp=s;dim=k;}}
    int mid=(int)its.size()/2;
    std::nth_element(its.begin(),its.begin()+mid,its.end(),
                     [&](int a,int b){return E[a].pos[dim]<E[b].pos[dim];});
    std::vector<int> li(its.begin(),its.begin()+mid), ri(its.begin()+mid,its.end());
    int l=(int)N.size(); N.push_back(Node()); N[l].items=li; bbox(N[l],li);
    int r=(int)N.size(); N.push_back(Node()); N[r].items=ri; bbox(N[r],ri);
    Node & nn=N[id];
    nn.left=l; nn.right=r; nn.splitdim=dim;
    nn.minmass=std::min(N[l].minmass,N[r].minmass);
  }
  struct Best { double d; int id; };
  inline void clb(const Entry & q, const Node & c, double & out) const {
    double r2=0;
    for (int k=0;k<D;++k) {
      double v=q.pos[k];
      if (v<c.lo[k]) { double g=c.lo[k]-v; r2+=g*g; }
      else if (v>c.hi[k]) { double g=v-c.hi[k]; r2+=g*g; }
    }
    double mi=q.mass, mm=c.minmass;
    out=r2*mi*mm/(mi+mm);
  }
  // exact NN by Ward distance, ties -> smallest id
  void query(const Entry & q, Best & best) const {
    ++g_q;
    best.d=std::numeric_limits<double>::infinity();
    best.id=std::numeric_limits<int>::max();
    if (root<0) return;
    struct It { int n; double lb; };
    It st[2048]; int sp=0;
    st[sp].n=root; st[sp].lb=-1; ++sp;
    while (sp) {
      --sp; int nid=st[sp].n;
      if (st[sp].lb>=0 && st[sp].lb>best.d) continue;
      ++g_visit;
      const Node & nd=N[nid];
      if (nd.left<0) {
        for (int eid: nd.items) {
          const Entry & e=E[eid];
          if (!e.alive || e.id==q.id) continue;
          ++g_eval;
          double s=0; for(int k=0;k<D;++k){double df=q.pos[k]-e.pos[k]; s+=df*df;}
          double d=s*q.mass*e.mass/(q.mass+e.mass);
          if (d<best.d || (d==best.d && e.id<best.id)) { best.d=d; best.id=e.id; }
        }
      } else {
        double l0,l1; clb(q,N[nd.left],l0); clb(q,N[nd.right],l1);
        if (l0<=l1) { st[sp].n=nd.right; st[sp].lb=l1; ++sp; st[sp].n=nd.left; st[sp].lb=l0; ++sp; }
        else { st[sp].n=nd.left; st[sp].lb=l0; ++sp; st[sp].n=nd.right; st[sp].lb=l1; ++sp; }
      }
    }
  }
};

template <int D>
static void ward_fast(const double * X, int N, std::vector<double> & Z, int & zero_rows, int & distinct) {
  // coalesce exact duplicates
  typedef std::vector<long long> Key;
  struct Hash {
    size_t operator()(const Key & k) const {
      size_t h=1469598103934665603ULL;
      for (long long v: k) { h^=(size_t)v; h*=1099511628211ULL; }
      return h;
    }
  };
  std::unordered_map<Key, int, Hash> uniq;
  std::vector<Key> keys;
  std::vector<double> pos;      // distinct positions
  std::vector<double> mass;     // distinct masses
  std::vector<std::vector<int>> members;
  for (int i=0;i<N;++i) {
    Key k(D);
    for (int d=0;d<D;++d) {
      double v=X[(size_t)i*D+d];
      long long bits; std::memcpy(&bits,&v,sizeof bits); k[d]=bits;
    }
    auto it=uniq.find(k);
    int id;
    if (it==uniq.end()) {
      id=(int)keys.size(); uniq.emplace(k,id); keys.push_back(k);
      for (int d=0;d<D;++d) pos.push_back(X[(size_t)i*D+d]);
      mass.push_back(1.0); members.push_back({i});
    } else {
      id=it->second; mass[id]+=1.0; members[id].push_back(i);
    }
  }
  int M=(int)keys.size();
  distinct=M;
  zero_rows=N-M;
  Z.clear();
  int row=0;
  std::vector<double> logical_id(M);       // current cluster id of each distinct point
  std::vector<double> csize(M);
  for (int i=0;i<M;++i) { logical_id[i]=i; csize[i]=mass[i]; }
  // zero merges: chain each duplicate group into a balanced-free chain
  std::vector<int> group_last_node(M, -1);
  for (int g=0; g<M; ++g) {
    const std::vector<int> & mem = members[g];
    if (mem.size() < 2) continue;
    int cur = mem[0];
    for (size_t t=1; t<mem.size(); ++t) {
      int other = mem[t];
      int lo = std::min(cur, other), hi = std::max(cur, other);
      double size = (double)(t+1);
      Z.push_back(lo); Z.push_back(hi); Z.push_back(0.0); Z.push_back(size);
      cur = N + row;
      ++row;
    }
    group_last_node[g] = cur;
  }
  for (int g=0; g<M; ++g)
    logical_id[g] = group_last_node[g] >= 0 ? group_last_node[g] : g;
  int r0=0;
  for (int g=0; g<M; ++g) csize[g] = (double)members[g].size();
  if (M==0) return;
  // kd-tree over distinct points
  Kd<D> T;
  T.E.reserve((size_t)M + M/2 + 8);
  std::vector<int> eid(M);
  for (int i=0;i<M;++i) eid[i]=T.add(&pos[(size_t)i*D], mass[i], i);
  T.live=M; T.rebuild();

  // NN chain over distinct clusters
  int active=M;
  std::vector<int> chain;
  chain.reserve(1024);
  // alive flag per distinct id
  std::vector<char> alive(M,1);
  // any active start: keep a rotating pointer
  int start=0;
  typename Kd<D>::Best best;
  while (active>1) {
    while (start<M && !alive[start]) ++start;
    if (chain.empty()) chain.push_back(start);
    int a=chain.back();
    T.query(T.E[eid[a]], best);
    int b=best.id;
    if (b==std::numeric_limits<int>::max()) { fprintf(stderr,"no NN!\n"); std::abort(); }
    bool in_chain=false;
    for (int c: chain) if (c==b) { in_chain=true; break; }
    if (chain.size()>=2 && b==chain[chain.size()-2]) {
      // merge a,b
      int i=a, j=b;
      double mi=mass[i], mj=mass[j];
      double w1=mi/(mi+mj), w2=mj/(mi+mj);
      for (int d=0;d<D;++d)
        pos[(size_t)j*D+d]=pos[(size_t)i*D+d]*w1 + pos[(size_t)j*D+d]*w2;
      mass[j]=mi+mj;
      double h=std::sqrt(2*best.d);
      int n1=(int)logical_id[i], n2=(int)logical_id[j];
      int lo=std::min(n1,n2), hi=std::max(n1,n2);
      double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
      double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
      int newid=N+row;
      Z.push_back(lo); Z.push_back(hi); Z.push_back(h); Z.push_back(s1+s2);
      logical_id[j]=newid; ++row;
      alive[i]=0;
      T.E[eid[i]].alive=false; T.live--;
      T.E[eid[j]].alive=false; T.live--;
      eid[j]=T.add(&pos[(size_t)j*D], mass[j], j);
      T.insert(eid[j]); T.live++; T.dead+=2;
      active--;
      chain.pop_back(); chain.pop_back();
    } else if (in_chain) {
      // tie cycle: merge the last two chain entries a and previous
      // (a's NN points deeper in chain; adjacent edge is a global minimum)
      if (chain.size()<2) { chain.push_back(b); continue; }
      int i=chain[chain.size()-2], j=a;
      // distance between them
      double s=0; for(int d=0;d<D;++d){double df=pos[(size_t)i*D+d]-pos[(size_t)j*D+d]; s+=df*df;}
      double dist=s*mass[i]*mass[j]/(mass[i]+mass[j]);
      double mi=mass[i], mj=mass[j];
      double w1=mi/(mi+mj), w2=mj/(mi+mj);
      for (int d=0;d<D;++d)
        pos[(size_t)j*D+d]=pos[(size_t)i*D+d]*w1 + pos[(size_t)j*D+d]*w2;
      mass[j]=mi+mj;
      double h=std::sqrt(2*dist);
      int n1=(int)logical_id[i], n2=(int)logical_id[j];
      int lo=std::min(n1,n2), hi=std::max(n1,n2);
      double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
      double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
      Z.push_back(lo); Z.push_back(hi); Z.push_back(h); Z.push_back(s1+s2);
      logical_id[j]=N+row; ++row;
      alive[i]=0;
      T.E[eid[i]].alive=false; T.live--;
      T.E[eid[j]].alive=false; T.live--;
      eid[j]=T.add(&pos[(size_t)j*D], mass[j], j);
      T.insert(eid[j]); T.live++; T.dead+=2;
      active--;
      chain.clear();
    } else {
      chain.push_back(b);
    }
    if (T.dead > 64 + T.live/2) T.rebuild();
    if (chain.size() > 8u*(size_t)M + 64) { fprintf(stderr,"chain runaway %zu\n",chain.size()); std::abort(); }
  }
}

static void read_csv(const char * fn, int dim, std::vector<double> & X, int & n) {
  FILE * f=std::fopen(fn,"r");
  if (!f) { std::perror("open"); std::exit(2); }
  char line[65536]; n=0;
  while (std::fgets(line,sizeof line,f)) {
    char * p=std::strchr(line,','); if(!p) continue; ++p;
    for (int k=0;k<dim;++k) {
      char * e; double v=std::strtod(p,&e); if(e==p) break;
      X.push_back(v); p=e; if(*p==',') ++p;
    }
    ++n;
  }
  std::fclose(f);
}

int main(int argc,char**argv){
  if (argc<4) { std::fprintf(stderr,"usage: wardfast3 <csv> <dim> <out>\n"); return 2; }
  int dim=std::atoi(argv[2]);
  std::vector<double> X; int n;
  read_csv(argv[1],dim,X,n);
  if (getenv("LEAFCAP")) {}
  auto t0=std::chrono::steady_clock::now();
  std::vector<double> Z; int zr=0, nd=0;
  switch(dim){
    case 2: ward_fast<2>(X.data(),n,Z,zr,nd); break;
    case 3: ward_fast<3>(X.data(),n,Z,zr,nd); break;
    default: std::fprintf(stderr,"dim unsupported\n"); return 2;
  }
  double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE*o=std::fopen(argv[3],"w");
  for (int t=0;t<(int)Z.size()/4;++t)
    std::fprintf(o,"%.0f %.0f %.17g %.0f\n",Z[(size_t)t*4],Z[(size_t)t*4+1],Z[(size_t)t*4+2],Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr,"n=%d dim=%d distinct=%d zeros=%d time=%.3f q=%lld visit=%lld eval=%lld rebuild=%lld\n",
               n,dim,nd,zr,dt,g_q,g_visit,g_eval,g_rebuild);
  return 0;
}

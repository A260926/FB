// v11: exact greedy Ward for low-dimensional vector data.
//  - exact duplicate coalescing (sort-based)
//  - dynamic kd-tree with real deletion (tight boxes, no rebuilds)
//  - indexed min-heap over clusters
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

static long long g_q=0, g_eval=0, g_del=0, g_ins=0, g_split=0;

template <int D>
struct dyn_kd {
#ifndef LEAFMAX_V
#define LEAFMAX_V 16
#endif
  static const int LEAFMAX = LEAFMAX_V;
  struct node {
    double lo[D], hi[D];
    double minsz;
    int left, right, parent;
    int dim;
    double val;
    int nitems;
    unsigned char empty;
    int items[LEAFMAX];
  };

  const double * cd[D];
  const double * cm;
  std::vector<node> nodes;
  std::vector<int> leaf_of;     // slot -> leaf node
  std::vector<int> freelist;
  int root;

  dyn_kd() : root(-1) { for (int k=0;k<D;++k) cd[k]=0; cm=0; }

  void set_data(const double * const * coords, const double * mass, int cap) {
    for (int k=0;k<D;++k) cd[k]=coords[k];
    cm=mass;
    leaf_of.assign((size_t)cap,-1);
  }
  int make_node() {
    if (!freelist.empty()) { int id=freelist.back(); freelist.pop_back(); nodes[id]=node(); return id; }
    nodes.push_back(node());
    return (int)nodes.size()-1;
  }
  inline void grow(node & nd,int e) const {
    for (int k=0;k<D;++k){double v=cd[k][e]; if(v<nd.lo[k])nd.lo[k]=v; if(v>nd.hi[k])nd.hi[k]=v;}
    if (cm[e]<nd.minsz) nd.minsz=cm[e];
    nd.empty=0;
  }
  void reset(node & nd) const {
    nd.left=nd.right=nd.parent=-1; nd.dim=-1; nd.val=0; nd.nitems=0; nd.empty=0;
    for (int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minsz=std::numeric_limits<double>::infinity();
  }
  void fit(node & nd) const {
    for (int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minsz=std::numeric_limits<double>::infinity();
    for (int t=0;t<nd.nitems;++t) grow(nd,nd.items[t]);
    nd.empty = (nd.nitems==0);
  }
  int build_rec(int * ids,int lo,int hi,int parent) {
    int id=make_node();
    node & nd=nodes[id];
    reset(nd);
    nd.parent=parent;
    for (int t=lo;t<hi;++t) grow(nd,ids[t]);
    if (hi-lo<=LEAFMAX) {
      nd.nitems=hi-lo;
      std::memcpy(nd.items,ids+lo,sizeof(int)*(size_t)(hi-lo));
      for (int t=0;t<nd.nitems;++t) leaf_of[(size_t)nd.items[t]]=id;
      return id;
    }
    int dim=0; double spread=-1;
    for (int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k]; if(s>spread){spread=s;dim=k;}}
    int mid=(lo+hi)>>1;
    std::nth_element(ids+lo,ids+mid,ids+hi,[&](int a,int b){return cd[dim][a]<cd[dim][b];});
    nd.dim=dim; nd.val=cd[dim][ids[mid]];
    int l=build_rec(ids,lo,mid,id);
    int r=build_rec(ids,mid,hi,id);
    nodes[id].left=l; nodes[id].right=r;
    return id;
  }
  void build(const std::vector<int> & ids,int cap) {
    nodes.clear(); freelist.clear(); root=-1;
    leaf_of.assign((size_t)cap,-1);
    if (ids.empty()) return;
    std::vector<int> tmp(ids);
    root=build_rec(tmp.data(),0,(int)tmp.size(),-1);
  }

  inline void pull(int id) {
    // recompute an internal node's bbox/minsz/empty from children
    node & nd=nodes[id];
    int l=nd.left, r=nd.right;
    if (l<0) return;
    if (nodes[l].empty && nodes[r].empty) {
      nd.empty=1; nd.minsz=std::numeric_limits<double>::infinity();
      for (int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
      return;
    }
    nd.empty=0;
    if (nodes[l].empty) {
      for (int k=0;k<D;++k){nd.lo[k]=nodes[r].lo[k];nd.hi[k]=nodes[r].hi[k];}
      nd.minsz=nodes[r].minsz;
    } else if (nodes[r].empty) {
      for (int k=0;k<D;++k){nd.lo[k]=nodes[l].lo[k];nd.hi[k]=nodes[l].hi[k];}
      nd.minsz=nodes[l].minsz;
    } else {
      for (int k=0;k<D;++k){nd.lo[k]=std::min(nodes[l].lo[k],nodes[r].lo[k]);
                            nd.hi[k]=std::max(nodes[l].hi[k],nodes[r].hi[k]);}
      nd.minsz=std::min(nodes[l].minsz,nodes[r].minsz);
    }
  }
  void propagate(int id) {
    while (id>=0) { int p=nodes[id].parent; pull(id); id=p; }
  }

  void split_leaf(int id) {
    ++g_split;
    node & nd=nodes[id];
    int its[LEAFMAX];
    int n=nd.nitems;
    std::memcpy(its,nd.items,sizeof(int)*(size_t)n);
    int dim=0; double spread=-1;
    for (int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k]; if(s>spread){spread=s;dim=k;}}
    int mid=n>>1;
    std::nth_element(its,its+mid,its+n,[&](int a,int b){return cd[dim][a]<cd[dim][b];});
    double sv=cd[dim][its[mid]];
    int l=make_node(), r=make_node();
    reset(nodes[l]); reset(nodes[r]);
    nodes[l].parent=id; nodes[r].parent=id;
    nodes[l].nitems=mid; std::memcpy(nodes[l].items,its,sizeof(int)*(size_t)mid);
    nodes[r].nitems=n-mid; std::memcpy(nodes[r].items,its+mid,sizeof(int)*(size_t)(n-mid));
    fit(nodes[l]); fit(nodes[r]);
    for (int t=0;t<nodes[l].nitems;++t) leaf_of[(size_t)nodes[l].items[t]]=l;
    for (int t=0;t<nodes[r].nitems;++t) leaf_of[(size_t)nodes[r].items[t]]=r;
    node & p=nodes[id];
    p.left=l; p.right=r; p.dim=dim; p.val=sv; p.nitems=0;
    pull(id);
  }

  void insert(int e) {
    ++g_ins;
    if (root<0) { root=make_node(); reset(nodes[root]); nodes[root].nitems=1; nodes[root].items[0]=e; fit(nodes[root]); leaf_of[(size_t)e]=root; return; }
    int cur=root;
    while (true) {
      node & nd=nodes[cur];
      grow(nd,e);
      if (nd.left<0) {
        nd.items[nd.nitems++]=e;
        nd.empty=0;
        leaf_of[(size_t)e]=cur;
        if (nd.nitems>LEAFMAX) split_leaf(cur);
        return;
      }
      cur = (cd[nd.dim][e] < nd.val) ? nd.left : nd.right;
    }
  }

  void erase(int e) {
    ++g_del;
    int id=leaf_of[(size_t)e];
    if (id<0) return;
    node & leaf=nodes[id];
    int n=leaf.nitems;
    int t=0;
    while (t<n && leaf.items[t]!=e) ++t;
    if (t>=n) return;
    leaf.items[t]=leaf.items[n-1];
    leaf.nitems=n-1;
    leaf_of[(size_t)e]=-1;
    fit(leaf);
    propagate(id);
  }

  struct best_t { double d; int id; };
  inline double box_lb(int qi,const node & nd) const {
    double r2=0;
    for (int k=0;k<D;++k) {
      double v=cd[k][qi];
      if (v<nd.lo[k]) {double g=nd.lo[k]-v; r2+=g*g;}
      else if (v>nd.hi[k]) {double g=v-nd.hi[k]; r2+=g*g;}
    }
    double mi=cm[qi], mm=nd.minsz;
    return r2*mi*mm/(mi+mm);
  }
  inline double pdist(int a,int b) const {
    double s=0;
    for (int k=0;k<D;++k){double df=cd[k][a]-cd[k][b]; s+=df*df;}
    double ma=cm[a], mb=cm[b];
    return s*ma*mb/(ma+mb);
  }
  void query(int qi,best_t & best) const {
    ++g_q;
    best.d=std::numeric_limits<double>::infinity();
    best.id=-1;
    if (root<0 || nodes[root].empty) return;
    struct item {int n;double lb;};
    item st[512];
    int sp=0;
    st[sp].n=root; st[sp].lb=-1.0; ++sp;
    while (sp) {
      --sp;
      int ni=st[sp].n;
      if (st[sp].lb>=0 && st[sp].lb>best.d) continue;
      const node & nd=nodes[ni];
      if (nd.empty) continue;
      if (nd.left<0) {
        int n=nd.nitems;
        for (int t=0;t<n;++t) {
          int e=nd.items[t];
          if (e==qi) continue;
          ++g_eval;
          double d=pdist(qi,e);
          if (d<best.d || (d==best.d && (best.id<0 || e<best.id))) {best.d=d;best.id=e;}
        }
      } else {
        const node & L=nodes[nd.left]; const node & R=nodes[nd.right];
        double l0=L.empty?std::numeric_limits<double>::infinity():box_lb(qi,L);
        double l1=R.empty?std::numeric_limits<double>::infinity():box_lb(qi,R);
        if (l0<=l1) { st[sp].n=nd.right; st[sp].lb=l1; ++sp; st[sp].n=nd.left; st[sp].lb=l0; ++sp; }
        else { st[sp].n=nd.left; st[sp].lb=l0; ++sp; st[sp].n=nd.right; st[sp].lb=l1; ++sp; }
      }
    }
  }
};

template <int D>
static void ward_greedy(const double * X,int N,std::vector<double> & Z,int & distinct_out) {
  // ---- sort-based exact duplicate coalescing ---------------------------
  std::vector<unsigned long long> hash((size_t)N);
  std::vector<int> idx((size_t)N);
  for (int i=0;i<N;++i) {
    unsigned long long h=1469598103934665603ULL;
    for (int d=0;d<D;++d) {
      double v=X[(size_t)i*D+d];
      if (v==0.0) v=0.0;                 // -0 -> +0
      unsigned long long b; std::memcpy(&b,&v,sizeof b);
      h^=b; h*=1099511628211ULL;
      h^=(h>>29);
    }
    hash[(size_t)i]=h; idx[(size_t)i]=i;
  }
  std::sort(idx.begin(),idx.end(),[&](int a,int b){
    if (hash[(size_t)a]!=hash[(size_t)b]) return hash[(size_t)a]<hash[(size_t)b];
    for (int d=0;d<D;++d) {
      double va=X[(size_t)a*D+d], vb=X[(size_t)b*D+d];
      if (va==0.0) va=0.0;
      if (vb==0.0) vb=0.0;
      if (va<vb) return true;
      if (va>vb) return false;
    }
    return a<b;
  });
  // walk runs
  Z.clear();
  Z.reserve((size_t)(N-1)*4);
  std::vector<double> coord[D];
  std::vector<double> cmass;
  std::vector<int> label;
  int M=0, row=0;
  int s=0;
  std::vector<int> rep;
  while (s<N) {
    int e=s+1;
    while (e<N && hash[(size_t)idx[(size_t)e]]==hash[(size_t)idx[(size_t)s]]) {
      // exact compare
      int a=idx[(size_t)e], b=idx[(size_t)s];
      bool eq=true;
      for (int d=0;d<D;++d) {
        double va=X[(size_t)a*D+d], vb=X[(size_t)b*D+d];
        if (va==0.0) va=0.0; if (vb==0.0) vb=0.0;
        if (va!=vb) {eq=false;break;}
      }
      if (!eq) break;
      ++e;
    }
    int cnt=e-s;
    int first=idx[(size_t)s];
    int label_g;
    if (cnt==1) label_g=first;
    else {
      int cur=first;
      for (int t=s+1;t<e;++t) {
        int o=idx[(size_t)t];
        int lo=std::min(cur,o), hi=std::max(cur,o);
        Z.push_back((double)lo); Z.push_back((double)hi);
        Z.push_back(0.0); Z.push_back((double)(t-s+1));
        cur=N+row; ++row;
      }
      label_g=cur;
    }
    for (int d=0;d<D;++d) coord[d].push_back(X[(size_t)first*D+d]);
    cmass.push_back((double)cnt);
    label.push_back(label_g);
    ++M;
    s=e;
  }
  distinct_out=M;
  if (M<2) return;

  const int cap=2*M-1;
  for (int d=0;d<D;++d) coord[d].resize((size_t)cap);
  cmass.resize((size_t)cap);
  label.resize((size_t)cap);
  std::vector<unsigned char> alive((size_t)cap,0);
  for (int i=0;i<M;++i) alive[(size_t)i]=1;
  const double * cptr[D];
  for (int d=0;d<D;++d) cptr[d]=coord[d].data();

  dyn_kd<D> tree;
  tree.set_data(cptr,cmass.data(),cap);
  std::vector<int> ids((size_t)M);
  for (int i=0;i<M;++i) ids[(size_t)i]=i;
  tree.build(ids,cap);

  std::vector<double> key_((size_t)cap,std::numeric_limits<double>::infinity());
  std::vector<int> nn_id((size_t)cap,-1);
  std::vector<int> hpos((size_t)cap,-1);
  std::vector<int> heap; heap.reserve((size_t)M);

  auto sift_down=[&](int i){
    int n=(int)heap.size();
    while (true) {
      int l=2*i+1,r=l+1,s2=i;
      if (l<n && key_[(size_t)heap[l]]<key_[(size_t)heap[s2]]) s2=l;
      if (r<n && key_[(size_t)heap[r]]<key_[(size_t)heap[s2]]) s2=r;
      if (s2==i) break;
      std::swap(heap[i],heap[s2]);
      hpos[(size_t)heap[i]]=i; hpos[(size_t)heap[s2]]=s2;
      i=s2;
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

  int active=M, next_id=M;
  while (active>1) {
    int a=heap[0];
    int b=nn_id[(size_t)a];
    if (!alive[(size_t)b]) { compute_nn(a); continue; }
    { int last=heap.back(); heap.pop_back(); hpos[(size_t)a]=-1;
      if (!heap.empty()) { heap[0]=last; hpos[(size_t)last]=0; sift_down(0);} }
    if (!alive[(size_t)a]) continue;
    double ma=cmass[(size_t)a], mb=cmass[(size_t)b];
    int nn=next_id++;
    for (int d=0;d<D;++d)
      coord[d][(size_t)nn]=(coord[d][(size_t)a]*ma+coord[d][(size_t)b]*mb)/(ma+mb);
    cmass[(size_t)nn]=ma+mb;
    double sdist=0;
    for (int d=0;d<D;++d){double df=coord[d][(size_t)a]-coord[d][(size_t)b]; sdist+=df*df;}
    double dist=sdist*ma*mb/(ma+mb);
    int n1=label[(size_t)a], n2=label[(size_t)b];
    int lo=std::min(n1,n2), hi=std::max(n1,n2);
    double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
    double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
    Z.push_back((double)lo); Z.push_back((double)hi);
    Z.push_back(std::sqrt(2.0*dist)); Z.push_back(s1+s2);
    label[(size_t)nn]=N+row; ++row;
    alive[(size_t)a]=0; alive[(size_t)b]=0; alive[(size_t)nn]=1;
    tree.erase(a); tree.erase(b);
    tree.insert(nn);
    --active;
    compute_nn(nn);
  }
}

} // namespace wf

int main(int argc,char**argv){
  if (argc<4){std::fprintf(stderr,"usage: v11 <csv> <dim> <out>\n");return 2;}
  int dim=std::atoi(argv[2]);
  FILE * f=std::fopen(argv[1],"r"); if(!f){std::perror("open");return 2;}
  std::vector<double> X; X.reserve(1<<20);
  { char line[1<<16];
    while(std::fgets(line,sizeof line,f)){
      char * p=std::strchr(line,','); if(!p)continue; ++p;
      for(int k=0;k<dim;++k){char*e;double v=std::strtod(p,&e); if(e==p)break; X.push_back(v); p=e; if(*p==',')++p;}
    }
    std::fclose(f);
  }
  int n=(int)(X.size()/dim);
  auto t0=std::chrono::steady_clock::now();
  std::vector<double> Z; int nd=0;
  if (dim==2) wf::ward_greedy<2>(X.data(),n,Z,nd);
  else if (dim==3) wf::ward_greedy<3>(X.data(),n,Z,nd);
  else {std::fprintf(stderr,"unsupported\n");return 2;}
  double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE * o=std::fopen(argv[3],"w");
  for(int t=0;t<n-1;++t)
    std::fprintf(o,"%.0f %.0f %.17g %.0f\n",Z[(size_t)t*4],Z[(size_t)t*4+1],Z[(size_t)t*4+2],Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr,"v11 n=%d dim=%d distinct=%d time=%.4f q=%lld eval=%lld del=%lld ins=%lld split=%lld\n",
               n,dim,nd,dt,wf::g_q,wf::g_eval,wf::g_del,wf::g_ins,wf::g_split);
  return 0;
}

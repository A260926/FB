// Prototype: exact greedy Ward over all N points, with proper mass-aware kd bound.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace wf {

static long long g_q=0,g_ev=0;

template <int D>
struct kd_tree {
  enum { LEAF = 16 };
  struct node {
    double lo[D], hi[D], minmass;
    int left, right, parent, dim;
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
  kd_tree() : root(-1) { for(int k=0;k<D;++k) coord[k]=0; mass=0; }
  void init(const double * const * c, const double * m, int cap) {
    for(int k=0;k<D;++k) coord[k]=c[k];
    mass=m; leaf_of.assign((size_t)cap,-1); nodes.clear(); root=-1;
  }
  int make_node(){ nodes.push_back(node()); return (int)nodes.size()-1; }
  void reset_node(node & nd) const {
    nd.left=nd.right=nd.parent=-1; nd.dim=-1; nd.splitval=0; nd.nitems=0; nd.empty=0;
    for(int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minmass=std::numeric_limits<double>::infinity();
  }
  void grow(node & nd,int e) const {
    for(int k=0;k<D;++k){double v=coord[k][e]; if(v<nd.lo[k])nd.lo[k]=v; if(v>nd.hi[k])nd.hi[k]=v;}
    if(mass[e]<nd.minmass) nd.minmass=mass[e];
    nd.empty=0;
  }
  void fit_leaf(node & nd) const {
    for(int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minmass=std::numeric_limits<double>::infinity();
    for(int t=0;t<nd.nitems;++t)grow(nd,nd.items[t]);
    nd.empty=(nd.nitems==0);
  }
  int build_rec(int * ids,int lo,int hi,int parent){
    int id=make_node(); node & nd=nodes[(size_t)id]; reset_node(nd); nd.parent=parent;
    for(int t=lo;t<hi;++t)grow(nd,ids[t]);
    if(hi-lo<=LEAF){nd.nitems=hi-lo;std::memcpy(nd.items,ids+lo,sizeof(int)*(size_t)(hi-lo));
      for(int t=0;t<nd.nitems;++t)leaf_of[(size_t)nd.items[t]]=id;return id;}
    int dim=0;double sp=-1;
    for(int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k];if(s>sp){sp=s;dim=k;}}
    int mid=(lo+hi)>>1;
    std::nth_element(ids+lo,ids+mid,ids+hi,[&](int a,int b){return coord[dim][a]<coord[dim][b];});
    nd.dim=dim;nd.splitval=coord[dim][ids[mid]];
    int l=build_rec(ids,lo,mid,id),r=build_rec(ids,mid,hi,id);
    nodes[(size_t)id].left=l;nodes[(size_t)id].right=r;return id;
  }
  void build(std::vector<int> & ids,int cap){
    nodes.clear();leaf_of.assign((size_t)cap,-1);root=-1;
    if(ids.empty())return;
    nodes.reserve(ids.size()/(LEAF/2)*4+64);
    root=build_rec(ids.data(),0,(int)ids.size(),-1);
  }
  void pull(int id){
    node & nd=nodes[(size_t)id];if(nd.left<0)return;
    const node & L=nodes[(size_t)nd.left];const node & R=nodes[(size_t)nd.right];
    nd.empty=(L.empty&&R.empty);
    if(L.empty){for(int k=0;k<D;++k){nd.lo[k]=R.lo[k];nd.hi[k]=R.hi[k];}nd.minmass=R.minmass;}
    else if(R.empty){for(int k=0;k<D;++k){nd.lo[k]=L.lo[k];nd.hi[k]=L.hi[k];}nd.minmass=L.minmass;}
    else{for(int k=0;k<D;++k){nd.lo[k]=std::min(L.lo[k],R.lo[k]);nd.hi[k]=std::max(L.hi[k],R.hi[k]);}
      nd.minmass=std::min(L.minmass,R.minmass);}
  }
  void propagate(int id){while(id>=0){pull(id);id=nodes[(size_t)id].parent;}}
  void split_leaf(int id){
    node & nd=nodes[(size_t)id];int its[LEAF+1];int n=nd.nitems;
    std::memcpy(its,nd.items,sizeof(int)*(size_t)n);
    int dim=0;double sp=-1;
    for(int k=0;k<D;++k){double s=nd.hi[k]-nd.lo[k];if(s>sp){sp=s;dim=k;}}
    int mid=n>>1;
    std::nth_element(its,its+mid,its+n,[&](int a,int b){return coord[dim][a]<coord[dim][b];});
    double sv=coord[dim][its[mid]];
    int l=make_node(),r=make_node();
    reset_node(nodes[(size_t)l]);reset_node(nodes[(size_t)r]);
    nodes[(size_t)l].parent=id;nodes[(size_t)r].parent=id;
    nodes[(size_t)l].nitems=mid;std::memcpy(nodes[(size_t)l].items,its,sizeof(int)*(size_t)mid);
    nodes[(size_t)r].nitems=n-mid;std::memcpy(nodes[(size_t)r].items,its+mid,sizeof(int)*(size_t)(n-mid));
    fit_leaf(nodes[(size_t)l]);fit_leaf(nodes[(size_t)r]);
    for(int t=0;t<mid;++t)leaf_of[(size_t)its[t]]=l;
    for(int t=mid;t<n;++t)leaf_of[(size_t)its[t]]=r;
    node & p=nodes[(size_t)id];p.left=l;p.right=r;p.dim=dim;p.splitval=sv;p.nitems=0;pull(id);
  }
  void insert(int e){
    if(root<0){root=make_node();reset_node(nodes[(size_t)root]);nodes[(size_t)root].nitems=1;
      nodes[(size_t)root].items[0]=e;fit_leaf(nodes[(size_t)root]);leaf_of[(size_t)e]=root;return;}
    int cur=root;
    for(;;){node & nd=nodes[(size_t)cur];grow(nd,e);
      if(nd.left<0){nd.items[nd.nitems++]=e;leaf_of[(size_t)e]=cur;if(nd.nitems>LEAF)split_leaf(cur);return;}
      cur=(coord[nd.dim][e]<nd.splitval)?nd.left:nd.right;}
  }
  void erase(int e){
    int id=leaf_of[(size_t)e];if(id<0)return;node & leaf=nodes[(size_t)id];
    int t=0;while(t<leaf.nitems&&leaf.items[t]!=e)++t;if(t>=leaf.nitems)return;
    leaf.items[t]=leaf.items[leaf.nitems-1];--leaf.nitems;leaf_of[(size_t)e]=-1;
    fit_leaf(leaf);propagate(id);
  }
  struct best_t{double d;int id;bool tie;};
  inline double box_lb(int qi,const node & nd) const {
    double r2=0;
    for(int k=0;k<D;++k){double v=coord[k][qi];
      if(v<nd.lo[k]){double g=nd.lo[k]-v;r2+=g*g;} else if(v>nd.hi[k]){double g=v-nd.hi[k];r2+=g*g;}}
    double mi=mass[qi], mm=nd.minmass;
    return r2*mi*mm/(mi+mm);
  }
  inline double pdist(int a,int b) const {
    double s=0;for(int k=0;k<D;++k){double df=coord[k][a]-coord[k][b];s+=df*df;}
    double ma=mass[a],mb=mass[b];return s*ma*mb/(ma+mb);
  }
  void query(int qi,const unsigned char * alive,best_t & best) const {
    ++g_q; best.d=std::numeric_limits<double>::infinity();best.id=-1;best.tie=false;
    if(root<0||nodes[(size_t)root].empty)return;
    int cur=root;
    while(nodes[(size_t)cur].left>=0){const node& nd=nodes[(size_t)cur];cur=(coord[nd.dim][qi]<nd.splitval)?nd.left:nd.right;}
    {const node& lf=nodes[(size_t)cur];
     for(int t=0;t<lf.nitems;++t){int e=lf.items[t];if(!alive[e]||e==qi)continue;++g_ev;double d=pdist(qi,e);
       if(d<best.d){best.d=d;best.id=e;best.tie=false;}else if(d==best.d)best.tie=true;}}
    struct item{int n;double lb;};item st[256];int sp=0;
    st[sp].n=root;st[sp].lb=-1.0;++sp;
    while(sp){--sp;int ni=st[sp].n;if(st[sp].lb>=0&&st[sp].lb>best.d)continue;
      const node& nd=nodes[(size_t)ni];if(nd.empty)continue;
      if(nd.left<0){if(ni==cur)continue;
        for(int t=0;t<nd.nitems;++t){int e=nd.items[t];if(!alive[e]||e==qi)continue;++g_ev;double d=pdist(qi,e);
          if(d<best.d){best.d=d;best.id=e;best.tie=false;}else if(d==best.d)best.tie=true;}}
      else{const node& L=nodes[(size_t)nd.left];const node& R=nodes[(size_t)nd.right];
        double l0=L.empty?std::numeric_limits<double>::infinity():box_lb(qi,L);
        double l1=R.empty?std::numeric_limits<double>::infinity():box_lb(qi,R);
        if(l0<=l1){st[sp].n=nd.right;st[sp].lb=l1;++sp;st[sp].n=nd.left;st[sp].lb=l0;++sp;}
        else{st[sp].n=nd.left;st[sp].lb=l0;++sp;st[sp].n=nd.right;st[sp].lb=l1;++sp;}}}
  }
};

} // namespace wf

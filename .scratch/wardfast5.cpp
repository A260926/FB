// Prototype 5: symmetric nearest-neighbor lazy heap over a dynamic kd-tree,
// with exact duplicate coalescing. Global-min-greedy Ward.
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

static long long g_q=0,g_visit=0,g_eval=0,g_rebuild=0,g_recomp=0,g_ins=0,g_split=0,g_inssteps=0;

template <int D>
struct Kd {
  struct Entry { double pos[D]; double mass; int row; bool alive; };
  struct Node {
    double lo[D], hi[D], minmass;
    int left, right, splitdim;
    std::vector<int> items;
  };
  std::vector<Entry> E;
  std::vector<Node> N;
  int root=-1, live=0, dead=0;
  int leafcap=8, leafmax=32;

  int add(const double* p,double m,int row){
    Entry e; for(int k=0;k<D;++k) e.pos[k]=p[k];
    e.mass=m; e.row=row; e.alive=true;
    E.push_back(e); return (int)E.size()-1;
  }
  void kill(int id){ E[id].alive=false; }
  void bbox(Node& nd,const std::vector<int>& it) const {
    for(int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
    nd.minmass=std::numeric_limits<double>::infinity();
    for(int id:it){const Entry&e=E[id];
      for(int k=0;k<D;++k){if(e.pos[k]<nd.lo[k])nd.lo[k]=e.pos[k];if(e.pos[k]>nd.hi[k])nd.hi[k]=e.pos[k];}
      if(e.mass<nd.minmass)nd.minmass=e.mass;}
  }
  int build(std::vector<int>& ids,int lo,int hi){
    int id=(int)N.size(); N.push_back(Node());
    {Node&nd=N[id];
     for(int k=0;k<D;++k){nd.lo[k]=1e300;nd.hi[k]=-1e300;}
     nd.minmass=std::numeric_limits<double>::infinity();
     nd.left=nd.right=-1;nd.splitdim=-1;
     for(int t=lo;t<hi;++t){const Entry&e=E[ids[t]];
       for(int k=0;k<D;++k){if(e.pos[k]<nd.lo[k])nd.lo[k]=e.pos[k];if(e.pos[k]>nd.hi[k])nd.hi[k]=e.pos[k];}
       if(e.mass<nd.minmass)nd.minmass=e.mass;}}
    if(hi-lo<=leafcap){N[id].items.assign(ids.begin()+lo,ids.begin()+hi);return id;}
    int dim=0;double sp=-1;
    for(int k=0;k<D;++k){double s=N[id].hi[k]-N[id].lo[k];if(s>sp){sp=s;dim=k;}}
    int mid=(lo+hi)>>1;
    std::nth_element(ids.begin()+lo,ids.begin()+mid,ids.begin()+hi,
      [&](int a,int b){return E[a].pos[dim]<E[b].pos[dim];});
    int l=build(ids,lo,mid),r=build(ids,mid,hi);
    N[id].left=l;N[id].right=r;N[id].splitdim=dim;return id;
  }
  void rebuild(){
    ++g_rebuild; dead=0;
    std::vector<int> ids; ids.reserve(live);
    for(int i=0;i<(int)E.size();++i) if(E[i].alive) ids.push_back(i);
    N.clear(); root=-1;
    if(!ids.empty()) root=build(ids,0,(int)ids.size());
  }
  void insert(int eid){
    if(root<0){root=(int)N.size();N.push_back(Node());N[root].items.push_back(eid);bbox(N[root],N[root].items);return;}
    int cur=root;
    while(true){
      ++g_inssteps;
      Node&nd=N[cur];const Entry&e=E[eid];
      for(int k=0;k<D;++k){if(e.pos[k]<nd.lo[k])nd.lo[k]=e.pos[k];if(e.pos[k]>nd.hi[k])nd.hi[k]=e.pos[k];}
      if(e.mass<nd.minmass)nd.minmass=e.mass;
      if(nd.left<0){nd.items.push_back(eid);if((int)nd.items.size()>leafmax)split_leaf(cur);return;}
      double sv=0.5*(nd.lo[nd.splitdim]+nd.hi[nd.splitdim]);
      cur=(e.pos[nd.splitdim]<sv)?nd.left:nd.right;
    }
  }
  void split_leaf(int id){
    Node&nd=N[id];std::vector<int> its=nd.items;nd.items.clear();
    int dim=0;double sp=-1;
    for(int k=0;k<D;++k){double s=(nd.hi[k]-nd.lo[k]);if(s>sp){sp=s;dim=k;}}
    int mid=(int)its.size()/2;
    std::nth_element(its.begin(),its.begin()+mid,its.end(),
      [&](int a,int b){return E[a].pos[dim]<E[b].pos[dim];});
    std::vector<int> li(its.begin(),its.begin()+mid),ri(its.begin()+mid,its.end());
    int l=(int)N.size();N.push_back(Node());N[l].items=li;bbox(N[l],li);
    int r=(int)N.size();N.push_back(Node());N[r].items=ri;bbox(N[r],ri);
    Node&nn=N[id];nn.left=l;nn.right=r;nn.splitdim=dim;
    nn.minmass=std::min(N[l].minmass,N[r].minmass);
  }
  struct Best{double d;int row;};
  inline void clb(const Entry&q,const Node&c,double&out) const{
    double r2=0;
    for(int k=0;k<D;++k){double v=q.pos[k];
      if(v<c.lo[k]){double g=c.lo[k]-v;r2+=g*g;}
      else if(v>c.hi[k]){double g=v-c.hi[k];r2+=g*g;}}
    double mi=q.mass,mm=c.minmass;
    out=r2*mi*mm/(mi+mm);
  }
  // nearest neighbor among all alive except self; ties -> smallest row
  void query(const Entry&q,Best&best) const{
    ++g_q; best.d=std::numeric_limits<double>::infinity(); best.row=-1;
    if(root<0)return;
    struct It{int n;double lb;};
    std::vector<It> st;
    st.reserve(64);
    st.push_back({root,-1.0});
    while(!st.empty()){int nid=st.back().n;double lbv=st.back().lb;st.pop_back();
      if(lbv>=0&&lbv>best.d)continue;
      ++g_visit;const Node&nd=N[nid];
      if(nd.left<0){for(int eid:nd.items){const Entry&e=E[eid];
          if(!e.alive||e.row==q.row)continue;
          ++g_eval;double s=0;for(int k=0;k<D;++k){double df=q.pos[k]-e.pos[k];s+=df*df;}
          double d=s*q.mass*e.mass/(q.mass+e.mass);
          if(d<best.d||(d==best.d&&e.row<best.row)){best.d=d;best.row=e.row;}}}
      else{double l0,l1;clb(q,N[nd.left],l0);clb(q,N[nd.right],l1);
        if(l0<=l1){st.push_back({nd.right,l1});st.push_back({nd.left,l0});}
        else{st.push_back({nd.left,l0});st.push_back({nd.right,l1});}}
    }
  }
};

template <int D>
static void ward_fast(const double* X,int N,std::vector<double>& Z,int& distinct,int& zeros){
  typedef std::vector<long long> Key;
  struct Hash{size_t operator()(const Key&k)const{size_t h=1469598103934665603ULL;
    for(long long v:k){h^=(size_t)v;h*=1099511628211ULL;}return h;}};
  std::unordered_map<Key,int,Hash> uniq;
  std::vector<double> pos;
  std::vector<double> mass;
  std::vector<std::vector<int>> members;
  for(int i=0;i<N;++i){
    Key k(D);
    for(int d=0;d<D;++d){double v=X[(size_t)i*D+d]; if(v==0)v=0; long long b;std::memcpy(&b,&v,sizeof b);k[d]=b;}
    auto it=uniq.find(k);
    if(it==uniq.end()){
      int id=(int)mass.size();uniq.emplace(k,id);
      for(int d=0;d<D;++d)pos.push_back(X[(size_t)i*D+d]);
      mass.push_back(1.0);members.push_back({i});
    } else {int id=it->second;mass[id]+=1.0;members[id].push_back(i);}
  }
  int M=(int)mass.size(); distinct=M; zeros=N-M;
  Z.clear(); Z.reserve((size_t)(N-1)*4);
  std::vector<double> label(M);
  int row=0;
  for(int g=0;g<M;++g){
    const auto&mem=members[g];
    if(mem.size()<2){label[g]=mem[0];continue;}
    int cur=mem[0];
    for(size_t t=1;t<mem.size();++t){
      int o=mem[t];int lo=std::min(cur,o),hi=std::max(cur,o);
      Z.push_back(lo);Z.push_back(hi);Z.push_back(0.0);Z.push_back((double)(t+1));
      cur=N+row;++row;
    }
    label[g]=cur;
  }
  if(M<2) return;

  Kd<D> T; T.E.reserve((size_t)M+M/4+8);
  std::vector<int> eid(M);
  for(int i=0;i<M;++i) eid[i]=T.add(&pos[(size_t)i*D],mass[i],i);
  T.live=M;T.rebuild();
  std::vector<char> alive(M,1);
  std::vector<int> ver(M,0);

  struct HE{double val;int cid,partner,cver,pver;};
  struct Cmp{bool operator()(const HE&a,const HE&b)const{
    if(a.val!=b.val)return a.val>b.val;
    if(a.cid!=b.cid)return a.cid>b.cid;
    return a.partner>b.partner;}};
  std::priority_queue<HE,std::vector<HE>,Cmp> heap;
  typename Kd<D>::Best best;
  for(int i=0;i<M;++i){
    if(getenv("DBG")&&i%500==0)fprintf(stderr,"init %d/%d visit=%lld\n",i,M,g_visit);
    T.query(T.E[eid[i]],best);
    if(best.row<0) continue; // only possible if M==1
    heap.push({best.d,i,best.row,0,ver[best.row]});
  }
  int active=M;
  pos.resize((size_t)(M+M)*D);
  mass.resize((size_t)(M+M));
  ver.resize((size_t)(M+M),0);
  alive.resize((size_t)(M+M),0);
  eid.resize((size_t)(M+M),-1);
  label.resize((size_t)(M+M));
  int next_id=M;
  long long iters=0;
  if(getenv("DBG"))fprintf(stderr,"init done, entering loop\n");
  while(active>1){
    if(++iters>(long long)5*M+10000){fprintf(stderr,"SPIN active=%d heap=%zu M=%d\n",active,heap.size(),M);return;}
    if(heap.empty()){fprintf(stderr,"EMPTY HEAP active=%d\n",active);return;}
    if(getenv("DBG")) { if(iters%10==0){ HE tv=heap.top(); fprintf(stderr,"iter %lld active %d heap %zu q %lld visit %lld eval %lld rebuild %lld nodes %zu cid %d partner %d inssteps %lld\n",iters,active,heap.size(),g_q,g_visit,g_eval,g_rebuild,T.N.size(),tv.cid,tv.partner,g_inssteps);} if(iters>2000) return; }
    HE e=heap.top();heap.pop();
    if(e.cid<0||e.cid>=(int)alive.size())continue;
    if(!alive[e.cid]||e.cver!=ver[e.cid])continue;
    if(e.partner<0||e.partner>=(int)alive.size()||!alive[e.partner]||e.pver!=ver[e.partner]){
      ++g_recomp;
      T.query(T.E[eid[e.cid]],best);
      heap.push({best.d,e.cid,best.row,ver[e.cid],best.row<0?0:ver[best.row]});
      continue;
    }
    int a=e.cid,b=e.partner;
    int m=next_id++;
    double ma=mass[a],mb=mass[b],w1=ma/(ma+mb),w2=mb/(ma+mb);
    double* pm=&pos[(size_t)m*D];const double* pa=&pos[(size_t)a*D];const double* pb=&pos[(size_t)b*D];
    for(int d=0;d<D;++d)pm[d]=pa[d]*w1+pb[d]*w2;
    mass[m]=ma+mb;ver[m]=0;
    int n1=(int)label[a],n2=(int)label[b];
    int lo=std::min(n1,n2),hi=std::max(n1,n2);
    double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
    double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
    Z.push_back(lo);Z.push_back(hi);Z.push_back(std::sqrt(2*e.val));Z.push_back(s1+s2);
    label[m]=N+row;++row;
    alive[a]=0;alive[b]=0;alive[m]=1;
    T.kill(eid[a]);T.kill(eid[b]);T.live-=2;T.dead+=2;
    eid[m]=T.add(pm,mass[m],m);
    T.insert(eid[m]);T.live++;
    active--;
    T.query(T.E[eid[m]],best);
    heap.push({best.d,m,best.row,0,best.row<0?0:ver[best.row]});
    if(T.dead>64+T.live/4)T.rebuild();
  }
}

static void read_csv(const char* fn,int dim,std::vector<double>&X,int&n){
  FILE*f=std::fopen(fn,"r");if(!f){std::perror("open");std::exit(2);}
  char line[65536];n=0;
  while(std::fgets(line,sizeof line,f)){
    char*p=std::strchr(line,',');if(!p)continue;++p;
    for(int k=0;k<dim;++k){char*e;double v=std::strtod(p,&e);if(e==p)break;X.push_back(v);p=e;if(*p==',')++p;}
    ++n;
  }
  std::fclose(f);
}

int main(int argc,char**argv){
  if(argc<4){std::fprintf(stderr,"usage: wardfast5 <csv> <dim> <out>\n");return 2;}
  int dim=std::atoi(argv[2]);std::vector<double>X;int n;
  read_csv(argv[1],dim,X,n);
  if(getenv("LC")){}
  auto t0=std::chrono::steady_clock::now();
  std::vector<double>Z;int nd=0,zr=0;
  if(dim==2)ward_fast<2>(X.data(),n,Z,nd,zr);
  else if(dim==3)ward_fast<3>(X.data(),n,Z,nd,zr);
  else if(dim==4)ward_fast<4>(X.data(),n,Z,nd,zr);
  else if(dim==5)ward_fast<5>(X.data(),n,Z,nd,zr);
  else {std::fprintf(stderr,"dim unsupported\n");return 2;}
  double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE*o=std::fopen(argv[3],"w");
  for(int t=0;t<(int)Z.size()/4;++t)
    std::fprintf(o,"%.0f %.0f %.17g %.0f\n",Z[(size_t)t*4],Z[(size_t)t*4+1],Z[(size_t)t*4+2],Z[(size_t)t*4+3]);
  std::fclose(o);
  std::fprintf(stderr,"n=%d dim=%d distinct=%d zeros=%d time=%.3f q=%lld visit=%lld eval=%lld rebuild=%lld recompute=%lld\n",
    n,dim,nd,zr,dt,g_q,g_visit,g_eval,g_rebuild,g_recomp);
  return 0;
}

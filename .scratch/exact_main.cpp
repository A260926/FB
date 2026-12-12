#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>
#include <algorithm>
#include <cmath>
#include <string>
#include <fstream>
#include <chrono>
typedef int_fast32_t t_index; typedef double t_float;
#include "proto_exact.cpp"

template <int D>
static bool exact_greedy(const t_float * X, t_index N, t_float * Z) {
  const int cap = 2*N-1;
  std::vector<double> coord[D];
  for (int k=0;k<D;++k) coord[k].assign((size_t)cap,0.0);
  std::vector<double> mass((size_t)cap,0.0);
  std::vector<t_float> label((size_t)cap,0.0);
  std::vector<unsigned char> alive((size_t)cap,0);
  for (t_index i=0;i<N;++i){
    for(int k=0;k<D;++k) coord[k][(size_t)i]=X[(size_t)i*D+k];
    mass[(size_t)i]=1.0; alive[(size_t)i]=1; label[(size_t)i]=(t_float)i;
  }
  const double * cptr[D]; for(int k=0;k<D;++k) cptr[k]=coord[k].data();
  wf::kd_tree<D> tree; tree.init(cptr, mass.data(), cap);
  std::vector<int> ids((size_t)N); for(t_index i=0;i<N;++i) ids[(size_t)i]=(int)i;
  tree.build(ids,cap);
  std::vector<double> hkey((size_t)cap, std::numeric_limits<double>::infinity());
  std::vector<int> nnid((size_t)cap,-1), hpos((size_t)cap,-1);
  std::vector<unsigned char> htie((size_t)cap,0);
  std::vector<int> heap; heap.reserve((size_t)N);
  auto sift_down=[&](int i){int hn=(int)heap.size();for(;;){int l=2*i+1,r=l+1,m=i;
      if(l<hn&&hkey[(size_t)heap[(size_t)l]]<hkey[(size_t)heap[(size_t)m]])m=l;
      if(r<hn&&hkey[(size_t)heap[(size_t)r]]<hkey[(size_t)heap[(size_t)m]])m=r;
      if(m==i)break;std::swap(heap[(size_t)i],heap[(size_t)m]);
      hpos[(size_t)heap[(size_t)i]]=i;hpos[(size_t)heap[(size_t)m]]=m;i=m;}};
  auto sift_up=[&](int i){while(i>0){int p=(i-1)>>1;
      if(!(hkey[(size_t)heap[(size_t)i]]<hkey[(size_t)heap[(size_t)p]]))break;
      std::swap(heap[(size_t)i],heap[(size_t)p]);
      hpos[(size_t)heap[(size_t)i]]=i;hpos[(size_t)heap[(size_t)p]]=p;i=p;}};
  auto hset=[&](int a,double k,int b,bool tie){hkey[(size_t)a]=k;nnid[(size_t)a]=b;htie[(size_t)a]=tie?1:0;
    int i=hpos[(size_t)a];if(i<0){int j=(int)heap.size();heap.push_back(a);hpos[(size_t)a]=j;sift_up(j);}
    else{sift_up(i);sift_down(hpos[(size_t)a]);}};
  auto hrem=[&](int a){int i=hpos[(size_t)a];if(i<0)return;int last=heap.back();heap.pop_back();hpos[(size_t)a]=-1;
    if(i<(int)heap.size()){heap[(size_t)i]=last;hpos[(size_t)last]=i;sift_up(i);sift_down(hpos[(size_t)last]);}};
  typename wf::kd_tree<D>::best_t best;
  auto cn=[&](int a){tree.query(a,alive.data(),best);hset(a,best.d,best.id,best.tie);};
  for(t_index i=0;i<N;++i) cn((int)i);
  int active=N, next_id=N; t_index steps=0;
  while(active>1){
    if(heap.empty())return false;
    int a=heap.front(), b=nnid[(size_t)a];
    if(b<0)return false;
    if(!alive[(size_t)b]){cn(a);continue;}
    if(htie[(size_t)a]){if(getenv("DBG"))fprintf(stderr,"decline tie a=%d d=%.17g\n",a,hkey[(size_t)a]);return false;}
    double d=hkey[(size_t)a];
    if(!(d>0.0)||!std::isfinite(d)){if(getenv("DBG"))fprintf(stderr,"decline zero d=%.3g a=%d b=%d\n",d,a,b);return false;}
    hrem(a);hrem(b);
    for(;;){if(heap.empty())break;int c=heap.front();if(!(hkey[(size_t)c]<=d))break;
      int p=nnid[(size_t)c];if(p>=0&&alive[(size_t)p]){if(hkey[(size_t)c]==d){if(getenv("DBG"))fprintf(stderr,"decline globaltie d=%.17g c=%d\n",d,c);return false;}break;}cn(c);}
    size_t as=(size_t)a,bs=(size_t)b;double ma=mass[as],mb=mass[bs];
    int nn=next_id++;size_t ns=(size_t)nn;
    for(int k=0;k<D;++k) coord[k][ns]=(coord[k][as]*ma+coord[k][bs]*mb)/(ma+mb);
    mass[ns]=ma+mb;label[ns]=(t_float)(N+steps);
    int n1=(int)label[as],n2=(int)label[bs];int lo=std::min(n1,n2),hi=std::max(n1,n2);
    double s1=n1<N?1.0:Z[(size_t)(n1-N)*4+3];
    double s2=n2<N?1.0:Z[(size_t)(n2-N)*4+3];
    Z[(size_t)steps*4]=lo;Z[(size_t)steps*4+1]=hi;Z[(size_t)steps*4+2]=std::sqrt(2*d);Z[(size_t)steps*4+3]=s1+s2;
    ++steps;
    alive[as]=0;alive[bs]=0;alive[ns]=1;
    tree.erase(a);tree.erase(b);tree.insert(nn);--active;cn(nn);
  }
  return steps==N-1;
}

int main(int argc,char**argv){
  int dim=std::atoi(argv[2]);
  std::ifstream in(argv[1]);std::string line;std::vector<double> X;
  while(std::getline(in,line)){if(line.empty())continue;size_t c=line.find(',');const char*p=line.c_str()+c+1;
    for(int k=0;k<dim;++k){char*e;double v=std::strtod(p,&e);X.push_back(v);p=e;if(*p==',')++p;}}
  t_index n=(t_index)(X.size()/dim);
  std::vector<double> Z((size_t)(n-1)*4);
  auto t0=std::chrono::steady_clock::now();
  bool ok=false;
  if(dim==2)ok=exact_greedy<2>(X.data(),n,Z.data());
  else if(dim==3)ok=exact_greedy<3>(X.data(),n,Z.data());
  double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  FILE*o=fopen(argv[3],"w");
  for(t_index t=0;t<n-1;++t)fprintf(o,"%.0f %.0f %.17g %.0f\n",Z[(size_t)t*4],Z[(size_t)t*4+1],Z[(size_t)t*4+2],Z[(size_t)t*4+3]);
  fclose(o);
  std::fprintf(stderr,"ok=%d n=%d dim=%d time=%.4f q=%lld ev=%lld\n",(int)ok,(int)n,dim,dt,wf::g_q,wf::g_ev);
}

#include "Sources/Hoa_Reflection.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
static long total_new=0;
void* operator new(std::size_t n){ ++total_new; void* p=std::malloc(n); if(!p) throw std::bad_alloc(); return p; }
void* operator new[](std::size_t n){ ++total_new; void* p=std::malloc(n); if(!p) throw std::bad_alloc(); return p; }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
int main(){
  size_t delays[6]={1,2,3,4,5,6};
  hoa::Reflection3d proc(5,delays,0.6);
  hoa::ReflectionParameters p1={{0.7,0.4,-0.2,0.55},{0.2,-0.6,0.77},{0.5,0.3,0.2}};
  hoa::ReflectionParameters p2={{1,0,0,0},{0,1,0},{0.8,-0.1,0.1}};
  proc.submit(p1,0);
  proc.submit(p2,8);
  const size_t K=36, N=500;
  double* in=(double*)std::calloc(N*K,sizeof(double));
  double* out=(double*)std::calloc(N*K,sizeof(double));
  for(size_t i=0;i<N*K;++i) in[i]=((i*1103515245u+12345u)&0xffff)/65536.0-0.5;
  long before=total_new;
  proc.process(in,out,N);
  proc.process(in,out,1); proc.process(in,out,7); proc.process(in,out,31);
  proc.process(in,out,4);
  proc.reset();
  proc.process(nullptr,nullptr,0);
  long after=total_new;
  std::printf("process/reset allocations: %ld\n",after-before);
  bool ok=(after==before);
  std::free(in); std::free(out);
  std::printf(ok?"NOALLOC_OK\n":"UNEXPECTED ALLOCATION\n");
  return ok?0:1;
}

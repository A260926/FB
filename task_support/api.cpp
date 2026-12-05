#include "signalsmith-stems.h"
#include <vector>
#include <cmath>
#include <cstdlib>
#include <cstdio>
int main(){
 signalsmith::stretch::SignalsmithStems<double> s(73L);s.configure(2,1,1024,256,true);
 std::vector<double>a(256),b(256),x(320),y(320),m(320);
 const double* in[]={a.data(),b.data()};double* out[]={x.data(),y.data(),m.data()};double e=0;
 for(int block=0;block<32;++block){for(int i=0;i<256;++i){int n=block*256+i;a[i]=.2*std::sin(.057*n);b[i]=.13*std::cos(.119*n);}s.process(in,256,out,320);for(int i=0;i<320;++i){if(!std::isfinite(m[i])||std::abs(x[i]+y[i]-m[i])>1e-8)return 3;e+=x[i]*x[i]+y[i]*y[i];}}
 if(e<1)return 4;s.reset();s.seek(in,256,.8);s.flush(out,128);if(s.inputLatency()<1||s.outputLatency()<1)return 5;
 std::puts("STEMS_API_OK");
}

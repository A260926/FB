#include "task_support/transport.hpp"
#include <cmath>
#include <iostream>
int main(){
 transport::Boundary b;for(auto&x:b)x={1,1,1};
 transport::Field f;
 {transport::Medium m({0,0,0},1,{{0,0,0,0,1,.5,{0,0,0}}});f=m.solve(b);}
 if(f.radiance.size()!=1||f.mean.size()!=1||f.residual>1e-10)return 2;
 for(auto&v:f.radiance[0])for(double c:v)if(std::abs(c-2.0/3)>1e-9)return 3;
 auto a=f.integrate({{-1,.5,.5},{2,0,0},0,2},{0,0,0});
 if(std::abs(a[0]-(1-std::exp(-1.0))/3)>1e-9)return 4;
 auto e=f.balance();if(std::abs(e.incoming[0]-e.outgoing[0]-e.absorbed[0])>1e-9)return 5;
 std::cout<<"TRANSPORT_API mean=2/3 path=(1-exp(-1))/3 COMPLETE\n";
}

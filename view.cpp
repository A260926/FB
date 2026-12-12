#include "replay.hpp"
#include <cstdio>
#include <ctime>
using namespace replay;
int main(){
 CheapRuler r(49.1,CheapRuler::Meters);
 line_string x={{179.99,49.1},{179.99,49.1},{-179.97,49.1}};
 auto m=r.lineDistance(x)*.5;
 auto l=r.lineSliceAlong(m,0,x);
 printf("mid %.8f slice %zu end %.8f\n",r.along(x,m).x,l.size(),l.empty()?0:l.back().x);
 for(int i=0;i<6570;i++)x.push_back({-179.97+i*.000003,49.1+.0001*std::sin(i*.02)});
 double t=r.lineDistance(x);double a[769];point p[769];
 for(int i=0;i<769;i++)a[i]=t*((239*i)%769)/769;
 auto start=clock();replay::locate(r,x,a,769,p);
 printf("preview %.2f ms lon %.8f\n",1000.*(clock()-start)/CLOCKS_PER_SEC,p[233].x);
}

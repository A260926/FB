#include <cassert>
#include <cmath>
#include <cstdio>
#include "src.cmd/Simplify.h"
static void fill(bool flat) {
 using namespace Simplify;
 vertices.clear(); triangles.clear(); refs.clear(); materials.clear(); mtllib.clear();
 for(int y=0;y<=12;y++)for(int x=0;x<=12;x++){
  Vertex v={}; v.p=vec3f(x/12.,y/12.,flat?0.:.035*sin(x*.71)*cos(y*.63));vertices.push_back(v);
 }
 for(int y=0;y<12;y++)for(int x=0;x<12;x++)for(int k=0;k<2;k++){
  Triangle t={};int a=y*13+x,b=a+1,c=a+13,d=c+1;
  t.v[0]=a;t.v[1]=k?d:b;t.v[2]=k?c:d;t.attr=TEXCOORD;t.material=x<6?0:1;
  for(int j=0;j<3;j++){const vec3f&p=vertices[t.v[j]].p;t.uvs[j]=vec3f(x<6?p.x:2.-p.x,p.y,.2*p.x);}
  triangles.push_back(t);
 }
}
static void finite_uv(){
 for(const auto&t:Simplify::triangles)for(int j=0;j<3;j++){
  assert(t.v[j]>=0 && size_t(t.v[j])<Simplify::vertices.size());
  assert(std::isfinite(t.uvs[j].x)&&std::isfinite(t.uvs[j].y)&&std::isfinite(t.uvs[j].z));
  assert(t.material==0||t.material==1);
 }
}
int main(){
 fill(false);size_t before=Simplify::triangles.size();Simplify::simplify_mesh(100);finite_uv();
 assert(!Simplify::triangles.empty()&&Simplify::triangles.size()<before);
 printf("TEXTURED_QEM before=%zu after=%zu finite_uv=1\n",before,Simplify::triangles.size());
 fill(true);before=Simplify::triangles.size();Simplify::simplify_mesh_lossless();finite_uv();
 assert(!Simplify::triangles.empty()&&Simplify::triangles.size()<before);
 printf("LOSSLESS before=%zu after=%zu finite_uv=1\n",before,Simplify::triangles.size());
 puts("BASELINE_COMPLETE");
}

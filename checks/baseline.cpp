#include "RayTracer.h"
#include "FlatColor.h"
#include "Sphere.h"
#include "Triangle.h"
#include "BSP.h"
#include "Air.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <iterator>
static void need(bool b,const char* s){if(!b){std::fprintf(stderr,"BASELINE_FAIL %s\n",s);std::exit(1);}}
int main(){
 std::istringstream rgb("0.5 0.25 0.125");FlatColor material(rgb);material.setNormalMap(0);Air air;
 Sphere sphere(Vector(0,0,-5),1,&material);
 Triangle triangle(Vector(-1,-1,-8),Vector(1,-1,-8),Vector(0,1,-8),&material);
 Ray ray(Vector(0,0,0),Vector(0,0,-1),3,&air);
 Intersection sh=sphere.intersect(ray),th=triangle.intersect(ray);
 need(sh.didIntersect&&std::fabs(sh.distance-3.999)<1e-9,"sphere distance");
 need(th.didIntersect&&std::fabs(th.distance-7.999)<1e-9,"triangle distance");
 std::vector<Object*> objects;objects.push_back(&triangle);objects.push_back(&sphere);BSP bsp(0,'x',objects);
 Intersection bh=bsp.getClosestIntersection(ray);need(bh.object==&sphere&&std::fabs(bh.intersection.z+4)<1e-9,"nearest BSP and position");
 need(std::fabs(bh.getColor().r-.5)<1e-12,"material red");
 RayTracer scene(16,12,2,1,1);std::istringstream input("dispersion -1\ncameraPosition 0 0 5\ncameraLookAt 0 0 0\ncameraUp 0 1 0\ncameraScreenWidth 4\nsphere 0 0 0 1 FlatColor 0.5 0.25 0.125 null\n");scene.readScene(input);scene.traceRays(".task-build/baseline.tga");
 std::ifstream image(".task-build/baseline.tga",std::ios::binary);std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(image)),{});
 need(bytes.size()==18+16*12*3,"TGA bytes");need(bytes[2]==2&&bytes[12]==16&&bytes[14]==12&&bytes[16]==24,"TGA header");
 size_t offset=18+(6*16+8)*3;need(bytes[offset]==6&&bytes[offset+1]==12&&bytes[offset+2]==25,"ambient center BGR");
 need(scene.raysCast==192,"production camera count");
 std::printf("RAY_BASELINE_OK sphere=3.999 triangle=7.999 rays=%llu center=6,12,25 bytes=%zu\n",scene.raysCast,bytes.size());
}

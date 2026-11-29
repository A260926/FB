#include "Scene.hpp"
#include <sstream>
#include <iostream>
using namespace hxa7241_minilight;
int main(){
 std::istringstream in("(0 0 0) (0 0 0)\n(0 -10 0) (10 10 -10) (-10 10 10) (0 0 0) (0 0 0)\n(10 -10 1) (-10 -10 1) (0 10 1) (0 0 0) (0 0 0)\n(-1 -10 -10) (-1 10 -10) (-1 0 10) (0 0 0) (0 0 0)\n");
 in.exceptions(std::ios::badbit);
 Scene s(in,Vector3f(0,0,-5));
 std::cout<<"fail="<<in.fail()<<" eof="<<in.eof()<<" count="<<s.getTriangleCount()<<"\n";
}

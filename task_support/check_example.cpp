#include "libHh/GMesh.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using namespace hh;
int main(int argc,char**argv){
 if(argc!=2)return 2;std::ifstream stream(argv[1]);if(!stream)return 3;GMesh m;m.read(stream);m.ok();if(m.num_vertices()<7||m.num_faces()<6)return 4;
 for(auto f:m.faces())for(auto c:m.corners(f)){float uv[2];if(!m.parse_corner_key_vec(c,"uv",uv)||!std::isfinite(uv[0])||!std::isfinite(uv[1]))return 5;}
 for(auto v:m.vertices()){float r[1];if(!m.parse_corner_key_vec(m.corner(v,*m.faces(v).begin()),"cp_radius",r)||!(r[0]>0)||!std::isfinite(r[0]))return 6;}
 std::cout<<"PACKING_EXAMPLE_OK vertices="<<m.num_vertices()<<" faces="<<m.num_faces()<<"\n";
}

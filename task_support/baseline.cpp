#include "meshoptimizer.h"
#include <cassert>
#include <iostream>
void runTests();
int main(){runTests();float p[]={0,0,0,1,0,0,0,1,0,1,1,0};unsigned int idx[]={0,1,2,2,1,3};meshopt_Meshlet m[2];unsigned int v[6];unsigned char t[6];
auto n=meshopt_buildMeshlets(m,v,t,idx,6,p,4,12,64,64,0);assert(n==1&&m[0].triangle_count==2&&m[0].vertex_count==4);for(int j=0;j<6;j++)assert(v[t[j]]==idx[j]);
std::cout<<"BASELINE native_tests=passed meshlets="<<n<<" triangles="<<m[0].triangle_count<<" reconstructed_indices=6\n";}

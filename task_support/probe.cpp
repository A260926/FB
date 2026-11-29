#include "meshoptimizer.h"
#include <iostream>
int main(){meshopt_TextureGrid g={4,4};float uv[]={.01f,.01f,.2f,.01f,.01f,.2f};meshopt_TextureTile tiles[4];auto f=meshopt_computeTextureFootprint(tiles,4,uv,0,&g,1);if(f!=1||tiles[0].texture||tiles[0].x||tiles[0].y)return 2;
float pos[]={0,0,0,1,0,0,0,1,0};unsigned int ix[]={0,1,2},tex[]={0},v[3],src[1];unsigned char tri[3];meshopt_TextureMeshlet m[1];auto n=meshopt_buildMeshletsTextured(m,v,tri,src,tiles,ix,3,pos,3,12,uv,tex,&g,1,1,64,64,0);
if(n!=1||m[0].meshlet.triangle_count!=1||m[0].tile_count!=1||src[0]!=0)return 3;
unsigned short shortix[]={0,1,2};n=meshopt_buildMeshletsTextured(m,v,tri,src,tiles,shortix,3,pos,3,12,uv,tex,&g,1,1,64,64,0);if(n!=1)return 4;
std::cout<<"API_PROBE_OK\n";}

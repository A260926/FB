#include "meshoptimizer.h"
int main(void){struct meshopt_TextureGrid g={4,4};struct meshopt_TextureTile t[1];float uv[6]={.01f,.01f,.2f,.01f,.01f,.2f};return meshopt_computeTextureFootprint(t,1,uv,0,&g,1)!=1;}

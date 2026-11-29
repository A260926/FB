#include "RenderHelp.h"
#include <cstdlib>
#include <cstdio>
#include <set>
int main(int argc,char** argv){
 if(argc!=4)return 2;
 Bitmap* b=Bitmap::LoadFile(argv[1]);
 if(!b||b->GetW()!=std::atoi(argv[2])||b->GetH()!=std::atoi(argv[3]))return 3;
 std::set<uint32_t> colors;
 for(int y=0;y<b->GetH();++y)for(int x=0;x<b->GetW();++x)colors.insert(b->GetPixel(x,y));
 delete b;if(colors.size()<8)return 4;
 std::printf("IMAGE_COMPLETE dimensions=%sx%s colors=%zu\n",argv[2],argv[3],colors.size());return 0;
}

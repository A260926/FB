#include <fstream>
#include <string>
int main(int argc,char**argv){if(argc!=2)return 1;std::ifstream in(argv[1]);std::string magic;int w,h,maxv,v; if(!(in>>magic>>w>>h>>maxv)||magic!="P3"||w<8||h<8||w>4096||h>4096||maxv!=255)return 2;for(int i=0;i<w*h*3;i++)if(!(in>>v)||v<0||v>255)return 3; if(in>>magic)return 4;}

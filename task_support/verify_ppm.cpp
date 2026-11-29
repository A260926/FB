#include <fstream>
#include <iostream>
#include <vector>
#include <algorithm>
int main(int argc,char**argv){
 if(argc!=2)return 2;std::ifstream f(argv[1],std::ios::binary);
 std::string magic;int w=0,h=0,maxv=0;f>>magic>>w>>h>>maxv;
 if(!f||magic!="P6"||w<32||h<32||w>4096||h>4096||maxv!=255)return 3;
 if(f.get()!='\n')return 4;std::vector<unsigned char> p((size_t)w*h*3);
 f.read((char*)p.data(),p.size());if((size_t)f.gcount()!=p.size()||f.peek()!=EOF)return 5;
 if(*std::min_element(p.begin(),p.end())==*std::max_element(p.begin(),p.end()))return 6;
 bool varies=false;for(size_t i=3;i<p.size();i+=3)if(p[i]!=p[0]||p[i+1]!=p[1]||p[i+2]!=p[2]){varies=true;break;}
 if(!varies)return 7;std::cout<<"FRESH_PPM width="<<w<<" height="<<h<<" pixels="<<w*h<<" COMPLETE\n";
}

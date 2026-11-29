#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <set>
#include <iterator>
int main(int argc,char**argv){
 if(argc!=2)return 1;std::ifstream f(argv[1],std::ios::binary);std::string magic;int w=0,h=0,m=0;
 if(!(f>>magic>>w>>h>>m)||magic!="P6"||w<2||h<2||w>4096||h>4096||m!=255)return 2;
 char separator=0;f.get(separator);if(separator!='\n'&&separator!=' ')return 3;
 std::vector<unsigned char> b((std::istreambuf_iterator<char>(f)),{});if(b.size()!=size_t(w)*h*3)return 4;
 std::set<unsigned> colors;for(size_t i=0;i<b.size();i+=3)colors.insert((unsigned(b[i])<<16)|(unsigned(b[i+1])<<8)|b[i+2]);
 if(colors.size()<2)return 5;std::cout<<"EXAMPLE_FRESH_OK "<<w<<"x"<<h<<"\n";
}

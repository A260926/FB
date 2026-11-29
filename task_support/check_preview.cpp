#include <fstream>
#include <sstream>
#include <string>
#include <vector>
int main(int argc,char**argv){if(argc!=2)return 2;std::ifstream f(argv[1],std::ios::binary);std::string l;if(!std::getline(f,l)||l!="P7")return 3;int w=0,h=0,d=0,m=0;bool end=false,tuple=false;while(std::getline(f,l)){if(l=="ENDHDR"){end=true;break;}std::istringstream s(l);std::string k,v;s>>k;if(k=="WIDTH")s>>w;else if(k=="HEIGHT")s>>h;else if(k=="DEPTH")s>>d;else if(k=="MAXVAL")s>>m;else if(k=="TUPLTYPE"){s>>v;tuple=v=="RGB_ALPHA";}}if(!end||!tuple||w!=960||h!=540||d!=4||m!=255)return 4;std::vector<unsigned char>b(std::istreambuf_iterator<char>(f),{});if(b.size()!=960*540*4)return 5;unsigned long long alpha=0;for(size_t i=3;i<b.size();i+=4)alpha+=b[i];return alpha?0:6;}

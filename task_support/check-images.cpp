#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
std::string token(std::istream& in) {
  std::string s;
  while(in>>s) { if(s[0]!='#') return s;std::getline(in,s); }
  throw std::runtime_error("truncated image");
}
size_t check(const std::filesystem::path& root,const std::string& stem) {
  std::ifstream in(root/(stem+".ppm"),std::ios::binary);
  if(!in) throw std::runtime_error("missing PPM");
  auto magic=token(in);auto w=std::stoul(token(in)),h=std::stoul(token(in));auto scale=std::stoul(token(in));
  if((magic!="P3"&&magic!="P6")||!w||!h||w*h<16||w*h>1048576||scale!=255) throw std::runtime_error("bad PPM header");
  bool nonzero=false;
  if(magic=="P6") in.get();
  for(size_t i=0;i<3*w*h;i++) {
    int v=magic=="P3"?std::stoi(token(in)):in.get();
    if(v<0||v>255) throw std::runtime_error("bad PPM data");nonzero|=v!=0;
  }
  if(!nonzero) throw std::runtime_error("black image");
  std::ifstream csv(root/(stem+".csv"));if(!csv) throw std::runtime_error("missing CSV");
  std::string text((std::istreambuf_iterator<char>(csv)),{});std::replace(text.begin(),text.end(),',',' ');std::istringstream values(text);
  for(size_t i=0;i<3*w*h;i++){double x;if(!(values>>x)||!std::isfinite(x)||x<0)throw std::runtime_error("bad linear CSV");}
  double extra;if(values>>extra)throw std::runtime_error("extra CSV data");
  return w*h;
}
int main(int argc,char**argv){try{if(argc!=2)return 2;auto n=check(argv[1],"narrow");if(check(argv[1],"wide")!=n)return 3;std::cout<<"IMAGES_VALID pixels="<<n<<"\n";}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}

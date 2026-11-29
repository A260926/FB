#include <fstream>
#include <iterator>
#include <string>
#include <cstdio>
static std::string read(const std::string& p){std::ifstream f(p);return std::string(std::istreambuf_iterator<char>(f),{});}
int main(int argc,char** argv){
 if(argc!=2)return 2;std::string root=argv[1];
 for(auto file:{"ordinary.glsl","unswitched.glsl","unswitched.metal","report.txt"}){
  auto s=read(root+"/"+file);if(s.size()<16)return 3;
  if(std::string(file).find("glsl")!=std::string::npos&&s.find("void main")==std::string::npos)return 4;
  if(std::string(file).find("metal")!=std::string::npos&&s.find("fragment ")==std::string::npos)return 5;
 }
 std::puts("ARTIFACTS_O3002_COMPLETE ordinary_glsl=1 unswitched_glsl=1 metal=1 report=1");return 0;
}

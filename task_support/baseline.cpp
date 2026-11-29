#include <FastNoise/FastNoise.h>
#include <FastNoise/Metadata.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace FastNoise;
static void need(bool v,const char* s){if(!v)throw std::runtime_error(s);}
static const Metadata* type(const char* name){for(auto m:Metadata::GetAll())if(!std::strcmp(m->name,name))return m;throw std::runtime_error(name);}
static void var(NodeData& n,const char* name,float value){for(size_t i=0;i<n.variables.size();++i)if(!std::strcmp(n.metadata->memberVariables[i].name,name)){n.variables[i].f=value;return;}throw std::runtime_error(name);}
int main(){try{
 NodeData sine(type("SineWave"));var(sine,"Feature Scale",2.0f);
 NodeData mul(type("Multiply"));mul.nodeLookups.at(0)=&sine;mul.hybrids.at(0).first=&sine;
 NodeData add(type("Add"));add.nodeLookups.at(0)=&mul;add.hybrids.at(0).second=0.25f;
 std::string encoded=Metadata::SerialiseNodeData(&add,false);need(!encoded.empty(),"empty encoded tree");
 auto live=NewFromEncodedNodeTree(encoded.c_str());need(bool(live),"no decoded generator");
 std::vector<std::unique_ptr<NodeData>> parsed;auto root=Metadata::DeserialiseNodeData(encoded.c_str(),parsed);need(root && parsed.size()==3,"shared graph roundtrip");
 std::vector<float> image(7*5);auto range=live->GenUniformGrid2D(image.data(),-1.3f,-0.7f,7,5,0.31f,0.23f,123);
 double sum=0,mn=1e100,mx=-1e100;unsigned count=0;
 for(int j=0;j<5;++j)for(int i=0;i<7;++i){float x=-1.3f+i*0.31f,y=-0.7f+j*0.23f;double v=image[j*7+i];double q=std::sin(double(x)/2)*std::sin(double(y)/2);need(std::isfinite(v),"nonfinite");need(std::abs(v-(q*q+0.25))<2e-4,"SIMD sine product");need(std::abs(v-live->GenSingle2D(x,y,123))<2e-5,"grid/single mismatch");sum+=v;mn=std::min(mn,v);mx=std::max(mx,v);++count;}
 need(count==35 && mx-mn>0.005 && sum>0,"empty or flat output");
 std::cout<<"FASTNOISE_NATIVE_OK samples="<<count<<" checksum="<<sum<<" metadata_nodes="<<parsed.size()<<"\n";
 return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}

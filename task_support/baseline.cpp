#include <manifold/manifold.h>
#include <cmath>
#include <iostream>
int main(){
 using namespace manifold;
 auto props=[](double*out,vec3 p,const double*){out[0]=p.x+2*p.y;out[1]=p.z-3*p.y;};
 Manifold base=Manifold::Cube({3,2,2}).SetProperties(2,props);
 Manifold tool=Manifold::Cube({1,1,3}).Translate({1,.5,-.5}).SetProperties(2,props);
 Manifold root=base-tool;
 const auto before=root.GetMeshGL64();
 if(root.Status()!=Manifold::Error::NoError||std::abs(root.Volume()-10)>1e-8||before.numProp!=5||before.NumTri()==0||before.runOriginalID.empty())return 1;
 for(size_t i=0;i<before.NumVert();++i){size_t off=i*before.numProp;const auto &v=before.vertProperties;
  if(std::abs(v[off+3]-(v[off]+2*v[off+1]))>1e-8||std::abs(v[off+4]-(v[off+2]-3*v[off+1]))>1e-8)return 2;
 }
 base=Manifold::Cube({4,2,2});
 if(std::abs(root.Volume()-10)>1e-8||std::abs(base.Volume()-16)>1e-8)return 3;
 auto after=root.GetMeshGL64();if(before.triVerts!=after.triVerts||before.vertProperties!=after.vertProperties)return 4;
 Manifold roundtrip(before);if(roundtrip.Status()!=Manifold::Error::NoError||std::abs(roundtrip.Volume()-10)>1e-8)return 5;
 std::cout<<"BOOLEAN_VOLUME value=10\nPROPERTY_FIELD channels=2 verified\nIMMUTABLE_ROOT volume=10 replacement=16\nMANIFOLD_BASELINE_OK\n";
}

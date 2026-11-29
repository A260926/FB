#include <cstdio>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "sr/sr.hpp"
#include "sr/MipTexture.hpp"
#include "sr/TextureFit.hpp"
int main(){
    sr::MipTexture t(2,2,std::vector<sr::Color>(4,sr::Color{.25f,.5f,.75f,1.f}));
    if(t.getLevelCount()!=2||t.getWidth(1)!=1||t.getHeight(1)!=1)return 21;
    auto c=t.sample(.4f,.6f,.5f);if(std::abs(c.r-.25f)>1e-5)return 22;
    std::vector<sr::Vertex> v(3);
    v[0].position=sr::Vector<float,4>{-.8f,-.8f,.5f,1.f};
    v[1].position=sr::Vector<float,4>{.8f,-.8f,.5f,1.f};
    v[2].position=sr::Vector<float,4>{0.f,.8f,.5f,1.f};
    for(auto& x:v)x.texCoords[0]=sr::Vector<float,2>{.3f,.4f};
    auto frame=sr::drawTextureFit(t,v,{0,1,2},sr::Matrix<float,4>::identity(),8,8);
    if(frame.getPixels().size()!=64||std::abs(frame.getPixels()[4*8+4].r-.25f)>1e-5)return 23;
    std::vector<sr::Color> g(64);g[4*8+4]=sr::Color{1.f,0.f,0.f,0.f};
    auto grad=frame.backward(g);if(grad.baseTexels.size()!=4||grad.vertexUV.size()!=3)return 24;
    float sum=0;for(auto x:grad.baseTexels)sum+=x.r;
    if(std::abs(sum-1.f)>1e-4)return 25;
    std::puts("API_PROBE_COMPLETE mip/sample/draw/backward");
    std::puts("API_PROBE_COMPLETE mip/sample/draw/backward");
}

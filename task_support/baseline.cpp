#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "sr/sr.hpp"
static unsigned visits;
static sr::VertexShaderOutput vs(const sr::Matrix<float,4>& m, const sr::Vertex& v) {
    sr::VertexShaderOutput o{};o.position=m*v.position;o.color=v.color;o.texCoords[0]=v.texCoords[0];return o;
}
static sr::Color fs(const sr::VertexShaderOutput& v,const std::array<const sr::Sampler*,2>& s,const std::array<const sr::Texture*,2>& t) {
    ++visits;return t[0]->sample(s[0],v.texCoords[0]);
}
int main() {
    sr::Texture color(sr::PixelFormat::rgba8,16,16),depth(sr::PixelFormat::float32,16,16),tex(sr::PixelFormat::rgba8,2,2);
    tex.setData(std::vector<std::uint8_t>{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255});
    for(std::size_t i=0;i<256;i++){float d=1;std::memcpy(depth.getData().data()+4*i,&d,4);}
    std::vector<sr::Vertex> v(3);
    v[0].position=sr::Vector<float,4>{-0.75f,-0.75f,0.5f,1.f};
    v[1].position=sr::Vector<float,4>{0.75f,-0.75f,0.5f,1.f};
    v[2].position=sr::Vector<float,4>{0.f,0.75f,0.5f,1.f};
    for(auto& x:v)x.texCoords[0]=sr::Vector<float,2>{0.1f,0.1f};
    sr::Sampler s;sr::BlendState b;sr::DepthState d;d.read=true;d.write=true;
    sr::drawTriangles(color,depth,vs,fs,{&s,nullptr},{&tex,nullptr},
        sr::Rect<float>{0.f,0.f,16.f,16.f},sr::Rect<float>{0.f,0.f,1.f,1.f},b,d,{0,1,2},v,sr::Matrix<float,4>::identity());
    auto off=(8*16+8)*4;float z;std::memcpy(&z,depth.getData().data()+off,4);
    auto& a=color.getData();if(!visits||a[off]!=255||a[off+1]!=0||a[off+2]!=0||std::abs(z-.5f)>1e-6)return 2;
    auto green=tex.sample(&s,sr::Vector<float,2>{1.f,0.f});if(green.g!=1.f||green.r!=0.f)return 3;
    std::printf("BASELINE drawTriangles visits=%u center=255,0,0 depth=%.3f point_green=1\n",visits,z);
}

#include <ImfDeepImage.h>
#include <ImfDeepImageIO.h>
#include <ImfDeepScanLineInputFile.h>
#include <ImfCompositeDeepScanLine.h>
#include <ImfDeepCompositing.h>
#include <ImfHeader.h>
#include <ImfChannelList.h>
#include <ImfFrameBuffer.h>
#include <ImfThreading.h>
#include <ImathBox.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace Imf;
using namespace Imath;
static void check(bool v) { if(!v) throw std::runtime_error("deep baseline mismatch"); }
static void near(float a,float b) { check(std::abs(a-b)<1e-6f); }
static void populate(DeepImage& image) {
    for(const char* n:{"Z","ZBack","A","R","G","B"}) image.insertChannel(n,FLOAT);
    auto& l=image.level();
    const auto dw=l.dataWindow();
    l.sampleCounts().set(dw.min.x,dw.min.y,2);
    l.sampleCounts().set(dw.min.x+1,dw.min.y,0);
    l.sampleCounts().set(dw.min.x,dw.min.y+1,1);
    l.sampleCounts().set(dw.min.x+1,dw.min.y+1,3);
    for(int y=dw.min.y;y<=dw.max.y;y++) for(int x=dw.min.x;x<=dw.max.x;x++) {
        unsigned count=l.sampleCounts()(x,y);
        for(unsigned i=0;i<count;i++) {
            l.typedChannel<float>("Z")(x,y)[i]=float(i+1);
            l.typedChannel<float>("ZBack")(x,y)[i]=float(i+2);
            l.typedChannel<float>("A")(x,y)[i]=.5f;
            l.typedChannel<float>("R")(x,y)[i]=i==0?.5f:0;
            l.typedChannel<float>("G")(x,y)[i]=i==1?.5f:0;
            l.typedChannel<float>("B")(x,y)[i]=i==2?.5f:0;
        }
    }
}
static void verify(const DeepImage& image) {
    auto& l=image.level();auto dw=l.dataWindow();
    check(dw==Box2i(V2i(3,5),V2i(4,6)));
    check(l.sampleCounts()(3,5)==2 && l.sampleCounts()(4,5)==0);
    check(l.sampleCounts()(3,6)==1 && l.sampleCounts()(4,6)==3);
    near(l.typedChannel<float>("ZBack")(4,6)[2],4);
    near(l.typedChannel<float>("G")(3,5)[1],.5f);
}
int main(int argc,char** argv) {
 try {
    check(argc==2);setGlobalThreadCount(0);
    DeepImage image(Box2i(V2i(3,5),V2i(4,6)));populate(image);verify(image);
    auto& l=image.level();l.sampleCounts().set(3,6,13);
    near(l.typedChannel<float>("R")(3,6)[0],.5f);
    near(l.typedChannel<float>("G")(3,5)[1],.5f);
    for(int i=1;i<13;i++) near(l.typedChannel<float>("R")(3,6)[i],0);
    l.sampleCounts().set(3,6,1);verify(image);
    std::cout<<"RAGGED_STORAGE_OK counts=2,0,1,3 origin=3,5\n";
    std::string filename=std::string(argv[1])+"/baseline.exr";
    saveDeepImage(filename,image);DeepImage restored;loadDeepImage(filename,restored);verify(restored);
    std::cout<<"DEEP_SCANLINE_ROUNDTRIP_OK zback=4 green=0.5\n";
    std::string tiled=std::string(argv[1])+"/baseline-tile.exr";
    Header hdr;hdr.displayWindow()=image.dataWindow();hdr.setTileDescription(TileDescription(2,2));
    saveDeepImage(tiled,hdr,image);DeepImage tileImage;loadDeepImage(tiled,tileImage);verify(tileImage);
    std::cout<<"DEEP_TILED_ROUNDTRIP_OK counts=2,0,1,3\n";
    DeepScanLineInputFile in(filename.c_str());CompositeDeepScanLine comp;comp.addSource(&in);
    std::vector<float> a(7*5,-1),r(7*5,-1),g(7*5,-1),b(7*5,-1);
    FrameBuffer fb;
    fb.insert("A",Slice(FLOAT,reinterpret_cast<char*>(a.data()),sizeof(float),5*sizeof(float)));
    fb.insert("R",Slice(FLOAT,reinterpret_cast<char*>(r.data()),sizeof(float),5*sizeof(float)));
    fb.insert("G",Slice(FLOAT,reinterpret_cast<char*>(g.data()),sizeof(float),5*sizeof(float)));
    fb.insert("B",Slice(FLOAT,reinterpret_cast<char*>(b.data()),sizeof(float),5*sizeof(float)));
    comp.setFrameBuffer(fb);comp.readPixels(5,6);
    near(a[5*5+3],.75f);near(r[5*5+3],.5f);near(g[5*5+3],.25f);
    near(a[5*5+4],0);near(a[6*5+4],.875f);near(b[6*5+4],.125f);
    std::cout<<"ORDINARY_DEEP_OVER_OK rgba=0.5,0.25,0,0.75 empty_alpha=0\n";
    std::cout<<"BASELINE_PASS\n";
    return 0;
 } catch(const std::exception& e) { std::cerr<<e.what()<<"\n";return 1; }
}

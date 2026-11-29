#include "HorizonAO.h"
#include "ForwardRasterizer.h"
#include "PERSPECTIVECAMERA.H"
#include <cmath>
int main() {
 World w; ForwardRasterizer r(&w);
 PerspectiveCamera c({0,0,0},{0,0,1},1,1,&r,1,30,90); w.m_camera=&c;
 horizon::Frame frame; frame.width=1; frame.height=1;
 frame.samples.push_back({Point3D(0,0,5),Vector3D(0,0,-1),true});
 horizon::Settings s{2,0,4}; auto out=horizon::evaluate(frame,c,s,true);
 if(out.ao.size()!=1 || out.bent.size()!=1 || std::abs(out.ao[0]-1)>1e-9 || std::abs(out.bent[0].z+1)>1e-9)return 41;
 r.setHorizon(&s); r.render(true,false);
 if(r.horizonResult().ao.size()!=1)return 42;
 r.setHorizon(nullptr);
 return 0;
}

#include "opennurbs.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>
static void need(bool value){ if(!value)throw std::runtime_error("cage/mesh baseline mismatch"); }
static double b1(double x){return 3*x*(1-x)*(1-x);}
int main(){
  ON::Begin();
  {
    ON_BezierCage cage;
    need(cage.Create(ON_BoundingBox(ON_3dPoint(0,0,0),ON_3dPoint(1,1,1)),4,4,4));
    ON_3dPoint cv;need(cage.GetCV(1,1,1,cv));cv.z+=0.1;need(cage.SetCV(1,1,1,cv));
    double worst=0,checksum=0;
    for(int i=1;i<=7;++i){
      const double u=.07+.11*i,v=.13+.073*i,w=.19+.061*i;
      const ON_3dPoint p=cage.PointAt(u,v,w);
      const ON_3dPoint expected(u,v,w+.1*b1(u)*b1(v)*b1(w));
      worst=std::max(worst,p.DistanceTo(expected));need(worst<1e-12);checksum+=p.x+2*p.y+3*p.z;
    }
    ON_NurbsCage nurbs(cage);
    double jet[12]={};need(nurbs.Evaluate(.2,.3,.4,1,3,jet));
    const double du=.1*3*(1-.2)*(1-3*.2)*b1(.3)*b1(.4);
    const double dv=.1*b1(.2)*3*(1-.3)*(1-3*.3)*b1(.4);
    const double dw=.1*b1(.2)*b1(.3)*3*(1-.4)*(1-3*.4);
    need(std::abs(jet[3]-1)<1e-12 && std::abs(jet[4])<1e-12 && std::abs(jet[5]-du)<1e-12);
    need(std::abs(jet[6])<1e-12 && std::abs(jet[7]-1)<1e-12 && std::abs(jet[8]-dv)<1e-12);
    need(std::abs(jet[9])<1e-12 && std::abs(jet[10])<1e-12 && std::abs(jet[11]-1-dw)<1e-12);
    ON_Mesh mesh(2,4,true,true);
    need(mesh.SetVertex(0,ON_3dPoint(0,0,0)));need(mesh.SetVertex(1,ON_3dPoint(1,0,0)));
    need(mesh.SetVertex(2,ON_3dPoint(1,1,0)));need(mesh.SetVertex(3,ON_3dPoint(0,1,0)));
    need(mesh.SetTriangle(0,0,1,2));need(mesh.SetTriangle(1,0,2,3));
    for(int i=0;i<4;++i){need(mesh.SetVertexNormal(i,ON_3dVector(0,0,1)));need(mesh.SetTextureCoord(i,float(i%2),float(i/2)));}
    mesh.UpdateDoublePrecisionVertices();need(mesh.HasDoublePrecisionVertices());
    need(mesh.ComputeFaceNormals());need(mesh.IsValid());
    const ON_BoundingBox old_box=mesh.BoundingBox();need(std::abs(old_box.m_max.x-1)<1e-12);
    ON_Xform xf(ON_Xform::IdentityTransformation);xf[0][1]=.25;xf[2][0]=.4;xf[0][3]=2;
    need(mesh.Transform(xf));need(mesh.HasSynchronizedDoubleAndSinglePrecisionVertices());
    ON_3dVector normal(-.4,.1,1);need(normal.Unitize());
    for(int i=0;i<4;++i)need((ON_3dVector(mesh.m_N[i])-normal).Length()<1e-6);
    const ON_3dPoint p=mesh.DoublePrecisionVertices()[2];need(p.DistanceTo(ON_3dPoint(3.25,1,.4))<1e-12);
    need(mesh.BoundingBox().m_max.x>3.24);need(mesh.FaceCount()==2);need(mesh.m_T.Count()==4);
    std::printf("BASELINE_CAGE_OK samples=7 max_error=%.3g checksum=%.12g mesh_vertices=%d faces=%d\n",worst,checksum,mesh.VertexCount(),mesh.FaceCount());
  }
  ON::End();
}

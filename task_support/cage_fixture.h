#pragma once
#include "opennurbs.h"
#include <cmath>
#include <stdexcept>
namespace cage_fixture {
inline void need(bool ok){if(!ok)throw std::runtime_error("FIXED_CAGE_MISMATCH");}
inline ON_3dPoint q(int i){static const double v[6][3]={{.2,.25,.3},{.7,.25,.4},{.7,.75,.55},{.2,.25,.3},{.7,.75,.55},{.2,.75,.6}};return ON_3dPoint(v[i][0],v[i][1],v[i][2]);}
inline ON_BezierCage cage(int kind){
 ON_BezierCage c;need(c.Create(ON_BoundingBox(ON_3dPoint(0,0,0),ON_3dPoint(1,1,1)),3,3,3));
 for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k){
  double u=i*.5,v=j*.5,w=k*.5;ON_3dPoint p(u,v,w+.2*u*v);
  if(kind==1)p=ON_3dPoint(2*u+.1*v,v,w+.4*u*v+.3*(i==2?1:0));
  if(kind==2)p=ON_3dPoint(i==1?-.25:.25,v,w); // (u-.5)^2 Bernstein coefficients
  if(kind==3)p=ON_3dPoint(-u,v,w+.2*u*v); // reflect rest in x
  need(c.SetCV(i,j,k,p));
 }return c;
}
inline ON_Mesh mesh(bool folded=false){
 ON_Mesh m(2,6,true,true);
 for(int i=0;i<6;++i){auto t=q(i);ON_3dPoint p(t.x,t.y,t.z+.2*t.x*t.y);
  if(folded)p=ON_3dPoint(.09,t.y,t.z);
  need(m.SetVertex(i,p));need(m.SetVertexNormal(i,i==3?ON_3dVector(1,0,0):ON_3dVector(0,0,1)));
  need(m.SetTextureCoord(i,float(i)/7,float(6-i)/7));m.m_C.Append(ON_Color(20+i,40+i,60+i));
 }need(m.SetTriangle(0,0,1,2));need(m.SetTriangle(1,3,4,5));m.UpdateDoublePrecisionVertices();need(m.ComputeFaceNormals());need(m.IsValid());return m;
}
inline ON_3dPoint position(int i){auto t=q(i);return ON_3dPoint(2*t.x+.1*t.y,t.y,t.z+.4*t.x*t.y+.3*t.x*t.x);}
inline ON_3dVector normal(int i){if(i==3){ON_3dVector n(1,-.1,0);need(n.Unitize());return n;}auto t=q(i);double a=.2*t.y+.6*t.x;ON_3dVector n(-a,.1*a-.4*t.x,2);need(n.Unitize());return n;}
inline void check(const ON_Mesh&m){
 ON_Mesh rest=mesh();need(m.VertexCount()==6&&m.FaceCount()==2);need(m.HasSynchronizedDoubleAndSinglePrecisionVertices());
 need(m.m_N.Count()==6&&m.m_T.Count()==6&&m.m_C.Count()==6&&m.m_FN.Count()==2);
 for(int i=0;i<6;++i){need(m.DoublePrecisionVertices()[i].DistanceTo(position(i))<2e-5);
  need(ON_3dPoint(m.m_V[i]).DistanceTo(position(i))<2e-5);need((ON_3dVector(m.m_N[i])-normal(i)).Length()<2e-5);
  need(m.m_T[i].x==rest.m_T[i].x&&m.m_T[i].y==rest.m_T[i].y&&m.m_C[i]==rest.m_C[i]);
 }for(int f=0;f<2;++f)for(int k=0;k<4;++k)need(m.m_F[f].vi[k]==rest.m_F[f].vi[k]);
 need(m.DoublePrecisionVertices()[0].DistanceTo(m.DoublePrecisionVertices()[3])<1e-12);
 for(int f=0;f<2;++f){auto a=position(m.m_F[f].vi[0]),b=position(m.m_F[f].vi[1]),c=position(m.m_F[f].vi[2]);ON_3dVector n=ON_CrossProduct(b-a,c-a);need(n.Unitize());need((ON_3dVector(m.m_FN[f])-n).Length()<2e-5);}
 ON_BoundingBox b=m.BoundingBox();need(b.m_max.x>1.47&&b.m_min.x>.42);
}
inline void write(const ON_Mesh&m,const char*path){ONX_Model model;auto ref=model.AddModelGeometryComponent(&m,nullptr);need(!ref.IsEmpty());need(model.Write(path,80));}
inline void read_check(const char*path){ONX_Model model;need(model.Read(path));ONX_ModelComponentIterator it(model,ON_ModelComponent::Type::ModelGeometry);
 auto g=ON_ModelGeometryComponent::Cast(it.FirstComponent());need(g!=nullptr);auto m=ON_Mesh::Cast(g->Geometry(nullptr));need(m!=nullptr);ON_Mesh restored(*m);need(restored.ComputeFaceNormals());check(restored);need(it.NextComponent()==nullptr);
}
}

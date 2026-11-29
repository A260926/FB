#include "opennurbs_curvedcage.h"
#include "cage_fixture.h"
#include <cstdio>
using namespace cage_fixture;
int main(int argc,char**argv){try{ON::Begin();{
 if(argc==2){read_check(argv[1]);std::puts("FIXED_3DM_OK vertices=6 faces=2 coordinates_normals_uv_colors");}
 else {
  need(argc==1);ON_CurvedCageBinding binding;ON_CurvedCageBinding::Options opts;
  {auto rest=cage(0);auto m=mesh();need(binding.Bind(rest,m,opts)==ON_CurvedCageBinding::Status::Success);}
  for(int i=0;i<6;++i){ON_3dPoint p;need(binding.Parameter(i,p));need(p.DistanceTo(q(i))<1e-7);}
  auto target=cage(1);ON_Mesh out;need(binding.Apply(target,out));check(out);
  write(out,".task-build/fixed-curvedcage.3dm");read_check(".task-build/fixed-curvedcage.3dm");
  auto folded=cage(2);auto badmesh=mesh(true);
  need(binding.Bind(folded,badmesh,opts)==ON_CurvedCageBinding::Status::MultiplePreimages);
  ON_Mesh again;need(binding.Apply(target,again));check(again);
  auto reflect=cage(3);ON_Mesh mirrored;need(binding.Apply(reflect,mirrored));
  for(int i=0;i<6;++i){auto p=q(i);p=ON_3dPoint(-p.x,p.y,p.z+.2*p.x*p.y);need(mirrored.DoublePrecisionVertices()[i].DistanceTo(p)<2e-5);
   ON_3dVector n=i==3?ON_3dVector(1,0,0):ON_3dVector(0,0,-1);need((ON_3dVector(mirrored.m_N[i])-n).Length()<2e-5);}
  auto singular=cage(1);for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k){ON_3dPoint p;need(singular.GetCV(i,j,k,p));p.z=0;need(singular.SetCV(i,j,k,p));}
  need(!binding.Apply(singular,out));check(out);
  ON_Mesh third;need(binding.Apply(target,third));check(third);
  auto rest=cage(0);auto bare=mesh();bare.m_N.SetCount(0);ON_CurvedCageBinding no_normals;
  need(no_normals.Bind(rest,bare,opts)==ON_CurvedCageBinding::Status::Success);ON_Mesh bare_out;need(no_normals.Apply(target,bare_out));need(bare_out.m_N.Count()==0);
  std::puts("FIXED_CAGE_OK curved_rest apply global_ambiguity reflection ownership");
 }
 }ON::End();return 0;}catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}}

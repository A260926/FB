#include <DemBones/DemBones.h>
#include <Eigen/Geometry>
#include <cassert>
#include <cmath>
#include <iostream>
#include <fstream>
using Solver=Dem::DemBones<double,double>;
static Eigen::Matrix4d truth(int k,int j){
 Eigen::Matrix4d x=Eigen::Matrix4d::Identity();
 x.topLeftCorner<3,3>()=Eigen::AngleAxisd((j?-.17:.13)*k,Eigen::Vector3d(0,0,1)).toRotationMatrix();
 x.topRightCorner<3,1>()=j?Eigen::Vector3d(0,.1*k,.3):Eigen::Vector3d(.2*k,0,0);
 return x;
}
static void setup(Solver& d,bool fractional,bool known){
 d.nV=8;d.nB=2;d.nS=1;d.nF=3;d.fStart.resize(2);d.fStart<<0,3;
 d.subjectID=Eigen::VectorXi::Zero(3);d.u.resize(3,8);
 d.u<<0,1,0,0, 3,4,3,3,
      0,0,1,0, 0,0,1,0,
      0,0,0,1, 0,0,0,1;
 d.m=Eigen::Matrix4d::Identity().replicate(3,2);d.v.resize(9,8);
 std::vector<Eigen::Triplet<double>> trip;
 for(int i=0;i<8;++i){
  double a=fractional?.1*(i+1):(i<4?1.:0.);
  if(known){trip.emplace_back(0,i,.5);trip.emplace_back(1,i,.5);}
  else{if(a)trip.emplace_back(0,i,a);if(a!=1.)trip.emplace_back(1,i,1.-a);}
  for(int k=0;k<3;++k){
   Eigen::Vector4d u=d.u.col(i).homogeneous();
   Eigen::Vector4d pt=a*truth(k,0)*u+(1.-a)*truth(k,1)*u;
   d.v.block<3,1>(3*k,i)=pt.head<3>();
  }
 }
 d.w.resize(2,8);d.w.setFromTriplets(trip.begin(),trip.end());
 if(known)for(int k=0;k<3;++k)for(int j=0;j<2;++j)d.m.block<4,4>(4*k,4*j)=truth(k,j);
 d.lockW=Eigen::VectorXd::Zero(8);d.lockM=Eigen::VectorXi::Zero(2);
 d.fv={{0,1,2},{0,3,1},{0,2,3},{1,3,2},{4,5,6},{4,7,5},{4,6,7},{5,7,6}};
 d.nnz=2;d.transAffine=0;d.weightsSmooth=0;d.nTransIters=5;d.nWeightsIters=5;
}
int main(){
 Solver t;setup(t,false,false);t.computeTranformations();
 assert(t.rmse()<1e-10);
 for(int k=0;k<3;++k)for(int j=0;j<2;++j){
  Eigen::Matrix4d m=t.m.block<4,4>(k*4,j*4);
  assert((m-truth(k,j)).norm()<1e-9);
  assert(std::abs(m.topLeftCorner<3,3>().determinant()-1)<1e-10);
 }
 Solver w;setup(w,true,true);w.computeWeights();assert(w.rmse()<1e-9);
 for(int i=0;i<8;++i){assert(std::abs(w.w.coeff(0,i)-.1*(i+1))<1e-8);assert(std::abs(w.w.col(i).sum()-1.)<1e-12);}
 std::ofstream obj(".task-build/baseline.obj");
 for(int i=0;i<8;++i){Eigen::Vector4d pt=Eigen::Vector4d::Zero();for(int j=0;j<2;++j)pt+=w.w.coeff(j,i)*w.m.block<4,4>(8,j*4)*w.u.col(i).homogeneous();obj<<"v "<<pt.x()<<" "<<pt.y()<<" "<<pt.z()<<"\n";}
 for(const auto& f:w.fv)obj<<"f "<<f[0]+1<<" "<<f[1]+1<<" "<<f[2]+1<<"\n";
 obj.close();assert(obj.good());
 std::cout<<"BASELINE frames=3 bones=2 vertices=8 transform_rmse="<<t.rmse()<<" weight_rmse="<<w.rmse()<<" simplex=OK proper_rotation=OK\n";
}

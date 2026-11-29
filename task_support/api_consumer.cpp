#include "FlightMedium.h"
#include "Test.h"
#include <cmath>
#include <cstdio>
int main(){
  if(std::abs(FlightSurvival(SurfaceOrigin,1.0,2.0)-2.0*std::exp(-2.0))>1e-10)return 71;
  if(std::abs(FlightSurvival(CollisionOrigin,1.0,2.0)-3.0*std::exp(-2.0))>1e-10)return 72;
  double q=FlightQuantile(CollisionOrigin,1.0,0.5); if(!(q>1&&q<2))return 73;
  InitializeTest(); UpdateTest(0,0,8,8,0);
  if(!ConfigureFlight(1.0,float3(0.5f),std::vector<FlightBox>{}))return 74;
  uint32_t state=17;int rays=0;
  float3 c=TraceFlight(Ray(float3(0,100,0),float3(0,1,0)),state,rays);
  ShutdownTest(); if(rays<=0||std::abs(c.getX()-.15f)>1e-5||std::abs(c.getY()-.21f)>1e-5||std::abs(c.getZ()-.3f)>1e-5)return 75;
  std::puts("FLIGHT_API_CONSUMER_COMPLETE");
}

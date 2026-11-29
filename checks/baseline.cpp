#include "AmbisonicEncoder.h"
#include "AmbisonicRotator.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){
 spaudio::AmbisonicEncoder enc; spaudio::BFormat bf;
 assert(enc.Configure(3,true,48000,0)); assert(bf.Configure(3,true,19));
 float x[19]; for(int n=0;n<19;n++)x[n]=0.2f*std::sin(0.3f*n)+0.1f;
 enc.SetPosition({0,0,1}); enc.Process(x,19,&bf);
 for(int n=0;n<19;n++) { assert(std::abs(bf.GetChannelPointer(0)[n]-x[n])<1e-6); assert(std::abs(bf.GetChannelPointer(3)[n]-x[n])<1e-6); assert(std::abs(bf.GetChannelPointer(1)[n])<1e-6); }
 spaudio::AmbisonicRotator rot; assert(rot.Configure(3,true,19,48000,0));
 rot.Process(&bf,19);
 for(int n=0;n<19;n++)assert(std::abs(bf.GetChannelPointer(3)[n]-x[n])<1e-6);
 std::cout<<"SPATIAL_BASELINE_OK frames=19 channels=16 max_error<1e-6\n";
}

#include "headless.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
int main(){headless::Factory f;
const char*json=R"JSON({"version":"5.5","compatibleVersion":"5.5","name":"cpu","frameRate":4,"armature":[{"name":"rig","type":"Armature","bone":[{"name":"root"},{"name":"tip","parent":"root","transform":{"x":2,"y":1}}],"animation":[{"name":"move","duration":4,"playTimes":0,"bone":[{"name":"root","translateFrame":[{"duration":2,"x":0,"y":0,"tweenEasing":0},{"duration":2,"x":4,"y":0,"tweenEasing":0}]}]}]}]})JSON";
if(!f.parseDragonBonesData(json))throw std::runtime_error("parse failed");
auto a=f.buildArmature("rig");if(!a)throw std::runtime_error("build failed");
auto state=a->getAnimation()->play("move",0);if(!state)throw std::runtime_error("play failed");
a->advanceTime(.25f);auto root=a->getBone("root");auto tip=a->getBone("tip");
if(!root||!tip||std::fabs(root->globalTransformMatrix.tx-2)>1e-4||std::fabs(tip->globalTransformMatrix.tx-4)>1e-4)throw std::runtime_error("pose mismatch");
std::cout<<"DRAGONBONES_BASELINE_OK root="<<root->globalTransformMatrix.tx<<" tip="<<tip->globalTransformMatrix.tx<<" time="<<state->getCurrentTime()<<"\n";
a->dispose();f.runtime.advanceTime(0);
}

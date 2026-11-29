// Fixed API consumer; only a one-vertex normal path, not the requested implementation.
#include "SkeletalAnimation/SkinningAdjoint.h"
#include "fixture.h"
#include <cmath>
int main(){
 SA::SkeletalModel m;skin_fixture::make(m);SA::SkinningTape tape;
 if(!SA::RecordSkinning(m,{0},tape)||tape.positions.size()!=1)return 10;
 if(glm::length(tape.positions[0]-glm::dvec3(3,1,0))>2e-5)return 11;
 SA::SkinningGradient g;
 if(!SA::BackpropSkinning(tape,{glm::dvec3(1,0,0)},g))return 12;
 if(g.channels.size()!=1||g.channels[0].positionKeys.size()!=2||g.channels[0].rotationKeys.size()!=2)return 13;
 if(glm::length(g.channels[0].positionKeys[0]-glm::dvec3(1,0,0))>2e-5)return 14;
 if(glm::length(g.channels[0].positionKeys[1])>2e-5)return 15;
 return 0;
}

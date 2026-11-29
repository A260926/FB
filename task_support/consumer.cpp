#include "fixture.h"
#include "ofbx_morph.h"
#include <cmath>
#include <cstdio>
int main(){auto s=load_fixture();auto g=s->getGeometry(0);auto c=g->getBlendShape()->getBlendShapeChannel(0);if(c->getFullWeightsCount()!=2||c->getFullWeights()[0]!=50||c->getFullWeights()[1]!=100)return 1;ofbx::MorphBake m;ofbx::MorphChannelTrack t{0,{{0,0,100,100},{1,100,100,100}}};ofbx::compileProgressiveMorph(*g,{t},0,1,64,m);s->destroy();if(m.base_positions.size()!=3||m.targets.size()!=2||m.targets[0].size()!=3||m.targets[1].size()!=3||m.times.size()!=3)return 2;if(std::abs(m.times[1]-.5)>1e-10||m.values.size()!=6||m.in_tangent.size()!=6||m.out_tangent.size()!=6)return 3;if(std::abs(m.values[2]-1)>1e-10||std::abs(m.values[3])>1e-10)return 4;if(m.targets[0][1].z!=2||m.targets[1][2].y!=3)return 5;puts("MORPH_API_OK targets=2 keys=3");}

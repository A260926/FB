// Fixed consumer: calls the requested API; contains no phase-sync implementation.
#include "egPhaseSync.h"
#include "egModel.h"
#include "egModules.h"
#include "egScene.h"
#include "fixtures.h"
#include <cmath>
using namespace Horde3D;
int main() {
 if(!h3dInit(static_cast<H3DRenderDevice::List>(256))) return 10;
 h3dSetOption(H3DOptions::FastAnimation,0);
 H3DRes a=motion_fixture::load(H3DResTypes::Animation,"probe.anim",motion_fixture::animation());
 H3DRes g=motion_fixture::load(H3DResTypes::Geometry,"probe.geo",motion_fixture::geometry());
 if(!a||!g)return 11;
 H3DNode h=h3dAddModelNode(H3DRootNode,"probe",g);
 h3dAddJointNode(h,"root",0);
 auto *model=static_cast<ModelNode*>(Modules::sceneMan().resolveNodeHandle(h));
 auto *anim=static_cast<AnimationResource*>(Modules::resMan().resolveResHandle(a));
 PhaseSyncConfig config; config.initialPhase=.25;
 PhaseSyncClip clip;clip.stage=0;clip.animation=anim;clip.fps=1;clip.markers={0,2};
 config.clips={clip};PhaseSyncKey key;key.seconds=0;key.weights={1};config.keys={key};
 if(!model->configurePhaseSync(config)||!model->applyPhaseSync(0))return 12;
 if(std::abs(model->getPhaseSyncPhase()-.25)>1e-8)return 13;
 if(!model->applyPhaseSync(.5)||std::abs(model->getPhaseSyncPhase()-.5)>1e-8)return 14;
 model->clearPhaseSync();h3dRelease();
 return 0;
}

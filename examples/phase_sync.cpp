// *************************************************************************************************
//
// Headless phase synchronization demo. Builds a two-clip synchronization group on a synthetic
// model, drives it through the public ModelNode API and prints the resulting phase and pose.
// No window or GPU is required (NULL render backend).
//
// *************************************************************************************************

#include "task_support/fixtures.h"
#include "egPhaseSync.h"
#include "egModel.h"
#include "egModules.h"
#include "egScene.h"
#include "Horde3D.h"

#include <cmath>
#include <iostream>


using namespace Horde3D;
using namespace motion_fixture;

namespace {

int failures = 0;

void check( bool condition, const char *expr, const char *file, int line )
{
	if( !condition )
	{
		std::cerr << "DEMO_FAIL " << file << ":" << line << " " << expr << "\n";
		++failures;
	}
}

}  // namespace

#define DEMO_CHECK( x ) check( ( x ), #x, __FILE__, __LINE__ )

int main()
{
	if( !h3dInit( static_cast< H3DRenderDevice::List >( 256 ) ) ) return 10;
	h3dSetOption( H3DOptions::FastAnimation, 0 );

	H3DRes anim = load( H3DResTypes::Animation, "demo.anim", animation() );
	H3DRes geo = load( H3DResTypes::Geometry, "demo.geo", geometry() );
	DEMO_CHECK( anim != 0 && geo != 0 );

	H3DNode modelHandle = h3dAddModelNode( H3DRootNode, "demo_model", geo );
	H3DNode root = h3dAddJointNode( modelHandle, "root", 0 );
	h3dAddJointNode( root, "limb", 1 );
	Modules::sceneMan().updateNodes();
	auto *model = static_cast< ModelNode * >( Modules::sceneMan().resolveNodeHandle( modelHandle ) );
	auto *animRes = static_cast< AnimationResource * >( Modules::resMan().resolveResHandle( anim ) );

	// Two clips share the three-frame animation (period 2 s at 1 fps), each with the single
	// marker interval [0, 2]. Weights cross-fade from (1, 1) to (2, 0) over the first second.
	PhaseSyncConfig config;
	config.initialPhase = 0.0;
	for( int stage = 0; stage < 2; ++stage )
	{
		PhaseSyncClip clip;
		clip.stage = stage;
		clip.animation = animRes;
		clip.fps = 1.0;
		clip.markers = { 0.0, 2.0 };
		config.clips.push_back( clip );
	}
	PhaseSyncKey k0; k0.seconds = 0.0; k0.weights = { 1.0, 1.0 };
	PhaseSyncKey k1; k1.seconds = 1.0; k1.weights = { 2.0, 0.0 };
	config.keys = { k0, k1 };

	DEMO_CHECK( model->configurePhaseSync( config ) );
	DEMO_CHECK( std::fabs( model->getPhaseSyncPhase() ) < 1e-12 );

	// Applying at t = 0 commits the stages without advancing the phase
	DEMO_CHECK( model->applyPhaseSync( 0.0 ) );
	DEMO_CHECK( std::fabs( model->getPhaseSyncPhase() ) < 1e-12 );

	// Total weight stays 2 and every interval length is 2, so dq/dt = 2 / (2 * 2) = 0.5
	DEMO_CHECK( model->applyPhaseSync( 1.0 ) );
	const double phaseAtOne = model->getPhaseSyncPhase();
	std::cout << "phase(t=1.0) = " << phaseAtOne << " (expected 0.5)\n";
	DEMO_CHECK( std::fabs( phaseAtOne - 0.5 ) < 2e-6 );

	// Both stages map q = 0.5 to frame time 1.0; after the key, stage 0 carries weight 2 and
	// stage 1 weight 0.
	float time0, weight0, time1, weight1;
	model->getAnimParams( 0, &time0, &weight0 );
	model->getAnimParams( 1, &time1, &weight1 );
	std::cout << "stage0 time=" << time0 << " weight=" << weight0 << "\n";
	std::cout << "stage1 time=" << time1 << " weight=" << weight1 << "\n";
	DEMO_CHECK( std::fabs( time0 - 1.0f ) < 1e-6f && std::fabs( time1 - 1.0f ) < 1e-6f );
	DEMO_CHECK( std::fabs( weight0 - 2.0f ) < 1e-6f && std::fabs( weight1 ) < 1e-6f );

	// The blended pose is visible through the ordinary node matrices: root frame 1 has x = 3
	const float *relMat = 0;
	h3dGetNodeTransMats( root, &relMat, 0 );
	std::cout << "root rel translation x=" << relMat[12] << " (expected 3)\n";
	DEMO_CHECK( std::fabs( relMat[12] - 3.0f ) < 2e-4f );

	// Repeated and backwards queries are deterministic
	DEMO_CHECK( model->applyPhaseSync( 0.25 ) );
	const double backPhase = model->getPhaseSyncPhase();
	DEMO_CHECK( model->applyPhaseSync( 0.25 ) );
	DEMO_CHECK( std::fabs( model->getPhaseSyncPhase() - backPhase ) < 1e-12 );
	DEMO_CHECK( std::fabs( backPhase - 0.125 ) < 2e-6 );

	model->clearPhaseSync();
	h3dRelease();

	if( failures != 0 )
	{
		std::cout << "PHASE_SYNC_DEMO_FAILED checks_failed=" << failures << "\n";
		return 1;
	}
	std::cout << "PHASE_SYNC_DEMO_OK\n";
	return 0;
}

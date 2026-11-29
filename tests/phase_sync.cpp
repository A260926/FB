// *************************************************************************************************
//
// Phase synchronization task cases. No main(): task_support/driver.c provides the runner and the
// TASK_CHECK implementation.
//
// *************************************************************************************************

#include "task_support/check.h"
#include "task_support/fixtures.h"
#include "egPhaseSync.h"
#include "egModel.h"
#include "egModules.h"
#include "egScene.h"
#include "Horde3D.h"

#include <vector>
#include <string>
#include <cmath>


using namespace Horde3D;
using namespace motion_fixture;

namespace {

const double PI = 3.14159265358979323846;

struct F3 { float x, y, z; };

// -------------------------------------------------------------------------------------------------
// Programmatic H3DA generation
// -------------------------------------------------------------------------------------------------

// One animated entity with identity rotation/scale and the given per-frame translations, plus
// constant (single-frame, compressed) entities for the static-track checks.
static Bytes makeAnim( int numFrames, const std::vector< std::string > &animatedNames,
                       const std::vector< std::vector< F3 > > &tracks,
                       const std::vector< std::string > &constantNames )
{
	Bytes b;
	b.text( "H3DA", 4 );
	b.u32( 3 );
	b.u32( (uint32_t)( animatedNames.size() + constantNames.size() ) );
	b.u32( (uint32_t)numFrames );

	for( size_t e = 0; e < animatedNames.size(); ++e )
	{
		b.text( animatedNames[e].c_str(), 256 );
		b.u8( 0 );  // Not compressed
		for( int f = 0; f < numFrames; ++f )
		{
			b.f32( 0 ); b.f32( 0 ); b.f32( 0 ); b.f32( 1 );  // Identity quaternion
			b.f32( tracks[e][f].x ); b.f32( tracks[e][f].y ); b.f32( tracks[e][f].z );
			b.f32( 1 ); b.f32( 1 ); b.f32( 1 );               // Unit scale
		}
	}
	for( size_t e = 0; e < constantNames.size(); ++e )
	{
		b.text( constantNames[e].c_str(), 256 );
		b.u8( 1 );  // Compressed: single frame
		b.f32( 0 ); b.f32( 0 ); b.f32( 0 ); b.f32( 1 );
		b.f32( 0 ); b.f32( 0 ); b.f32( 0 );
		b.f32( 1 ); b.f32( 1 ); b.f32( 1 );
	}
	return b;
}

// -------------------------------------------------------------------------------------------------
// Programmatic H3DG generation: two skinned joints with non-identity inverse bind matrices,
// three vertices (single-joint and two-joint binding) and one morph target.
// -------------------------------------------------------------------------------------------------

static void writeTransMatrix( Bytes &b, float tx, float ty, float tz )
{
	for( int i = 0; i < 16; ++i )
		b.f32( i == 12 ? tx : i == 13 ? ty : i == 14 ? tz : ( i % 5 == 0 ? 1.f : 0.f ) );
}

static Bytes makeGeo( bool withMorph )
{
	const int jointCount = 2;
	const int vertCount = 3;
	const F3 positions[vertCount] = { { 1, 0, 0 }, { 0, 2, 0 }, { 0, 0, 3 } };
	const unsigned char jointIdx[vertCount][4] = { { 1, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 1, 0, 0 } };
	const unsigned char jointWt[vertCount][4] = { { 255, 0, 0, 0 }, { 255, 0, 0, 0 }, { 128, 127, 0, 0 } };

	Bytes b;
	b.text( "H3DG", 4 );
	b.u32( 5 );
	b.u32( jointCount );
	writeTransMatrix( b, 0.3f, 0.0f, 0.0f );   // Inverse bind of root
	writeTransMatrix( b, 0.5f, 0.5f, 0.0f );   // Inverse bind of limb

	b.u32( 5 );            // Five vertex streams
	b.u32( vertCount );
	b.u32( 0 ); b.u32( 12 );
	for( int i = 0; i < vertCount; ++i ) b.f32( positions[i].x ), b.f32( positions[i].y ), b.f32( positions[i].z );
	for( int stream = 1; stream <= 2; ++stream )
	{
		b.u32( stream ); b.u32( 6 );
		for( int i = 0; i < vertCount; ++i )
			b.u16( stream == 1 ? 32767 : 0 ), b.u16( 0 ), b.u16( 0 );
	}
	b.u32( 4 ); b.u32( 4 );
	for( int i = 0; i < vertCount; ++i )
		for( int c = 0; c < 4; ++c ) b.u8( jointIdx[i][c] );
	b.u32( 5 ); b.u32( 4 );
	for( int i = 0; i < vertCount; ++i )
		for( int c = 0; c < 4; ++c ) b.u8( jointWt[i][c] );

	b.u32( 3 );  // Three indices
	b.u32( 0 ); b.u32( 1 ); b.u32( 2 );

	b.u32( withMorph ? 1 : 0 );
	if( withMorph )
	{
		b.text( "lift", 256 );
		b.u32( 1 );            // One modified vertex
		b.u32( 0 );            // Vertex index
		b.u32( 3 );            // Three morph streams
		b.u32( 0 ); b.u32( 12 );
		b.f32( 0 ); b.f32( 0.5f ); b.f32( 0 );  // Position difference
		b.u32( 1 ); b.u32( 12 );
		b.f32( 0 ); b.f32( 0 ); b.f32( 0 );     // Normal difference
		b.u32( 2 ); b.u32( 12 );
		b.f32( 0 ); b.f32( 0 ); b.f32( 0 );     // Tangent difference
	}
	return b;
}

static H3DRes loadBytes( int type, const char *name, const Bytes &bytes )
{
	H3DRes r = h3dAddResource( type, name, 0 );
	return r && h3dLoadResource( r, bytes.data.data(), (int)bytes.data.size() ) ? r : 0;
}

// -------------------------------------------------------------------------------------------------
// Independent high-precision reference: fine-step midpoint integration of dq/dt = N/D
// -------------------------------------------------------------------------------------------------

struct RefClip { double fps; std::vector< double > markers; };
struct RefKey { double seconds; std::vector< double > weights; };

static double refWeight( const std::vector< RefKey > &keys, double t, int clip )
{
	if( t <= keys.front().seconds ) return keys.front().weights[clip];
	if( t >= keys.back().seconds ) return keys.back().weights[clip];
	size_t j = 1;
	while( j < keys.size() && keys[j].seconds <= t ) ++j;
	double a = ( t - keys[j - 1].seconds ) / ( keys[j].seconds - keys[j - 1].seconds );
	return keys[j - 1].weights[clip] +
		( keys[j].weights[clip] - keys[j - 1].weights[clip] ) * a;
}

// Independent high-precision reference: midpoint quadrature of dq/dt = N/D with every step
// geometrically constrained not to straddle a weight-key or marker boundary. The engine itself
// integrates the same ODE in closed form, so this is a method-independent check; avoiding kinks
// inside steps leaves only the smooth O(h^2) midpoint error.
static double refPhaseImpl( const std::vector< RefClip > &clips, const std::vector< RefKey > &keys,
                            double initialPhase, double seconds, double baseStep )
{
	const int intervalCount = (int)clips[0].markers.size() - 1;

	auto intervalOf = [&]( double q ) {
		long whole = (long)std::floor( q );
		int k = (int)( whole % intervalCount );
		if( k < 0 ) k += intervalCount;
		return k;
	};
	auto rateAt = [&]( double t, int k ) {
		double num = 0.0, den = 0.0;
		for( size_t i = 0; i < clips.size(); ++i )
		{
			const double w = refWeight( keys, t, (int)i );
			den += w * ( clips[i].markers[k + 1] - clips[i].markers[k] );
			num += w;
		}
		return num > 0.0 ? num / den : 0.0;
	};

	double t = 0.0;
	double q = initialPhase;
	while( t < seconds - 1e-13 )
	{
		double dt = std::min( baseStep, seconds - t );

		// Do not straddle a weight-key boundary
		for( size_t j = 1; j < keys.size(); ++j )
		{
			if( keys[j].seconds > t && keys[j].seconds < t + dt )
				dt = keys[j].seconds - t;
		}

		// Do not straddle a marker boundary either; bisect until the step stays inside the cell
		bool snapped = false;
		for( int guard = 0; guard < 40; ++guard )
		{
			const double dq = rateAt( t + dt * 0.5, intervalOf( q ) ) * dt;
			if( std::floor( q + dq ) == std::floor( q ) ) break;
			dt *= 0.5;
			if( dt < 1e-12 ) { q = std::floor( q ) + 1.0; snapped = true; break; }
		}
		if( !snapped ) q += rateAt( t + dt * 0.5, intervalOf( q ) ) * dt;
		t += dt;
	}
	return q;
}

static double refPhase( const std::vector< RefClip > &clips, const std::vector< RefKey > &keys,
                        double initialPhase, double seconds )
{
	return refPhaseImpl( clips, keys, initialPhase, seconds, 2e-5 );
}

static double refClipTime( const RefClip &clip, double phase )
{
	const int m = (int)clip.markers.size() - 1;
	const double whole = std::floor( phase );
	const double f = phase - whole;
	int k = (long)whole % m;
	if( k < 0 ) k += m;
	return clip.markers[k] + f * ( clip.markers[k + 1] - clip.markers[k] );
}

// Piecewise-linear sampling of the generated animation translations (frame f holds tracks[*][f]).
static float trackValue( const std::vector< F3 > &track, int axis, double frameTime )
{
	const int last = (int)track.size() - 1;
	if( frameTime <= 0 ) return axis == 0 ? track[0].x : axis == 1 ? track[0].y : track[0].z;
	if( frameTime >= last )
	{
		const F3 &v = track[last];
		return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
	}
	const int f0 = (int)std::floor( frameTime );
	const double a = frameTime - f0;
	const F3 &v0 = track[f0];
	const F3 &v1 = track[f0 + 1];
	const float a0 = axis == 0 ? v0.x : axis == 1 ? v0.y : v0.z;
	const float a1 = axis == 0 ? v1.x : axis == 1 ? v1.y : v1.z;
	return (float)( a0 + ( a1 - a0 ) * a );
}

// -------------------------------------------------------------------------------------------------
// Shared scenario: three clips, four frames each, period 3 s, non-uniform marker intervals
// -------------------------------------------------------------------------------------------------

struct Scenario
{
	H3DRes anim[3];
	H3DRes geo;
	std::vector< std::vector< F3 > > tracks[3];
	std::vector< RefClip > refClips;
	std::vector< RefKey > refKeys;
};

static Scenario makeScenario( bool withMorph )
{
	Scenario s;
	const std::vector< std::string > names = { "root" };
	const std::vector< std::string > constants = { "const" };

	s.tracks[0] = { { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 }, { 3, 0, 0 } } };    // walk: +x
	s.tracks[1] = { { { 0, 0, 0 }, { 2, 0, 0 }, { 5, 0, 0 }, { 9, 0, 0 } } };    // run:  +x, uneven steps
	s.tracks[2] = { { { 0, 0, 0 }, { 0, 0.5f, 0 }, { 0, 1.5f, 0 }, { 0, 3, 0 } } };  // side: +y

	Bytes a0 = makeAnim( 4, names, s.tracks[0], constants );
	Bytes a1 = makeAnim( 4, names, s.tracks[1], constants );
	Bytes a2 = makeAnim( 4, names, s.tracks[2], constants );
	s.anim[0] = loadBytes( H3DResTypes::Animation, "walk.anim", a0 );
	s.anim[1] = loadBytes( H3DResTypes::Animation, "run.anim", a1 );
	s.anim[2] = loadBytes( H3DResTypes::Animation, "side.anim", a2 );
	s.geo = loadBytes( H3DResTypes::Geometry, "skinned.geo", makeGeo( withMorph ) );

	// Same interval count M=3 on every clip, deliberately different interval lengths
	s.refClips = {
		{ 1.0, { 0.0, 0.5, 1.5, 3.0 } },
		{ 1.0, { 0.0, 1.0, 2.0, 3.0 } },
		{ 1.0, { 0.0, 0.2, 1.2, 3.0 } }
	};
	// Time-varying consensus weights
	s.refKeys = {
		{ 0.0, { 1.0, 1.0, 1.0 } },
		{ 2.0, { 2.0, 0.0, 1.0 } },
		{ 4.0, { 2.0, 2.0, 1.0 } }
	};
	return s;
}

static PhaseSyncConfig makeConfig( const Scenario &s, AnimationResource *const anims[3],
                                   const int stages[3], double initialPhase,
                                   const std::vector< RefKey > *keysOverride = 0 )
{
	PhaseSyncConfig cfg;
	cfg.initialPhase = initialPhase;
	for( int i = 0; i < 3; ++i )
	{
		PhaseSyncClip clip;
		clip.stage = stages[i];
		clip.animation = anims[i];
		clip.fps = s.refClips[i].fps;
		clip.markers = s.refClips[i].markers;
		cfg.clips.push_back( clip );
	}
	const std::vector< RefKey > &keys = keysOverride ? *keysOverride : s.refKeys;
	for( size_t i = 0; i < keys.size(); ++i )
	{
		PhaseSyncKey key;
		key.seconds = keys[i].seconds;
		key.weights = keys[i].weights;
		cfg.keys.push_back( key );
	}
	return cfg;
}

struct Rig
{
	H3DNode parent;
	H3DNode model;
	H3DNode root;
	H3DNode limb;
	H3DNode rest;
	ModelNode *mn;
};

static Rig makeRig( H3DRes geo, bool swSkinning, const F3 &modelPos, bool withMesh )
{
	Rig r;
	r.parent = h3dAddGroupNode( H3DRootNode, "placement" );
	h3dSetNodeTransform( r.parent, 7, 0, -3, 0, 30, 0, 1, 1, 1 );
	r.model = h3dAddModelNode( r.parent, "character", geo );
	h3dSetNodeTransform( r.model, modelPos.x, modelPos.y, modelPos.z, 0, 0, 0, 1, 1, 1 );
	if( swSkinning ) h3dSetNodeParamI( r.model, H3DModel::SWSkinningI, 1 );
	r.root = h3dAddJointNode( r.model, "root", 0 );
	r.limb = h3dAddJointNode( r.root, "limb", 1 );
	h3dSetNodeTransform( r.limb, 0, 2, 0, 0, 0, 0, 1, 1, 1 );
	r.rest = h3dAddJointNode( r.root, "rest", 2 );
	h3dSetNodeTransform( r.rest, 0, 0, 2, 0, 0, 0, 1, 1, 1 );
	if( withMesh )
	{
		H3DRes material = h3dAddResource( H3DResTypes::Material, "unrendered.material", 0 );
		h3dAddMeshNode( r.model, "triangle", material, H3DMeshPrimType::TriangleList, 0, 3, 0, 2 );
	}
	Modules::sceneMan().updateNodes();
	r.mn = (ModelNode *)Modules::sceneMan().resolveNodeHandle( r.model );
	return r;
}

static bool nearEq( double a, double b, double eps )
{
	return std::isfinite( a ) && std::isfinite( b ) && std::fabs( a - b ) <= eps;
}

static bool initEngine()
{
	if( !h3dInit( static_cast< H3DRenderDevice::List >( 256 ) ) ) return false;
	h3dSetOption( H3DOptions::FastAnimation, 0 );
	return true;
}

static AnimationResource *const *resolveAnims( const Scenario &s, AnimationResource *out[3] )
{
	for( int i = 0; i < 3; ++i )
		out[i] = (AnimationResource *)Modules::resMan().resolveResHandle( s.anim[i] );
	return out;
}

// =================================================================================================
// clock group: phase integration, determinism, freeze, laps, backwards queries
// =================================================================================================

static int clock_initial_and_zero()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 1.25 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), 1.25, 1e-12 ) );

	// First apply, even at zero seconds, commits the pose; the phase itself stays at the initial one
	TASK_CHECK( rig.mn->applyPhaseSync( 0.0 ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), 1.25, 1e-12 ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 0.0 ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), 1.25, 1e-12 ) );

	// Illegal queries leave phase and configuration untouched
	const double before = rig.mn->getPhaseSyncPhase();
	TASK_CHECK( !rig.mn->applyPhaseSync( -0.0001 ) );
	TASK_CHECK( !rig.mn->applyPhaseSync( 30.0001 ) );
	TASK_CHECK( !rig.mn->applyPhaseSync( std::nan( "" ) ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), before, 1e-12 ) );

	// The range endpoints are legal, including the full 30 s span
	TASK_CHECK( rig.mn->applyPhaseSync( 30.0 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() > 1.25 );
	const double expected30 = refPhase( s.refClips, s.refKeys, 1.25, 30.0 );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), expected30, 2e-6 ) );
	h3dRelease();
	return 0;
}

static int clock_reference_tracking()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 3, 4, 5 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.37 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	const double probes[] = { 0.0, 0.13, 0.7, 1.5, 2.0, 2.0001, 3.4, 4.0, 5.25, 7.0 };
	for( double t : probes )
	{
		TASK_CHECK( rig.mn->applyPhaseSync( t ) );
		const double expected = refPhase( s.refClips, s.refKeys, 0.37, t );
		TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), expected, 2e-6 ) );
	}
	h3dRelease();
	return 0;
}

static int clock_split_matches_direct()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 6, 7, 8 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	// Direct query
	TASK_CHECK( rig.mn->applyPhaseSync( 3.0 ) );
	const double direct = rig.mn->getPhaseSyncPhase();

	// Split query landing on key and marker boundaries along the way
	for( double t : { 0.4, 1.1, 1.9999, 2.0, 2.6, 3.0 } )
		TASK_CHECK( rig.mn->applyPhaseSync( t ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), direct, 2e-7 ) );

	// Repeated identical queries are bit-for-bit stable
	TASK_CHECK( rig.mn->applyPhaseSync( 3.0 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == direct );
	h3dRelease();
	return 0;
}

static int clock_backward_query()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 9, 10, 11 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.9 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	TASK_CHECK( rig.mn->applyPhaseSync( 6.5 ) );
	const double farPhase = rig.mn->getPhaseSyncPhase();
	TASK_CHECK( farPhase > 0.9 );

	// Going backwards reproduces the same result as a fresh forward query from the initial state
	TASK_CHECK( rig.mn->applyPhaseSync( 1.3 ) );
	const double backPhase = rig.mn->getPhaseSyncPhase();
	const double expected = refPhase( s.refClips, s.refKeys, 0.9, 1.3 );
	TASK_CHECK( nearEq( backPhase, expected, 2e-6 ) );
	TASK_CHECK( backPhase < farPhase );
	h3dRelease();
	return 0;
}

static int clock_freeze_and_resume()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 2, 4 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	// All-zero weight interval [2, 4]; phase must freeze, then continue from the frozen phase
	std::vector< RefKey > keys = {
		{ 0.0, { 1.0, 0.0, 0.0 } },
		{ 1.0, { 1.0, 0.0, 0.0 } },
		{ 2.0, { 0.0, 0.0, 0.0 } },
		{ 4.0, { 0.0, 0.0, 0.0 } },
		{ 5.0, { 1.0, 0.0, 0.0 } }
	};
	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.1, &keys );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	TASK_CHECK( rig.mn->applyPhaseSync( 2.0 ) );
	const double frozenAt = rig.mn->getPhaseSyncPhase();
	TASK_CHECK( rig.mn->applyPhaseSync( 3.0 ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), frozenAt, 1e-12 ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 4.0 ) );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), frozenAt, 1e-12 ) );

	TASK_CHECK( rig.mn->applyPhaseSync( 5.5 ) );
	const double expected = refPhase( s.refClips, keys, 0.1, 5.5 );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), expected, 2e-6 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() > frozenAt );
	h3dRelease();
	return 0;
}

static int clock_multiple_laps()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 1, 3, 5 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 2.5 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	TASK_CHECK( rig.mn->applyPhaseSync( 25.0 ) );
	const double phase = rig.mn->getPhaseSyncPhase();
	const double expected = refPhase( s.refClips, s.refKeys, 2.5, 25.0 );
	TASK_CHECK( nearEq( phase, expected, 2e-6 ) );
	// Many full laps (each M=3 phase units) must have passed
	TASK_CHECK( phase > 2.5 + 3.0 * 5.0 );
	// A full lap must return every clip to its starting time
	TASK_CHECK( nearEq( refClipTime( s.refClips[0], phase ),
	                    refClipTime( s.refClips[0], phase + 3.0 ), 1e-12 ) );
	h3dRelease();
	return 0;
}

// =================================================================================================
// mapping group: phase -> per-clip marker intervals and weight passthrough
// =================================================================================================

static int mapping_nonuniform_intervals()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.5 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 0.0 ) );

	// q = 0.5: halfway through marker interval 0 of every clip
	float t0, w0, t1, w1, t2, w2;
	rig.mn->getAnimParams( 0, &t0, &w0 );
	rig.mn->getAnimParams( 1, &t1, &w1 );
	rig.mn->getAnimParams( 2, &t2, &w2 );
	TASK_CHECK( nearEq( t0, 0.25, 1e-6 ) );  // walk: 0 + .5*(0.5-0), fps=1
	TASK_CHECK( nearEq( t1, 0.50, 1e-6 ) );  // run:  0 + .5*(1.0-0)
	TASK_CHECK( nearEq( t2, 0.10, 1e-6 ) );  // side: 0 + .5*(0.2-0)
	TASK_CHECK( nearEq( w0, 1.0, 1e-6 ) && nearEq( w1, 1.0, 1e-6 ) && nearEq( w2, 1.0, 1e-6 ) );
	h3dRelease();
	return 0;
}

static int mapping_marker_cross_and_wrap()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 2, 3, 4 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 2.5 ) );
	const double phase = rig.mn->getPhaseSyncPhase();

	// Every stage time must agree with the marker mapping of the reported phase (fps = 1)
	for( int i = 0; i < 3; ++i )
	{
		float t, w;
		rig.mn->getAnimParams( stages[i], &t, &w );
		TASK_CHECK( nearEq( t, refClipTime( s.refClips[i], phase ), 1e-5 ) );
	}

	// A full lap later maps to the same clip time (markers repeat every M=3 phase units)
	const double wrapped = phase + 3.0;
	for( int i = 0; i < 3; ++i )
		TASK_CHECK( nearEq( refClipTime( s.refClips[i], wrapped ),
		                    refClipTime( s.refClips[i], phase ), 1e-12 ) );

	// Fraction at an exact integer phase is zero and clip time is a marker
	PhaseSyncConfig intCfg = makeConfig( s, anims, stages, 2.0 );
	Rig rig2 = makeRig( s.geo, false, F3{ 5, 0, 0 }, false );
	TASK_CHECK( rig2.mn->configurePhaseSync( intCfg ) );
	TASK_CHECK( rig2.mn->applyPhaseSync( 0.0 ) );
	float t = 0.0f, w = 0.0f;
	rig2.mn->getAnimParams( stages[0], &t, &w );
	TASK_CHECK( nearEq( t, s.refClips[0].markers[2], 1e-6 ) );
	h3dRelease();
	return 0;
}

static int mapping_weight_interpolation()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 5, 6, 7 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );

	// Mid-key weights are linearly interpolated; past the last key they stay constant
	TASK_CHECK( rig.mn->applyPhaseSync( 1.0 ) );
	float w0, w1, w2, dummy;
	rig.mn->getAnimParams( stages[0], &dummy, &w0 );
	rig.mn->getAnimParams( stages[1], &dummy, &w1 );
	rig.mn->getAnimParams( stages[2], &dummy, &w2 );
	TASK_CHECK( nearEq( w0, 1.5, 1e-6 ) );  // 1 -> 2 over [0,2]
	TASK_CHECK( nearEq( w1, 0.5, 1e-6 ) );  // 1 -> 0 over [0,2]
	TASK_CHECK( nearEq( w2, 1.0, 1e-6 ) );

	TASK_CHECK( rig.mn->applyPhaseSync( 6.0 ) );
	rig.mn->getAnimParams( stages[0], &dummy, &w0 );
	rig.mn->getAnimParams( stages[1], &dummy, &w1 );
	rig.mn->getAnimParams( stages[2], &dummy, &w2 );
	TASK_CHECK( nearEq( w0, 2.0, 1e-6 ) && nearEq( w1, 2.0, 1e-6 ) && nearEq( w2, 1.0, 1e-6 ) );
	h3dRelease();
	return 0;
}

// =================================================================================================
// pipeline group: real joints, non-identity inverse bind, morph, software skinning, parent rigid
// =================================================================================================

static int pipeline_blended_pose()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.2 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 2.5 ) );
	const double phase = rig.mn->getPhaseSyncPhase();

	// Expected root translation. The controller runs all same-layer non-additive stages in
	// descending stage order: the first active stage assigns its pose and each later stage lerps
	// in with its layer-normalized weight (the production hierarchical TRS blend, not a flat
	// weighted mean). Rotations are identity here, so translation lerp is exact.
	double weights[3];
	for( int i = 0; i < 3; ++i ) weights[i] = refWeight( s.refKeys, 2.5, i );
	const double wsum = weights[0] + weights[1] + weights[2];
	TASK_CHECK( wsum > 0.0 );
	double expX = 0.0, expY = 0.0;
	bool firstStage = true;
	for( int i = 2; i >= 0; --i )
	{
		const double frameTime = refClipTime( s.refClips[i], phase ) * s.refClips[i].fps;
		const double tx = trackValue( s.tracks[i][0], 0, frameTime );
		const double ty = trackValue( s.tracks[i][0], 1, frameTime );
		if( firstStage ) { expX = tx; expY = ty; firstStage = false; }
		else
		{
			const double blend = weights[i] / wsum;
			expX += blend * ( tx - expX );
			expY += blend * ( ty - expY );
		}
	}

	const float *rel = 0;
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	TASK_CHECK( nearEq( rel[12], expX, 2e-4 ) );
	TASK_CHECK( nearEq( rel[13], expY, 2e-4 ) );
	TASK_CHECK( nearEq( rel[14], 0.0, 2e-4 ) );

	// The constant track keeps its identity frame and the untracked joint its authored rest pose
	h3dGetNodeTransMats( rig.limb, &rel, 0 );
	TASK_CHECK( nearEq( rel[13], 2.0, 2e-4 ) );
	h3dGetNodeTransMats( rig.rest, &rel, 0 );
	TASK_CHECK( nearEq( rel[14], 2.0, 2e-4 ) );
	h3dRelease();
	return 0;
}

static int pipeline_skinning_morph_and_parent()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( true );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, true, F3{ 2, 0, 1 }, true );
	TASK_CHECK( h3dSetModelMorpher( rig.model, "lift", 0.4f ) );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 1.7 ) );
	const double phase = rig.mn->getPhaseSyncPhase();

	// Hand-computed model-space skinned positions. All rotations are identity, so each skin
	// matrix is a pure translation: relModelMat(joint) * invBind(joint). The limb's model-space
	// matrix is root relative times limb relative; joint matrices exclude the model transform.
	const float *rootRel = 0, *limbRel = 0;
	h3dGetNodeTransMats( rig.root, &rootRel, 0 );
	h3dGetNodeTransMats( rig.limb, &limbRel, 0 );
	const F3 rootBind = { 0.3f, 0, 0 };
	const F3 limbBind = { 0.5f, 0.5f, 0 };
	const F3 basePos[3] = { { 1, 0, 0 }, { 0, 2, 0 }, { 0, 0, 3 } };

	const double rootSkinX = rootRel[12] + rootBind.x;
	const double rootSkinY = rootRel[13];
	const double rootSkinZ = rootRel[14];
	const double limbModelX = rootRel[12] + limbRel[12];
	const double limbModelY = rootRel[13] + limbRel[13];
	const double limbModelZ = rootRel[14] + limbRel[14];
	const double limbSkinX = limbModelX + limbBind.x;
	const double limbSkinY = limbModelY + limbBind.y;
	const double limbSkinZ = limbModelZ;

	// Vertex 0: fully bound to limb (joint 1), plus morph diff (0, .5, 0) * .4
	const double v0x = basePos[0].x + limbSkinX;
	const double v0y = basePos[0].y + limbSkinY + 0.5 * 0.4;
	const double v0z = basePos[0].z + limbSkinZ;
	Vec3f out0 = rig.mn->getGeometryResource()->getVertPosData()[0];
	TASK_CHECK( nearEq( out0.x, v0x, 2e-4 ) );
	TASK_CHECK( nearEq( out0.y, v0y, 2e-4 ) );
	TASK_CHECK( nearEq( out0.z, v0z, 2e-4 ) );

	// Vertex 1: fully bound to root (joint 0), no morph
	const double v1x = basePos[1].x + rootSkinX;
	const double v1y = basePos[1].y + rootSkinY;
	const double v1z = basePos[1].z + rootSkinZ;
	Vec3f out1 = rig.mn->getGeometryResource()->getVertPosData()[1];
	TASK_CHECK( nearEq( out1.x, v1x, 2e-4 ) );
	TASK_CHECK( nearEq( out1.y, v1y, 2e-4 ) );
	TASK_CHECK( nearEq( out1.z, v1z, 2e-4 ) );

	// Vertex 2: 128/255 root, 127/255 limb
	const double wr = 128.0 / 255.0, wl = 127.0 / 255.0;
	const double skinX = wr * rootSkinX + wl * limbSkinX;
	const double skinY = wr * rootSkinY + wl * limbSkinY;
	const double skinZ = wr * rootSkinZ + wl * limbSkinZ;
	Vec3f out2 = rig.mn->getGeometryResource()->getVertPosData()[2];
	TASK_CHECK( nearEq( out2.x, basePos[2].x + skinX, 2e-4 ) );
	TASK_CHECK( nearEq( out2.y, basePos[2].y + skinY, 2e-4 ) );
	TASK_CHECK( nearEq( out2.z, basePos[2].z + skinZ, 2e-4 ) );

	// World space includes the model transform and the rigid parent transform (30 deg yaw,
	// translated to (7,0,-3))
	const Matrix4f &modelAbs = rig.mn->getAbsTrans();
	const Vec3f world = modelAbs * out0;
	const double localx = v0x + 2.0, localz = v0z + 1.0;
	const double cp = std::cos( PI / 6.0 ), sp = std::sin( PI / 6.0 );
	TASK_CHECK( nearEq( world.x, 7 + cp * localx + sp * localz, 2e-4 ) );
	TASK_CHECK( nearEq( world.z, -3 - sp * localx + cp * localz, 2e-4 ) );
	TASK_CHECK( phase > 0.0 );
	h3dRelease();
	return 0;
}

static int pipeline_freeze_keeps_pose()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, true, F3{ 0, 0, 0 }, true );

	std::vector< RefKey > keys = {
		{ 0.0, { 1.0, 1.0, 0.0 } },
		{ 1.0, { 1.0, 1.0, 0.0 } },
		{ 2.0, { 0.0, 0.0, 0.0 } },
		{ 4.0, { 0.0, 0.0, 0.0 } },
		{ 5.0, { 1.0, 1.0, 0.0 } }
	};
	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0, &keys );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 1.5 ) );
	const Vec3f moving = rig.mn->getGeometryResource()->getVertPosData()[1];
	TASK_CHECK( rig.mn->applyPhaseSync( 3.5 ) );  // Inside the frozen interval
	const Vec3f frozen = rig.mn->getGeometryResource()->getVertPosData()[1];
	TASK_CHECK( nearEq( frozen.x, moving.x, 1e-6 ) );
	TASK_CHECK( nearEq( frozen.y, moving.y, 1e-6 ) );
	TASK_CHECK( nearEq( frozen.z, moving.z, 1e-6 ) );
	h3dRelease();
	return 0;
}

// =================================================================================================
// lifecycle group: validation, protection, clear/reuse, resource lifetime, two characters
// =================================================================================================

static int lifecycle_invalid_recovery()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	auto base = [&]() { return makeConfig( s, anims, stages, 0.0 ); };

	{ PhaseSyncConfig c = base(); c.initialPhase = -1.0; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.initialPhase = std::nan( "" ); TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[1].stage = 0; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[2].stage = 16; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[0].fps = 0.0; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[0].markers = { 0.0, 1.0, 3.0 }; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[1].markers = { 0.0, 1.0, 2.0, 2.5 }; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[2].markers = { 0.1, 1.0, 2.0, 3.0 }; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[0].markers = { 0.0, 0.5, 0.5, 3.0 }; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.keys[0].seconds = 0.5; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.keys[1].seconds = 0.0; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.keys[0].weights = { 1.0, 1.0 }; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.keys[0].weights[0] = -0.1; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips.clear(); TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.keys.clear(); TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	{ PhaseSyncConfig c = base(); c.clips[0].animation = 0; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }

	// Nothing was installed: no phase group and no active animation stages
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == 0.0 );
	TASK_CHECK( rig.mn->getParamI( ModelNodeParams::AnimCountI ) == 0 );
	float t = -1.0f, w = -1.0f;
	rig.mn->getAnimParams( 0, &t, &w );
	TASK_CHECK( t == -1.0f && w == -1.0f );  // Inactive stage is not written

	// A group cannot take over a stage already in use, and the rejected configuration does
	// not disturb the existing stage's parameters
	h3dSetupModelAnimStage( rig.model, 7, s.anim[0], 0, "", false );
	h3dSetModelAnimParams( rig.model, 7, 1.25f, 0.5f );
	{ PhaseSyncConfig c = base(); c.clips[0].stage = 7; TASK_CHECK( !rig.mn->configurePhaseSync( c ) ); }
	float t7 = 0.0f, w7 = 0.0f;
	rig.mn->getAnimParams( 7, &t7, &w7 );
	TASK_CHECK( nearEq( t7, 1.25, 1e-6 ) && nearEq( w7, 0.5, 1e-6 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == 0.0 );

	// A valid configuration is accepted after the failed attempts
	PhaseSyncConfig good = base();
	TASK_CHECK( rig.mn->configurePhaseSync( good ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 1.0 ) );
	const double livePhase = rig.mn->getPhaseSyncPhase();
	TASK_CHECK( livePhase > 0.0 );
	const float *rel = 0;
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	const float posedX = rel[12];

	// Reconfiguring an active model without clearing is rejected, and phase plus the already
	// displayed bone pose stay exactly as they were
	{ PhaseSyncConfig bad = good; bad.initialPhase = -5.0; TASK_CHECK( !rig.mn->configurePhaseSync( bad ) ); }
	TASK_CHECK( !rig.mn->configurePhaseSync( good ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == livePhase );
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	TASK_CHECK( rel[12] == posedX );

	// Illegal queries likewise leave phase and the displayed pose untouched
	TASK_CHECK( !rig.mn->applyPhaseSync( -1.0 ) );
	TASK_CHECK( !rig.mn->applyPhaseSync( 31.0 ) );
	TASK_CHECK( !rig.mn->applyPhaseSync( std::nan( "" ) ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == livePhase );
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	TASK_CHECK( rel[12] == posedX );
	h3dRelease();
	return 0;
}

static int lifecycle_stage_protection()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	// A normal stage outside the group keeps working
	h3dSetupModelAnimStage( rig.model, 5, s.anim[0], 0, "", false );
	h3dSetModelAnimParams( rig.model, 5, 1.5f, 0.75f );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 1.0 ) );

	float guardedTime, guardedWeight;
	rig.mn->getAnimParams( 0, &guardedTime, &guardedWeight );
	h3dSetModelAnimParams( rig.model, 0, 99.0f, 0.01f );
	TASK_CHECK( h3dGetError() );
	float t, w;
	rig.mn->getAnimParams( 0, &t, &w );
	TASK_CHECK( t == guardedTime && w == guardedWeight );

	h3dSetupModelAnimStage( rig.model, 1, s.anim[2], 0, "", false );
	TASK_CHECK( h3dGetError() );
	rig.mn->getAnimParams( 1, &t, &w );
	TASK_CHECK( t != 0.0f || w > 0.0f );  // Stage still driven by the group

	// The outside stage is untouched and still writable
	rig.mn->getAnimParams( 5, &t, &w );
	TASK_CHECK( nearEq( t, 1.5, 1e-6 ) && nearEq( w, 0.75, 1e-6 ) );
	h3dSetModelAnimParams( rig.model, 5, 2.0f, 0.5f );
	rig.mn->getAnimParams( 5, &t, &w );
	TASK_CHECK( nearEq( t, 2.0, 1e-6 ) && nearEq( w, 0.5, 1e-6 ) );
	h3dRelease();
	return 0;
}

static int lifecycle_clear_and_reuse()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.4 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 2.0 ) );
	const float *rel = 0;
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	const float posedX = rel[12];
	TASK_CHECK( posedX != 0.0f );

	rig.mn->clearPhaseSync();
	TASK_CHECK( rig.mn->getPhaseSyncPhase() == 0.0 );

	// The displayed pose is not changed by clearing
	h3dGetNodeTransMats( rig.root, &rel, 0 );
	TASK_CHECK( rel[12] == posedX );

	// Stages are released and configurable through the normal API again
	h3dSetupModelAnimStage( rig.model, 0, s.anim[0], 0, "", false );
	h3dSetModelAnimParams( rig.model, 0, 1.0f, 1.0f );
	float t, w;
	rig.mn->getAnimParams( 0, &t, &w );
	TASK_CHECK( nearEq( t, 1.0, 1e-6 ) && nearEq( w, 1.0, 1e-6 ) );

	// A fresh group can take the stages once they are freed
	h3dSetupModelAnimStage( rig.model, 0, 0, 0, "", false );
	h3dSetupModelAnimStage( rig.model, 1, 0, 0, "", false );
	h3dSetupModelAnimStage( rig.model, 2, 0, 0, "", false );
	PhaseSyncConfig cfg2 = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg2 ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 0.5 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() > 0.0 );
	h3dRelease();
	return 0;
}

static int lifecycle_resource_lifetime()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( false );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stages[3] = { 0, 1, 2 };
	Rig rig = makeRig( s.geo, false, F3{ 0, 0, 0 }, false );

	PhaseSyncConfig cfg = makeConfig( s, anims, stages, 0.0 );
	TASK_CHECK( rig.mn->configurePhaseSync( cfg ) );
	TASK_CHECK( rig.mn->applyPhaseSync( 1.0 ) );
	const double expected = rig.mn->getPhaseSyncPhase();

	// Release every user reference to the animations; the group retains ownership itself
	for( int i = 0; i < 3; ++i ) TASK_CHECK( h3dRemoveResource( s.anim[i] ) == 0 );
	h3dReleaseUnusedResources();

	TASK_CHECK( rig.mn->applyPhaseSync( 2.0 ) );
	const double ref = refPhase( s.refClips, s.refKeys, 0.0, 2.0 );
	TASK_CHECK( nearEq( rig.mn->getPhaseSyncPhase(), ref, 2e-6 ) );
	TASK_CHECK( rig.mn->getPhaseSyncPhase() > expected );

	// Geometry resource is still alive as well
	TASK_CHECK( rig.mn->getGeometryResource() != 0 );
	h3dRelease();
	return 0;
}

static int lifecycle_two_characters()
{
	if( !initEngine() ) return 1;

	Scenario s = makeScenario( true );
	AnimationResource *anims[3]; resolveAnims( s, anims );
	const int stagesA[3] = { 0, 1, 2 };
	const int stagesB[3] = { 0, 1, 2 };

	Rig a = makeRig( s.geo, true, F3{ 0, 0, 0 }, true );
	Rig b = makeRig( s.geo, true, F3{ 10, 0, 0 }, true );

	PhaseSyncConfig cfgA = makeConfig( s, anims, stagesA, 0.0 );
	std::vector< RefKey > keysB = {
		{ 0.0, { 0.2, 2.0, 0.4 } },
		{ 3.0, { 1.5, 0.5, 1.0 } }
	};
	PhaseSyncConfig cfgB = makeConfig( s, anims, stagesB, 1.1, &keysB );
	TASK_CHECK( a.mn->configurePhaseSync( cfgA ) );
	TASK_CHECK( b.mn->configurePhaseSync( cfgB ) );

	// Interleaved, different query times and different weight keys
	TASK_CHECK( a.mn->applyPhaseSync( 1.0 ) );
	TASK_CHECK( b.mn->applyPhaseSync( 4.0 ) );
	TASK_CHECK( a.mn->applyPhaseSync( 3.0 ) );
	TASK_CHECK( b.mn->applyPhaseSync( 0.5 ) );
	TASK_CHECK( a.mn->applyPhaseSync( 2.0 ) );

	const double expA = refPhase( s.refClips, s.refKeys, 0.0, 2.0 );
	const double expB = refPhase( s.refClips, keysB, 1.1, 0.5 );
	TASK_CHECK( nearEq( a.mn->getPhaseSyncPhase(), expA, 2e-6 ) );
	TASK_CHECK( nearEq( b.mn->getPhaseSyncPhase(), expB, 2e-6 ) );
	TASK_CHECK( std::fabs( a.mn->getPhaseSyncPhase() - b.mn->getPhaseSyncPhase() ) > 1e-3 );

	// Both models actually skin their own private geometry copies
	TASK_CHECK( a.mn->getGeometryResource() != b.mn->getGeometryResource() );
	const Vec3f va = a.mn->getGeometryResource()->getVertPosData()[0];
	const Vec3f vb = b.mn->getGeometryResource()->getVertPosData()[0];
	TASK_CHECK( std::fabs( va.x - vb.x ) > 1e-4 || std::fabs( va.y - vb.y ) > 1e-4 );

	// Clearing one group does not affect the other
	a.mn->clearPhaseSync();
	TASK_CHECK( b.mn->applyPhaseSync( 2.5 ) );
	TASK_CHECK( nearEq( b.mn->getPhaseSyncPhase(),
	                    refPhase( s.refClips, keysB, 1.1, 2.5 ), 2e-6 ) );
	h3dRelease();
	return 0;
}

}  // namespace

// =================================================================================================
// Registration
// =================================================================================================

extern const struct task_case task_cases[] = {
	{ "clock", "initial_and_zero", clock_initial_and_zero },
	{ "clock", "reference_tracking", clock_reference_tracking },
	{ "clock", "split_matches_direct", clock_split_matches_direct },
	{ "clock", "backward_query", clock_backward_query },
	{ "clock", "freeze_and_resume", clock_freeze_and_resume },
	{ "clock", "multiple_laps", clock_multiple_laps },

	{ "mapping", "nonuniform_intervals", mapping_nonuniform_intervals },
	{ "mapping", "marker_cross_and_wrap", mapping_marker_cross_and_wrap },
	{ "mapping", "weight_interpolation", mapping_weight_interpolation },

	{ "pipeline", "blended_pose", pipeline_blended_pose },
	{ "pipeline", "skinning_morph_parent", pipeline_skinning_morph_and_parent },
	{ "pipeline", "freeze_keeps_pose", pipeline_freeze_keeps_pose },

	{ "lifecycle", "invalid_recovery", lifecycle_invalid_recovery },
	{ "lifecycle", "stage_protection", lifecycle_stage_protection },
	{ "lifecycle", "clear_and_reuse", lifecycle_clear_and_reuse },
	{ "lifecycle", "resource_lifetime", lifecycle_resource_lifetime },
	{ "lifecycle", "two_characters", lifecycle_two_characters },
};

extern const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );

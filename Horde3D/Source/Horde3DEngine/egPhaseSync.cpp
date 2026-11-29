// *************************************************************************************************
//
// Horde3D
//   Next-Generation Graphics Engine
// --------------------------------------
// Copyright (C) 2006-2021 Nicolas Schulz and Horde3D team
//
// This software is distributed under the terms of the Eclipse Public License v1.0.
// A copy of the license may be obtained at: http://www.eclipse.org/legal/epl-v10.html
//
// *************************************************************************************************

#include "egPhaseSync.h"
#include "egModel.h"
#include "egModules.h"
#include "egCom.h"

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <memory>


namespace Horde3D {

using namespace std;

static const double PhaseSyncMaxTime = 30.0;

// =================================================================================================
// PhaseSyncGroup
// =================================================================================================

PhaseSyncGroup::PhaseSyncGroup() :
	_active( false ), _initialPhase( 0.0 ), _phase( 0.0 )
{
}


PhaseSyncGroup::~PhaseSyncGroup()
{
	clear();
}


void PhaseSyncGroup::clear()
{
	_active = false;
	_initialPhase = 0.0;
	_phase = 0.0;
	_clips.clear();
	_keys.clear();
}


bool PhaseSyncGroup::ownsStage( int stage ) const
{
	if( !_active ) return false;
	for( size_t i = 0; i < _clips.size(); ++i )
	{
		if( _clips[i].stage == stage ) return true;
	}
	return false;
}


bool PhaseSyncGroup::configure( const PhaseSyncConfig &config )
{
	if( !isfinite( config.initialPhase ) || config.initialPhase < 0.0 ) return false;
	if( config.clips.empty() || config.keys.empty() ) return false;

	const size_t clipCount = config.clips.size();
	const size_t keyCount = config.keys.size();

	// Stages are unique, in range 0..15
	bool stageUsed[MaxNumAnimStages] = { false };
	size_t intervalCount = 0;

	vector< ClipData > clips;
	clips.reserve( clipCount );

	for( size_t i = 0; i < clipCount; ++i )
	{
		const PhaseSyncClip &src = config.clips[i];
		if( src.animation == 0x0 || !src.animation->isLoaded() ) return false;
		if( src.stage < 0 || src.stage >= (int)MaxNumAnimStages ) return false;
		if( stageUsed[src.stage] ) return false;
		stageUsed[src.stage] = true;

		if( !isfinite( src.fps ) || src.fps <= 0.0 ) return false;
		if( src.markers.size() < 2 ) return false;

		const int entityCount = src.animation->getElemCount( AnimationResData::EntityElem );
		if( entityCount <= 0 ) return false;
		const int frameCount = src.animation->getElemParamI(
			AnimationResData::EntityElem, 0, AnimationResData::EntFrameCountI );
		if( frameCount < 2 ) return false;

		const double period = (double)( frameCount - 1 ) / src.fps;
		const vector< double > &markers = src.markers;

		if( markers[0] != 0.0 ) return false;
		for( size_t j = 1; j < markers.size(); ++j )
		{
			if( !isfinite( markers[j] ) || markers[j] <= markers[j - 1] ) return false;
		}
		// Last marker is the period endpoint: no segment from the last frame back to the first
		if( fabs( markers.back() - period ) > 1e-9 * max( 1.0, period ) ) return false;

		if( i == 0 ) intervalCount = markers.size() - 1;
		else if( markers.size() - 1 != intervalCount ) return false;

		ClipData dst;
		dst.stage = src.stage;
		dst.animation = src.animation;  // SmartResPtr retains the resource
		dst.fps = src.fps;
		dst.markers = src.markers;
		clips.push_back( dst );
	}

	if( config.keys[0].seconds != 0.0 ) return false;

	vector< KeyData > keys;
	keys.reserve( keyCount );
	for( size_t i = 0; i < keyCount; ++i )
	{
		const PhaseSyncKey &src = config.keys[i];
		if( !isfinite( src.seconds ) ) return false;
		if( i > 0 && src.seconds <= config.keys[i - 1].seconds ) return false;
		if( src.weights.size() != clipCount ) return false;
		for( size_t j = 0; j < clipCount; ++j )
		{
			if( !isfinite( src.weights[j] ) || src.weights[j] < 0.0 ) return false;
		}

		KeyData dst;
		dst.seconds = src.seconds;
		dst.weights = src.weights;
		keys.push_back( dst );
	}

	// Commit (SmartResPtr assignment and vector copies do not touch the old configuration)
	_clips = clips;
	_keys = keys;
	_initialPhase = config.initialPhase;
	_phase = config.initialPhase;
	_active = true;

	return true;
}


void PhaseSyncGroup::weightsAt( double seconds, vector< double > &weights ) const
{
	const size_t n = _clips.size();
	weights.resize( n );

	if( seconds <= _keys.front().seconds )
	{
		weights = _keys.front().weights;
		return;
	}
	if( seconds >= _keys.back().seconds )
	{
		weights = _keys.back().weights;
		return;
	}

	size_t j = 1;
	while( j < _keys.size() && _keys[j].seconds <= seconds ) ++j;
	const KeyData &k0 = _keys[j - 1];
	const KeyData &k1 = _keys[j];
	const double alpha = ( seconds - k0.seconds ) / ( k1.seconds - k0.seconds );
	for( size_t i = 0; i < n; ++i )
		weights[i] = k0.weights[i] + ( k1.weights[i] - k0.weights[i] ) * alpha;
}


double PhaseSyncGroup::mapPhaseToTime( size_t clipIndex, double phase ) const
{
	const vector< double > &markers = _clips[clipIndex].markers;
	const int64_t m = (int64_t)( markers.size() - 1 );

	double whole = floor( phase );
	double fraction = phase - whole;
	if( fraction < 0.0 ) fraction = 0.0;
	if( fraction >= 1.0 ) fraction = 0.0;

	int64_t k = (int64_t)whole % m;
	if( k < 0 ) k += m;

	return markers[k] + fraction * ( markers[k + 1] - markers[k] );
}


// Exact phase advance over a time interval where every clip weight is affine in time:
// N(u) = N0 + Ns*u = sum of weights, D(u) = D0 + Ds*u = sum of weights times interval lengths.
// dq/du = N(u)/D(u), integrated in closed form.
static double phaseDelta( double u, double n0, double ns, double d0, double ds )
{
	if( u <= 0.0 ) return 0.0;

	if( d0 > 0.0 )
	{
		if( ds != 0.0 )
		{
			const double c = n0 - ns * d0 / ds;
			// Clamp the ratio: when weights decay to exactly zero at the interval end the true
			// log coefficient c vanishes, so the clamp has no meaningful effect there.
			double ratio = ( d0 + ds * u ) / d0;
			if( !( ratio > 1e-300 ) ) ratio = 1e-300;
			return ( ns / ds ) * u + ( c / ds ) * log( ratio );
		}
		return n0 * u / d0 + ns * u * u / ( 2.0 * d0 );
	}

	// N0 (and hence D0) is zero. Non-negative affine weights that vanish at u=0 grow linearly,
	// so N/D is the constant ratio Ns/Ds for u > 0 (or the phase stays frozen).
	if( ds > 0.0 ) return ( ns / ds ) * u;
	return 0.0;
}


bool PhaseSyncGroup::sample( double seconds, double &phaseOut, vector< float > &animTimes,
                             vector< float > &weightsOut )
{
	if( !_active ) return false;
	if( !isfinite( seconds ) || seconds < 0.0 || seconds > PhaseSyncMaxTime ) return false;

	const size_t clipCount = _clips.size();
	const int64_t intervalCount = (int64_t)( _clips[0].markers.size() - 1 );

	// Every query is integrated from the same initial state, so backwards and repeated queries
	// are deterministic and split queries match direct queries.
	double t = 0.0;
	double phase = _initialPhase;
	size_t keyIdx = 0;
	const double timeEps = 1e-12 * max( 1.0, seconds );

	// Number of cells is bounded by weight-key and marker crossings; this only guards against a
	// degenerate configuration whose crossing time is below double resolution.
	uint64_t cellGuard = 0;
	const uint64_t maxCells = 1ull << 24;

	while( t < seconds - timeEps )
	{
		if( ++cellGuard > maxCells ) break;

		// Re-derive the marker interval and the fraction inside it from the unwrapped phase on
		// every cell, so crossing bookkeeping can never drift over many laps.
		double whole = floor( phase );
		int64_t interval = (int64_t)whole % intervalCount;
		if( interval < 0 ) interval += intervalCount;
		double fraction = phase - whole;
		if( fraction < 0.0 ) fraction = 0.0;
		if( fraction >= 1.0 - 1e-12 ) fraction = 0.0;

		while( keyIdx + 1 < _keys.size() && _keys[keyIdx + 1].seconds <= t ) ++keyIdx;

		const double keyEnd = keyIdx + 1 < _keys.size() ? _keys[keyIdx + 1].seconds : PhaseSyncMaxTime + 1.0;
		const double keyLen = keyEnd - _keys[keyIdx].seconds;
		const double alpha0 = ( t - _keys[keyIdx].seconds ) / keyLen;

		double n0 = 0.0, ns = 0.0, d0 = 0.0, ds = 0.0;
		for( size_t i = 0; i < clipCount; ++i )
		{
			const size_t next = keyIdx + 1 < _keys.size() ? keyIdx + 1 : keyIdx;
			// The weight is affine over the whole key interval, so its time slope depends only
			// on the two endpoint values and the key span.
			const double slope = ( _keys[next].weights[i] - _keys[keyIdx].weights[i] ) / keyLen;
			const double w0 = _keys[keyIdx].weights[i] +
				( _keys[next].weights[i] - _keys[keyIdx].weights[i] ) * alpha0;
			const double intervalLength =
				_clips[i].markers[interval + 1] - _clips[i].markers[interval];
			n0 += w0;
			ns += slope;
			d0 += w0 * intervalLength;
			ds += slope * intervalLength;
		}

		const double remaining = seconds - t;
		const double toKey = keyEnd - t;
		const double cellLength = min( remaining, toKey );

		if( cellLength <= 0.0 ) break;

		if( n0 == 0.0 && ns == 0.0 )
		{
			// Total weight is zero for the whole key interval: phase is frozen
			t += cellLength;
			continue;
		}

		// Time at which the current marker interval ends (fraction reaches 1), if it lies in
		// this cell. Bisection on the monotone closed-form integral keeps the marker bookkeeping
		// exact instead of replacing weights by endpoint or average values.
		const double deltaToMarker = 1.0 - fraction;
		double stepLength = cellLength;
		if( phaseDelta( cellLength, n0, ns, d0, ds ) >= deltaToMarker )
		{
			double lo = 0.0, hi = cellLength;
			for( int it = 0; it < 52; ++it )
			{
				const double mid = ( lo + hi ) * 0.5;
				if( phaseDelta( mid, n0, ns, d0, ds ) < deltaToMarker ) lo = mid;
				else hi = mid;
			}
			stepLength = hi;
		}

		phase += phaseDelta( stepLength, n0, ns, d0, ds );
		t += stepLength;
	}

	_phase = phase;

	animTimes.resize( clipCount );
	weightsOut.resize( clipCount );
	vector< double > weights;
	weightsAt( seconds, weights );
	for( size_t i = 0; i < clipCount; ++i )
	{
		// Controller stage time is expressed in frames, not seconds
		animTimes[i] = (float)( mapPhaseToTime( i, phase ) * _clips[i].fps );
		weightsOut[i] = (float)weights[i];
	}

	phaseOut = phase;
	return true;
}


// =================================================================================================
// ModelNode integration
// =================================================================================================

bool ModelNode::configurePhaseSync( const PhaseSyncConfig &config )
{
	if( _phaseSync ) return false;  // Clear the existing group before reconfiguring

	// Validate into a temporary object first so that failure leaves every state untouched
	unique_ptr< PhaseSyncGroup > candidate( new PhaseSyncGroup() );
	if( !candidate->configure( config ) ) return false;

	// The group exclusively owns its stages, which must still be unused by the model
	for( size_t i = 0; i < config.clips.size(); ++i )
	{
		const int stage = config.clips[i].stage;
		if( _animCtrl.isStageActive( stage ) ) return false;
	}

	_phaseSync = std::move( candidate );
	_phaseSyncCommitted = false;
	// The visible pose is intentionally not touched: the first applyPhaseSync commits the stages
	return true;
}


bool ModelNode::applyPhaseSync( double seconds )
{
	if( !_phaseSync ) return false;
	if( !isfinite( seconds ) || seconds < 0.0 || seconds > PhaseSyncMaxTime ) return false;

	double phase = 0.0;
	vector< float > animTimes, weights;
	if( !_phaseSync->sample( seconds, phase, animTimes, weights ) ) return false;

	if( _nodeListDirty ) recreateNodeList();

	// Stages are installed lazily by the first apply so configuration alone never changes the pose
	if( !_phaseSyncCommitted )
	{
		for( size_t i = 0; i < _phaseSync->getClipCount(); ++i )
		{
			_animCtrl.setupAnimStage( _phaseSync->getStage( i ), _phaseSync->getAnimation( i ),
			                          0, "", false );  // Same layer, non-additive, full skeleton
		}
		_phaseSyncCommitted = true;
	}

	for( size_t i = 0; i < _phaseSync->getClipCount(); ++i )
	{
		_animCtrl.setAnimParams( _phaseSync->getStage( i ), animTimes[i], weights[i] );
	}

	// Make sure rigid transforms of parent nodes are current, then run the production animation
	// and geometry paths (hierarchical TRS blending, missing/constant tracks, morph and SW skinning)
	Modules::sceneMan().updateNodes();
	update( ModelUpdateFlags::Animation | ModelUpdateFlags::Geometry );

	return true;
}


double ModelNode::getPhaseSyncPhase() const
{
	return _phaseSync ? _phaseSync->getPhase() : 0.0;
}


void ModelNode::clearPhaseSync()
{
	if( !_phaseSync ) return;

	// Release the group stages so they can be configured again. The controller is driven
	// directly; passing a null resource does not mark the model dirty, so the currently
	// displayed pose remains unchanged. (A group that was never applied installed no stages.)
	if( _phaseSyncCommitted )
	{
		for( size_t i = 0; i < _phaseSync->getClipCount(); ++i )
		{
			_animCtrl.setupAnimStage( _phaseSync->getStage( i ), 0x0, 0, "", false );
		}
	}

	_phaseSync.reset();
	_phaseSyncCommitted = false;
}

}  // namespace

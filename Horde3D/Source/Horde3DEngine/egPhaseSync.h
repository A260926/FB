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

// Phase synchronization group
//
// A phase sync group drives a set of non-additive, full-skeleton animation stages that share the
// same layer. The group has no primary clip: its phase velocity is determined by the instantaneous
// weights of all clips in the group. The same unwrapped phase is mapped to every clip through its
// own (possibly non-uniform) marker intervals.
//
// Time units are seconds. A clip with N frames sampled at fps has the period (N-1)/fps; its last
// frame is the period endpoint and no segment from the last frame back to the first is added.

#ifndef _egPhaseSync_H_
#define _egPhaseSync_H_

#include "egPrerequisites.h"
#include "egAnimation.h"

#include <vector>


namespace Horde3D {

// One animation participating in a phase sync group.
struct PhaseSyncClip
{
	int                  stage;       // Animation stage of the model, range 0..15, unique within a config
	AnimationResource   *animation;   // Animation resource (ownership is retained by the group)
	double               fps;         // Sampling rate used to convert animation time into frame indices
	std::vector< double > markers;    // Marker positions in seconds: markers[0] == 0, last == period

	PhaseSyncClip() : stage( 0 ), animation( 0x0 ), fps( 0.0 ) {}
};

// Weight key in seconds. Weights are interpolated linearly between keys; after the last key the
// last weights stay constant. Every key holds one weight per clip.
struct PhaseSyncKey
{
	double               seconds;
	std::vector< double > weights;

	PhaseSyncKey() : seconds( 0.0 ) {}
};

// Configuration of a phase sync group. A successfully validated configuration is copied by the
// model; the caller may release its references afterwards.
struct PhaseSyncConfig
{
	double                  initialPhase;  // Finite, non-negative unwrapped phase
	std::vector< PhaseSyncClip > clips;
	std::vector< PhaseSyncKey >  keys;

	PhaseSyncConfig() : initialPhase( 0.0 ) {}
};


class PhaseSyncGroup
{
public:
	PhaseSyncGroup();
	~PhaseSyncGroup();

	// Validates and takes a copy of the configuration. Returns false and leaves this object
	// untouched when the configuration is invalid.
	bool configure( const PhaseSyncConfig &config );

	// Recalculates the phase for an absolute query time (seconds since the initial state) and
	// returns the per-clip animation times (in frames) and instantaneous weights in clip order.
	// The query may go backwards and may be repeated; results are always derived from the same
	// initial state.
	bool sample( double seconds, double &phaseOut, std::vector< float > &animTimes,
	             std::vector< float > &weightsOut );

	void clear();

	bool isActive() const { return _active; }
	bool ownsStage( int stage ) const;
	double getPhase() const { return _phase; }
	size_t getClipCount() const { return _clips.size(); }
	int getStage( size_t index ) const { return _clips[index].stage; }
	AnimationResource *getAnimation( size_t index ) const { return _clips[index].animation; }
	double getFps( size_t index ) const { return _clips[index].fps; }

	// Maps an unwrapped phase to the animation time (seconds) of the given clip.
	double mapPhaseToTime( size_t clipIndex, double phase ) const;

protected:
	struct ClipData
	{
		int                     stage;
		PAnimationResource      animation;
		double                  fps;
		std::vector< double >   markers;
	};

	struct KeyData
	{
		double                 seconds;
		std::vector< double >  weights;
	};

	void weightsAt( double seconds, std::vector< double > &weights ) const;

protected:
	bool                   _active;
	double                 _initialPhase;
	double                 _phase;
	std::vector< ClipData > _clips;
	std::vector< KeyData >  _keys;
};

}  // namespace
#endif  // _egPhaseSync_H_

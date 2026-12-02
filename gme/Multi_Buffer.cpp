// Blip_Buffer 0.4.1. http://www.slack.net/~ant/

#include "Multi_Buffer.h"

/* Copyright (C) 2003-2006 Shay Green. This module is free software; you
can redistribute it and/or modify it under the terms of the GNU Lesser
General Public License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version. This
module is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License for more
details. You should have received a copy of the GNU Lesser General Public
License along with this module; if not, write to the Free Software Foundation,
Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA */

#include "blargg_source.h"

#ifdef BLARGG_ENABLE_OPTIMIZER
	#include BLARGG_ENABLE_OPTIMIZER
#endif

Multi_Buffer::Multi_Buffer( int spf ) : samples_per_frame_( spf )
{
	length_ = 0;
	sample_rate_ = 0;
	channels_changed_count_ = 1;
}

blargg_err_t Multi_Buffer::set_channel_count( int ) { return 0; }

// Silent_Buffer

Silent_Buffer::Silent_Buffer() : Multi_Buffer( 1 ) // 0 channels would probably confuse
{
	// TODO: better to use empty Blip_Buffer so caller never has to check for NULL?
	chan.left   = 0;
	chan.center = 0;
	chan.right  = 0;
}

// Mono_Buffer

Mono_Buffer::Mono_Buffer() : Multi_Buffer( 1 )
{
	chan.center = &buf;
	chan.left   = &buf;
	chan.right  = &buf;
}

Mono_Buffer::~Mono_Buffer() { }

blargg_err_t Mono_Buffer::set_sample_rate( long rate, int msec )
{
	RETURN_ERR( buf.set_sample_rate( rate, msec ) );
	return Multi_Buffer::set_sample_rate( buf.sample_rate(), buf.length() );
}

// Stereo_Buffer

Stereo_Buffer::Stereo_Buffer() : Multi_Buffer( 2 )
{
	chan.center = &bufs [0];
	chan.left = &bufs [1];
	chan.right = &bufs [2];
	stereo_added = 0;
	was_stereo   = false;
	pan_read_frame_ = 0;
	pan_left_gain_  = pan_gain_unit;
	pan_right_gain_ = pan_gain_unit;
}

Stereo_Buffer::~Stereo_Buffer() { }

// Center pan automation

blargg_err_t Stereo_Buffer::add_pan_event( const Pan_Event& ev )
{
	if ( ev.frame < 0 || ev.duration_frames < 0 )
		return "Invalid pan event";

	// Events cannot start in frames that have already been read out.
	if ( ev.frame < pan_read_frame_ )
		return "Pan event is in the past";

	// A queued transition owns [frame, frame + duration]; zero-length events
	// own just their single frame. Reject any overlap with such an interval.
	long const ev_end = ev.frame + ev.duration_frames;
	for ( size_t i = pan_events_.size(); i--; )
	{
		Pan_Event const& q = pan_events_ [i];
		if ( q.frame < ev.frame )
		{
			if ( q.frame + q.duration_frames >= ev.frame )
				return "Pan event overlaps queued transition";
			break; // remaining events are even earlier and cannot overlap
		}
		if ( ev_end >= q.frame )
			return "Pan event overlaps queued transition";
	}

	// Keep the queue sorted by frame; the mix loop relies on that order.
	size_t pos = pan_events_.size();
	while ( pos && pan_events_ [pos - 1].frame > ev.frame )
		--pos;
	pan_events_.insert( pan_events_.begin() + pos, ev );
	return 0;
}

void Stereo_Buffer::clear_pan_events()
{
	pan_events_.clear();
	pan_left_gain_  = pan_gain_unit;
	pan_right_gain_ = pan_gain_unit;
}

blargg_err_t Stereo_Buffer::set_sample_rate( long rate, int msec )
{
	for ( int i = 0; i < buf_count; i++ )
		RETURN_ERR( bufs [i].set_sample_rate( rate, msec ) );
	// The blip buffers were cleared, so the frame origin and any queued
	// automation no longer have a meaning.
	clear_pan_events();
	pan_read_frame_ = 0;
	return Multi_Buffer::set_sample_rate( bufs [0].sample_rate(), bufs [0].length() );
}

void Stereo_Buffer::clock_rate( uint32_t rate )
{
	for ( int i = 0; i < buf_count; i++ )
		bufs [i].clock_rate( rate );
}

void Stereo_Buffer::bass_freq( int bass )
{
	for ( int i = 0; i < buf_count; i++ )
		bufs [i].bass_freq( bass );
}

void Stereo_Buffer::clear()
{
	stereo_added = 0;
	was_stereo   = false;
	for ( int i = 0; i < buf_count; i++ )
		bufs [i].clear();
	clear_pan_events();
	pan_read_frame_ = 0;
}

void Stereo_Buffer::end_frame( blip_time_t clock_count )
{
	stereo_added = 0;
	for ( int i = 0; i < buf_count; i++ )
	{
		stereo_added |= bufs [i].clear_modified() << i;
		bufs [i].end_frame( clock_count );
	}
}

long Stereo_Buffer::read_samples( blip_sample_t* out, long count )
{
	require( !(count & 1) ); // count must be even
	count = (unsigned) count / 2;

	long avail = bufs [0].samples_avail();
	if ( count > avail )
		count = avail;
	if ( count )
	{
		// Pan events only scale the center contribution; buffers with no
		// center data use the untouched side-only path regardless of panning.
		// Stays active after the queue drains while a non-unity gain persists.
		bool const panning = !pan_events_.empty() ||
				pan_left_gain_ != pan_gain_unit ||
				pan_right_gain_ != pan_gain_unit;
		int bufs_used = stereo_added | was_stereo;
		//debug_printf( "%X\n", bufs_used );
		if ( bufs_used <= 1 )
		{
			if ( panning )
				mix_mono_pan( out, count, pan_read_frame_ );
			else
				mix_mono( out, count );
			bufs [0].remove_samples( count );
			bufs [1].remove_silence( count );
			bufs [2].remove_silence( count );
		}
		else if ( bufs_used & 1 )
		{
			if ( panning )
				mix_stereo_pan( out, count, pan_read_frame_ );
			else
				mix_stereo( out, count );
			bufs [0].remove_samples( count );
			bufs [1].remove_samples( count );
			bufs [2].remove_samples( count );
		}
		else
		{
			mix_stereo_no_center( out, count );
			bufs [0].remove_silence( count );
			bufs [1].remove_samples( count );
			bufs [2].remove_samples( count );
		}

		// Advance the pan cursor past the frames just consumed and retire any
		// events that are entirely behind it, carrying their final gains on.
		if ( panning )
		{
			long const end_frame = pan_read_frame_ + count;
			while ( !pan_events_.empty() &&
					pan_events_.front().frame + pan_events_.front().duration_frames < end_frame )
			{
				Pan_Event const& done = pan_events_.front();
				pan_left_gain_  = done.left_gain;
				pan_right_gain_ = done.right_gain;
				pan_events_.erase( pan_events_.begin() );
			}
			pan_read_frame_ = end_frame;
		}
		else
		{
			pan_read_frame_ += count;
		}

		// to do: this might miss opportunities for optimization
		if ( !bufs [0].samples_avail() )
		{
			was_stereo   = stereo_added;
			stereo_added = 0;
		}
	}

	return count * 2;
}

void Stereo_Buffer::mix_stereo( blip_sample_t* out_, int32_t count )
{
	blip_sample_t* BLIP_RESTRICT out = out_;
	int const bass = BLIP_READER_BASS( bufs [1] );
	BLIP_READER_BEGIN( left, bufs [1] );
	BLIP_READER_BEGIN( right, bufs [2] );
	BLIP_READER_BEGIN( center, bufs [0] );

	for ( ; count; --count )
	{
		int c = BLIP_READER_READ( center );
		int32_t l = c + BLIP_READER_READ( left );
		int32_t r = c + BLIP_READER_READ( right );
		if ( (int16_t) l != l )
			l = 0x7FFF - (l >> 24);

		BLIP_READER_NEXT( center, bass );
		if ( (int16_t) r != r )
			r = 0x7FFF - (r >> 24);

		BLIP_READER_NEXT( left, bass );
		BLIP_READER_NEXT( right, bass );

		out [0] = l;
		out [1] = r;
		out += 2;
	}

	BLIP_READER_END( center, bufs [0] );
	BLIP_READER_END( right, bufs [2] );
	BLIP_READER_END( left, bufs [1] );
}

void Stereo_Buffer::mix_stereo_no_center( blip_sample_t* out_, int32_t count )
{
	blip_sample_t* BLIP_RESTRICT out = out_;
	int const bass = BLIP_READER_BASS( bufs [1] );
	BLIP_READER_BEGIN( left, bufs [1] );
	BLIP_READER_BEGIN( right, bufs [2] );

	for ( ; count; --count )
	{
		int32_t l = BLIP_READER_READ( left );
		if ( (int16_t) l != l )
			l = 0x7FFF - (l >> 24);

		int32_t r = BLIP_READER_READ( right );
		if ( (int16_t) r != r )
			r = 0x7FFF - (r >> 24);

		BLIP_READER_NEXT( left, bass );
		BLIP_READER_NEXT( right, bass );

		out [0] = l;
		out [1] = r;
		out += 2;
	}

	BLIP_READER_END( right, bufs [2] );
	BLIP_READER_END( left, bufs [1] );
}

void Stereo_Buffer::mix_mono( blip_sample_t* out_, int32_t count )
{
	blip_sample_t* BLIP_RESTRICT out = out_;
	int const bass = BLIP_READER_BASS( bufs [0] );
	BLIP_READER_BEGIN( center, bufs [0] );

	for ( ; count; --count )
	{
		int32_t s = BLIP_READER_READ( center );
		if ( (int16_t) s != s )
			s = 0x7FFF - (s >> 24);

		BLIP_READER_NEXT( center, bass );
		out [0] = s;
		out [1] = s;
		out += 2;
	}

	BLIP_READER_END( center, bufs [0] );
}

// Center pan automation mixers. Only the center contribution is scaled, with
// gains interpolated per audible stereo frame; the side readers advance in the
// same order as the plain mixers so their integrators stay sample-identical.

static inline blip_sample_t pan_saturate( int32_t v )
{
	if ( (int16_t) v != v )
		v = 0x7FFF - (v >> 24);
	return (blip_sample_t) v;
}

void Stereo_Buffer::mix_stereo_pan( blip_sample_t* out_, int32_t count, long base_frame )
{
	static_assert( pan_gain_unit == 256,
			"pan gain math below assumes an 8-bit fractional unit" );
	blip_sample_t* BLIP_RESTRICT out = out_;
	int const bass = BLIP_READER_BASS( bufs [1] );
	BLIP_READER_BEGIN( left, bufs [1] );
	BLIP_READER_BEGIN( right, bufs [2] );
	BLIP_READER_BEGIN( center, bufs [0] );

	int cur_left  = pan_left_gain_;
	int cur_right = pan_right_gain_;
	size_t qi = 0;

	for ( long frame = base_frame; count; --count, ++frame )
	{
		// Skip transitions that finished before this frame, carrying their
		// end gains forward as the baseline for the next transition.
		while ( qi < pan_events_.size() &&
				pan_events_ [qi].frame + pan_events_ [qi].duration_frames < frame )
		{
			cur_left  = pan_events_ [qi].left_gain;
			cur_right = pan_events_ [qi].right_gain;
			++qi;
		}

		int gain_left  = cur_left;
		int gain_right = cur_right;
		if ( qi < pan_events_.size() && frame >= pan_events_ [qi].frame )
		{
			Pan_Event const& ev = pan_events_ [qi];
			if ( ev.duration_frames == 0 )
			{
				// Zero-length transition: cut straight to the new gain.
				gain_left  = ev.left_gain;
				gain_right = ev.right_gain;
			}
			else
			{
				// First frame keeps the old gain (step == 0), the last frame
				// reaches the new gain (step == duration_frames).
				long step = frame - ev.frame;
				if ( step > ev.duration_frames )
					step = ev.duration_frames;
				gain_left  = cur_left  +
						(ev.left_gain  - cur_left)  * step / ev.duration_frames;
				gain_right = cur_right +
						(ev.right_gain - cur_right) * step / ev.duration_frames;
			}
		}

		int c = BLIP_READER_READ( center );
		int32_t c_left  = (int32_t) ((int64_t) c * gain_left  >> 8);
		int32_t c_right = (int32_t) ((int64_t) c * gain_right >> 8);
		int32_t l = c_left  + BLIP_READER_READ( left );
		int32_t r = c_right + BLIP_READER_READ( right );

		BLIP_READER_NEXT( center, bass );
		BLIP_READER_NEXT( left, bass );
		BLIP_READER_NEXT( right, bass );

		out [0] = pan_saturate( l );
		out [1] = pan_saturate( r );
		out += 2;
	}

	BLIP_READER_END( center, bufs [0] );
	BLIP_READER_END( right, bufs [2] );
	BLIP_READER_END( left, bufs [1] );
}

void Stereo_Buffer::mix_mono_pan( blip_sample_t* out_, int32_t count, long base_frame )
{
	blip_sample_t* BLIP_RESTRICT out = out_;
	int const bass = BLIP_READER_BASS( bufs [0] );
	BLIP_READER_BEGIN( center, bufs [0] );

	int cur_left  = pan_left_gain_;
	int cur_right = pan_right_gain_;
	size_t qi = 0;

	for ( long frame = base_frame; count; --count, ++frame )
	{
		while ( qi < pan_events_.size() &&
				pan_events_ [qi].frame + pan_events_ [qi].duration_frames < frame )
		{
			cur_left  = pan_events_ [qi].left_gain;
			cur_right = pan_events_ [qi].right_gain;
			++qi;
		}

		int gain_left  = cur_left;
		int gain_right = cur_right;
		if ( qi < pan_events_.size() && frame >= pan_events_ [qi].frame )
		{
			Pan_Event const& ev = pan_events_ [qi];
			if ( ev.duration_frames == 0 )
			{
				gain_left  = ev.left_gain;
				gain_right = ev.right_gain;
			}
			else
			{
				long step = frame - ev.frame;
				if ( step > ev.duration_frames )
					step = ev.duration_frames;
				gain_left  = cur_left  +
						(ev.left_gain  - cur_left)  * step / ev.duration_frames;
				gain_right = cur_right +
						(ev.right_gain - cur_right) * step / ev.duration_frames;
			}
		}

		int c = BLIP_READER_READ( center );
		int32_t c_left  = (int32_t) ((int64_t) c * gain_left  >> 8);
		int32_t c_right = (int32_t) ((int64_t) c * gain_right >> 8);

		BLIP_READER_NEXT( center, bass );

		// No side channels are active in this path, so each output is just
		// its own pan tap of the single center stream.
		out [0] = pan_saturate( c_left );
		out [1] = pan_saturate( c_right );
		out += 2;
	}

	BLIP_READER_END( center, bufs [0] );
}
